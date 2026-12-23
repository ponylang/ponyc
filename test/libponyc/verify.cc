#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"
#include <string>
#include <string.h>
#include <vector>


#define TEST_COMPILE(src) DO(test_compile(src, "verify"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define TEST_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }


class VerifyTest : public PassTest
{};


TEST_F(VerifyTest, MainActorFunCreate)
{
  // From issue #906
  const char* src =
    "actor Main\n"
    "  fun create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "the create method of the Main actor must be a constructor");
}

TEST_F(VerifyTest, MainActorNewCreateTypeParams)
{
  const char* src =
    "actor Main\n"
    "  new create[A: Number](env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "the create constructor of the Main actor must not take type parameters");
}

TEST_F(VerifyTest, MainActorNewCreateTwoParams)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env, bogus: Bool) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "the create constructor of the Main actor must take only a single Env "
    "parameter");
}

TEST_F(VerifyTest, MainActorNewCreateParamWrongType)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Bool) =>\n"
    "    None";

  TEST_ERRORS_1(src, "must be of type Env");
}

TEST_F(VerifyTest, MainActorNoConstructor)
{
  // From issue #1259
  const char* src =
    "actor Main\n";

  TEST_ERRORS_1(src,
    "The Main actor must have a create constructor which takes only a single "
    "Env parameter");
}

TEST_F(VerifyTest, PrimitiveWithTypeParamsInit)
{
  const char* src =
    "primitive Foo[A: Number]\n"
    "  fun _init() =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "a primitive with type parameters cannot have an _init method");
}

TEST_F(VerifyTest, PrimitiveNewInit)
{
  const char* src =
    "primitive Foo\n"
    "  new _init() =>\n"
    "    None";

  TEST_ERRORS_3(src,
    "a primitive _init method must be a function",
    "a primitive _init method must use box as the receiver capability",
    "a primitive _init method must return None");
}

TEST_F(VerifyTest, PrimitiveFunRefInit)
{
  const char* src =
    "primitive Foo\n"
    "  fun ref _init() =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "a primitive _init method must use box as the receiver capability");
}

TEST_F(VerifyTest, PrimitiveInitWithTypeParams)
{
  const char* src =
    "primitive Foo\n"
    "  fun _init[A: Number]() =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "a primitive _init method must not take type parameters");
}

TEST_F(VerifyTest, PrimitiveInitWithParams)
{
  const char* src =
    "primitive Foo\n"
    "  fun _init(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "a primitive _init method must take no parameters");
}

TEST_F(VerifyTest, PrimitiveInitReturnBool)
{
  const char* src =
    "primitive Foo\n"
    "  fun _init(): Bool =>\n"
    "    true";

  TEST_ERRORS_1(src,
    "a primitive _init method must return None");
}

TEST_F(VerifyTest, PrimitiveInitPartial)
{
  const char* src =
    "primitive Foo\n"
    "  fun _init() ? =>\n"
    "    error";

  TEST_ERRORS_1(src,
    "a primitive _init method cannot be a partial function");
}

TEST_F(VerifyTest, StructFinal)
{
  const char* src =
    "struct Foo\n"
    "  fun _final() =>\n"
    "    None";

  TEST_ERRORS_1(src, "a struct cannot have a _final method");
}

TEST_F(VerifyTest, StructEmbedFieldFinal)
{
  const char* src =
    "class Foo\n"
    "  fun _final() =>\n"
    "    None\n"

    "struct Bar\n"
    "  embed f: Foo = Foo";

  TEST_ERRORS_1(src, "a struct cannot have a field with a _final method");
}

TEST_F(VerifyTest, StructEmbedFieldFinalThroughAlias)
{
  // Mid has no _final, but it embeds Foo, which has one.
  const char* src =
    "class Foo\n"
    "  fun _final() =>\n"
    "    None\n"

    "type FooAlias is Foo\n"

    "class Mid\n"
    "  embed f: FooAlias = Foo\n"

    "type MidAlias is Mid\n"

    "struct Bar\n"
    "  embed m: MidAlias = Mid";

  TEST_ERRORS_1(src, "a struct cannot have a field with a _final method");
}

TEST_F(VerifyTest, PrimitiveWithTypeParamsFinal)
{
  const char* src =
    "primitive Foo[A: Number]\n"
    "  fun _final() =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "a primitive with type parameters cannot have a _final method");
}

TEST_F(VerifyTest, ClassWithTypeParamsFinal)
{
  const char* src =
    "class Foo[A: Number]\n"
    "  fun _final() =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ActorBeFinal)
{
  const char* src =
    "actor Foo\n"
    "  be _final() =>\n"
    "    None";

  TEST_ERRORS_2(src,
    "a _final method must be a function",
    "a _final method must use box as the receiver capability");
}

TEST_F(VerifyTest, ClassFunRefFinal)
{
  const char* src =
    "class Foo\n"
    "  fun ref _final() =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "a _final method must use box as the receiver capability");
}

TEST_F(VerifyTest, ClassFinalWithTypeParams)
{
  const char* src =
    "class Foo\n"
    "  fun _final[A: Number]() =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "a _final method must not take type parameters");
}

TEST_F(VerifyTest, ClassFinalWithParams)
{
  const char* src =
    "class Foo\n"
    "  fun _final(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "a _final method must take no parameters");
}

TEST_F(VerifyTest, ClassFinalReturnBool)
{
  const char* src =
    "class Foo\n"
    "  fun _final(): Bool =>\n"
    "    true";

  TEST_ERRORS_1(src,
    "a _final method must return None");
}

TEST_F(VerifyTest, ClassFinalPartial)
{
  const char* src =
    "class Foo\n"
    "  fun _final() ? =>\n"
    "    error";

  TEST_ERRORS_1(src,
    "a _final method cannot be a partial function");
}

TEST_F(VerifyTest, TryNoError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    try None end";

  TEST_ERRORS_1(src, "try expression never results in an error");
}

TEST_F(VerifyTest, TryError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    try error end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TryTryElseError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    try try error else error end end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TryBranchedError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    try if true then error else None end end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TryCallPartialFunction)
{
  const char* src =
    "primitive Foo\n"
    "  fun partial() ? => error\n"
    "  fun apply() =>\n"
    "    try partial()? end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TryCallCurriedPartialFunction)
{
  const char* src =
    "primitive Foo\n"
    "  fun partial() ? => error\n"
    "  fun apply() =>\n"
    "    let fn = this~partial()\n"
    "    try fn()? end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TryCallChainedPartialFunction)
{
  const char* src =
    "primitive Foo\n"
    "  fun partial() ? => error\n"
    "  fun apply() =>\n"
    "    try this.>partial()? end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialFunctionNoError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() ? =>\n"
    "    None";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialFunctionSelfRecursiveOnly)
{
  // From issue #2392
  const char* src =
    "primitive Foo\n"
    "  fun apply() ? =>\n"
    "    apply()?";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialFunctionSelfRecursiveWithError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: Bool) ? =>\n"
    "    if x then error end\n"
    "    apply(x)?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialFunctionSelfRecursiveInTry)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() ? =>\n"
    "    try\n"
    "      apply()?\n"
    "    end";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialFunctionSelfRecursiveInTryElse)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() ? =>\n"
    "    try\n"
    "      apply()?\n"
    "    else\n"
    "      apply()?\n"
    "    end";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialFunctionSelfRecursiveInBranch)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: Bool) ? =>\n"
    "    if x then\n"
    "      apply(x)?\n"
    "    end";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialFunctionSelfRecursiveDifferentArgs)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply(x: Bool) ? =>\n"
    "    apply(not x)?";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialFunctionRecursiveOnUnionType)
{
  const char* src =
    "type Step is (StepA | StepB)\n"
    "\n"
    "primitive StepA\n"
    "  fun run(next: Step) ? =>\n"
    "    next.run(StepB)?\n"
    "\n"
    "primitive StepB\n"
    "  fun run(next: Step) ? =>\n"
    "    error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialFunctionSelfRecursiveChainedCall)
{
  const char* src =
    "class Foo\n"
    "  fun other(): Foo ? => error\n"
    "  fun apply(): Foo ? =>\n"
    "    apply()?.other()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialFunctionSelfRecursiveViaTypeAlias)
{
  const char* src =
    "type MyFoo is Foo ref\n"
    "class Foo\n"
    "  fun ref apply(x: Bool): Bool ? =>\n"
    "    let f: MyFoo = this\n"
    "    f.apply(x)?";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialFunctionSelfRecursiveViaTypeAliasWithError)
{
  const char* src =
    "type MyFoo is Foo ref\n"
    "class Foo\n"
    "  fun ref apply(x: Bool): Bool ? =>\n"
    "    if x then error end\n"
    "    let f: MyFoo = this\n"
    "    f.apply(x)?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialDefaultCallsItsOwnSpecialization)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? => f[U8]()?\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialSpecializationCallsTheDefault)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? => error\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => f[U16]()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialDefaultCallsOnlyItself)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? => f[U16]()?\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => error";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialSpecializationCallsOnlyItself)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? => error\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => f[U8]()?";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialDefaultPassesItsOwnTypeParameter)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? => f[T]()?\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => error";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialSpecializationPassesItsOwnTypeParameter)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? => error\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => f[T]()?";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialDefaultPassesItsNarrowedTypeParameter)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? =>\n"
    "    iftype T <: U16 then f[T]()? else f[T]()? end\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => error";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialDefaultPassesItsOwnTypeParametersInAnotherOrder)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[A: Any val, B: Any val](): U8 ? => f[B, A]()?\n"
    "  fun f[A: Any val, B: Any val](): U8 iftype A <: U8 ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialSpecializationCallsWithAnUndecidedGuard)
{
  // The guard is undecided for [B, A], so the call can run the default.
  const char* src =
    "primitive Foo\n"
    "  fun f[A: Any val, B: Any val](): U8 ? => error\n"
    "  fun f[A: Any val, B: Any val](): U8 iftype A <: U8 ? => f[B, A]()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialDefaultAndSpecializationCallEachOther)
{
  // Two methods that call each other are accepted outside a method group too.
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? => f[U8]()?\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => f[U16]()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialDefaultPassesAnAliasOfItsOwnTypeParameter)
{
  // An alias of a type parameter can have another capability, so the call
  // isn't taken as a call that runs the default again.
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? => f[T!]()?\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialDefaultCallsItselfUnderATypeParameterGuard)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(): U8 ? => f()?\n"
    "  fun f(): U8 iftype A <: U8 ? => error";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialSpecializationCallsItselfUnderATypeParameterGuard)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(): U8 ? => error\n"
    "  fun f(): U8 iftype A <: U8 ? => f()?";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialDefaultCallsItselfOnAReceiverWithItsOwnTypeArguments)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(x: Foo[A] box): U8 ? => x.f(x)?\n"
    "  fun f(x: Foo[A] box): U8 iftype A <: U8 ? => error";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialDefaultCallsAReceiverWithOtherTypeArguments)
{
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(): U8 ? => Foo[U8].f()?\n"
    "  fun f(): U8 iftype A <: U8 ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialDefaultPassesItsTypeParameterToTheReceiverType)
{
  // The guard takes the receiver's type argument, which is T here and not A.
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create() => None\n"
    "  fun f[T: Any val](x: Foo[T] box): U8 ? => x.f[T](x)?\n"
    "  fun f[T: Any val](x: Foo[T] box): U8 iftype A <: U8 ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialSpecializationPassesItsTypeParameterToTheReceiverType)
{
  // Foo[U8].f[U16] runs the specialization, which calls Foo[U16].f[U16]: the
  // default.
  const char* src =
    "class Foo[A: Any val]\n"
    "  new create() => None\n"
    "  fun f[T: Any val](): U8 ? => error\n"
    "  fun f[T: Any val](): U8 iftype A <: U8 ? => Foo[T].f[T]()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialDefaultConstructorCallsItsOwnSpecialization)
{
  const char* src =
    "class Foo\n"
    "  new create[T: Any val]() ? => Foo.create[U8]()?\n"
    "  new create[T: Any val]() iftype T <: U8 ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialSpecializationConstructorCallsOnlyItself)
{
  const char* src =
    "class Foo\n"
    "  new create[T: Any val]() ? => error\n"
    "  new create[T: Any val]() iftype T <: U8 ? => Foo.create[U8]()?";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialDefaultChainsToItsOwnSpecialization)
{
  const char* src =
    "class Foo\n"
    "  fun f[T: Any val](): U8 ? => this.>f[U8]()?; 0\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialSpecializationChainsOnlyToItself)
{
  const char* src =
    "class Foo\n"
    "  fun f[T: Any val](): U8 ? => error\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => this.>f[U8]()?; 0";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialDefaultInfersItsOwnSpecialization)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](x: T): U8 ? => f(U8(1))?\n"
    "  fun f[T: Any val](x: T): U8 iftype T <: U8 ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialDefaultInfersItsOwnTypeParameter)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](x: T): U8 ? => f(x)?\n"
    "  fun f[T: Any val](x: T): U8 iftype T <: U8 ? => error";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialLaterSpecializationCallsOnlyItself)
{
  const char* src =
    "primitive Foo\n"
    "  fun f[T: Any val](): U8 ? => error\n"
    "  fun f[T: Any val](): U8 iftype T <: U8 ? => error\n"
    "  fun f[T: Any val](): U8 iftype T <: U16 ? => f[U16]()?";

  TEST_ERRORS_1(src, "function signature is marked as partial but the function "
    "body cannot raise an error");
}

TEST_F(VerifyTest, PartialFunctionError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() ? =>\n"
    "    error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialFunctionBranchedError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() ? =>\n"
    "    if true then error else None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialFunctionCallPartialFunction)
{
  const char* src =
    "primitive Foo\n"
    "  fun partial() ? => error\n"
    "  fun apply() ? =>\n"
    "    partial()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialFunctionCallCurriedPartialFunction)
{
  const char* src =
    "primitive Foo\n"
    "  fun partial() ? => error\n"
    "  fun apply() ? =>\n"
    "    let fn = this~partial()\n"
    "    fn()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialFunctionCallNonPartialFunction)
{
  const char* src =
    "primitive Foo\n"
    "  fun non_partial() => None\n"
    "  fun apply() =>\n"
    "    non_partial()?";

  TEST_ERRORS_1(src, "call is partial but the method is not");
}

TEST_F(VerifyTest, NonPartialFunctionCallPartialFunction)
{
  const char* src =
    "primitive Foo\n"
    "  fun partial() ? => error\n"
    "  fun apply() ? =>\n"
    "    partial()";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

TEST_F(VerifyTest, NonPartialFunctionCallPartialFunctionWithTypeArgs)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/5332
  // A qualified call to a partial method should emit the error exactly once.
  const char* src =
    "class Foo\n"
    "  fun partial[A: Any val](x: A): A ? => error\n"
    "  fun apply() ? =>\n"
    "    partial[U32](42)";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

TEST_F(VerifyTest, PartialFunctionCallNonPartialFunctionWithTypeArgs)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/5332
  // A qualified call to a non-partial method should emit the error
  // exactly once when an extraneous question mark is present.
  const char* src =
    "class Foo\n"
    "  fun non_partial[A: Any val](x: A): A => x\n"
    "  fun apply() =>\n"
    "    non_partial[U32](42)?";

  TEST_ERRORS_1(src, "call is partial but the method is not");
}

TEST_F(VerifyTest, NonPartialFunctionCallPartialFunctionWithTypeArgsChain)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/5332
  // A qualified `.>` chain call to a partial method should also emit
  // the error exactly once.
  const char* src =
    "class Foo\n"
    "  fun partial[A: Any val](x: A): A ? => error\n"
    "  fun apply() ? =>\n"
    "    this.>partial[U32](42)";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

TEST_F(VerifyTest, NonPartialConstructorCallPartialConstructorWithTypeArgs)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/5332
  // A qualified call to a partial constructor with type arguments should
  // emit the error exactly once.
  const char* src =
    "class Foo\n"
    "  new create[A: Any val](x: A) ? => error\n"
    "primitive Bar\n"
    "  fun apply() ? =>\n"
    "    Foo.create[U32](42)";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

TEST_F(VerifyTest, NonPartialFunctionCallPartialFunctionWithDefaultTypeArgs)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/5332
  // The wrap shape also arises when a method's type parameters have
  // defaults and the caller omits explicit type arguments. The error
  // must still be emitted exactly once.
  const char* src =
    "class Foo\n"
    "  fun partial[A: Any val = U32](x: A): A ? => error\n"
    "  fun apply() ? =>\n"
    "    partial(U32(42))";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

TEST_F(VerifyTest, AddressOfFunctionWithTypeArgs)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/5332: taking
  // the address of a method with type arguments must not trigger a compiler
  // assertion.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(addressof fn[U32])\n"
    "  fun fn[A: Any val]() => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, BareMethodMustHandleError)
{
  const char* src =
    "primitive Foo\n"
    "  fun @apply() =>\n"
    "    error";

  TEST_ERRORS_1(src, "a bare method must handle any potential error");
}

TEST_F(VerifyTest, BareLambdaMustHandleError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    @{() => error}";

  TEST_ERRORS_1(src, "a bare method must handle any potential error");
}

TEST_F(VerifyTest, NonPartialFunctionError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    error";

  TEST_ERRORS_1(src, "function signature is not marked as partial but the "
    "function body can raise an error");
}

TEST_F(VerifyTest, ErroringBehaviourError)
{
  const char* src =
    "actor Foo\n"
    "  be apply() =>\n"
    "    error";

  TEST_ERRORS_1(src, "a behaviour must handle any potential error");
}

TEST_F(VerifyTest, ErroringActorConstructorError)
{
  const char* src =
    "actor Foo\n"
    "  new create() =>\n"
    "    error";

  TEST_ERRORS_1(src, "an actor constructor must handle any potential error");
}

TEST_F(VerifyTest, TraitPartialFunctionNoError)
{
  const char* src =
    "trait Foo\n"
    "  fun apply() ? =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TraitNonPartialFunctionError)
{
  const char* src =
    "trait Foo\n"
    "  fun apply() =>\n"
    "    error";

  TEST_ERRORS_1(src, "function signature is not marked as partial but the "
    "function body can raise an error");
}

TEST_F(VerifyTest, InterfacePartialFunctionNoError)
{
  const char* src =
    "interface Foo\n"
    "  fun apply() ? =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, InterfaceNonPartialFunctionError)
{
  const char* src =
    "interface Foo\n"
    "  fun apply() =>\n"
    "    error";

  TEST_ERRORS_1(src, "function signature is not marked as partial but the "
    "function body can raise an error");
}

TEST_F(VerifyTest, TraitPartialCallMissingQuestionMark)
{
  const char* src =
    "trait T\n"
    "  fun f1() ? => error\n"
    "  fun f2() ? => f1()";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

TEST_F(VerifyTest, TraitPartialCallWithQuestionMark)
{
  const char* src =
    "trait T\n"
    "  fun f1() ? => error\n"
    "  fun f2() ? => f1()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TraitPartialChainCallMissingQuestionMark)
{
  const char* src =
    "trait T\n"
    "  fun f1() ? => error\n"
    "  fun f2() ? => this.>f1()";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

TEST_F(VerifyTest, TraitNonPartialCallWithQuestionMark)
{
  const char* src =
    "trait T\n"
    "  fun f1() => None\n"
    "  fun f2() => f1()?";

  TEST_ERRORS_1(src, "call is partial but the method is not");
}

TEST_F(VerifyTest, TraitPartialConstructorCallMissingQuestionMark)
{
  const char* src =
    "class C\n"
    "  new partial() ? => error\n"
    "trait T\n"
    "  fun f() ? => C.partial()";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

TEST_F(VerifyTest, TraitInheritsTraitPartialBodyStillCompiles)
{
  const char* src =
    "trait T1\n"
    "  fun f1() ? => error\n"
    "  fun f2() ? => f1()?\n"
    "trait T2 is T1\n"
    "class C is T2";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TraitInheritsTraitPartialCallMissingQuestionMark)
{
  const char* src =
    "trait T1\n"
    "  fun f1() ? => error\n"
    "trait T2 is T1\n"
    "  fun f2() ? => f1()";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

// Defensive regression: interfaces have always errored correctly here
// (the trait-skip in verify/verify_call.c only matches TK_TRAIT). This guards
// against accidentally broadening that skip to interfaces.
TEST_F(VerifyTest, InterfacePartialCallMissingQuestionMark)
{
  const char* src =
    "interface I\n"
    "  fun f1() ? => error\n"
    "  fun f2() ? => f1()";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

TEST_F(VerifyTest, IfTypeError)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"

    "primitive Foo\n"
    "  fun apply[X: (A|B)]() =>\n"
    "    iftype X <: A then\n"
    "      error\n"
    "    end\n";

  TEST_ERRORS_1(src, "function signature is not marked as partial but the "
    "function body can raise an error");
}

TEST_F(VerifyTest, NonPartialSugaredApplyCall)
{
  const char* src =
    "primitive Bar\n"
    "  new create() => None\n"
    "  fun apply() => None\n"

    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let bar = Bar\n"
    "    bar()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialSugaredApplyCall)
{
  const char* src =
    "primitive Bar\n"
    "  new create() => None\n"
    "  fun apply() ? => error\n"

    "primitive Foo\n"
    "  fun apply() ? =>\n"
    "    let bar = Bar\n"
    "    bar()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, NonPartialSugaredApplyCallAfterSugaredConstructor)
{
  const char* src =
    "primitive Bar\n"
    "  new create() => None\n"
    "  fun apply() => None\n"

    "primitive Foo\n"
    "  fun apply() =>\n"
    "    Bar()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialSugaredApplyCallAfterSugaredConstructor)
{
  const char* src =
    "primitive Bar\n"
    "  new create() => None\n"
    "  fun apply() ? => error\n"

    "primitive Foo\n"
    "  fun apply() ? =>\n"
    "    Bar()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, NonPartialSugaredBinaryOperatorCall)
{
  const char* src =
    "class val Bar\n"
    "  new val create() => None\n"
    "  fun val add(other: Bar): Bar => this\n"

    "primitive Foo\n"
    "  fun apply(): Bar =>\n"
    "    Bar + Bar";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialSugaredBinaryOperatorCall)
{
  const char* src =
    "class val Bar\n"
    "  new val create() => None\n"
    "  fun val add_partial(other: Bar): Bar ? => error\n"

    "primitive Foo\n"
    "  fun apply(): Bar ? =>\n"
    "    Bar +? Bar";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialTraitCall)
{
  // From issue #2228
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b = B\n"

    "trait A\n"
    "  fun a1() ?\n"
    "  fun a2() ? => a1()?\n"

    "class B is A\n"
    "  fun a1() =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LambdaTypeGenericAliased)
{
  const char* src =
    "type Foo[T] is {(T): T}";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialFunCallInTryBlock)
{
  // From issue #2146
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try partial()? else partial()? end\n"
    "fun partial() ? => error";

  {
      const char* errs[] =
        {"an actor constructor must handle any potential error", NULL};
      const char* frame1[] = {"an error can be raised here", NULL};
      const char** frames[] = {frame1, NULL};
      DO(test_expected_error_frames(src, "verify", errs, frames));
  }
}

TEST_F(VerifyTest, ConsumeVarReassignTrySameExpressionPartial)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C): C iso^ ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c = P(consume c) ?\n"
        "end\n";

  // Outside a loop, the else clause sees c consumed when P raises an error.
  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarReassignTrySameExpressionPartialInLoop)
{
  // Each path through the body assigns c again or leaves the loop by an
  // error. Code doesn't have to reassign c before an error leaves the loop.
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C): C iso^ ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  while true do\n"
        "    c = P(consume c) ?\n"
        "  end\n"
        "end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarReassignTrySameExpression)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c = consume c\n"
        "  error\n"
        "end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarReassignTrySameExpressionTryElse)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c = try error else consume c end\n"
        "  error\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarReassignTrySameExpressionTryError)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c = (try error else error end; consume c)\n"
        "end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, ConsumeVarReassignTrySameExpressionIfError)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c = if true then error else consume c end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarReassignTrySameExpressionIfErrorInLoop)
{
  // Each path through the body assigns c again or leaves the loop by an
  // error. Code doesn't have to reassign c before an error leaves the loop.
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  while true do\n"
        "    c = if true then error else consume c end\n"
        "  end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarReassignTrySameExpressionAs)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "var x: (C | None) = None\n"
        "try\n"
        "  c = (x as C; consume c)\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarReassignTrySameExpressionAsInLoop)
{
  // Each path through the body assigns c again or leaves the loop by an
  // error. Code doesn't have to reassign c before an error leaves the loop.
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "var x: (C | None) = None\n"
        "try\n"
        "  while true do\n"
        "    c = (x as C; consume c)\n"
        "  end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, AsFieldAssignInTry)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/3604
  // Assigning to a field on the result of `as` inside a try block should not
  // produce a spurious "can't reassign to a consumed identifier" error.
  const char* src =
    "class Wumpus\n"
    "  var hunger: USize = 0\n"
    "  fun ref self(): Wumpus => this\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let a: (Wumpus | None) = Wumpus\n"
        "try\n"
        "  (a as Wumpus).hunger = 1\n"
        "end\n"
        "let b: (Wumpus | None) = Wumpus\n"
        "try\n"
        "  (b as Wumpus).self().hunger = 2\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldReassignTrySameExpressionPartial)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C): C iso^ ? => error\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c = P(consume c) ?\n"
        "end\n";

  // The partial call raises an error that leaves the assignment with c
  // consumed.
  const char* errs[] = {
    "this error leaves the assignment to 'c' while 'c' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 9, 20, "the assignment to 'c' is here", 9, 5));
  DO(check_info_at("'c' is consumed here", 9, 9));
}

TEST_F(VerifyTest, ConsumeVarFieldReassignTrySameExpression)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c = consume c\n"
        "  error\n"
        "end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldReassignTrySameExpressionTryElse)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c = try error else consume c end\n"
        "  error\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldReassignTrySameExpressionTryError)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c = (try error else error end; consume c)\n"
        "end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, ConsumeVarFieldReassignTrySameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c = if true then error else consume c end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldReassignTrySameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "var x: (C | None) = None\n"
        "try\n"
        "  c = (x as C; consume c)\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldReassignTry)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  let d = consume c\n"
        "  c = consume d\n"
        "  error\n"
        "end\n";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeVarFieldReassignSameExpressionPartial)
{
  const char* src =
    "class iso C\n"

    "primitive P\n"
      "fun apply(c: C): C iso^ ? => error\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = P(consume c) ?";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c' while 'c' is consumed");
}

TEST_F(VerifyTest, ConsumeVarFieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = consume c\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldReassignSameExpressionTryElse)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = try error else consume c end\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldReassignSameExpressionTryError)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = (try error else error end; consume c)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, ConsumeVarFieldReassignSameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = if true then error else consume c end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldReassignSameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var x: (C | None) = None\n"
        "c = (x as C; consume c)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldReassign)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let d = consume c\n"
        "c = consume d";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest,
  ConsumeVarFieldReassignSameExpressionConsumedReferenceFunction)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = blah(consume c)\n"
        "error\n"

      "fun ref blah(d: C): C iso^ =>\n"
        "c = consume c\n"
        "consume d";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldReassignSameExpressionFunctionReference)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do2() => c\n"

      "fun ref do1(z: C): C iso^ =>\n"
        "do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c = do1(consume c)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldReassignSameExpressionTraitFunctionReference)
{
  const char* src =
    "class iso C\n"

    "trait T\n"
      "fun ref do1(z: C): C iso^ => consume z\n"

    "class D is T\n"

    "actor Main\n"
      "var c: C\n"
      "var d: T\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = D\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = d.do1(consume c)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldReassignSameExpressionTraitConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"

    "trait T\n"
      "fun ref do1(z: C): C iso^ => consume z\n"

    "class D is T\n"

    "actor Main\n"
      "var c: C\n"
      "var d: D\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = D\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = d.do1(consume c)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeVarFieldReassignSameExpressionInterfaceFunctionReference)
{
  const char* src =
    "class iso C\n"

    "interface I\n"
      "fun ref do1(z: C): C iso^ => consume z\n"

    "class D is I\n"

    "actor Main\n"
      "var c: C\n"
      "var d: I\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = D\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = d.do1(consume c)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldReassignSameExpressionInterfaceConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"

    "interface I\n"
      "fun ref do1(z: C): C iso^ => consume z\n"

    "class D is I\n"

    "actor Main\n"
      "var c: C\n"
      "var d: D\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = D\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c = d.do1(consume c)\n"
        "error";

  TEST_COMPILE(src);
}

#define CONSUMED_FIELD_REFERENCED \
  "Cannot reference consumed field or a field of the same type after consume" \
  " or in any function called."

TEST_F(VerifyTest, CtorShorthandOnUnassignedLocalAllowed)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  fun f() =>\n"
    "    var m: Item\n"
    "    m = m.create()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, CtorShorthandOnUnassignedTypeParamLocalRejected)
{
  // Constructor shorthand doesn't apply to a type parameter, so the call reads
  // m.
  const char* src =
    "interface Makeable\n"
    "  new create()\n"
    "class C\n"
    "  fun f[A: Makeable ref]() =>\n"
    "    var m: A\n"
    "    m = m.create()";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, CtorShorthandOnTypeParamLocalInOwnInitialiserRejected)
{
  const char* src =
    "interface Makeable\n"
    "  new create()\n"
    "class C\n"
    "  fun f[A: Makeable ref]() =>\n"
    "    let m: A = m.create()";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, CtorShorthandOnUnassignedTypeParamFieldRejected)
{
  const char* src =
    "interface Makeable\n"
    "  new create()\n"
    "class H[A: Makeable ref]\n"
    "  var f: A\n"
    "  new create() =>\n"
    "    f = f.create()";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, CtorShorthandOnUnassignedViewpointLocalRejected)
{
  // `this->Item ref` doesn't simplify to a concrete type, so constructor
  // shorthand doesn't apply.
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "  fun box f() =>\n"
    "    var m: this->Item ref\n"
    "    let q: Item = m.create()\n"
    "    m = this";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, CtorShorthandOnUnassignedFieldsAllowed)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "type Alias is Item\n"
    "class C\n"
    "  var f: Item\n"
    "  let g: Item\n"
    "  embed e: Item\n"
    "  var a: Alias\n"
    "  var t: Item\n"
    "  new create() =>\n"
    "    f = f.create()\n"
    "    g = g.create()\n"
    "    e = e.create()\n"
    "    a = a.create()\n"
    "    t = this.t.create()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, CtorShorthandOnUnassignedTypeParamLetFieldRejected)
{
  const char* src =
    "interface Makeable\n"
    "  new create()\n"
    "class H[A: Makeable ref]\n"
    "  let f: A\n"
    "  new create() =>\n"
    "    f = f.create()";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, CtorShorthandOnUnassignedLocalWithInferredTypeRejected)
{
  // The break skips the declaration of s. Constructor shorthand doesn't apply
  // to a local with no written type, so the call reads s.
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  fun f(c: Bool): Item =>\n"
    "    while if c then break end; let s = Item; false do\n"
    "      Item\n"
    "    else\n"
    "      s.create()\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, CtorShorthandOnUnassignedLocalWithWrittenTypeAllowed)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  fun f(c: Bool): Item =>\n"
    "    while if c then break end; let s: Item = Item; false do\n"
    "      Item\n"
    "    else\n"
    "      s.create()\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  CtorShorthandOnTypeParamFieldAssignedInShortCircuitRhsRejected)
{
  // The right side of the and doesn't always run, so x can be unassigned at
  // the call.
  const char* src =
    "interface Makeable\n"
    "  new create()\n"
    "class K[A: Makeable ref]\n"
    "  var x: A\n"
    "  new create(a: A, c: Bool) =>\n"
    "    if c and (x = a; true) then None end\n"
    "    x.create()\n"
    "    x = a";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, CtorShorthandOnUnassignedInferredLocalInLambdaRejected)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  fun f(): {(Bool): Item} =>\n"
    "    {(c: Bool): Item =>\n"
    "      while if c then break end; let s = Item; false do\n"
    "        Item\n"
    "      else\n"
    "        s.create()\n"
    "      end\n"
    "    }";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  CtorShorthandOnTypeParamLocalConsumedInShortCircuitRhsRejected)
{
  // The right side of the and can consume m, and constructor shorthand doesn't
  // apply to a type parameter, so the call reads m.
  const char* src =
    "interface Makeable\n"
    "  new iso create()\n"
    "class C\n"
    "  fun f[A: Makeable iso](a: A, c: Bool) =>\n"
    "    var m: A = consume a\n"
    "    if c and (let q: A = consume m; true) then None end\n"
    "    m = m.create()";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, CtorShorthandOnLocalConsumedInShortCircuitRhsAllowed)
{
  const char* src =
    "class Item\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(a: Item iso, c: Bool) =>\n"
    "    var m: Item iso = consume a\n"
    "    if c and (let q: Item iso = consume m; true) then None end\n"
    "    m = m.create()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, CtorShorthandOnTypeParamFieldInRepeatElseRejected)
{
  // The continue runs the else clause before x is assigned.
  const char* src =
    "interface Makeable\n"
    "  new create()\n"
    "class K[A: Makeable ref]\n"
    "  var x: A\n"
    "  new create(a: A, c: Bool) =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      x = a\n"
    "    until c\n"
    "    else\n"
    "      if c and (x = a; true) then\n"
    "        x.create()\n"
    "      end\n"
    "      x = a\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandInReassignment)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandThroughThis)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; this.f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandWithTypeArgs)
{
  const char* src =
    "class C\n"
    "  new iso create[A]() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C.create[U8]() end\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; f.create[U8]())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandActorConstructor)
{
  const char* src =
    "actor A\n"
    "  new create() => None\n"
    "class Holder\n"
    "  var a: A = A\n"
    "  fun ref reset() =>\n"
    "    a = (consume a; a.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandInBehaviour)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "actor Main\n"
    "  var f: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    reset()\n"
    "  be reset() =>\n"
    "    f = (consume f; f.create())";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandInConstructor)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso\n"
    "  new create() =>\n"
    "    f = recover C end\n"
    "    f = (consume f; f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandInFieldInitialiser)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  var g: U8 = (f = (consume f; f.create()); 0)\n"
    "  var h: U8 = (f = (consume f; this.f.create()); 0)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandInTupleReassignment)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  var g: U8 = 0\n"
    "  fun ref reset() =>\n"
    "    (f, g) = (consume f; (f.create(), 1))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeStructVarFieldCtorShorthand)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "struct Holder\n"
    "  var f: C iso = recover C end\n"
    "  new create() => None\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorCallBeforeConsume)
{
  // Before the consume, `f` is assigned, so `f.create()` is an ordinary
  // constructor call.
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "primitive Take\n"
    "  fun apply(a: C iso, b: C iso): C iso^ => consume b\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref reset() =>\n"
    "    f = Take(f.create(), consume f)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandInRecover)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; recover f.create() end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandInObjectLiteralInitialiser)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "primitive Take\n"
    "  fun apply(o: Any ref, b: C iso): C iso^ => consume b\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref reset() =>\n"
    "    f = (consume f\n"
    "      Take(object ref var g: C iso = f.create() end, recover C end))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeObjectLiteralVarFieldCtorShorthandInMethod)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      var x: C iso = recover C end\n"
    "      fun ref m() => x = (consume x; x.create())\n"
    "    end\n"
    "    o.m()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeActorObjectLiteralVarFieldCtorShorthandInInitialiser)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      var g: C iso = recover C end\n"
    "      var h: C iso = (g = (consume g; this.g.create()); recover C end)\n"
    "      be go() => None\n"
    "    end\n"
    "    o.go()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLambdaCaptureCtorShorthandInBody)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(x: C iso = recover C end) =>\n"
    "      x = (consume x; x.create())}\n"
    "    fn()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorOnParenthesisedThisRejected)
{
  // A parenthesised receiver is not constructor shorthand, so this call reads
  // the consumed field.
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; (this).f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ConsumeObjectLiteralFieldCtorOnParenthesisedFieldRejected)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "primitive T\n"
    "  fun two(a: C iso, b: C iso): C iso^ => consume a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    object\n"
    "      var a: C iso = recover C end\n"
    "      var b: U8 = (a = T.two(consume a, (a).create()); 1)\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ConsumeFieldReassignedThroughParentheses)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "primitive T\n"
    "  fun take(a: C iso): C iso^ => consume a\n"
    "class Inner\n"
    "  var f: C iso = recover C end\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  var i: Inner = Inner\n"
    "  fun ref on_this() => (this).f = T.take(consume this.f)\n"
    "  fun ref nested() => (this.i).f = T.take(consume this.i.f)\n"
    "  fun ref inner() => ((this).i).f = T.take(consume this.i.f)\n"
    "  fun ref on_local(h: Holder ref) =>\n"
    "    ((h)).f = T.take(consume h.f)\n"
    "  fun ref in_tuple() =>\n"
    "    (let a: U8, (this).f) = (1, T.take(consume this.f))\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldThroughParentheses)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "primitive T\n"
    "  fun take(a: C iso): C iso^ => consume a\n"
    "class Inner\n"
    "  var f: C iso = recover C end\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  var i: Inner = Inner\n"
    "  fun ref on_this() => f = T.take(consume (this).f)\n"
    "  fun ref twice() => this.f = T.take(consume ((this)).f)\n"
    "  fun ref nested() => i.f = T.take(consume (this.i).f)\n"
    "  fun ref inner() => i.f = T.take(consume ((this).i).f)\n"
    "  fun ref on_local(h: Holder ref) => h.f = T.take(consume (h).f)\n"
    "  fun ref on_nested_local(h: Holder ref) =>\n"
    "    h.i.f = T.take(consume (h).i.f)\n"
    "  fun ref in_actor_literal(h: Holder ref) =>\n"
    "    h.i.f = (object\n"
    "      var z: C iso = consume (h).i.f\n"
    "      be g() => None\n"
    "      end; recover C end)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldThroughParenthesesUsedAfterRejected)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun tag m() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref g() => f = (consume (this).f; f.m(); recover C end)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "can't use a consumed local or field in an expression", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, ConsumeFieldOfAParenthesizedValueRejected)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref me(): Holder ref => this\n"
    "  fun ref call() => f = consume (me()).f\n"
    "  fun ref sequence() => f = consume (None; this).f\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* consume =
    "Consume expressions must specify an identifier or field";
  const char* errs[] = {consume, consume, NULL};
  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(VerifyTest, ConsumeFieldNotReassignedThroughParenthesesRejected)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "primitive T\n"
    "  fun take(a: C iso): C iso^ => consume a\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  var g: C iso = recover C end\n"
    "  fun ref other() => (this).g = T.take(consume this.f)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same "
    "expression");
}

TEST_F(VerifyTest, ConsumeVarFieldCtorOnCallResultFieldRejected)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref me(): Holder ref => this\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; me().f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);
}

TEST_F(VerifyTest, ConsumeLocalFieldCtorOnParenthesisedLocalRejected)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.f = (consume h.f; (h).f.create())";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ConsumeLocalFieldCtorShorthandRejected)
{
  // On a field, constructor shorthand applies only to a field on `this`.
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.f = (consume h.f; h.f.create())";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 8, 26, "'h.f' is consumed here", 8, 12));
}

TEST_F(VerifyTest, ConsumeParamFieldCtorShorthandRejected)
{
  // On a field, constructor shorthand applies only to a field on `this`.
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "primitive Reset\n"
    "  fun apply(h: Holder ref) =>\n"
    "    h.f = (consume h.f; h.f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Reset(Holder)";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 7, 26, "'h.f' is consumed here", 7, 12));
}

TEST_F(VerifyTest, ConsumeNestedFieldCtorShorthandRejected)
{
  // On a field, constructor shorthand applies only to a field on `this`.
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Inner\n"
    "  var f: C iso = recover C end\n"
    "class Holder\n"
    "  var a: Inner ref = Inner\n"
    "  fun ref reset() =>\n"
    "    a.f = (consume a.f; a.f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 8, 26, "'a.f' is consumed here", 8, 12));
}

TEST_F(VerifyTest, ConsumeParamFieldCtorOnThisFieldRejected)
{
  // `h` can alias `this`, so `f` can be the consumed field.
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref reset(h: Holder ref) =>\n"
    "    h.f = (consume h.f; f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset(Holder)";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorOnOtherObjectFieldRejected)
{
  // `h` can alias `this`, so `h.f` can be the consumed field.
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  var h: Holder ref = Holder.none()\n"
    "  new none() => None\n"
    "  new create() => h = this\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; h.f.create())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorInCalledFunctionRejected)
{
  // In `helper`, `f` is not the consumed binding, so `f.create()` there is
  // an ordinary constructor call that evaluates `f`.
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "class Holder\n"
    "  var f: C iso = recover C end\n"
    "  fun ref helper(): C iso^ => f.create()\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; helper())\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, e);
  ASSERT_EQ(5u, e->line);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandArgumentReadRejected)
{
  const char* src =
    "class C\n"
    "  new iso create_with(n: USize) => None\n"
    "class Holder\n"
    "  var f: C iso = recover C.create_with(0) end\n"
    "  fun box peek(): USize => digestof f\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; f.create_with(peek()))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);

  // The read is in `peek`, not the constructor shorthand's receiver.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, e);
  ASSERT_EQ(5u, e->line);
}

TEST_F(VerifyTest, ConsumeVarFieldCtorShorthandBodyReadRejected)
{
  const char* src =
    "class Node\n"
    "  new ref make() => None\n"
    "  new ref peek(h: Holder box) => let n = digestof h.f\n"
    "class Holder\n"
    "  var f: Node ref = Node.make()\n"
    "  fun ref reset() =>\n"
    "    f = (consume f; f.peek(this))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder.reset()";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);

  // The read is in the constructor's body, not its receiver.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, e);
  ASSERT_EQ(3u, e->line);
}

TEST_F(VerifyTest, ConsumeVarFieldReadInIftypeInTraitDefaultMethod)
{
  // From issue #6977
  const char* src =
    "class Token\n"
      "var v: U64\n"
      "new iso create(v': U64) => v = v'\n"
    "class Box\n"
      "var c: Token iso\n"
      "new ref create(t: Token iso) => c = consume t\n"
    "class Holder\n"
      "var t: (Token tag | None) = None\n"
      "new ref create() => None\n"
    "trait Helper[A1, A2]\n"
      "fun steal(a: A1, x: Token iso, h: Holder ref): Token iso^ =>\n"
        "iftype A1 <: Box ref then\n"
        "  h.t = a.c\n"
        "end\n"
        "consume x\n"
    "class Reader[B] is Helper[B, B]\n"
      "new ref create() => None\n"
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let b = Box(Token(42))\n"
        "let r = Reader[Box ref]\n"
        "let h = Holder\n"
        "b.c = r.steal(b, consume b.c, h)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldReadInIftypeInTraitDefaultMethodCompoundTypeArg)
{
  // From issue #6977
  // The class passes a union as the narrowed type argument.
  const char* src =
    "class Token\n"
      "var v: U64\n"
      "new iso create(v': U64) => v = v'\n"
    "class Box\n"
      "var c: Token iso\n"
      "new ref create(t: Token iso) => c = consume t\n"
    "class Holder\n"
      "var t: (Token tag | None) = None\n"
      "new ref create() => None\n"
    "trait Helper[A1, A2]\n"
      "fun steal(a: A1, x: Token iso, h: Holder ref): Token iso^ =>\n"
        "iftype A1 <: Box ref then\n"
        "  h.t = a.c\n"
        "end\n"
        "consume x\n"
    "class Reader[B] is Helper[(B | None), B]\n"
      "new ref create() => None\n"
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let b = Box(Token(42))\n"
        "let r = Reader[Box ref]\n"
        "let h = Holder\n"
        "b.c = r.steal(b, consume b.c, h)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldReadInNestedIftypeInTraitDefaultMethod)
{
  // From issue #6977
  // The receiver's narrowed constraint is another narrowed type parameter.
  const char* src =
    "class Token\n"
      "var v: U64\n"
      "new iso create(v': U64) => v = v'\n"
    "class Box\n"
      "var c: Token iso\n"
      "new ref create(t: Token iso) => c = consume t\n"
    "class Holder\n"
      "var t: (Token tag | None) = None\n"
      "new ref create() => None\n"
    "trait Helper[A1, A2]\n"
      "fun steal(a2: A2, x: Token iso, h: Holder ref): Token iso^ =>\n"
        "iftype A1 <: Box ref then\n"
        "  iftype A2 <: A1 then\n"
        "    h.t = a2.c\n"
        "  end\n"
        "end\n"
        "consume x\n"
    "class Reader[B] is Helper[B, B]\n"
      "new ref create() => None\n"
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let b = Box(Token(42))\n"
        "let r = Reader[Box ref]\n"
        "let h = Holder\n"
        "b.c = r.steal(b, consume b.c, h)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldReadInIftypeInTraitDefaultMethodConstrainedParam)
{
  // From issue #6977
  // The receiver's type is the intersection of B and Box ref, and B's
  // constraint is Other ref. Matching only the first member of the
  // intersection finds Other, not Box, and misses the consumed field.
  const char* src =
    "class Token\n"
      "var v: U64\n"
      "new iso create(v': U64) => v = v'\n"
    "trait Other\n"
    "class Box is Other\n"
      "var c: Token iso\n"
      "new ref create(t: Token iso) => c = consume t\n"
    "class Holder\n"
      "var t: (Token tag | None) = None\n"
      "new ref create() => None\n"
    "trait Helper[A1, A2]\n"
      "fun steal(a: A1, x: Token iso, h: Holder ref): Token iso^ =>\n"
        "iftype A1 <: Box ref then\n"
        "  h.t = a.c\n"
        "end\n"
        "consume x\n"
    "class Reader[B: Other ref] is Helper[B, B]\n"
      "new ref create() => None\n"
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let b = Box(Token(42))\n"
        "let r = Reader[Box ref]\n"
        "let h = Holder\n"
        "b.c = r.steal(b, consume b.c, h)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldEmbedSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "embed s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"

      "new create(env: Env) =>\n"
        "c = C\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeVarFieldLetSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "let s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"

      "new create(env: Env) =>\n"
        "c = C\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignTrySameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "var c: C\n"

      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = P(consume c.s) ?\n"
        "end\n";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignTrySameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = consume c.s\n"
        "  error\n"
        "end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignTrySameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = try error else consume c.s end\n"
        "  error\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignTrySameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = (try error else error end; consume c.s)\n"
        "end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignTrySameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = if true then error else consume c.s end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignTrySameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "var x: (C | None) = None\n"
        "try\n"
        "  c.s = (x as C; consume c.s)\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignTry)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  let d = consume c.s\n"
        "  c.s = consume d\n"
        "  error\n"
        "end\n";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignSameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = P(consume c.s) ?";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = consume c.s\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignSameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = try error else consume c.s end\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignSameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = (try error else error end; consume c.s)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = if true then error else consume c.s end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignSameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var x: (C | None) = None\n"
        "c.s = (x as C; consume c.s)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassign)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let d = consume c.s\n"
        "c.s = consume d";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionConsumedReferenceFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = blah(consume c.s)\n"
        "error\n"

      "fun ref blah(d: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.s = consume c.s\n"
        "consume d";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do2() => c.s\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionFunctionReferenceSameObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "var c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.do3()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionFunctionReferenceDifferentObjectFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.do3()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionFunctionReferenceDifferentObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.s = consume d.s\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionFunctionConsumeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c = consume c\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot consume parent object of a consumed field in function call tree.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionFunctionConsumeFakeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do2() =>\n"
        "var c = String\n"
        "c = consume c\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionFunctionConsumeFakeParentField)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldVarSubfieldReassignSameExpressionFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: Array[U8] iso):\n"
      "  (Array[U8] iso^, Array[U8] iso^)\n"
      "=>\n"
        "(consume z, consume y)\n"

      "fun ref dostuff() ? =>\n"
        "(c.s, d.s) = do1(consume c.s, consume d.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionTraitFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "var e: T\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionTraitConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionInterfaceFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "var e: I\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarFieldVarSubfieldReassignSameExpressionInterfaceConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "var c: C\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}




TEST_F(VerifyTest, ConsumeLetFieldEmbedSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "embed s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"

      "new create(env: Env) =>\n"
        "c = C\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeLetFieldLetSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "let s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"

      "new create(env: Env) =>\n"
        "c = C\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignTrySameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "let c: C\n"

      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = P(consume c.s) ?\n"
        "end\n";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignTrySameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = consume c.s\n"
        "  error\n"
        "end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignTrySameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = try error else consume c.s end\n"
        "  error\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignTrySameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = (try error else error end; consume c.s)\n"
        "end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignTrySameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = if true then error else consume c.s end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignTrySameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "var x: (C | None) = None\n"
        "try\n"
        "  c.s = (x as C; consume c.s)\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignTry)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  let d = consume c.s\n"
        "  c.s = consume d\n"
        "  error\n"
        "end\n";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignSameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = P(consume c.s) ?";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = consume c.s\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignSameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = try error else consume c.s end\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignSameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = (try error else error end; consume c.s)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = if true then error else consume c.s end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignSameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var x: (C | None) = None\n"
        "c.s = (x as C; consume c.s)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassign)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let d = consume c.s\n"
        "c.s = consume d";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionConsumedReferenceFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = blah(consume c.s)\n"
        "error\n"

      "fun ref blah(d: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.s = consume c.s\n"
        "consume d";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do2() => c.s\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionFunctionReferenceSameObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "let c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.do3()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionFunctionReferenceDifferentObjectFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "let c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.do3()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionFunctionReferenceDifferentObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "let c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.s = consume d.s\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionFunctionConsumeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "let c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c = consume c\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src, "can't consume a let or embed field");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionFunctionConsumeFakeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do2() =>\n"
        "var c = String\n"
        "c = consume c\n"

    "actor Main\n"
      "let c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionFunctionConsumeFakeParentField)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "let c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetFieldVarSubfieldReassignSameExpressionFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "let c: C\n"
      "let d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: Array[U8] iso):\n"
      "  (Array[U8] iso^, Array[U8] iso^)\n"
      "=>\n"
        "(consume z, consume y)\n"

      "fun ref dostuff() ? =>\n"
        "(c.s, d.s) = do1(consume c.s, consume d.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionTraitFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "let c: C\n"
      "var d: C\n"
      "var e: T\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionTraitConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "let c: C\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionInterfaceFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "let c: C\n"
      "var d: C\n"
      "var e: I\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetFieldVarSubfieldReassignSameExpressionInterfaceConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "let c: C\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}





TEST_F(VerifyTest, ConsumeEmbedFieldEmbedSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "embed s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"

      "new create(env: Env) =>\n"
        "c = C\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeEmbedFieldLetSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "let s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"

      "new create(env: Env) =>\n"
        "c = C\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignTrySameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "embed c: C\n"

      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = P(consume c.s) ?\n"
        "end\n";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignTrySameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = consume c.s\n"
        "  error\n"
        "end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignTrySameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = try error else consume c.s end\n"
        "  error\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignTrySameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = (try error else error end; consume c.s)\n"
        "end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignTrySameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  c.s = if true then error else consume c.s end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignTrySameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "var x: (C | None) = None\n"
        "try\n"
        "  c.s = (x as C; consume c.s)\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignTry)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  let d = consume c.s\n"
        "  c.s = consume d\n"
        "  error\n"
        "end\n";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignSameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = P(consume c.s) ?";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = consume c.s\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignSameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = try error else consume c.s end\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignSameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = (try error else error end; consume c.s)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = if true then error else consume c.s end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignSameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var x: (C | None) = None\n"
        "c.s = (x as C; consume c.s)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassign)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let d = consume c.s\n"
        "c.s = consume d";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionConsumedReferenceFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = blah(consume c.s)\n"
        "error\n"

      "fun ref blah(d: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.s = consume c.s\n"
        "consume d";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do2() => c.s\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionFunctionReferenceSameObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "embed c: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.do3()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionFunctionReferenceDifferentObjectFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "embed c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.do3()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionFunctionReferenceDifferentObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "embed c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.s = consume d.s\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionFunctionConsumeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "embed c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c = consume c\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src, "can't consume a let or embed field");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionFunctionConsumeFakeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do2() =>\n"
        "var c = String\n"
        "c = consume c\n"

    "actor Main\n"
      "embed c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionFunctionConsumeFakeParentField)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "embed c: C\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "c.do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeEmbedFieldVarSubfieldReassignSameExpressionFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "embed c: C\n"
      "embed d: C\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: Array[U8] iso):\n"
      "  (Array[U8] iso^, Array[U8] iso^)\n"
      "=>\n"
        "(consume z, consume y)\n"

      "fun ref dostuff() ? =>\n"
        "(c.s, d.s) = do1(consume c.s, consume d.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionTraitFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "embed c: C\n"
      "var d: C\n"
      "var e: T\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionTraitConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "embed c: C\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionInterfaceFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "embed c: C\n"
      "var d: C\n"
      "var e: I\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeEmbedFieldVarSubfieldReassignSameExpressionInterfaceConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "embed c: C\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "c = C\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}





TEST_F(VerifyTest, ConsumeVarLocalEmbedSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "embed s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "var c = C\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeVarLocalLetSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "let s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "var c = C\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignTrySameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c.s = P(consume c.s) ?\n"
        "end\n";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignTrySameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c.s = consume c.s\n"
        "  error\n"
        "end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignTrySameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c.s = try error else consume c.s end\n"
        "  error\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignTrySameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c.s = (try error else error end; consume c.s)\n"
        "end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignTrySameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  c.s = if true then error else consume c.s end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignTrySameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "var x: (C | None) = None\n"
        "try\n"
        "  c.s = (x as C; consume c.s)\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignTry)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "var c = C\n"
        "try\n"
        "  let d = consume c.s\n"
        "  c.s = consume d\n"
        "  error\n"
        "end\n";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignSameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = P(consume c.s) ?";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = consume c.s\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignSameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = try error else consume c.s end\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignSameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = (try error else error end; consume c.s)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = if true then error else consume c.s end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignSameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "var x: (C | None) = None\n"
        "c.s = (x as C; consume c.s)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassign)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "let d = consume c.s\n"
        "c.s = consume d";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionConsumedReferenceFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = blah(consume c.s)\n"
        "error\n"

      "fun ref blah(d: Array[U8] iso): Array[U8] iso^ =>\n"
        "var c = C\n"
        "c.s = consume c.s\n"
        "consume d";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do2() =>\n"
        "var c = C\n"
        "c.s\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionFunctionReferenceSameObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: None): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = do1(consume c.s, c.do3())\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionFunctionReferenceDifferentObjectFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.do3()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionFunctionReferenceDifferentObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.s = consume d.s\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionFunctionConsumeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: C): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = do1(consume c.s, consume c)\n"
        "error";

  TEST_ERRORS_2(src,
    "Cannot consume parent object of a consumed field before the field is "
    "reassigned.",
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionFunctionConsumeFakeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do2() =>\n"
        "var c = recover iso Array[U8] end\n"
        "c = consume c\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: None): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = do1(consume c.s, c.do2())\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionFunctionConsumeFakeParentField)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: None): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = do1(consume c.s, c.do2())\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarLocalVarSubfieldReassignSameExpressionFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: Array[U8] iso):\n"
      "  (Array[U8] iso^, Array[U8] iso^)\n"
      "=>\n"
        "(consume z, consume y)\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "var d = C\n"
        "(c.s, d.s) = do1(consume c.s, consume d.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionTraitFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "var d: C\n"
      "var e: T\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionTraitConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionInterfaceFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "var d: C\n"
      "var e: I\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeVarLocalVarSubfieldReassignSameExpressionInterfaceConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "var c = C\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}





TEST_F(VerifyTest, ConsumeLetLocalEmbedSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "embed s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "let c = C\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeLetLocalLetSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "let s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff()\n"

      "fun ref dostuff() =>\n"
        "let c = C\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignTrySameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  c.s = P(consume c.s) ?\n"
        "end\n";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignTrySameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  c.s = consume c.s\n"
        "  error\n"
        "end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignTrySameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  c.s = try error else consume c.s end\n"
        "  error\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignTrySameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  c.s = (try error else error end; consume c.s)\n"
        "end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignTrySameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  c.s = if true then error else consume c.s end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignTrySameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "var x: (C | None) = None\n"
        "try\n"
        "  c.s = (x as C; consume c.s)\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignTry)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let c = C\n"
        "try\n"
        "  let d = consume c.s\n"
        "  c.s = consume d\n"
        "  error\n"
        "end\n";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignSameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = P(consume c.s) ?";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = consume c.s\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignSameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = try error else consume c.s end\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignSameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = (try error else error end; consume c.s)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = if true then error else consume c.s end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignSameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "var x: (C | None) = None\n"
        "c.s = (x as C; consume c.s)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassign)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "let d = consume c.s\n"
        "c.s = consume d";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionConsumedReferenceFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = blah(consume c.s)\n"
        "error\n"

      "fun ref blah(d: Array[U8] iso): Array[U8] iso^ =>\n"
        "let c = C\n"
        "c.s = consume c.s\n"
        "consume d";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do2() =>\n"
        "let c = C\n"
        "c.s\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "do2()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionFunctionReferenceSameObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: None): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = do1(consume c.s, c.do3())\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionFunctionReferenceDifferentObjectFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.do3()\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionFunctionReferenceDifferentObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.s = consume d.s\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionFunctionConsumeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: C): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = do1(consume c.s, consume c)\n"
        "error";

  TEST_ERRORS_2(src,
    "Cannot consume parent object of a consumed field before the field is "
    "reassigned.",
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionFunctionConsumeFakeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do2() =>\n"
        "var c = recover iso Array[U8] end\n"
        "c = consume c\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: None): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = do1(consume c.s, c.do2())\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionFunctionConsumeFakeParentField)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: None): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = do1(consume c.s, c.do2())\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLetLocalVarSubfieldReassignSameExpressionFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: Array[U8] iso):\n"
      "  (Array[U8] iso^, Array[U8] iso^)\n"
      "=>\n"
        "(consume z, consume y)\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "var d = C\n"
        "(c.s, d.s) = do1(consume c.s, consume d.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionTraitFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "var d: C\n"
      "var e: T\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionTraitConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionInterfaceFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "var d: C\n"
      "var e: I\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeLetLocalVarSubfieldReassignSameExpressionInterfaceConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff()?\n"
        "end\n"

      "fun ref dostuff() ? =>\n"
        "let c = C\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}









TEST_F(VerifyTest, ConsumeParamLocalEmbedSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "embed s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff(C)\n"

      "fun ref dostuff(c: C) =>\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeParamLocalLetSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "let s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff(C)\n"

      "fun ref dostuff(c: C) =>\n"
        "c.s = consume c.s";

  TEST_ERRORS_1(src,
    "can't consume let or embed fields");
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignTrySameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff(C)\n"

      "fun ref dostuff(c: C) =>\n"
        "try\n"
        "  c.s = P(consume c.s) ?\n"
        "end\n";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignTrySameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff(C)\n"

      "fun ref dostuff(c: C) =>\n"
        "try\n"
        "  c.s = consume c.s\n"
        "  error\n"
        "end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignTrySameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff(C)\n"

      "fun ref dostuff(c: C) =>\n"
        "try\n"
        "  c.s = try error else consume c.s end\n"
        "  error\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignTrySameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff(C)\n"

      "fun ref dostuff(c: C) =>\n"
        "try\n"
        "  c.s = (try error else error end; consume c.s)\n"
        "end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignTrySameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff(C)\n"

      "fun ref dostuff(c: C) =>\n"
        "try\n"
        "  c.s = if true then error else consume c.s end\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignTrySameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff(C)\n"

      "fun ref dostuff(c: C) =>\n"
        "var x: (C | None) = None\n"
        "try\n"
        "  c.s = (x as C; consume c.s)\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignTry)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "dostuff(C)\n"

      "fun ref dostuff(c: C) =>\n"
        "try\n"
        "  let d = consume c.s\n"
        "  c.s = consume d\n"
        "  error\n"
        "end\n";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignSameExpressionPartial)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "primitive P\n"
      "fun apply(a: Array[U8] iso): Array[U8] iso^ ? => error\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = P(consume c.s) ?";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c.s' while 'c.s' is consumed");
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignSameExpression)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = consume c.s\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignSameExpressionTryElse)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = try error else consume c.s end\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignSameExpressionTryError)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = (try error else error end; consume c.s)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionIfErrorCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = if true then error else consume c.s end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignSameExpressionAsCompiles)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "var x: (C | None) = None\n"
        "c.s = (x as C; consume c.s)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassign)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "let d = consume c.s\n"
        "c.s = consume d";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionConsumedReferenceFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = blah(consume c.s)\n"
        "error\n"

      "fun ref blah(d: Array[U8] iso): Array[U8] iso^ =>\n"
        "let c = C\n"
        "c.s = consume c.s\n"
        "consume d";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref do2() =>\n"
        "let c = C\n"
        "c.s\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "do2()\n"
        "consume z\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionFunctionReferenceSameObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: None): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = do1(consume c.s, c.do3())\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionFunctionReferenceDifferentObjectFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.do3()\n"
        "consume z\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionFunctionReferenceDifferentObject)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do3() => s\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso): Array[U8] iso^ =>\n"
        "d.s = consume d.s\n"
        "consume z\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionFunctionConsumeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: C): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = do1(consume c.s, consume c)\n"
        "error";

  TEST_ERRORS_2(src,
    "Cannot consume parent object of a consumed field before the field is "
    "reassigned.",
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionFunctionConsumeFakeParent)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "new iso create() => s = recover s.create() end\n"
      "fun ref do2() =>\n"
        "var c = recover iso Array[U8] end\n"
        "c = consume c\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: None): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = do1(consume c.s, c.do2())\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionFunctionConsumeFakeParentField)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "var d: C\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: None): Array[U8] iso^ =>\n"
        "consume z\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = do1(consume c.s, c.do2())\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParamLocalVarSubfieldReassignSameExpressionFunction)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"
      "fun ref do2() =>\n"
        "c = consume c\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref do1(z: Array[U8] iso, y: Array[U8] iso):\n"
      "  (Array[U8] iso^, Array[U8] iso^)\n"
      "=>\n"
        "(consume z, consume y)\n"

      "fun ref dostuff(c: C) ? =>\n"
        "var d = C\n"
        "(c.s, d.s) = do1(consume c.s, consume d.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionTraitFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "var d: C\n"
      "var e: T\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionTraitConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "trait T\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is T\n"

    "actor Main\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionInterfaceFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "var d: C\n"
      "var e: I\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest,
  ConsumeParamLocalVarSubfieldReassignSameExpressionInterfaceConcreteTypeFunctionReference)
{
  const char* src =
    "class iso C\n"
      "var s: Array[U8] iso\n"
      "var c: Array[U8] iso\n"
      "new iso create() =>\n"
        "s = recover s.create() end\n"
        "c = recover c.create() end\n"

    "interface I\n"
      "fun ref do1(z: Array[U8] iso): Array[U8] iso^\n"
      "=>\n"
        "consume z\n"

    "class E is I\n"

    "actor Main\n"
      "var d: C\n"
      "var e: E\n"
      "new create(env: Env) =>\n"
        "d = C\n"
        "e = E\n"
        "try\n"
        "  dostuff(C)?\n"
        "end\n"

      "fun ref dostuff(c: C) ? =>\n"
        "c.s = e.do1(consume c.s)\n"
        "error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, WhileElseNoFieldInitializationInBody)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "new create(env: Env) =>\n"
    "  while true do\n"
    "    None\n"
    "  else\n"
    "    _s = None\n"
    "  end";

    TEST_ERRORS_1(src,
      "field left undefined in constructor");
}

TEST_F(VerifyTest, WhileElseNoFieldInitializationInElse)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "new create(env: Env) =>\n"
    "  var i: U8 = 0\n"
    "  while true do\n"
    "    _s = None\n"
    "  else\n"
    "    None\n"
    "  end";

    TEST_ERRORS_1(src,
      "field left undefined in constructor");
}

TEST_F(VerifyTest, WhileElseNoFieldInitialization)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "new create(env: Env) =>\n"
    "  var i: U8 = 0\n"
    "  while true do\n"
    "    None\n"
    "  else\n"
    "    None\n"
    "  end";

    TEST_ERRORS_1(src,
      "field left undefined in constructor");
}

TEST_F(VerifyTest, TryElseNoFieldInitializationInBody)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      _s = errors()?\n"
    "    end\n"
    "  fun tag errors(): String ? =>\n"
    "    if true then\n"
    "      error\n"
    "    else\n"
    "      \"\"\n"
    "    end";

  TEST_ERRORS_1(src,
    "field left undefined in constructor");
}

TEST_F(VerifyTest, TryElseNoFieldInitializationInElse)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      errors()?\n"
    "    else"
    "      None\n"
    "    end\n"
    "  fun tag errors(): String ? =>\n"
    "    if true then\n"
    "      error\n"
    "    else\n"
    "      \"\"\n"
    "    end";

  TEST_ERRORS_1(src,
    "field left undefined in constructor");
}

TEST_F(VerifyTest, RepeatFieldInitInBody)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      _s = None\n"
    "    until true end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatFieldInitInBodyWithElse)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      _s = None\n"
    "      if true then continue end\n"
    "    until true else\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatFieldInitInBodyAndElseWithBreak)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      _s = None\n"
    "      if true then break end\n"
    "    until true else\n"
    "      _s = None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatFieldInitInBodyAndElseWithContinue)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      _s = None\n"
    "      if true then continue end\n"
    "    until true else\n"
    "      _s = None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatNoFieldInitialization)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      None\n"
    "    until true end";

  TEST_ERRORS_1(src,
    "field left undefined in constructor");
}

TEST_F(VerifyTest, RepeatNoFieldInitializationWithElse)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      if true then continue end\n"
    "    until true else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "field left undefined in constructor");
}

TEST_F(VerifyTest, RepeatFieldInitOnlyInElse)
{
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      if true then continue end\n"
    "    until true else\n"
    "      _s = None\n"
    "    end";

  TEST_ERRORS_1(src,
    "field left undefined in constructor");
}

TEST_F(VerifyTest, RepeatFieldInitInBodyNotElseWithBreak)
{
  // Issue #4010. The body unconditionally initializes _s before breaking,
  // so the field is always defined. The valueless break routes through the
  // else clause (see gen_repeat), but the body's definitions carry through.
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      _s = None\n"
    "      break\n"
    "    until true else\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatFieldInitAfterBreak)
{
  // Field init after a conditional break — the break path exits without
  // initializing the field.
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      if true then break end\n"
    "      _s = None\n"
    "    until true else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "field left undefined in constructor");
}

TEST_F(VerifyTest, RepeatFieldInitInConditionalWithBreak)
{
  // Field is only initialized in one branch of an if inside the body.
  // With a break present, the else also becomes a branch, and neither
  // path guarantees initialization.
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      if true then\n"
    "        _s = None\n"
    "        break\n"
    "      end\n"
    "    until true else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "field left undefined in constructor");
}

TEST_F(VerifyTest, RepeatFieldInitInBodyWithBreakAndContinue)
{
  // Both break and continue paths exist. The body assigns the field before
  // either jump.
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      _s = None\n"
    "      if true then\n"
    "        break\n"
    "      else\n"
    "        continue\n"
    "      end\n"
    "    until true else\n"
    "      _s = None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatFieldInitInBodyNotElseWithBreakAndContinue)
{
  // The body assigns the field before either jump, so every path that leaves
  // the loop has assigned it.
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      _s = None\n"
    "      if true then\n"
    "        break\n"
    "      else\n"
    "        continue\n"
    "      end\n"
    "    until true else\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatFieldInitInBodyNotElseWithBreakCodeAfterLoop)
{
  // Valueless break routes through the else clause to post (see gen_repeat).
  // Code after the loop must be considered reachable.
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      _s = None\n"
    "      break\n"
    "    until true else\n"
    "      None\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatFieldInitConditionalBreakBeforeInit)
{
  // A conditional break before the field init can exit the loop without
  // initializing the field, even though the body-end status shows it as
  // defined.
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      if true then break end\n"
    "      _s = None\n"
    "      break\n"
    "    until true else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "field left undefined in constructor");
}

TEST_F(VerifyTest, RepeatFieldInitInBodyWithBreakValue)
{
  // A break with a value leaves the loop without running an else clause. The
  // body initializes the field before breaking, so this should compile.
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    _s = repeat\n"
    "      _s = None\n"
    "      break _s\n"
    "    until true end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatFieldInitBodyUnconditionalError)
{
  // The body always errors, so no path reaches the end of the constructor.
  const char* src =
    "actor Main\n"
    "  var _s: (String | None)\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      error\n"
    "    until true end";

  TEST_ERRORS_1(src,
    "an actor constructor must handle any potential error");
}

TEST_F(VerifyTest, ConstructorBodyAlwaysErrors)
{
  // No path reaches the end of the body, so no field needs a value there.
  const char* src =
    "class A\n"
    "  let x: U8\n"
    "  new create() ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorEveryPathReturnsOrErrors)
{
  const char* src =
    "class B\n"
    "  let x: U8\n"
    "  new create(c: Bool) ? =>\n"
    "    if c then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      error\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorEveryPathReturns)
{
  const char* src =
    "class D\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      x = 2\n"
    "      return\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ActorConstructorEveryPathReturns)
{
  const char* src =
    "actor E\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      x = 2\n"
    "      return\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorEveryPathReturnsOneWithoutField)
{
  const char* src =
    "class D\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    end";

  TEST_ERRORS_1(src, "all fields must be defined before constructor returns");
}

TEST_F(VerifyTest, ConstructorEveryPathReturnsThroughThen)
{
  // Each return runs the then clause, which defines x.
  const char* src =
    "class T\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then error end\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    then\n"
    "      x = 1\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorEveryPathReturnsThroughThenWithoutField)
{
  const char* src =
    "class T\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then error end\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    then\n"
    "      if c then x = 1 end\n"
    "    end";

  TEST_ERRORS_2(src,
    "all fields must be defined before constructor returns",
    "all fields must be defined before constructor returns");
}

TEST_F(VerifyTest, ConstructorReturnsLeavingTryEachReported)
{
  // Each return that leaves a field undefined gets its own error, also when
  // both leave the same try.
  const char* src =
    "class C\n"
    "  let x: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    try\n"
    "      if c then return end\n"
    "      if d then error end\n"
    "      if d then return end\n"
    "      x = 1\n"
    "    else\n"
    "      x = 2\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)7, e->line);
}

TEST_F(VerifyTest, ConstructorReturnCompletedByThenClauseNotReported)
{
  // The then clause assigns x, which completes the first return. The second
  // return leaves y undefined.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    try\n"
    "      if c then y = 1; return end\n"
    "      if d then x = 1; return end\n"
    "      x = 1; y = 1\n"
    "    then\n"
    "      x = 2\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)7, e->line);
}

TEST_F(VerifyTest, ConstructorReturnsCompletedByThenClauseAllowed)
{
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    try\n"
    "      if c then return end\n"
    "      if d then return end\n"
    "    then\n"
    "      x = 1\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorReturnsCompletedByNestedThenClausesAllowed)
{
  // The inner then clause assigns x and the outer one assigns y.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    try\n"
    "      try\n"
    "        if c then y = 1; return end\n"
    "        if d then return end\n"
    "        y = 1\n"
    "      then\n"
    "        x = 1\n"
    "      end\n"
    "    then\n"
    "      y = 2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorReturnThroughNestedThenClausesMissingOuterField)
{
  // The inner then clause assigns x, and the outer one assigns y on one path
  // only, so only the return that lacks y is reported.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    try\n"
    "      try\n"
    "        if c then y = 1; return end\n"
    "        if d then return end\n"
    "        y = 1\n"
    "      then\n"
    "        x = 1\n"
    "      end\n"
    "    then\n"
    "      if c then y = 2 end\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, ConstructorReturnThroughWithInsideTryThenMissingField)
{
  // Both returns leave a with block and then a try whose then clause assigns
  // x. Only the second return leaves y undefined.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    try\n"
    "      with z = D do\n"
    "        if c then y = 1; return end\n"
    "        if d then x = 1; return end\n"
    "      end\n"
    "      x = 1; y = 1\n"
    "    then\n"
    "      x = 2\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)11, e->line);
}

TEST_F(VerifyTest, ConstructorReturnsLeavingWithEachReported)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  let x: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    with z = D do\n"
    "      if c then return end\n"
    "      if d then return end\n"
    "    end\n"
    "    x = 1";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)9, e->line);
}

TEST_F(VerifyTest, ConstructorReturnInLoopThroughThenClauseMissingField)
{
  // The then clause assigns x, which completes the first return but not the
  // second.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    try\n"
    "      while c do\n"
    "        if c then y = 1; return end\n"
    "        if d then return end\n"
    "      end\n"
    "      y = 1\n"
    "    then\n"
    "      x = 1\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, ConstructorReturnAfterExhaustiveMatchAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(u: (U8 | String), b: Bool) =>\n"
    "    match u\n"
    "    | let a: U8 => f = 1\n"
    "    | let s: String => f = 2\n"
    "    end\n"
    "    if b then return end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorReturnAfterRepeatConditionAssignsAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(b: Bool) =>\n"
    "    repeat\n"
    "      None\n"
    "    until (f = 2; b) end\n"
    "    if b then return end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorReturnFromInnerThenClauseAllowed)
{
  // f is defined at both returns, and the outer then clause assigns g.
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  var g: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      try\n"
    "        f = 1\n"
    "        if c then return end\n"
    "        f = 2\n"
    "      then\n"
    "        if c then return end\n"
    "      end\n"
    "    then\n"
    "      g = 3\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorReturnFromThenClauseInThenClauseAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    try\n"
    "      f = 1\n"
    "    then\n"
    "      try\n"
    "        None\n"
    "      then\n"
    "        if c then return end\n"
    "      end\n"
    "    end\n"
    "    if d then return end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorReturnInLoopConditionReportedOnce)
{
  // The condition runs before the first iteration and after each one.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      while (if c then return end; c) do\n"
    "        if c then continue end\n"
    "      end\n"
    "    then\n"
    "      x = 1\n"
    "    end\n"
    "    y = 2";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)6, e->line);
}

TEST_F(VerifyTest, ConstructorReturnInThenClauseReportedOnce)
{
  // The then clause runs for the normal exit and for the first return, and both
  // reach the second return without x.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then return end\n"
    "      y = 2\n"
    "    then\n"
    "      if c then return end\n"
    "      x = 1\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->next);
  size_t a = e->line;
  size_t b = e->next->line;
  EXPECT_EQ((size_t)6, (a < b) ? a : b);
  EXPECT_EQ((size_t)9, (a < b) ? b : a);
}

TEST_F(VerifyTest, LocalDeclaredAsAssignTargetBeforeJumpInValueAllowed)
{
  // Each loop body ends only with a jump. The value runs before the
  // declarations, so the break in the value leaves before them.
  const char* src =
    "class C\n"
    "  fun b(c: Bool): U8 =>\n"
    "    while true do\n"
    "      var y: U8 = (if c then break end; U8(1))\n"
    "      return y\n"
    "    end\n"
    "    0\n"
    "  fun d(c: Bool): U8 =>\n"
    "    while true do\n"
    "      (var y: U8, var z: U8) = (U8(1), (if c then break end; U8(2)))\n"
    "      return y\n"
    "    end\n"
    "    0";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorReturnInTryElseCompletedByThenClauseAllowed)
{
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then error end\n"
    "      x = 1; y = 1\n"
    "    else\n"
    "      y = 2\n"
    "      return\n"
    "    then\n"
    "      x = 3\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorReturnInTryElseMissingField)
{
  // The then clause assigns x, which completes the return in the body but not
  // the one in the else clause.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then y = 1; return end\n"
    "      if c then error end\n"
    "      x = 1; y = 1\n"
    "    else\n"
    "      if c then return end\n"
    "      y = 2\n"
    "    then\n"
    "      x = 3\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)10, e->line);
}

TEST_F(VerifyTest, ConstructorReturnInRepeatBodyThroughThenClauseMissingField)
{
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      repeat\n"
    "        if c then y = 1; return end\n"
    "        if c then return end\n"
    "      until c end\n"
    "      y = 1\n"
    "    then\n"
    "      x = 1\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, ConstructorReturnInDeadRepeatConditionAllowed)
{
  // The body always breaks, so the condition and its return can't run.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  new create(c: Bool) =>\n"
    "    repeat break until (if c then return end; true) end\n"
    "    x = 1";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorManyReturnsThroughNestedThenClausesMissingField)
{
  // Seven returns leave the inner try and move to the outer one.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      try\n"
    "        if c then y = 1; return end\n"
    "        if c then y = 1; return end\n"
    "        if c then y = 1; return end\n"
    "        if c then y = 1; return end\n"
    "        if c then y = 1; return end\n"
    "        if c then return end\n"
    "        if c then return end\n"
    "        y = 1\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "    then\n"
    "      x = 1\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)12, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)13, e->line);
}

TEST_F(VerifyTest, ConstructorReturnInRepeatConditionAfterContinueMissingField)
{
  // A continue skips f = 1 and runs the condition, which can return without f.
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(c: Bool, d: Bool, e: Bool) =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      f = 1\n"
    "    until (if d then return end; e) end\n"
    "    f = 2";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)7, e->line);
}

TEST_F(VerifyTest,
  ConstructorReturnInRepeatConditionAfterContinueThroughThenMissingField)
{
  // A continue skips f = 1 and runs the condition, which can return without f.
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(c: Bool, d: Bool, e: Bool) =>\n"
    "    try\n"
    "      repeat\n"
    "        if c then continue end\n"
    "        f = 1\n"
    "      until (if d then return end; e) end\n"
    "      f = 2\n"
    "    then\n"
    "      let k: U8 = 0\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, ConstructorDeadReturnInsideTryNotReported)
{
  // The loop's body always breaks, so its condition can't run and only the
  // first return can.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then return end\n"
    "      repeat break until (if c then return end; true) end\n"
    "      x = 1\n"
    "    then\n"
    "      None\n"
    "    end";

  const char* errs[] = {
    "all fields must be defined before constructor returns", NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
}

TEST_F(VerifyTest, ConstructorReturnInThenClauseIncompleteOnLaterWalkReported)
{
  // The return in the then clause has y on the normal exit but not on the
  // first return's path.
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  var y: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then x = 1; return end\n"
    "      x = 1; y = 2\n"
    "    then\n"
    "      if c then return end\n"
    "    end";

  const char* incomplete =
    "all fields must be defined before constructor returns";
  const char* errs[] = {incomplete, incomplete, NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->next);
  size_t a = e->line;
  size_t b = e->next->line;
  EXPECT_EQ((size_t)6, (a < b) ? a : b);
  EXPECT_EQ((size_t)9, (a < b) ? b : a);
}

TEST_F(VerifyTest, ConstructorReturnAfterTryThatCannotErrorAllowed)
{
  // The try body can't raise an error, so f is defined after the try.
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(b: Bool) =>\n"
    "    try\n"
    "      f = 1\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "    if b then return end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LocalDeclaredAsBreakValueNotAssignedRejected)
{
  // The declaration is the break's value, so it runs before the break.
  const char* src =
    "primitive P\n"
    "  fun f(b: Bool) =>\n"
    "    while b do\n"
    "      if b then break var y: U8 end\n"
    "      return\n"
    "    end";

  const char* errs[] = {
    "Local variable y is not assigned a value in all code paths", NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, MatchAllCasesJumpLocalAssignedInEveryCaseAllowed)
{
  // The match covers every case, so it has no else path.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)) =>\n"
    "    var x: U8\n"
    "    match v\n"
    "    | A => x = 1; return\n"
    "    | B => x = 2; return\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, ConstructorMatchAllCasesReturnFieldAssignedAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "class C\n"
    "  let f: U8\n"
    "  new create(v: (A | B)) =>\n"
    "    match v\n"
    "    | A => f = 1; return\n"
    "    | B => f = 2; return\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpAtEndOfFunctionAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)): U8 =>\n"
    "    match v\n"
    "    | A => return 1\n"
    "    | B => return 2\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpInLoopKeepsCodeAfterLoopReachable)
{
  // A continue reaches the repeat condition, and the while condition can be
  // false, so the code after each loop runs.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    until true end\n"
    "    3\n"
    "  fun g(v: (A | B), c: Bool): U8 =>\n"
    "    while c do\n"
    "      match v\n"
    "      | A => break\n"
    "      | B => return 2\n"
    "      end\n"
    "    end\n"
    "    3\n"
    "  fun h(v: (A | B), c: Bool): U8 =>\n"
    "    while c do\n"
    "      match v\n"
    "      | A => break None\n"
    "      | B => return 2\n"
    "      end\n"
    "    end\n"
    "    3\n"
    "  fun i(v: (A | B), c: Bool): U8 =>\n"
    "    let x: (U8 | None) = while c do\n"
    "      match v\n"
    "      | A => break U8(1)\n"
    "      | B => return 2\n"
    "      end\n"
    "    end\n"
    "    3";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchWithGuardAllCasesJumpCodeAfterReachable)
{
  // A guard can fail, so the match has an else path: the code after it runs,
  // and it has a value.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    match v\n"
    "    | A if c => return 1\n"
    "    | B => return 2\n"
    "    end\n"
    "    3\n"
    "  fun g(v: (A | B), c: Bool) =>\n"
    "    let y: None = match v\n"
    "    | A if c => return\n"
    "    | B => return\n"
    "    end\n"
    "    y";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpCodeAfterUnreachable)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)): U8 =>\n"
    "    match v\n"
    "    | A => return 1\n"
    "    | B => return 2\n"
    "    end\n"
    "    3";

  const char* errs[] = {
    "unreachable code",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)9, e->line);
}

TEST_F(VerifyTest, MatchAllCasesJumpElseUnreachable)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)): U8 =>\n"
    "    match v\n"
    "    | A => return 1\n"
    "    | B => return 2\n"
    "    else\n"
    "      return 3\n"
    "    end";

  const char* errs[] = {
    "match is exhaustive, the else clause is unreachable",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
}

TEST_F(VerifyTest, MatchAllCasesJumpInEnclosingExpressionsCodeAfterUnreachable)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive D\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    if c then\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "    4\n"
    "  fun g(v: (A | B), c: Bool): U8 =>\n"
    "    try\n"
    "      if c then error end\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "    4\n"
    "  fun h(v: (A | B)): U8 =>\n"
    "    with d = D do\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    end\n"
    "    4\n"
    "  fun i(v: (A | B), w: (A | B)): U8 =>\n"
    "    match w\n"
    "    | A =>\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    | B => return 3\n"
    "    end\n"
    "    4\n"
    "  fun j(v: (A | B)): U8 =>\n"
    "    repeat\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    until true end\n"
    "    4\n"
    "  fun k[T: Any val](v: (A | B)): U8 =>\n"
    "    iftype T <: A then\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "    4\n"
    "  fun l(v: (A | B), c: Bool): U8 =>\n"
    "    while c do\n"
    "      match v\n"
    "      | A => break\n"
    "      | B => return 2\n"
    "      end\n"
    "      U8(5)\n"
    "    end\n"
    "    4";

  const char* errs[] = {
    "unreachable code",
    "unreachable code",
    "unreachable code",
    "unreachable code",
    "unreachable code",
    "unreachable code",
    "unreachable code",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)15, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)26, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)34, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)44, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)52, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)62, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)69, e->line);
}

TEST_F(VerifyTest, MatchAllCasesJumpInThenClauseRejected)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)) =>\n"
    "    try\n"
    "      None\n"
    "    then\n"
    "      match v\n"
    "      | A => return\n"
    "      | B => return\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "then clause always terminates the function",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, MatchAllCasesJumpAsValueRejected)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun h(n: None) => None\n"
    "  fun f(v: (A | B)) =>\n"
    "    h(match v\n"
    "      | A => return\n"
    "      | B => return\n"
    "      end)\n"
    "  fun g(v: (A | B)): (None, U8) =>\n"
    "    (match v\n"
    "    | A => return (None, 1)\n"
    "    | B => return (None, 2)\n"
    "    end, U8(3))";

  const char* errs[] = {
    "an argument can't be an expression that jumps away with no value",
    "a tuple can't contain an expression that jumps away with no value",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)6, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)11, e->line);
}

TEST_F(VerifyTest, MatchAllCasesJumpInLoopAndIfdefWithJumpingElseAllowed)
{
  // The loops and the ifdef have no path that finishes.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    while c do\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "  fun g(v: (A | B), c: Bool): U8 =>\n"
    "    repeat\n"
    "      match v\n"
    "      | A => continue\n"
    "      | B => return 1\n"
    "      end\n"
    "    until c else\n"
    "      return 2\n"
    "    end\n"
    "  fun h(v: (A | B)): U8 =>\n"
    "    ifdef posix then\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest,
  MatchAllCasesJumpInLoopAndIfdefWithJumpingElseCodeAfterUnreachable)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    while c do\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "    4\n"
    "  fun g(v: (A | B), c: Bool): U8 =>\n"
    "    repeat\n"
    "      match v\n"
    "      | A => continue\n"
    "      | B => return 1\n"
    "      end\n"
    "    until c else\n"
    "      return 2\n"
    "    end\n"
    "    4\n"
    "  fun h(v: (A | B)): U8 =>\n"
    "    ifdef posix then\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "    4";

  const char* errs[] = {
    "unreachable code",
    "unreachable code",
    "unreachable code",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)13, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)23, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)33, e->line);
}

TEST_F(VerifyTest, MatchAllCasesJumpThenUserNoneInNoneFunctionUnreachable)
{
  // The sugar pass appends a None after the one written here, so the written
  // None is not the last expression.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)) =>\n"
    "    match v\n"
    "    | A => return\n"
    "    | B => return\n"
    "    end\n"
    "    None";

  const char* errs[] = {
    "unreachable code",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)9, e->line);
}

TEST_F(VerifyTest, MatchAnnotatedExhaustiveAllCasesJumpAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)): U8 =>\n"
    "    match \\exhaustive\\ v\n"
    "    | A => return 1\n"
    "    | B => return 2\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpUnreachableCaseRejected)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)) =>\n"
    "    match v\n"
    "    | A => return\n"
    "    | B => return\n"
    "    | A => return\n"
    "    end";

  const char* errs[] = {
    "match contains unreachable cases",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
}

TEST_F(VerifyTest, MatchAllCasesJumpLeavesNoNoneInIfValue)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    let x: U8 = if c then\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      3\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpAsOperandRejected)
{
  // Each gets the same error as an if whose branches all jump away, and the
  // other operand gets no "unreachable code" error.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): Bool =>\n"
    "    match v\n"
    "    | A => return true\n"
    "    | B => return false\n"
    "    end is c\n"
    "  fun g(v: (A | B), c: Bool): Bool =>\n"
    "    match v\n"
    "    | A if c => return true\n"
    "    else\n"
    "      return false\n"
    "    end is c\n"
    "  fun h(c: Bool): Bool =>\n"
    "    try\n"
    "      if c then error end\n"
    "      return true\n"
    "    else\n"
    "      return false\n"
    "    end is c\n"
    "  fun i(v: (A | B), c: Bool): Bool =>\n"
    "    if v is A then return true else return false end is c";

  const char* errs[] = {
    "an operand of an identity comparison can't be an expression that jumps "
    "away with no value",
    "an operand of an identity comparison can't be an expression that jumps "
    "away with no value",
    "an operand of an identity comparison can't be an expression that jumps "
    "away with no value",
    "an operand of an identity comparison can't be an expression that jumps "
    "away with no value",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)10, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)16, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)23, e->line);
}

TEST_F(VerifyTest, ConstructorMatchAllCasesJumpInTryThenAllowed)
{
  // f is assigned before each return, and the then clause doesn't jump away.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "class C\n"
    "  let f: U8\n"
    "  new create(v: (A | B)) =>\n"
    "    try\n"
    "      match v\n"
    "      | A => f = 1; return\n"
    "      | B => f = 2; return\n"
    "      end\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpInElseifAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool, d: Bool): U8 =>\n"
    "    if c then\n"
    "      return 3\n"
    "    elseif d then\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 4\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpInTryAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    try\n"
    "      if c then error end\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpInWithAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive D\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(v: (A | B)): U8 =>\n"
    "    with d = D, e = D do\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpInIftypeAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f[T: Any val](v: (A | B)): U8 =>\n"
    "    iftype T <: A then\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpInCaseBodyAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), w: (A | B)): U8 =>\n"
    "    match w\n"
    "    | A =>\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    | B => return 3\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpInRepeatAllowed)
{
  // No continue reaches the condition, so the loop jumps away.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)): U8 =>\n"
    "    repeat\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    until true end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpInRepeatWithDeadConditionBreakValueAllowed)
{
  // The condition can't run, so its break with a value doesn't keep the loop
  // from jumping away.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    repeat\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    until if c then break U8(3) else true end end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpInObjectLiteralMethodAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)): U8 =>\n"
    "    let o = object\n"
    "      fun apply(w: (A | B)): U8 =>\n"
    "        match w\n"
    "        | A => return 1\n"
    "        | B => return 2\n"
    "        end\n"
    "    end\n"
    "    o(v)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(VerifyTest, MatchAllCasesJumpLeavesNoNoneInTryValue)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    let x: U8 = try\n"
    "      if c then error end\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      3\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpLeavesNoNoneInIftypeValue)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f[T: Any val](v: (A | B)): U8 =>\n"
    "    let x: U8 = iftype T <: A then\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      3\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpLeavesNoNoneInCaseValue)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), w: (A | B)): U8 =>\n"
    "    let x: U8 = match w\n"
    "    | A =>\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    | B => 3\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpLeavesNoNoneInWhileValue)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    let x: U8 = while c do\n"
    "      match v\n"
    "      | A => break U8(1)\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      3\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpLeavesNoNoneInRepeatValue)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    let x: U8 = repeat\n"
    "      match v\n"
    "      | A => break U8(1)\n"
    "      | B => return 2\n"
    "      end\n"
    "    until c end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpBreakValueKeepsWhileFromJumping)
{
  // A break with a value leaves the loop even though its else clause jumps.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    while c do\n"
    "      match v\n"
    "      | A => break U8(1)\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "    4\n"
    "  fun g(v: (A | B), c: Bool, d: Bool): U8 =>\n"
    "    while if d then break U8(1) else c end do\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    end\n"
    "    4";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MatchAllCasesJumpBreakKeepsRepeatFromJumping)
{
  // A break leaves the loop through its else clause, or with its value.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)): U8 =>\n"
    "    repeat\n"
    "      match v\n"
    "      | A => break\n"
    "      | B => return 1\n"
    "      end\n"
    "    until true end\n"
    "    3\n"
    "  fun g(v: (A | B), c: Bool): U8 =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      match v\n"
    "      | A => break U8(1)\n"
    "      | B => return 2\n"
    "      end\n"
    "    until true else return 3 end\n"
    "    4\n"
    "  fun h(v: (A | B), c: Bool, d: Bool): U8 =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    until if d then break U8(3) else true end else\n"
    "      return 4\n"
    "    end\n"
    "    5";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest,
  MatchAllCasesJumpInRepeatWithDeadConditionBreakCodeAfterUnreachable)
{
  // The condition can't run, so its break doesn't reach the else clause.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B), c: Bool): U8 =>\n"
    "    repeat\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    until if c then break else true end end\n"
    "    4";

  const char* errs[] = {
    "unreachable code",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)11, e->line);
}

TEST_F(VerifyTest, MatchAllCasesJumpInTryNoCheckAllowed)
{
  // The for loop sugar writes this form of try.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "primitive P\n"
    "  fun f(v: (A | B)): U8 =>\n"
    "    $try_no_check\n"
    "      match v\n"
    "      | A => return 1\n"
    "      | B => return 2\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    then\n"
    "      None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeTupleDuplicateRejected)
{
  // A return-position reference is consumed in evaluation order, so the second
  // x reads a consumed local (#6881).
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: C iso): (C iso^, C iso^) =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
  EXPECT_EQ((size_t)9, e->pos);
}

TEST_F(VerifyTest, AutoConsumeTupleDuplicateValResultRejected)
{
  // The automatic consume depends on the local's type, not on the return
  // type.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: C iso): (C val, C val) =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeTrnTupleDuplicateRejected)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: C trn): (C trn^, C box) =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeGenericSendTupleDuplicateRejected)
{
  const char* src =
    "class C\n"
    "class D[A: C #send]\n"
    "  fun f(y: A): (A!, A!) =>\n"
    "    (y, y)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeTupleDistinctAllowed)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: C iso, y: C iso): (C iso^, C iso^) =>\n"
    "    (x, y)";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeValAndRefDuplicateAllowed)
{
  // Neither type loses capability when aliased.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: C val): (C val, C val) =>\n"
    "    (x, x)\n"
    "  fun g(x: C ref): (C ref, C ref) =>\n"
    "    (x, x)";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeOnePerBranchAllowed)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool, x: C iso): C iso^ =>\n"
    "    if c then x else x end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeBranchThenTupleElementRejected)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool, x: C iso, y: C iso): (C iso^, C iso^) =>\n"
    "    (if c then x else y end, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeThenClauseUseRejected)
{
  // The then clause runs after the body's value is consumed.
  const char* src =
    "class C\n"
    "  fun ref g() => None\n"
    "primitive P\n"
    "  fun f(x: C iso, d: C iso): C iso^ ? =>\n"
    "    try\n"
    "      if false then error end\n"
    "      x\n"
    "    else\n"
    "      error\n"
    "    then\n"
    "      x.g()\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)11, e->line);
}

TEST_F(VerifyTest, AutoConsumeLoopBodyRejected)
{
  // The loop can exit right after its body consumes x.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool, x: C iso): (C iso^ | None) =>\n"
    "    while c do x end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeConstructorOrBehaviourLoopAllowed)
{
  // Constructors and behaviours have no return positions.
  const char* src =
    "class C\n"
    "class D\n"
    "  new create(c: Bool, x: C iso) =>\n"
    "    while c do x end\n"
    "actor E\n"
    "  be b(c: Bool, x: C iso) =>\n"
    "    while c do x end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeLoopBeforeAppendedNoneAllowed)
{
  // A function that returns None ends with an appended None.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool, x: C iso) =>\n"
    "    while c do x end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, ReturnValueBranchAutoConsumeAllowed)
{
  // Every return position in a return value is auto-consumed (#7383).
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool, d: Bool, x: C iso, y: C iso): C iso^ =>\n"
    "    if d then return if c then x else y end end\n"
    "    recover C end\n"
    "  fun g(d: Bool, x: C iso, y: C iso): (C iso^, C iso^) =>\n"
    "    if d then return (x, y) end\n"
    "    (recover C end, recover C end)\n"
    "  fun h(d: Bool, x: C iso, y: C iso): C iso^ =>\n"
    "    if d then return (x; y) end\n"
    "    recover C end\n"
    "  fun i(d: Bool, x: C iso): C iso^ =>\n"
    "    if d then return recover iso x end end\n"
    "    recover C end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, ReturnValueTupleDuplicateRejected)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(d: Bool, x: C iso): (C iso^, C iso^) =>\n"
    "    if d then return (x, x) end\n"
    "    (recover C end, recover C end)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeThisViewpointOnPrimitiveAllowed)
{
  // The this of a method on a primitive is val or box, so this->A keeps its
  // capability when aliased.
  const char* src =
    "primitive P\n"
    "  fun box f[A: Any #any](x: this->A): (this->A!, this->A!) =>\n"
    "    (x, x)";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeThisViewpointInClassRejected)
{
  // The this of a fun box in a class can be ref.
  const char* src =
    "class C[A: Any #any]\n"
    "  fun box f(x: this->A): (this->A!, this->A!) =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)3, e->line);
}

TEST_F(VerifyTest, AutoConsumeValOriginViewpointAllowed)
{
  const char* src =
    "class Boxed\n"
    "  new create() => None\n"
    "class C[A: Any #any, B: Boxed val]\n"
    "  fun f(x: B->A): (B->A, B->A) =>\n"
    "    (x, x)";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeReadOriginViewpointRejected)
{
  // A #read origin can be ref.
  const char* src =
    "class Boxed\n"
    "  new create() => None\n"
    "class C[A: Any #any, B: Boxed #read]\n"
    "  fun f(x: B->A): (B->A!, B->A!) =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
}

TEST_F(VerifyTest, AutoConsumeIftypeNarrowingToValAllowed)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #any](x: A): (A!, A!) ? =>\n"
    "    iftype A <: Any val then (x, x) else error end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeIftypeNarrowingToIsoRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #any](x: A): (A!, A!) ? =>\n"
    "    iftype A <: Any iso then (x, x) else error end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)3, e->line);
}

TEST_F(VerifyTest, AutoConsumeTupleWithIsoElementRejected)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool, x: (C iso, C val)): ((C iso^, C val) | None) =>\n"
    "    while c do x end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeUnionOfRefAndValAllowed)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool, x: (C ref | C val)): (C ref | C val | None) =>\n"
    "    while c do x end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeTypeAliasOfIsoRejected)
{
  const char* src =
    "class C\n"
    "type S is C iso\n"
    "primitive P\n"
    "  fun f(c: Bool, x: S): (C iso^ | None) =>\n"
    "    while c do x end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
}

TEST_F(VerifyTest, ReturnValueThenClauseUseRejected)
{
  // The then clause runs after the returned branch is consumed (#7383).
  const char* src =
    "class C\n"
    "  fun ref g() => None\n"
    "primitive P\n"
    "  fun f(b: Bool, x: C iso, y: C iso): C iso^ =>\n"
    "    try\n"
    "      if b then error end\n"
    "      return if b then x else y end\n"
    "    else\n"
    "      return recover C end\n"
    "    then\n"
    "      x.g()\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)11, e->line);
}

TEST_F(VerifyTest, AutoConsumeIsoOriginViewpointRejected)
{
  // An iso origin adapts trn and ref to iso, which loses capability when
  // aliased.
  const char* src =
    "class Boxed\n"
    "  new create() => None\n"
    "class C\n"
    "class D[T: Boxed iso]\n"
    "  fun f(x: T->C trn): (T->C trn, T->C trn) =>\n"
    "    (x, x)\n"
    "  fun g(x: T->C ref): (T->C ref, T->C ref) =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)6, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, AutoConsumeTrnOriginViewpointRejected)
{
  // A trn origin adapts trn and ref to trn, which loses capability when
  // aliased.
  const char* src =
    "class Boxed\n"
    "  new create() => None\n"
    "class C\n"
    "class D[T: Boxed trn]\n"
    "  fun f(x: T->C trn): (T->C trn, T->C trn) =>\n"
    "    (x, x)\n"
    "  fun g(x: T->C ref): (T->C ref, T->C ref) =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)6, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, AutoConsumeIsoTrnOriginOfValBoxAllowed)
{
  // iso and trn origins adapt val to val and box to tag or box, which keep
  // their capability when aliased.
  const char* src =
    "class Boxed\n"
    "  new create() => None\n"
    "class C\n"
    "class D[T: Boxed iso]\n"
    "  fun f(x: T->C val): (T->C val, T->C val) =>\n"
    "    (x, x)\n"
    "  fun g(x: T->C box): (T->C box, T->C box) =>\n"
    "    (x, x)\n"
    "class E[T: Boxed trn]\n"
    "  fun f(x: T->C val): (T->C val, T->C val) =>\n"
    "    (x, x)\n"
    "  fun g(x: T->C box): (T->C box, T->C box) =>\n"
    "    (x, x)";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeReadOriginOfRefAllowed)
{
  // ref, val and box origins adapt ref to ref, val and box, which keep their
  // capability when aliased.
  const char* src =
    "class Boxed\n"
    "  new create() => None\n"
    "class C\n"
    "class D[T: Boxed #read]\n"
    "  fun f(x: T->C ref): (T->C ref, T->C ref) =>\n"
    "    (x, x)";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeAliasesOfKeepingTypesAllowed)
{
  // A type alias for a type that keeps its capability when aliased keeps it
  // too.
  const char* src =
    "class Boxed\n"
    "  new create() => None\n"
    "type V[X: Boxed val, Y: Any #any] is X->Y\n"
    "type Id[Z] is Z\n"
    "type T2[X: Boxed val, Y: Any #any] is (X->Y, None)\n"
    "class C[A: Any #any, B: Boxed val]\n"
    "  fun f(x: V[B, A]): (V[B, A], V[B, A]) =>\n"
    "    (x, x)\n"
    "  fun g(x: Id[B->A]): (Id[B->A], Id[B->A]) =>\n"
    "    (x, x)\n"
    "  fun h(x: (V[B, A] | None)): ((V[B, A] | None), (V[B, A] | None)) =>\n"
    "    (x, x)\n"
    "  fun i(c: Bool, x: T2[B, A]): (T2[B, A] | None) =>\n"
    "    while c do x end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeKeepingTypeParametersAllowed)
{
  // #read, #share and #alias keep their capability when aliased, and so does
  // A! for #send and #any.
  const char* src =
    "primitive P\n"
    "  fun a[A: Any #read](x: A): (A, A) => (x, x)\n"
    "  fun b[A: Any #share](x: A): (A, A) => (x, x)\n"
    "  fun c[A: Any #alias](x: A): (A, A) => (x, x)\n"
    "  fun d[A: Any #send](x: A!): (A!, A!) => (x, x)\n"
    "  fun e[A: Any #any](x: A!): (A!, A!) => (x, x)";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeLosingTypeParametersRejected)
{
  const char* src =
    "primitive P\n"
    "  fun a[A: Any #send](x: A): (A!, A!) =>\n"
    "    (x, x)\n"
    "  fun b[A: Any #any](x: A): (A!, A!) =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)3, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
}

TEST_F(VerifyTest, AutoConsumeInLambdaAndObjectLiteralFunRejected)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(): {(C iso): (C iso^, C iso^)} =>\n"
    "    {(x: C iso): (C iso^, C iso^) => (x, x)}\n"
    "  fun g(): Any =>\n"
    "    object\n"
    "      fun h(x: C iso): (C iso^, C iso^) => (x, x)\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)7, e->line);
}

TEST_F(VerifyTest, AutoConsumeInMatchCaseAndWithBodyRejected)
{
  const char* src =
    "class C\n"
    "primitive D\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(y: U8, x: C iso): (C iso^, C iso^) =>\n"
    "    (match y | 0 => x else x end, x)\n"
    "  fun g(x: C iso): (C iso^, C iso^) =>\n"
    "    (with d = D do x end, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)6, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, AutoConsumeElseAfterLaterElementErrorRejected)
{
  // The first element consumes x before the second raises the error.
  const char* src =
    "class C\n"
    "primitive Q\n"
    "  fun g(): U8 ? => error\n"
    "primitive P\n"
    "  fun f(x: C iso): (C iso^, U8) =>\n"
    "    try\n"
    "      (x, Q.g()?)\n"
    "    else\n"
    "      (x, 0)\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)9, e->line);
}

TEST_F(VerifyTest, AutoConsumeOtherLoopsRejected)
{
  // The loop can exit right after its body consumes x.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool, x: C iso): (C iso^ | None) =>\n"
    "    repeat x until c end\n"
    "  fun g(c: Bool): (C iso^ | None) =>\n"
    "    var x: C iso = recover C end\n"
    "    while c do\n"
    "      x = recover C end\n"
    "      x\n"
    "    end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    "identifier 'x' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)7, e->line);
}

TEST_F(VerifyTest, AutoConsumeThisViewpointInObjectLiteralAllowed)
{
  // A this-> type in an object literal's method doesn't record which method's
  // receiver it binds to, so a read of a local whose type has one isn't a
  // consume. Here each this-> comes from a primitive's method, so x can't be
  // iso.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun box f(): {(this->C iso): (Any tag, Any tag)} =>\n"
    "    {(x) => (x, x)}\n"
    "  fun box g(): {(Bool, this->C iso): (Any tag, Any tag)} =>\n"
    "    {(c, x) => if c then return (x, x) end; (x, x)}\n"
    "  fun box h(): {(this->C iso): (this->C iso^, this->C iso^)} =>\n"
    "    {(x) => (x, x)}";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeOtherTypesInObjectLiteralRejected)
{
  // In an object literal's method, a read of a local whose type has no this->
  // viewpoint is still a consume. The this-> here comes from a primitive's
  // method, so this there is val or box and x keeps its capability when
  // aliased.
  const char* src =
    "primitive P\n"
    "  fun box f(): {(this->String iso, String iso):\n"
    "    (Any tag, Any tag, Any tag, Any tag)} =>\n"
    "    {(x, y) => (x, x, y, y)}";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
  EXPECT_EQ((size_t)26, e->pos);
}

TEST_F(VerifyTest, AutoConsumeTupleViewpointKeepingAllowed)
{
  // A viewpoint of a tuple adapts each element; val adapts iso to val.
  const char* src =
    "class C\n"
    "class Boxed\n"
    "  new create() => None\n"
    "class D[B: Boxed val]\n"
    "  fun f(c: Bool, x: B->(C iso, C val)): (B->(C iso, C val) | None) =>\n"
    "    while c do x end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeTupleViewpointLosingRejected)
{
  // A #read origin can be ref, which adapts iso to iso.
  const char* src =
    "class C\n"
    "class Boxed\n"
    "  new create() => None\n"
    "class D[B: Boxed #read]\n"
    "  fun f(c: Bool, x: B->(C iso, C val)): (B->(C iso, C val) | None) =>\n"
    "    while c do x end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)6, e->line);
}

TEST_F(VerifyTest, AutoConsumeUnsatisfiableIftypeBranchAllowed)
{
  const char* src =
    "class D\n"
    "primitive P\n"
    "  fun f[A: String iso](x: A): (A!, A!) ? =>\n"
    "    iftype A <: D iso then (x, x) else error end\n"
    "  fun g[A: String iso](c: Bool, x: A): (A | None) =>\n"
    "    iftype A <: D iso then while c do x end else consume x end\n"
    "  fun h[A: Any iso](x: A): (A!, A!) ? =>\n"
    "    iftype A <: String iso then\n"
    "      iftype A <: D iso then (x, x) else error end\n"
    "    else\n"
    "      error\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeSatisfiableNestedIftypeRejected)
{
  const char* src =
    "primitive P\n"
    "  fun h[A: Any iso](x: A): (A!, A!) ? =>\n"
    "    iftype A <: String iso then\n"
    "      iftype A <: String iso then (x, x) else error end\n"
    "    else\n"
    "      error\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeThisViewpointInLiteralReturnValueRejected)
{
  // In an object literal's method, a read of a local whose type loses
  // capability only through a this-> viewpoint isn't a consume. In part of a
  // return value, the local keeps its unconsumed type, so the return is
  // rejected. The field makes the literal a class, whose this can be ref.
  const char* src =
    "primitive P\n"
    "  fun f(): Any =>\n"
    "    object\n"
    "      var f: U8 = 0\n"
    "      fun box h(c: Bool, x: this->String iso):\n"
    "        (this->String iso^, this->String iso^)\n"
    "      =>\n"
    "        if c then return (x, x) end\n"
    "        (recover String end, recover String end)\n"
    "    end";

  const char* errs[] = {
    "returned value isn't the return type",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, AutoConsumeThisViewpointInLiteralWholeReturnAllowed)
{
  // In an object literal's method, a local whose type loses capability only
  // through a this-> viewpoint still gets its consumed type when it is the
  // whole return value or the method's result. The field makes the literal a
  // class.
  const char* src =
    "primitive P\n"
    "  fun f(): Any =>\n"
    "    object\n"
    "      var f: U8 = 0\n"
    "      fun box h(c: Bool, x: this->String iso): this->String iso^ =>\n"
    "        if c then return x end\n"
    "        recover String end\n"
    "      fun box k(x: this->String iso): this->String iso^ =>\n"
    "        x\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeIntersectionWithIsoRejected)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "primitive P\n"
    "  fun f(c: Bool, x: (T1 iso & T2 iso)): ((T1 iso^ & T2 iso^) | None) =>\n"
    "    while c do x end\n"
    "  fun g(x: (T1 iso & T2 iso)):\n"
    "    ((T1 iso^ & T2 iso^), (T1 iso^ & T2 iso^))\n"
    "  =>\n"
    "    (x, x)";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)9, e->line);
}

TEST_F(VerifyTest, AutoConsumeIntersectionOfValAllowed)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "primitive P\n"
    "  fun f(x: (T1 val & T2 val)): ((T1 val & T2 val), (T1 val & T2 val)) =>\n"
    "    (x, x)";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeErrorBeforeConsumeAllowed)
{
  // An error raised before the automatic consume leaves x for the else clause.
  const char* src =
    "class C\n"
    "primitive Q\n"
    "  fun g(): U8 ? => error\n"
    "primitive P\n"
    "  fun f(x: C iso): (U8, C iso^) =>\n"
    "    try\n"
    "      (Q.g()?, x)\n"
    "    else\n"
    "      (0, x)\n"
    "    end\n"
    "  fun h(x: C iso): C iso^ =>\n"
    "    try\n"
    "      Q.g()?\n"
    "      x\n"
    "    else\n"
    "      x\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeLoopElseAllowed)
{
  // A loop's else clause runs at most once.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool, x: C iso): (C iso^ | None) =>\n"
    "    while c do None else x end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeDeepIftypeNestingAllowed)
{
  // Only the outermost of 40 nested iftypes makes the innermost branch
  // unsatisfiable.
  const char* src =
    "class D\n"
    "primitive P\n"
    "  fun f[A: String iso, B: Any #any](y: B): (B!, B!) ? =>\n"
    "    iftype A <: D iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    iftype B <: Any iso then\n"
    "    (y, y)\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end\n"
    "    else error end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeUnsatisfiableSpecializationAllowed)
{
  // A read of a local in a method specialization whose guard can't hold, alone
  // or with the conditions of the iftypes around the read, isn't a consume.
  const char* src =
    "class C[A: String val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) =>\n"
    "    (consume x, recover String end)\n"
    "  fun f(x: String iso): (String iso^, String iso^) iftype A <: U8 =>\n"
    "    (x, x)\n"
    "class D[A: String val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) =>\n"
    "    (consume x, recover String end)\n"
    "  fun f(x: String iso): (String iso^, String iso^)\n"
    "    iftype A <: U8 or A <: U16\n"
    "  =>\n"
    "    (x, x)\n"
    "class E[A: Any val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) ? =>\n"
    "    error\n"
    "  fun f(x: String iso): (String iso^, String iso^) iftype A <: U8 ? =>\n"
    "    iftype A <: String then (x, x) else error end\n"
    "class F[A: Any val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) ? => error\n"
    "  fun f(x: String iso): (String iso^, String iso^)\n"
    "    iftype A <: (String | U8) and A <: U8 ?\n"
    "  =>\n"
    "    iftype A <: String then (x, x) else error end\n"
    "class G[A: Any val]\n"
    "  fun f(c: Bool, x: String iso): (String iso^, String iso^) ? => error\n"
    "  fun f(c: Bool, x: String iso): (String iso^, String iso^)\n"
    "    iftype A <: U8 ?\n"
    "  =>\n"
    "    iftype A <: String then\n"
    "      if c then return (x, x) end\n"
    "    end\n"
    "    error\n"
    "class H[A: Any val, B: String val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) =>\n"
    "    (consume x, recover String end)\n"
    "  fun f(x: String iso): (String iso^, String iso^)\n"
    "    iftype A <: U8 and B <: U16\n"
    "  =>\n"
    "    (x, x)";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeSatisfiableSpecializationRejected)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) =>\n"
    "    (consume x, recover String end)\n"
    "  fun f(x: String iso): (String iso^, String iso^) iftype A <: U8 =>\n"
    "    (x, x)\n"
    "class D[A: String val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) =>\n"
    "    (consume x, recover String end)\n"
    "  fun f(x: String iso): (String iso^, String iso^)\n"
    "    iftype A <: U8 or A <: String\n"
    "  =>\n"
    "    (x, x)\n"
    "class E[A: Any val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) ? =>\n"
    "    error\n"
    "  fun f(x: String iso): (String iso^, String iso^) iftype A <: U8 ? =>\n"
    "    iftype A <: U8 then (x, x) else error end\n"
    "class F[A: Any val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) ? => error\n"
    "  fun f(x: String iso): (String iso^, String iso^)\n"
    "    iftype A <: (String | U8) and A <: String ?\n"
    "  =>\n"
    "    iftype A <: String then (x, x) else error end\n"
    "class G[A: String val]\n"
    "  fun f(x: String iso): (String iso^, String iso^) =>\n"
    "    (consume x, recover String end)\n"
    "  fun f(x: String iso): (String iso^, String iso^)\n"
    "    iftype A <: String or A <: U8\n"
    "  =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)12, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)17, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)23, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)30, e->line);
}

TEST_F(VerifyTest, AutoConsumeUnionWithIsoMemberRejected)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: (C iso | None)): ((C iso^ | None), (C iso^ | None)) =>\n"
    "    (x, x)\n"
    "  fun g(x: ((C iso, U8) | None)):\n"
    "    (((C iso^, U8) | None), ((C iso^, U8) | None))\n"
    "  =>\n"
    "    (x, x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
}

TEST_F(VerifyTest, AutoConsumeForLoopRejected)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(xs: Array[U8] val, x: C iso): (C iso^ | None) =>\n"
    "    for i in xs.values() do x end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeLetLocalDuplicateRejected)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(): (C iso^, C iso^) =>\n"
    "    let y: C iso = recover C end\n"
    "    (y, y)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
}

TEST_F(VerifyTest, AutoConsumeUnsatisfiableIftypeElseRejected)
{
  // The else branch of an unsatisfiable iftype can run.
  const char* src =
    "class D\n"
    "primitive P\n"
    "  fun f[A: String iso](x: A): (A!, A!) ? =>\n"
    "    iftype A <: D iso then error else (x, x) end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
}

TEST_F(VerifyTest, AutoConsumeOldValueAndDigestofRejected)
{
  // Assigning to x reads its old value, and digestof reads x.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(): (C iso^, C iso^) =>\n"
    "    var x: C iso = recover C end\n"
    "    (x, x = recover C end)\n"
    "  fun g(x: C iso): (C iso^, USize) =>\n"
    "    (x, digestof x)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)7, e->line);
}

TEST_F(VerifyTest, AutoConsumeOuterUnsatisfiableIftypeAllowed)
{
  // The outer iftype's condition on A makes the inner branch, which narrows B,
  // unsatisfiable.
  const char* src =
    "class D\n"
    "primitive P\n"
    "  fun f[A: String iso, B: Any #any](y: B): (B!, B!) ? =>\n"
    "    iftype A <: D iso then\n"
    "      iftype B <: Any iso then (y, y) else error end\n"
    "    else\n"
    "      error\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, AutoConsumeThenAfterElseRejected)
{
  // The else clause is the method's result, so it consumes x before the then
  // clause runs.
  const char* src =
    "class C\n"
    "  fun g() => None\n"
    "primitive Q\n"
    "  fun g(): U8 ? => error\n"
    "primitive P\n"
    "  fun h(x: C iso): C iso^ =>\n"
    "    try\n"
    "      Q.g()?\n"
    "      recover C end\n"
    "    else\n"
    "      x\n"
    "    then\n"
    "      x.g()\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)13, e->line);
}

TEST_F(VerifyTest, LoopConditionNestedWhileCompiles)
{
  // No condition or body here changes the state, so each loop's back edge
  // reaches the state its condition started from, and the walk from the
  // body's end reuses the condition's first walk. Without reuse, the
  // innermost loop is walked 2^48 times.
  std::string src = "primitive P\n  fun f(c: Bool) =>\n    while ";
  const int depth = 48;
  std::string cond = "c";

  for(int i = 0; i < depth; i++)
    cond = "(while " + cond + " do None end; c)";

  src += cond + " do None end";
  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopConditionNestedWhileContinueCompiles)
{
  // Each body's end state equals both its continue state and its loop's entry
  // state, so the continue path reuses an earlier walk.
  std::string src = "primitive P\n  fun f(c: Bool) =>\n    while ";
  const int depth = 48;
  std::string cond = "c";

  for(int i = 0; i < depth; i++)
    cond = "(while " + cond + " do if c then continue end end; c)";

  src += cond + " do None end";
  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopConditionNestedWhileQuietRewalkRejected)
{
  // The outer body reads v before it is assigned, so the error comes during
  // the outer body's first walk and every later walk of the outer condition is
  // quiet. The nested
  // conditions inside those quiet walks still reuse their first walks.
  std::string src =
    "primitive P\n  fun f(c: Bool) =>\n    var v: U8\n    while ";
  const int depth = 48;
  std::string cond = "c";

  for(int i = 0; i < depth; i++)
    cond = "(while " + cond + " do None end; c)";

  src += cond + " do v = v + 1 end";

  const char* errs[] = {
    "can't use an undefined variable in an expression", NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
}

TEST_F(VerifyTest, LoopConditionNestedWhileContinueBeforeAssignCompiles)
{
  // Each body continues before it assigns v, so the continue state equals the
  // state the condition was first walked from, and the body's end state
  // differs from both. The continue path reuses the first walk.
  std::string src =
    "primitive P\n  fun f(c: Bool) =>\n    var v: U8\n    while ";
  const int depth = 48;
  std::string cond = "c";

  for(int i = 0; i < depth; i++)
    cond = "(while " + cond + " do if c then continue end; v = 1 end; c)";

  src += cond + " do None end\n    v = 3";
  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopConditionNestedRepeatContinueCompiles)
{
  // Each body's end state equals its continue state, so the continue path
  // reuses the walk from the body's end.
  std::string src =
    "primitive P\n  fun f(c: Bool) =>\n"
    "    repeat if c then continue end until ";
  const int depth = 48;
  std::string cond = "c";

  for(int i = 0; i < depth; i++)
    cond = "(repeat if c then continue end until " + cond + " end; c)";

  src += cond + " end";
  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopConditionNestedWhileInitializedVarsCompiles)
{
  // The walker reuses a condition's first walk from an equal state even when
  // the condition declares vars with values.
  std::string src = "primitive P\n  fun f(c: Bool) =>\n    while ";
  const int depth = 48;
  std::string cond = "c";

  for(int i = 0; i < depth; i++)
    cond = "(while (var a" + std::to_string(i) + ": U8, var b" +
      std::to_string(i) + ": U8) = (1, 2); " + cond + " do None end; c)";

  src += cond + " do None end";
  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LetFieldInRepeatContinuePathPointsAtContinueAssignment)
{
  // The else clause is reached only through the continue, so the error for its
  // assignment names the earlier assignment on that path.
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    repeat\n"
    "      if c then f = 1; continue end\n"
    "      f = 2\n"
    "    until c else\n"
    "      f = 3\n"
    "    end";

  const char* errs[] = {
    "can't assign to let field 'f' in a loop",
    "can't assign to let field 'f' in a loop",
    "can't assign to let field 'f' more than once",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)5, e->frame->line);
  EXPECT_EQ((size_t)17, e->frame->pos);
}

TEST_F(VerifyTest, LetFieldInWhileContinuePathPointsAtContinueAssignment)
{
  // The else clause runs when the condition is first false, with f unassigned,
  // or after the continue, so the error for its assignment names the
  // assignment on the continue path.
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    while c do\n"
    "      if c then f = 1; continue end\n"
    "      f = 2\n"
    "    else\n"
    "      f = 3\n"
    "    end";

  const char* errs[] = {
    "can't assign to let field 'f' in a loop",
    "can't assign to let field 'f' in a loop",
    "can't assign to let field 'f' more than once",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  e = e->next;
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)8, e->line);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)5, e->frame->line);
  EXPECT_EQ((size_t)17, e->frame->pos);
}

TEST_F(VerifyTest, LoopPartReturnThroughThenLoopCompiles)
{
  // The loop in the then clause doesn't consume x, so it doesn't have to
  // reassign x, though the return that runs the clause leaves x consumed.
  const char* src =
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    var x: String iso = recover String end\n"
    "    try\n"
    "      while c do\n"
    "        Sink.take(consume x)\n"
    "        return\n"
    "      end\n"
    "    then\n"
    "      while c do None end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialConstructorEveryPathReturns)
{
  const char* src =
    "class D\n"
    "  let x: U8\n"
    "  new create(c: Bool) ? =>\n"
    "    if c then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      x = 2\n"
    "      return\n"
    "    end";

  TEST_ERRORS_1(src,
    "function signature is marked as partial but the function body cannot "
    "raise an error");
}

TEST_F(VerifyTest, PartialFunEveryPathReturns)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U8 ? =>\n"
    "    if c then return 1 else return 2 end";

  TEST_ERRORS_1(src,
    "function signature is marked as partial but the function body cannot "
    "raise an error");
}

// The compile-time disjoint-concrete check from #1977 must not flag these
// cases. Each test pins down a specific shape the rule is intentionally
// blind to (same type, alias, trait/interface, union, type parameter, or
// generic reified with different type args).

TEST_F(VerifyTest, IsBetweenSameClass)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: C = C\n"
    "    let b: C = C\n"
    "    if a is b then None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IsBetweenSameClassDifferentCaps)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: C iso = C\n"
    "    let b: C val = C\n"
    "    if (consume a) is b then None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IsBetweenClassAndTrait)
{
  const char* src =
    "trait T\n"
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let t: (T | None) = None\n"
    "    if c is t then None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IsBetweenClassAndUnion)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let u: (C | None) = C\n"
    "    if c is u then None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IsBetweenSameTypeViaAlias)
{
  const char* src =
    "class C\n"
    "type CA is C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let ca: CA = C\n"
    "    if c is ca then None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IsBetweenTypeParamAndClass)
{
  const char* src =
    "class C\n"
    "class Box[A]\n"
    "  let value: A\n"
    "  new create(value': A) => value = consume value'\n"
    "  fun ref check(c: C): Bool => value is c\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IsBetweenDifferentReificationsOfSameGeneric)
{
  // Reified generics share a root entity def pointer, so the disjoint-
  // concrete rule treats Array[U64] and Array[U32] as the same type. The
  // rule is deliberately silent on type-arg disjointness.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[U64] = []\n"
    "    let b: Array[U32] = []\n"
    "    if a is b then None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, SerialiseHooksAreOrdinaryMethods)
{
  // The _serialise_space/_serialise/_deserialise hooks are no longer a
  // recognised language feature, so a type may define them with any signature
  // and they compile as ordinary methods. Each signature below would have
  // failed the old verify-pass checks (_serialise_space must return USize;
  // _serialise must be box with one parameter returning None; _deserialise
  // must be ref with one parameter returning None).
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"

    "class C\n"
    "  fun _serialise_space(): None => None\n"
    "  fun ref _serialise() => None\n"
    "  fun box _deserialise(a: U8, b: U8): U8 => a";

  TEST_COMPILE(src);
}


TEST_F(VerifyTest, MethodGroupPartialityMismatch)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar ? => error";

  TEST_ERRORS_1(src,
    "specialization is partial but the default is not");
}

TEST_F(VerifyTest, MethodGroupTypeParamWithCapabilitySet)
{
  // The set is the same in both methods. A guard can narrow the type parameter
  // or name it on the right.
  for(const char* set : {"#read", "#send", "#share", "#alias", "#any"})
  {
    for(const char* guard : {"A <: U8", "A <: Any val", "B <: A",
      "A <: U8 and B <: U16", "A <: U8 or A <: U16"})
    {
      TearDown();
      SetUp();

      std::string sig = std::string("  fun f[A: Any ") + set + ", B: Any " +
        set + "](a: A, b: Array[B] tag): (A^ | None)";
      std::string src = "class Foo\n" + sig + " => None\n" + sig +
        " iftype " + guard + " => None\n";

      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(VerifyTest, MethodGroupTypeParamCapabilitySetMismatch)
{
  const char* pairs[][2] = {
    {"Any #any", "Any #read"}, {"Any #read", "Any #any"},
    {"Any #share", "Any val"}, {"Any val", "Any #share"},
    {"Any #read", "Foo #read"}, {"Foo #read", "Any #read"},
    // Each is a subtype of the other as the type of a value.
    {"(Foo iso | Any tag)", "Any tag"}, {"Any tag", "(Foo iso | Any tag)"}};

  for(auto pair : pairs)
  {
    TearDown();
    SetUp();

    std::string src = std::string("class Foo\n  fun f[A: ") + pair[0] +
      "](): None => None\n  fun f[A: " + pair[1] +
      "](): None iftype A <: U8 => None\n";

    TEST_ERRORS_1(src.c_str(),
      "specialization type parameter constraint does not match the default");
  }

  // One of the two has no constraint.
  const char* one_unconstrained[][2] = {
    {"A, B", "A: U8, B"}, {"A, B", "A: Any val, B"}, {"A, B", "A: Any #any, B"},
    {"A, B", "A: B, B"}, {"A: U8, B", "A, B"}, {"A: Any #any, B", "A, B"},
    {"A: B, B", "A, B"}};

  for(auto pair : one_unconstrained)
  {
    TearDown();
    SetUp();

    std::string src = std::string("class Foo\n  fun f[") + pair[0] +
      "](): None => None\n  fun f[" + pair[1] +
      "](): None iftype B <: U16 => None\n";

    TEST_ERRORS_1(src.c_str(),
      "specialization type parameter constraint does not match the default");
  }
}

TEST_F(VerifyTest, MethodGroupUnconstrainedTypeParamGuards)
{
  // Whether A <: B holds isn't known, so it doesn't cover the later guard.
  for(const char* params : {"A, B", "B, A", "A, B: Any val", "A, B: A"})
  {
    for(const char* later : {"A <: U8", "A <: Array[U8] ref",
      "A <: U8 and B <: U16"})
    {
      TearDown();
      SetUp();

      std::string sig = std::string("  fun f[") + params + "](): None";
      std::string src = "class Foo\n" + sig + " => None\n" + sig +
        " iftype A <: B => None\n" + sig + " iftype " + later + " => None\n";

      TEST_COMPILE(src.c_str());
    }
  }

  // The same guard again does cover it.
  TearDown();
  SetUp();

  TEST_ERRORS_1(
    "class Foo\n"
    "  fun f[A, B](): None => None\n"
    "  fun f[A, B](): None iftype A <: B => None\n"
    "  fun f[A, B](): None iftype A <: B => None\n",
    "specialization is unreachable because a previous guard matches all the "
    "same types");
}

TEST_F(VerifyTest, MethodGroupReceiverCapMismatch)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun box foo(): None => None\n"
    "  fun ref foo(): None iftype A <: Bar => None";

  TEST_ERRORS_1(src,
    "specialization receiver capability does not match the default");
}

TEST_F(VerifyTest, MethodGroupParamCountMismatch)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(x: U32): None => None\n"
    "  fun foo(x: U32, y: U32): None iftype A <: Bar => None";

  TEST_ERRORS_1(src,
    "specialization has a different number of parameters than the default");
}

TEST_F(VerifyTest, MethodGroupParamTypeMismatch)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(x: U32): None => None\n"
    "  fun foo(x: U64): None iftype A <: Bar => None";

  TEST_ERRORS_1(src,
    "specialization parameter type does not match the default");
}

TEST_F(VerifyTest, MethodGroupReturnTypeNotSubtype)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): U32 => U32(0)\n"
    "  fun foo(): U64 iftype A <: Bar => U64(0)";

  TEST_ERRORS_1(src,
    "specialization return type is not a subtype of the default return type");
}

TEST_F(VerifyTest, MethodGroupTypeParamCountMismatch)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo[B: Any val](): None => None\n"
    "  fun foo(): None iftype A <: Bar => None";

  TEST_ERRORS_1(src,
    "specialization has a different number of type parameters "
    "than the default");
}

TEST_F(VerifyTest, MethodGroupTypeParamConstraintMismatch)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"

    "class Foo[A: Any val]\n"
    "  fun foo[B: Bar](): None => None\n"
    "  fun foo[B: Baz](): None iftype A <: Bar => None";

  TEST_ERRORS_1(src,
    "specialization type parameter constraint does not match "
    "the default");
}

TEST_F(VerifyTest, MethodGroupOverlappingGuardIdentical)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar => None\n"
    "  fun foo(): None iftype A <: Bar => None";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupOverlappingGuardSubsumed)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz is Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar => None\n"
    "  fun foo(): None iftype A <: Baz => None";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupDifferentParamGuardsCompile)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"

    "class Foo[A: Any val, B: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar => None\n"
    "  fun foo(): None iftype B <: Baz => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupCompiles)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar => None";

  TEST_COMPILE(src);
}


TEST_F(VerifyTest, MethodGroupAndDoesNotShadowBroaderGuard)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"

    "class Foo[A: Any val, B: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar and B <: Baz"
    " => None\n"
    "  fun foo(): None iftype A <: Bar => None";

  TEST_COMPILE(src);
}


TEST_F(VerifyTest, MethodGroupSimpleGuardShadowsAndGuard)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"

    "class Foo[A: Any val, B: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar => None\n"
    "  fun foo(): None iftype A <: Bar and B <: Baz"
    " => None";

  TEST_ERRORS_1(src, "specialization is unreachable");
}


TEST_F(VerifyTest, MethodGroupBothPartialCompiles)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None ? => error\n"
    "  fun foo(): None iftype A <: Bar ? => error";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupPartialDefaultNonPartialSpec)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None ? => error\n"
    "  fun foo(): None iftype A <: Bar => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupAndGuardSameTypeParam)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar and A <: Baz => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupMethodLevelTypeParam)
{
  const char* src =
    "trait val Bar\n"

    "class Foo\n"
    "  fun foo[A: Any val](a: A): None => None\n"
    "  fun foo[A: Any val](a: A): None iftype A <: Bar => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupMethodLevelTypeParamWithClassParam)
{
  const char* src =
    "trait val Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo[B: Any val](b: B): None => None\n"
    "  fun foo[B: Any val](b: B): None iftype A <: Bar => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupAndGuardShadowedByIdenticalAndGuard)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar and A <: Baz => None\n"
    "  fun foo(): None iftype A <: Bar and A <: Baz => None";

  TEST_ERRORS_1(src, "specialization is unreachable");
}

TEST_F(VerifyTest, MethodGroupAndGuardNotShadowedByNarrowerAndGuard)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"
    "trait val Qux\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar and A <: Baz and A <: Qux => None\n"
    "  fun foo(): None iftype A <: Bar and A <: Baz => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupAndGuardShadowedByBroaderAndGuard)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"
    "trait val Qux\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar and A <: Baz => None\n"
    "  fun foo(): None iftype A <: Bar and A <: Baz and A <: Qux => None";

  TEST_ERRORS_1(src, "specialization is unreachable");
}

TEST_F(VerifyTest, MethodGroupOrGuardNotShadowedBySimple)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar => None\n"
    "  fun foo(): None iftype A <: Bar or A <: Baz => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupOrGuardShadowedBySimple)
{
  const char* src =
    "trait val Bar\n"
    "trait val Baz is Bar\n"

    "class Foo[A: Any val]\n"
    "  fun foo(): None => None\n"
    "  fun foo(): None iftype A <: Bar => None\n"
    "  fun foo(): None iftype A <: Bar or A <: Baz => None";

  DO(test_expected_error_with_frame(src, "verify",
    "specialization is unreachable because a previous guard matches all the "
    "same types",
    "this guard shadows the unreachable specialization"));
}

TEST_F(VerifyTest, MethodGroupInterfaceOtherGuardWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "trait val Bar\n"
    "trait val Baz\n"

    "interface Processable[A: Any val]\n"
    "  fun process(): I32\n"
    "  fun process(): I32 iftype A <: Bar\n"

    "class Container[A: Any val] is Processable[A]\n"
    "  fun process(): I32 => 0\n"
    "  fun process(): I32 iftype A <: Baz => 1";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MethodGroupInterfaceMatchingGuard)
{
  const char* src =
    "trait val Bar\n"

    "interface Processable[A: Any val]\n"
    "  fun process(): I32\n"
    "  fun process(): I32 iftype A <: Bar\n"

    "class Container[A: Any val] is Processable[A]\n"
    "  fun process(): I32 => 0\n"
    "  fun process(): I32 iftype A <: Bar => 1";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardOnInterfaceShadowsEquivalentInterface)
{
  // I1 and I2 have the same specializations in another order, with the same
  // result type where they overlap, so each is a subtype of the other.
  const char* src =
    "interface val I1\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "interface val I2\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: I2 => 1\n"
    "  fun f(): U8 iftype M <: I1 => 2\n"
    "  fun f(): U8 => 3\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, MethodGroupGuardOnTraitDoesntShadowInterfaceThatProvidesIt)
{
  // X is a subtype of Z, and doesn't provide Su.
  const char* src =
    "trait val Su\n"
    "  fun s(): U8 => 1\n"
    "interface val Z is Su\n"
    "primitive X\n"
    "  fun s(): U8 => 1\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: Su => 1\n"
    "  fun f(): U8 iftype M <: Z => 2\n"
    "  fun f(): U8 => 3\n"
    "actor Main\n"
    "  new create(env: Env) => S[X].f()\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardOnInterfaceShadowsIntersectionWithIt)
{
  // An intersection with I is always a subtype of I.
  const char* src =
    "interface val I\n"
    "  fun i(): U8\n"
    "interface val J\n"
    "  fun j(): U8\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: I => 1\n"
    "  fun f(): U8 iftype M <: (J & I) => 2\n"
    "  fun f(): U8 => 3\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "specialization is unreachable because a previous guard");
}

TEST_F(VerifyTest, MethodGroupGuardOnTraitShadowsSubtrait)
{
  // Traits are nominal, so what provides Sb provides Su.
  const char* src =
    "trait val Su\n"
    "trait val Sb is Su\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: Su => 1\n"
    "  fun f(): U8 iftype M <: Sb => 2\n"
    "  fun f(): U8 => 3\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "specialization is unreachable because a previous guard");
}

TEST_F(VerifyTest, MethodGroupGuardLambdaTypeParamIsntMethodTypeParam)
{
  // Q is the lambda type's own type parameter, and M is the method's.
  const char* src =
    "primitive S\n"
    "  fun f[M: Any val, N: Any val](): U8\n"
    "    iftype N <: {[Q: Any val](Q)} val => 1\n"
    "  fun f[M: Any val, N: Any val](): U8\n"
    "    iftype N <: {[Q: Any val](M)} val => 2\n"
    "  fun f[M: Any val, N: Any val](): U8 => 3\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardOnInterfaceShadowsItsSubtype)
{
  // X is an I, so the first guard holds for every type the second holds for.
  const char* src =
    "interface val I\n"
    "  fun i(): U8\n"
    "primitive X\n"
    "  fun i(): U8 => 0\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: I => 1\n"
    "  fun f(): U8 iftype M <: X => 2\n"
    "  fun f(): U8 => 3\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, MethodGroupGuardOnTraitDoesntShadowStruct)
{
  // A struct isn't a subtype of the traits that it provides.
  const char* src =
    "trait val Su\n"
    "struct val St is Su\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: Su => 1\n"
    "  fun f(): U8 iftype M <: St => 2\n"
    "  fun f(): U8 => 3\n";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MethodGroupGuardOnInterfaceWithProvidedMethodsShadowsItsSubtype)
{
  // J provides I's method, and X has it, so X is a J.
  const char* src =
    "interface val I\n"
    "  fun i(): U8\n"
    "interface val J is I\n"
    "primitive X\n"
    "  fun i(): U8 => 0\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: J => 1\n"
    "  fun f(): U8 iftype M <: X => 2\n"
    "  fun f(): U8 => 3\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, MethodGroupGuardOnOtherCapabilityDoesntShadow)
{
  // A type that satisfies a ref constraint never satisfies a val constraint.
  const char* src =
    "trait Su\n"
    "class Cl is Su\n"
    "primitive S[M: Any #any]\n"
    "  fun f(): U8 iftype M <: Su val => 1\n"
    "  fun f(): U8 iftype M <: Cl ref => 2\n"
    "  fun f(): U8 => 3\n";

  DO(test_compile(src, "verify"));
}

TEST_F(VerifyTest, MethodGroupGuardsOnRecursiveLambdaAliasesShadow)
{
  // F and G unfold to the same types, so they are the same type.
  const char* src =
    "class val K[X: Any val]\n"
    "type F[X: Any val] is {[Q: Any val](X): K[F[Q]]} val\n"
    "type G[X: Any val] is {[Q: Any val](X): K[G[Q]]} val\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: F[U8] => 1\n"
    "  fun f(): U8 iftype M <: G[U8] => 2\n"
    "  fun f(): U8 => 3\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, MethodGroupGuardsOnLayeredAliasesUndecided)
{
  // The aliases are finite, and differ only in the innermost type argument, so
  // neither guard shadows the other. The subtype check stops on types that
  // nest one generic type this deep, and a check that stopped isn't an answer.
  // TODO: accept this once the subtype check decides deeply nested finite
  // types (ponylang/ponyc#7553).
  const char* src =
    "type L[X: Any val] is Array[X] val\n"
    "type A1 is L[L[U8]]\n"
    "type A2 is L[L[A1]]\n"
    "type A3 is L[L[A2]]\n"
    "type A4 is L[L[A3]]\n"
    "type A5 is L[L[A4]]\n"
    "type B1 is L[L[U16]]\n"
    "type B2 is L[L[B1]]\n"
    "type B3 is L[L[B2]]\n"
    "type B4 is L[L[B3]]\n"
    "type B5 is L[L[B4]]\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: A5 => 1\n"
    "  fun f(): U8 iftype M <: B5 => 2\n"
    "  fun f(): U8 => 3\n";

  DO(test_expected_error_with_frame(src, "verify",
    "cannot decide whether a previous guard shadows this specialization",
    "this earlier guard could not be compared"));
}

TEST_F(VerifyTest, MethodGroupGuardsOnGrowingLambdaAliasesUndecided)
{
  // Through a lambda type, the type arguments of an alias can grow at each
  // level, so the comparison never gets back to the same types.
  const char* src =
    "class val K[X: Any val]\n"
    "type R[X: Any val] is {(X): K[R[Array[X] val]]} val\n"
    "type S[X: Any val] is {(X): K[S[Array[X] val]]} val\n"
    "primitive G[M: Any val]\n"
    "  fun f(): U8 iftype M <: R[U8] => 1\n"
    "  fun f(): U8 iftype M <: S[U8] => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_ERRORS_1(src,
    "cannot decide whether a previous guard shadows this specialization");
}

TEST_F(VerifyTest, MethodGroupGuardsOnDoublingGrowingAliasesUndecided)
{
  // Each alias names the next one twice, and the type arguments grow, so the
  // work doubles with each level. The comparison has to give up.
  std::string src = "class val K2[X: Any val, Y: Any val]\n";

  for(const char* name : {"R", "S"})
  {
    for(int i = 0; i < 20; i++)
    {
      std::string next = name + std::to_string((i + 1) % 20) +
        ((i < 19) ? "[X]" : "[Array[X] val]");
      src += std::string("type ") + name + std::to_string(i) +
        "[X: Any val] is {(X): K2[" + next + ", " + next + "]} val\n";
    }
  }

  src +=
    "primitive G[M: Any val]\n"
    "  fun f(): U8 iftype M <: R0[U8] => 1\n"
    "  fun f(): U8 iftype M <: S0[U8] => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_ERRORS_1(src.c_str(),
    "cannot decide whether a previous guard shadows this specialization");
}

TEST_F(VerifyTest, MethodGroupGuardsOnRecursiveLambdaParamsShadow)
{
  // F and G unfold to the same types, so they are the same type.
  const char* src =
    "class val K[X: Any val]\n"
    "type F[X: Any val] is {[Q: Any val](X, K[F[Q]])} val\n"
    "type G[X: Any val] is {[Q: Any val](X, K[G[Q]])} val\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: F[U8] => 1\n"
    "  fun f(): U8 iftype M <: G[U8] => 2\n"
    "  fun f(): U8 => 3\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, MethodGroupGuardsOnNestedCompoundAliasesDontShadow)
{
  // The compiler must not compare the same members once for each way through
  // the aliases, or the work doubles with each level.
  std::string src = "trait val A0\ntrait val B0\n"
    "type P0 is A0\ntype Q0 is B0\n";

  for(int i = 1; i <= 30; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "trait val A" + n + "\ntrait val B" + n + "\n"
      "type P" + n + " is (P" + p + " | A" + n + ")\n"
      "type Q" + n + " is (Q" + p + " & B" + n + ")\n";
  }

  src +=
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: P30 => 1\n"
    "  fun f(): U8 iftype M <: Q30 => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, MethodGroupGuardsOnDiamondAliasesDontShadow)
{
  // Each alias names the one before it in two ways. The compiler must not
  // collect the same members once for each way, or the work doubles with each
  // level.
  std::string src = "trait val A\ntrait val Z\ntype P0 is A\n";

  for(int i = 1; i <= 30; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "trait val B" + n + "\ntrait val C" + n + "\n"
      "type L" + n + " is (P" + p + " | B" + n + ")\n"
      "type R" + n + " is (P" + p + " | C" + n + ")\n"
      "type P" + n + " is (L" + n + " | R" + n + ")\n";
  }

  src +=
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: P30 => 1\n"
    "  fun f(): U8 iftype M <: Z => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, MethodGroupGuardShadowsItsOwnOpenAliasMember)
{
  // N[P] can't be unfolded, because that loses the capability of P.
  const char* src =
    "trait val A\n"
    "type N[X: Any #any] is Array[X!] val\n"
    "primitive S[M: Any val, P: Any #any]\n"
    "  fun f(): U8 iftype M <: (A | N[P]) => 1\n"
    "  fun f(): U8 iftype M <: N[P] => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard matches all the "
    "same types");
}

TEST_F(VerifyTest, MethodGroupGuardsOnLambdaParamOfOneSideDontShadow)
{
  // At the fourth level, the type parameter of F belongs to two lambda types,
  // and P to none, so the types differ.
  const char* src =
    "class val K[X: Any val]\n"
    "type F[X: Any val] is {[Q: Any val](X, K[F[Q]])} val\n"
    "type E4[P: Any val] is {[D: Any val](P, K[F[D]])} val\n"
    "type E3[X: Any val, P: Any val] is {[C: Any val](X, K[E4[P]])} val\n"
    "type E2[X: Any val, P: Any val] is {[B: Any val](X, K[E3[B, P]])} val\n"
    "type E1[P: Any val] is {[A: Any val](U8, K[E2[A, P]])} val\n"
    "primitive S[M: Any val, P: Any val]\n"
    "  fun f(): U8 iftype M <: F[U8] => 1\n"
    "  fun f(): U8 iftype M <: E1[P] => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardOnEmptyInterfaceShadowsOpenAlias)
{
  // N[P] can't be unfolded, and every type that it can name is an E.
  const char* src =
    "interface val E\n"
    "type N[X: Any #any] is Array[X!] val\n"
    "primitive S[M: Any #any, P: Any #any]\n"
    "  fun f(): U8 iftype M <: E => 1\n"
    "  fun f(): U8 iftype M <: N[P] => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard matches all the "
    "same types");
}

TEST_F(VerifyTest, MethodGroupGuardOnEmptyInterfaceDoesntShadowOpenAliasOfAnyCap)
{
  // Not every capability that P can have makes N[P] a val.
  const char* src =
    "interface val E\n"
    "type N[X: Any #any] is X!\n"
    "primitive S[M: Any #any, P: Any #any]\n"
    "  fun f(): U8 iftype M <: E => 1\n"
    "  fun f(): U8 iftype M <: N[P] => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupOrGuardShadowedByTwoEarlierGuards)
{
  // Neither earlier guard holds for every type that the `or` guard holds for,
  // and the two together do.
  const char* src =
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: U8 => 1\n"
    "  fun f(): U8 iftype M <: U16 => 2\n"
    "  fun f(): U8 iftype M <: U8 or M <: U16 => 3\n"
    "  fun f(): U8 => 4\n";

  DO(test_expected_error_with_frame(src, "verify",
    "specialization is unreachable because previous guards together match "
    "all the same types",
    "this is one of the guards that shadow the unreachable specialization"));
}

TEST_F(VerifyTest, MethodGroupOrGuardShadowedByOneOfTwoEarlierGuards)
{
  // The first earlier guard covers one branch. The second covers both, so the
  // report names one guard, not the two together.
  const char* src =
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: U16 => 1\n"
    "  fun f(): U8 iftype M <: (U8 | U16) => 2\n"
    "  fun f(): U8 iftype M <: U8 or M <: U16 => 3\n"
    "  fun f(): U8 => 4\n";

  DO(test_expected_error_with_frame(src, "verify",
    "specialization is unreachable because a previous guard matches all the "
    "same types",
    "this guard shadows the unreachable specialization"));

  // The guard that the report names is the second one, on line 3.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  ASSERT_NE((errormsg_t*)NULL, e->frame);
  ASSERT_EQ((size_t)3, e->frame->line);
}

TEST_F(VerifyTest, MethodGroupOrGuardWithABranchThatNoEarlierGuardCovers)
{
  // Control for MethodGroupOrGuardShadowedByTwoEarlierGuards: nothing earlier
  // holds for a U32.
  const char* src =
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: U8 => 1\n"
    "  fun f(): U8 iftype M <: U16 => 2\n"
    "  fun f(): U8 iftype M <: U8 or M <: U32 => 3\n"
    "  fun f(): U8 => 4\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupInheritedOrGuardShadowedByLocalAndInheritedGuard)
{
  // C's own guard comes first and covers one branch of T's `or` guard. T's
  // first guard covers the other branch. Neither covers the `or` guard alone.
  const char* src =
    "trait T\n"
    "  fun f[A: Any val](): U8 => 0\n"
    "  fun f[A: Any val](): U8 iftype A <: U8 => 1\n"
    "  fun f[A: Any val](): U8 iftype A <: U8 or A <: U16 => 2\n"
    "class C is T\n"
    "  fun f[A: Any val](): U8 iftype A <: U16 => 3\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because previous guards together match "
    "all the same types");
}

TEST_F(VerifyTest, MethodGroupInheritedOrGuardWithABranchThatNothingCovers)
{
  // Control for
  // MethodGroupInheritedOrGuardShadowedByLocalAndInheritedGuard: nothing
  // covers the U32 branch.
  const char* src =
    "trait T\n"
    "  fun f[A: Any val](): U8 => 0\n"
    "  fun f[A: Any val](): U8 iftype A <: U8 => 1\n"
    "  fun f[A: Any val](): U8 iftype A <: U32 or A <: U16 => 2\n"
    "class C is T\n"
    "  fun f[A: Any val](): U8 iftype A <: U16 => 3\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardsOnDiamondAliasInsideCompoundDontShadow)
{
  // As MethodGroupGuardsOnDiamondAliasesDontShadow, with the alias inside an
  // intersection inside a union: the members of a nested union or
  // intersection must be collected once each too.
  std::string src = "trait val A\ntrait val Z\ntrait val W\ntrait val V\n"
    "type P0 is A\n";

  for(int i = 1; i <= 30; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "trait val B" + n + "\ntrait val C" + n + "\n"
      "type L" + n + " is (P" + p + " | B" + n + ")\n"
      "type R" + n + " is (P" + p + " | C" + n + ")\n"
      "type P" + n + " is (L" + n + " | R" + n + ")\n";
  }

  src +=
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: ((P30 & W) | V) => 1\n"
    "  fun f(): U8 iftype M <: Z => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, MethodGroupIntersectionGuardShadowsItsAndForm)
{
  const char* src =
    "interface val I1\n"
    "  fun a(): None\n"
    "interface val I2\n"
    "  fun b(): None\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: (I1 & I2) => 1\n"
    "  fun f(): U8 iftype M <: I1 and M <: I2 => 2\n"
    "  fun f(): U8 => 3\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard matches all the "
    "same types");
}

TEST_F(VerifyTest, MethodGroupAndGuardShadowsItsIntersectionForm)
{
  const char* src =
    "interface val I1\n"
    "  fun a(): None\n"
    "interface val I2\n"
    "  fun b(): None\n"
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: I1 and M <: I2 => 2\n"
    "  fun f(): U8 iftype M <: (I1 & I2) => 1\n"
    "  fun f(): U8 => 3\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard matches all the "
    "same types");
}

TEST_F(VerifyTest, MethodGroupLocalSpecializationThatNoTypeSatisfiesAccepted)
{
  // No type is both a U8 and a String, so the specialization is never chosen.
  // ponyc doesn't report it.
  const char* src =
    "primitive S[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 and A <: String => 1\n"
    "  fun f(): U8 => 3\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupAndGuardShadowsSingleGuard)
{
  // Each clause of the first guard shadows the second guard.
  const char* src =
    "primitive S[M: Any val]\n"
    "  fun f(): U8 iftype M <: (U8 | U16) and M <: Any val => 1\n"
    "  fun f(): U8 iftype M <: U8 => 2\n"
    "  fun f(): U8 => 3\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "specialization is unreachable because a previous guard");
}

TEST_F(VerifyTest, MethodGroupLocalGuardShadowsInheritedMethodTypeParamGuard)
{
  // The local specialization comes before the inherited one and matches
  // every type the inherited one matches.
  const char* src =
    "trait T\n"
    "  fun f[X: Any val](x: X): U8 => 0\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U16 val => 2\n"

    "class C is T\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: (U32 val | U16 val) => 22";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupRenamedLocalGuardShadowsInheritedGuard)
{
  // As above, but the local specialization names the method's type parameter
  // differently from the trait.
  const char* src =
    "trait T\n"
    "  fun f[X: Any val](x: X): U8 => 0\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U16 val => 2\n"

    "class C is T\n"
    "  fun f[Y: Any val](x: Y): U8 iftype Y <: (U32 val | U16 val) => 22";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupGuardsOnDifferentTypeParamsAreReachable)
{
  // Both specializations guard a type parameter named B, but it is the
  // second type parameter in one and the first in the other.
  const char* src =
    "class C\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype B <: U32 val => 1\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 iftype B <: U32 val => 2";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupRenamedGuardShadowedInSameType)
{
  // The third specialization names the type parameter differently, and the
  // second matches every type it does.
  const char* src =
    "class C\n"
    "  fun f[A: Any val](a: A): U8 => 0\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: (U32 val | U16 val) => 1\n"
    "  fun f[X: Any val](a: X): U8 iftype X <: U32 val => 2";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupLocalGuardOnOtherTypeParamThanInherited)
{
  // The trait's specialization guards f's first type parameter and the local
  // one its second, so neither makes the other unreachable.
  const char* src =
    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U16 val => 2\n"

    "class C is T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 "
      "iftype B <: (U32 val | U16 val) => 22";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupLocalGuardOnClassTypeParamNotShadowing)
{
  // The local specialization guards the class's X, not the trait method's X.
  const char* src =
    "trait T\n"
    "  fun f[X: Any val](x: X): U8 => 0\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U16 val => 2\n"

    "class C[X: Any val] is T\n"
    "  fun f[Y: Any val](y: Y): U8 iftype X <: (U32 val | U16 val) => 22";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupInheritedAbstractSpecializationsCompileWhenUnified)
{
  // Inherited abstract specializations from a trait that compiles must also
  // compile in a subtrait even when their guard subjects become identical.
  const char* src =
    "class Foo\n"

    "trait T1[A, B]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype A <: Foo\n"
    "  fun foo(): U32 iftype B <: Foo\n"

    "trait T2 is T1[Foo, Foo]\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectClassTypeParamEphemeralNotShadowed)
{
  const char* src =
    "class C[A: Any iso]\n"
    "  fun foo(): U32 => 0\n"
    "  fun foo(): U32 iftype A <: Any iso^ => 1\n"
    "  fun foo(): U32 iftype A^ <: Any iso^ => 2\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectClassTypeParamAliasedNotShadowed)
{
  const char* src =
    "class C[A: Any iso]\n"
    "  fun foo(): U32 => 0\n"
    "  fun foo(): U32 iftype A <: Any tag => 1\n"
    "  fun foo(): U32 iftype A! <: Any tag => 2\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectMethodTypeParamEphemeralNotShadowed)
{
  const char* src =
    "class C\n"
    "  fun foo[X: Any iso](): U32 => 0\n"
    "  fun foo[X: Any iso](): U32 iftype X <: Any iso^ => 1\n"
    "  fun foo[X: Any iso](): U32 iftype X^ <: Any iso^ => 2\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectMethodTypeParamEphemeralShadowed)
{
  const char* src =
    "class C\n"
    "  fun foo[X: Any iso](): U32 => 0\n"
    "  fun foo[X: Any iso](): U32 iftype X^ <: Any iso^ => 1\n"
    "  fun foo[Y: Any iso](): U32 iftype Y^ <: Any iso^ => 2\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupGuardSubjectClassTypeParamNarrowedCapsShadowed)
{
  const char* src =
    "class C[A]\n"
    "  fun foo(): U32 => 0\n"
    "  fun foo(): U32 iftype A <: (Any ref | Any val) => 1\n"
    "  fun foo(): U32 iftype A <: U32 val => 2\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupGuardSubjectNarrowedTypeParamVsFinalNotShadowed)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U32 val => 1\n"

    "class C[B: Any val] is T[U32 val]\n"
    "  fun f(): U8 iftype B <: U32 val => 2\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectTypeAliasToTypeParamShadowed)
{
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A] is T1[Id[A]]\n"
    "  fun foo(): U32 iftype A <: (Any ref | Any val)\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectShadowedInheritedSpecDroppedBeforeLocalTypeParam)
{
  // T1[Id[A], A] simplifies away its shadowed `Q <: U32 val` specialization
  // (shadowed by `Id[A] <: Any val`), so T2 does not inherit `Q <: U32 val`
  // and its local `A <: U32 val` precedes `Id[A] <: Any val` (reachable).
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P, Q]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: Any val\n"
    "  fun foo(): U32 iftype Q <: U32 val\n"

    "trait T2[A] is T1[Id[A], A]\n"
    "  fun foo(): U32 iftype A <: U32 val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectAliasInSiblingTraitConflicts)
{
  // The guards are `A <: Any val` and `A <: U32 val`. One local specialization
  // doesn't resolve the conflict.
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: Any val\n"

    "trait T3[Q]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype Q <: U32 val\n"

    "trait T2[A] is (T1[Id[A]] & T3[A])\n"
    "  fun foo(): U32 iftype A <: U32 val\n";

  TEST_ERRORS_1(src,
    "provided types have different iftype specializations of method 'foo'");
}

TEST_F(VerifyTest, MethodGroupGuardSubjectTypeAliasCapOverrideNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A] is T1[Id[A] tag]\n"
    "  fun foo(): U32 iftype A <: Any tag\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectTypeAliasCapOverrideVsAliasedNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: Any iso\n"

    "trait T2[A: Any iso] is T1[Id[A] tag]\n"
    "  fun foo(): U32 iftype A! <: Any iso\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectTupleAliasVsTypeParamTupleNotShadowed)
{
  const char* src =
    "type Pair is (U32 val, String val)\n"

    "trait T[X, S]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: S => 1\n"

    "class C[A: Any val, B: Any val] is T[Pair, (U32 val, String val)]\n"
    "  fun f(): U8 iftype (A, B) <: (U32 val, String val) => 2\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectCompoundAndNarrowedTypeParamShadowed)
{
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P, R]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val and R <: Any box\n"

    "trait T2[A] is T1[Id[A], A]\n"
    "  fun foo(): U32 iftype A <: Any val\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectObjectLiteralCapturedTypeParamNotShadowed)
{
  const char* src =
    "class Outer\n"
    "  fun outer[X: Any val](): Any =>\n"
    "    object\n"
    "      fun foo[Y: Any val](): U8 => 0\n"
    "      fun foo[Y: Any val](): U8 iftype X <: U32 val => 1\n"
    "      fun foo[Y: Any val](): U8 iftype Y <: U32 val => 2\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectGrowingGenericAliasRejected)
{
  // Grow passes a larger type argument to itself at each level, so the
  // compiler rejects its declaration.
  const char* src =
    "interface I[V: Any #any]\n"
    "type Grow[T: Any #any] is (T | I[Grow[I[T]]])\n"

    "trait T1[P: Any #any, Q: Any #any]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: Any\n"
    "  fun foo(): U32 iftype Q <: Any\n"

    "trait T2[A: Any #any, B: Any #any] is T1[Grow[A], Grow[B]]\n";

  TEST_ERRORS_1(src,
    "type alias 'Grow' can't be infinitely recursive: its type arguments "
    "grow at each level of the recursion");
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectMethodTypeParamNarrowedClassConstraintShadowed)
{
  const char* src =
    "class C[A: Any #read]\n"
    "  fun foo[X: (A | U32 val)](): U32 => 0\n"
    "  fun foo[X: (A | U32 val)](): U32 iftype X <: Any val => 1\n"
    "  fun foo[X: (A | U32 val)](): U32\n"
    "    iftype A <: U32 val and X <: Any val => 2\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenTupleAliasShadowed)
{
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P, Q]\n"
    "  fun foo(): U8 => 0\n"
    "  fun foo(): U8 iftype (P, Q) <: (U32 val, String val) => 1\n"

    "class C[A: Any val, B: Any val] is T1[Id[A], B]\n"
    "  fun foo(): U8 iftype (A, B) <: ((U32 val | U16 val), String val) => 2\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenTupleEphemeralNotShadowed)
{
  const char* src =
    "class C[A: Any iso, B: Any val]\n"
    "  fun foo(): U8 => 0\n"
    "  fun foo(): U8 iftype (A, B) <: (Any iso^, U32 val) => 1\n"
    "  fun foo(): U8 iftype (A^, B) <: (Any iso^, U32 val) => 2\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenTupleArityMismatchNotShadowed)
{
  const char* src =
    "trait T1[P, S]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: S\n"

    "trait T2[A, B] is T1[(A, B, U32), (U32 val, String val)]\n"
    "  fun foo(): U32 iftype (A, B) <: (Any val, Any val)\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasAliasedVsParamNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A] is T1[Id[A]!]\n"
    "  fun foo(): U32 iftype A! <: Any tag\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasEphShadowed)
{
  // Id[A]^ is A^, and a Foo iso^ is an Any iso^.
  const char* src =
    "class Foo\n"
    "type Id[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: Foo iso^\n"

    "trait T2[A] is T1[Id[A]^]\n"
    "  fun foo(): U32 iftype A^ <: Any iso^\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasCapMatchesBoundNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any box] is T1[Id[A] box]\n"
    "  fun foo(): U32 iftype A <: Any box\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasAliasedBoxBoundNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"
    "trait T2[A: Any box] is T1[Id[A]!]\n"
    "  fun foo(): U32 iftype A <: Any box\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasNominalCapNotShadowed)
{
  // The capability applies to the nominal type Box, not to A.
  const char* src =
    "type Bx[X] is Box[X]\n"
    "type VBx[X] is Bx[X] val\n"
    "class Box[T]\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: Box[U32] val => 1\n"

    "trait T2[A] is T1[Bx[A] val]\n"
    "  fun foo(): U32 iftype A <: U32 val => 2\n"

    "trait T3[A] is T1[VBx[A]]\n"
    "  fun foo(): U32 iftype A <: U32 val => 3\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasBodyAliasedNotShadowed)
{
  const char* src =
    "type Aliased[X] is X!\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any box] is T1[Aliased[A]]\n"
    "  fun foo(): U32 iftype A <: Any box\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenChainedAliasCapNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type TagId[X] is Id[X] tag\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any tag] is T1[TagId[A]]\n"
    "  fun foo(): U32 iftype A <: Any tag\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenChainedAliasAliasedNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type TagId[X] is Id[X]!\n"
    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"
    "trait T2[A: Any tag] is T1[TagId[A]]\n"
    "  fun foo(): U32 iftype A <: Any tag\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectOpenChainedAliasBodyAliasedNotShadowed)
{
  const char* src =
    "type Aliased[X] is X!\n"
    "type OuterAliased[X] is Aliased[X]\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any box] is T1[OuterAliased[A]]\n"
    "  fun foo(): U32 iftype A <: Any box\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasUnionCapOverrideArgNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type Pair[X, Y] is (X | Y)\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any box] is T1[Pair[A, Id[A] box]]\n"
    "  fun foo(): U32 iftype A <: Any val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasUnionAliasedArgNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type Pair[X, Y] is (X | Y)\n"
    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"
    "trait T2[A: Any box] is T1[Pair[A, Id[A]!]]\n"
    "  fun foo(): U32 iftype A <: Any val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectOpenAliasUnionNestedBlockedAliasNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type BoxId[X] is Id[X] box\n"
    "type Pair[X] is (X | BoxId[X])\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any box] is T1[Pair[A]]\n"
    "  fun foo(): U32 iftype A <: Any val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectOpenAliasUnionNestedAliasedNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type BoxId[X] is Id[X]!\n"
    "type Pair[X] is (X | BoxId[X])\n"
    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"
    "trait T2[A: Any box] is T1[Pair[A]]\n"
    "  fun foo(): U32 iftype A <: Any val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasParamBodyBlockedArgNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type Wrap[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any box] is T1[Wrap[Id[A] box]]\n"
    "  fun foo(): U32 iftype A <: Any val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasWrapAliasedArgNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type Wrap[X] is X\n"
    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"
    "trait T2[A: Any box] is T1[Wrap[Id[A]!]]\n"
    "  fun foo(): U32 iftype A <: Any val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectOpenAliasParamBodyAliasedArgNotShadowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type Aliased[X] is X!\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any box] is T1[Id[Aliased[A]]]\n"
    "  fun foo(): U32 iftype A <: Any box\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasArrowCapOverrideArgNotShadowed)
{
  const char* src =
    "class Foo\n"
    "type Id[X] is X\n"
    "type View[L, X] is L->X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any box] is T1[View[Foo ref, Id[A] box]]\n"
    "  fun foo(): U32 iftype A <: Any val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasArrowAliasedArgNotShadowed)
{
  const char* src =
    "class Foo\n"
    "type Id[X] is X\n"
    "type View[L, X] is L->X\n"
    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"
    "trait T2[A: Any box] is T1[View[Foo ref, Id[A]!]]\n"
    "  fun foo(): U32 iftype A <: Any val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectOpenAliasArrowAliasedBodyArgNotShadowed)
{
  const char* src =
    "class Foo\n"
    "type Aliased[X] is X!\n"
    "type View[L, X] is L->X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any box] is T1[View[Foo ref, Aliased[A]]]\n"
    "  fun foo(): U32 iftype A <: Any box\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasArrowTupleBlockedArgNotShadowed)
{
  const char* src =
    "class Foo\n"
    "type Id[X] is X\n"
    "type Tup[X, Y] is (X, Y)\n"
    "type View[L, X] is L->X\n"

    "trait T1[P, S]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: S\n"

    "trait T2[A: Any box, B] is\n"
    "  T1[View[Foo ref, Tup[Id[A] box, B]], (U32 val, String val)]\n"
    "  fun foo(): U32 iftype (A, B) <: (Any val, Any val)\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectOpenAliasArrowTupleAliasedArgNotShadowed)
{
  const char* src =
    "class Foo\n"
    "type Id[X] is X\n"
    "type Tup[X, Y] is (X, Y)\n"
    "type View[L, X] is L->X\n"
    "trait T1[P, S]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: S\n"
    "trait T2[A: Any box, B] is\n"
    "  T1[View[Foo ref, Tup[Id[A]!, B]], (U32 val, String val)]\n"
    "  fun foo(): U32 iftype (A, B) <: (Any val, Any val)\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectOpenAliasArrowTupleNestedBlockedNotShadowed)
{
  const char* src =
    "class Foo\n"
    "type Id[X] is X\n"
    "type BoxId[X] is Id[X] box\n"
    "type Tup[X, Y] is (BoxId[X], Y)\n"
    "type View[L, X] is L->X\n"

    "trait T1[P, S]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: S\n"

    "trait T2[A: Any box, B] is\n"
    "  T1[View[Foo ref, Tup[A, B]], (U32 val, String val)]\n"
    "  fun foo(): U32 iftype (A, B) <: (Any val, Any val)\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectOpenAliasArrowTupleNestedAliasedNotShadowed)
{
  const char* src =
    "class Foo\n"
    "type Id[X] is X\n"
    "type BoxId[X] is Id[X]!\n"
    "type Tup[X, Y] is (BoxId[X], Y)\n"
    "type View[L, X] is L->X\n"
    "trait T1[P, S]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: S\n"
    "trait T2[A: Any box, B] is\n"
    "  T1[View[Foo ref, Tup[A, B]], (U32 val, String val)]\n"
    "  fun foo(): U32 iftype (A, B) <: (Any val, Any val)\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  MethodGroupGuardSubjectOpenAliasCapOverrideVsWrittenCapNotShadowed)
{
  // Id[A] val and A val record the capability differently, so the comparison
  // doesn't treat the guards as the same. That is conservative: it accepts a
  // specialization that a complete comparison would find unreachable.
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A: Any val] is T1[Id[A] val]\n"
    "  fun foo(): U32 iftype A val <: U32 val\n";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasNestedIdShadowed)
{
  const char* src =
    "type Id1[X] is X\n"
    "type Id2[X] is X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A] is T1[Id1[Id2[A]]]\n"
    "  fun foo(): U32 iftype A <: (Any ref | Any val)\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasSelfNestedArrowShadowed)
{
  const char* src =
    "class Foo\n"
    "type View[L, X] is L->X\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: U32 val\n"

    "trait T2[A] is T1[View[Foo ref, View[Foo ref, A]]]\n"
    "  fun foo(): U32 iftype A <: (Any ref | Any val)\n";

  TEST_ERRORS_1(src,
    "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(VerifyTest, MethodGroupGuardSubjectOpenAliasArrowLhsRefShadowed)
{
  // A is ref, and ref->B is B for every capability of B.
  const char* src =
    "class Foo\n"
    "type View[L, R] is L->R\n"

    "trait T1[P]\n"
    "  fun foo(): U32\n"
    "  fun foo(): U32 iftype P <: Foo iso^\n"

    "trait T2[A: Any ref, B] is T1[View[A, B]]\n"
    "  fun foo(): U32 iftype B <: Any iso^\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, ConsumeVarFieldUnionReceiverFirstSafeSecondUnsafe)
{
  const char* src =
    "class iso C\n"

    "class O\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "actor Main\n"
    "  var c: C\n"
    "  var u: (O | Main ref)\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    u = O\n"
    "    u = this\n"
    "    dostuff()\n"
    "  fun ref do2() => c\n"
    "  fun ref do1(z: C iso): C iso^ =>\n"
    "    do2()\n"
    "    consume z\n"
    "  fun ref dostuff() =>\n"
    "    c = u.do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldUnionReceiverFirstUnsafeSecondSafe)
{
  const char* src =
    "class iso C\n"

    "class O\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "actor Main\n"
    "  var c: C\n"
    "  var u: (Main ref | O)\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    u = O\n"
    "    u = this\n"
    "    dostuff()\n"
    "  fun ref do2() => c\n"
    "  fun ref do1(z: C iso): C iso^ =>\n"
    "    do2()\n"
    "    consume z\n"
    "  fun ref dostuff() =>\n"
    "    c = u.do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldUnionReceiverBothSafe)
{
  const char* src =
    "class iso C\n"

    "class O\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "class P\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "actor Main\n"
    "  var c: C\n"
    "  var u: (O | P)\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    u = O\n"
    "    dostuff()\n"
    "  fun ref dostuff() =>\n"
    "    c = u.do1(consume c)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldUnionReceiverWithTrait)
{
  const char* src =
    "class iso C\n"

    "class O\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "trait T\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "actor Main\n"
    "  var c: C\n"
    "  var u: (O | T ref)\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    u = O\n"
    "    dostuff()\n"
    "  fun ref dostuff() =>\n"
    "    c = u.do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldTypeAliasUnionReceiver)
{
  const char* src =
    "class iso C\n"

    "class O\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "type U is (O | Main ref)\n"

    "actor Main\n"
    "  var c: C\n"
    "  var u: U\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    u = O\n"
    "    dostuff()\n"
    "  fun ref do2() => c\n"
    "  fun ref do1(z: C iso): C iso^ =>\n"
    "    do2()\n"
    "    consume z\n"
    "  fun ref dostuff() =>\n"
    "    c = u.do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldIsectContainingUnionMarker)
{
  const char* src =
    "class iso C\n"

    "trait Marker\n"

    "class O is Marker\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "actor Main is Marker\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[Main ref](this)\n"
    "  fun ref do2() => c\n"
    "  fun ref do1(z: C iso): C iso^ =>\n"
    "    do2()\n"
    "    consume z\n"
    "  fun ref dostuff[U: ((O | Main ref) & Marker ref)](u: U) =>\n"
    "    c = u.do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldIsectContainingUnionWithoutCommonSignature)
{
  // `lookup` finds no method for the union, because A's doesn't agree with C's.
  // The call uses B's.
  const char* src =
    "interface A\n"
    "  fun ref m(x: (U8 | None)): (U8 | None)\n"
    "  fun one()\n"

    "interface B\n"
    "  fun ref m(x: U8): U8\n"
    "  fun two()\n"

    "interface C\n"
    "  fun ref m(x: U8): U8\n"
    "  fun three()\n"

    "interface D\n"
    "  fun four()\n"

    "type Union is ((A & B) | C)\n"

    "class iso Token\n"

    "actor Main\n"
    "  var c: Token\n"
    "  new create(env: Env) => c = Token\n"
    "  fun ref go[X: (Union & D)](x: X) =>\n"
    "    c = take(consume c, x.m(9))\n"
    "  fun take(t: Token, u: U8): Token^ => consume t";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in "
    "any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldIsectContainingUnionAndTrait)
{
  const char* src =
    "class iso C\n"

    "trait T\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "class O is T\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "actor Main is T\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[Main ref](this)\n"
    "  fun ref do2() => c\n"
    "  fun ref do1(z: C iso): C iso^ =>\n"
    "    do2()\n"
    "    consume z\n"
    "  fun ref dostuff[U: ((O | Main ref) & T ref)](u: U) =>\n"
    "    c = u.do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldIsectWithConcreteSafeBothOrders)
{
  const char* src =
    "class iso C\n"

    "trait T\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "class O is T\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[O ref, O ref](O, O)\n"
    "  fun ref dostuff[U1: (O & T ref), U2: (T ref & O)](u1: U1, u2: U2) =>\n"
    "    c = u1.do1(consume c)\n"
    "    c = u2.do1(consume c)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldTypeParamUnionConstraint)
{
  const char* src =
    "class iso C\n"

    "class O\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[Main ref](this)\n"
    "  fun ref do2() => c\n"
    "  fun ref do1(z: C iso): C iso^ =>\n"
    "    do2()\n"
    "    consume z\n"
    "  fun ref dostuff[U: (O ref | Main ref)](u: U) =>\n"
    "    c = u.do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldArrowUnionReceiver)
{
  const char* src =
    "class iso C\n"

    "class O\n"
    "  fun box do1(z: C iso): C iso^ => consume z\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[Main ref](this)\n"
    "  fun box do2() => c\n"
    "  fun box do1(z: C iso): C iso^ =>\n"
    "    do2()\n"
    "    consume z\n"
    "  fun ref dostuff[A: Any #read](u: A->(O | Main ref)) =>\n"
    "    c = u.do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldTraitMethodGroup)
{
  const char* src =
    "class iso C\n"

    "trait T\n"
    "  fun ref do1[A: Any val](z: C iso): C iso^ => consume z\n"
    "  fun ref do1[A: Any val](z: C iso): C iso^ iftype A <: U32 val =>\n"
    "    consume z\n"

    "class D is T\n"

    "actor Main\n"
    "  var c: C\n"
    "  var t: T ref\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    t = D\n"
    "    dostuff()\n"
    "  fun ref dostuff() =>\n"
    "    c = t.do1[U32](consume c)";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldUnionBeAndTraitTag)
{
  const char* src =
    "class iso C\n"

    "actor A\n"
    "  be do1(z: C iso) => None\n"

    "trait T\n"
    "  fun tag do1(z: C iso) => None\n"

    "actor Main\n"
    "  var c: C\n"
    "  var u: (A | T tag)\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    u = A\n"
    "    dostuff()\n"
    "  fun ref dostuff() =>\n"
    "    c = (u.do1(consume c); C)";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldUnionBeChainAndTraitTag)
{
  const char* src =
    "class iso C\n"

    "actor A\n"
    "  be do1(z: C iso) => None\n"

    "trait T\n"
    "  fun tag do1(z: C iso) => None\n"

    "actor Main\n"
    "  var c: C\n"
    "  var u: (A | T tag)\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    u = A\n"
    "    dostuff()\n"
    "  fun ref dostuff() =>\n"
    "    c = (u.>do1(consume c); C)";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldUnionTraitTagAndBe)
{
  const char* src =
    "class iso C\n"

    "actor A\n"
    "  be do1(z: C iso) => None\n"

    "trait T\n"
    "  fun tag do1(z: C iso) => None\n"

    "actor Main\n"
    "  var c: C\n"
    "  var u: (T tag | A)\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    u = A\n"
    "    dostuff()\n"
    "  fun ref dostuff() =>\n"
    "    c = (u.do1(consume c); C)";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldUnionBeAndSafeFunTag)
{
  const char* src =
    "class iso C\n"

    "actor A\n"
    "  be do1(z: C iso) => None\n"

    "class O\n"
    "  fun tag do1(z: C iso) => None\n"

    "actor Main\n"
    "  var c: C\n"
    "  var u: (A | O tag)\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    u = A\n"
    "    dostuff()\n"
    "  fun ref dostuff() =>\n"
    "    c = (u.do1(consume c); C)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldIsectUnsafeClassAndInterfaceBe)
{
  const char* src =
    "class iso C\n"

    "interface I\n"
    "  be do1(z: C iso)\n"

    "class Foo\n"
    "  var c: C\n"
    "  new create() => c = C\n"
    "  fun tag do1(z: C iso) =>\n"
    "    let f = Foo\n"
    "    f.c\n"
    "  fun ref dostuff[U: (Foo ref & I ref)](u: U) =>\n"
    "    c = (u.do1(consume c); C)\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldBoxMethodRead)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff()\n"
    "  fun box do1(z: C iso): C iso^ =>\n"
    "    c\n"
    "    consume z\n"
    "  fun ref dostuff() =>\n"
    "    c = do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldTypeAliasReceiverRead)
{
  const char* src =
    "class iso C\n"

    "type M is Main\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff()\n"
    "  fun ref do1(z: C iso): C iso^ =>\n"
    "    let m: M ref = this\n"
    "    m.c\n"
    "    consume z\n"
    "  fun ref dostuff() =>\n"
    "    c = do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldTypeParamLocalReadInCallee)
{
  const char* src =
    "class iso C\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[Main ref](this)\n"
    "  fun ref do1[H: Main ref](h: H, z: C iso): C iso^ =>\n"
    "    let x: H = h\n"
    "    x.c\n"
    "    consume z\n"
    "  fun ref dostuff[H: Main ref](h: H) =>\n"
    "    c = do1[H](h, consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldIsectTrialMapIsolation)
{
  const char* src =
    "class iso C\n"

    "class O\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "class P\n"
    "  fun ref do1(z: C iso): C iso^ => consume z\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[Main ref](this)\n"
    "  fun ref do2() => c\n"
    "  fun ref do1(z: C iso): C iso^ =>\n"
    "    do2()\n"
    "    consume z\n"
    "  fun ref dostuff[U: ((O | Main ref) & (P | Main ref))](u: U) =>\n"
    "    c = u.do1(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldTypeParamClassConstructorUnsafe)
{
  const char* src =
    "class iso C\n"

    "class Maker\n"
    "  new make(m: Main ref, z: C iso) =>\n"
    "    let x = m\n"
    "    x.read_c()\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[Maker ref]()\n"
    "  fun ref read_c() => c\n"
    "  fun ref dostuff[A: Maker ref]() =>\n"
    "    c = (A.make(this, consume c); C)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldTypeParamTraitConstructor)
{
  const char* src =
    "class iso C\n"

    "trait Maker\n"
    "  new make(z: C iso)\n"

    "class ConcreteMaker is Maker\n"
    "  new make(z: C iso) => None\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[ConcreteMaker ref]()\n"
    "  fun ref dostuff[A: Maker ref]() =>\n"
    "    c = (A.make(consume c); C)";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in"
    " any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldActorConstructorSafe)
{
  const char* src =
    "class iso C\n"

    "actor SafeActor\n"
    "  new make(z: C iso) => None\n"

    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    dostuff[SafeActor tag]()\n"
    "  fun ref dostuff[A: SafeActor tag]() =>\n"
    "    c = (SafeActor.make(consume c); C)\n"
    "    c = (A.make(consume c); C)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldParamReceiverRead)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Reader\n"
    "  fun ref read_param(m: Main ref, c: C iso): C iso^ =>\n"
    "    m.c\n"
    "    consume c\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    let r: Reader ref = Reader\n"
    "    c = r.read_param(this, consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldCallReceiverRead)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Reader\n"
    "  fun ref get_main(m: Main ref): Main ref => m\n"
    "  fun ref read_call(m: Main ref, c: C iso): C iso^ =>\n"
    "    get_main(m).c\n"
    "    consume c\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    let r: Reader ref = Reader\n"
    "    c = r.read_call(this, consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldTupleElemReceiverRead)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Reader\n"
    "  fun ref read_tuple(t: (Main ref, U8), c: C iso): C iso^ =>\n"
    "    t._1.c\n"
    "    consume c\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    let r: Reader ref = Reader\n"
    "    c = r.read_tuple((this, 1), consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldControlExprReceiverRead)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Reader\n"
    "  fun ref read_if(b: Bool, m: Main ref, c: C iso): C iso^ =>\n"
    "    (if b then m else m end).c\n"
    "    consume c\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    let r: Reader ref = Reader\n"
    "    c = r.read_if(true, this, consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldParamReceiverUnrelatedType)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Other\n"
    "  var c: U32 = 0\n"

    "class Reader\n"
    "  fun ref read_other(o: Other ref, c: C iso): C iso^ =>\n"
    "    o.c\n"
    "    consume c\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    let r: Reader ref = Reader\n"
    "    let o: Other ref = Other\n"
    "    c = r.read_other(o, consume c)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCallReceiverUnrelatedType)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Other\n"
    "  var c: U32 = 0\n"

    "class Reader\n"
    "  fun ref get_other(o: Other ref): Other ref => o\n"
    "  fun ref read_other(o: Other ref, c: C iso): C iso^ =>\n"
    "    get_other(o).c\n"
    "    consume c\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    let r: Reader ref = Reader\n"
    "    let o: Other ref = Other\n"
    "    c = r.read_other(o, consume c)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCallReceiverUnrelatedTypeUnsafeCall)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Other\n"
    "  var c: U32 = 0\n"

    "class Reader\n"
    "  fun ref get_other(m: Main ref): Other ref =>\n"
    "    m.read_c()\n"
    "    Other\n"
    "  fun ref read_other(m: Main ref, c: C iso): C iso^ =>\n"
    "    get_other(m).c\n"
    "    consume c\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  fun ref read_c() => c\n"
    "  new create(env: Env) =>\n"
    "    let r: Reader ref = Reader\n"
    "    c = r.read_other(this, consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldNestedArrowReceiverRead)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Holder\n"
    "  var h: Main ref\n"
    "  new create(m: Main ref) => h = m\n"
    "  fun box read_nested(z: C iso): C iso^ =>\n"
    "    this.h.c\n"
    "    consume z\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    let holder: Holder box = Holder(this)\n"
    "    c = holder.read_nested(consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldNestedArrowReceiverUnrelatedType)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Other\n"
    "  var c: U32 = 0\n"

    "class Holder\n"
    "  var o: Other ref\n"
    "  new create(o': Other ref) => o = o'\n"
    "  fun box read_nested(z: C iso): C iso^ =>\n"
    "    this.o.c\n"
    "    consume z\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    let holder: Holder box = Holder(Other)\n"
    "    c = holder.read_nested(consume c)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldTypeParamParamReceiverRead)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    dostuff[Main ref](this)\n"
    "  fun ref do1[H: Main ref](h: H, z: C iso): C iso^ =>\n"
    "    h.c\n"
    "    consume z\n"
    "  fun ref dostuff[H: Main ref](h: H) =>\n"
    "    c = do1[H](h, consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldTypeAliasParamReceiverRead)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "type M is Main\n"

    "class Reader\n"
    "  fun ref read_alias(m: M ref, z: C iso): C iso^ =>\n"
    "    m.c\n"
    "    consume z\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  new create(env: Env) =>\n"
    "    let r: Reader ref = Reader\n"
    "    c = r.read_alias(this, consume c)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldSameExprParamReceiverRead)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  fun ref pass(z: C iso, ignored: C tag): C iso^ => consume z\n"
    "  fun ref dostuff(m: Main ref) =>\n"
    "    c = pass(consume c, m.c)\n"
    "  new create(env: Env) =>\n"
    "    dostuff(this)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldSameExprParamReceiverUnrelatedType)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Other\n"
    "  var c: U32 = 0\n"

    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  fun ref pass(z: C iso, ignored: U32): C iso^ => consume z\n"
    "  fun ref dostuff(o: Other ref) =>\n"
    "    c = pass(consume c, o.c)\n"
    "  new create(env: Env) =>\n"
    "    dostuff(Other)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCrossPackageSameNameInlineRead)
{
  const char* other_src =
    "class Box\n"
    "  var c: U64 = 1";

  const char* src =
    "use other = \"other\"\n"

    "class Box\n"
    "  var c: U64 = 1\n"
    "  fun ref f(o: other.Box) =>\n"
    "    c = (consume c) + o.c\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  add_module("other", other_src);
  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCrossPackageSameNameCalleeRead)
{
  const char* other_src =
    "class Box\n"
    "  var c: U64 = 1\n"
    "  fun read(): U64 => c";

  const char* src =
    "use other = \"other\"\n"

    "class Box\n"
    "  var c: U64 = 1\n"
    "  fun helper(v: U64, o: other.Box): U64 => v + o.read()\n"
    "  fun ref f(o: other.Box) =>\n"
    "    c = helper(consume c, o)\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  add_module("other", other_src);
  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCrossPackageSameNameTypeAlias)
{
  const char* other_src =
    "class Box\n"
    "  var c: U64 = 1";

  const char* src =
    "use other = \"other\"\n"

    "type RenamedBox is other.Box\n"

    "class Box\n"
    "  var c: U64 = 1\n"
    "  fun ref f(o: RenamedBox) =>\n"
    "    c = (consume c) + o.c\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  add_module("other", other_src);
  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCrossPackageSameNameTypeParam)
{
  const char* other_src =
    "class Box\n"
    "  var c: U64 = 1";

  const char* src =
    "use other = \"other\"\n"

    "class Box\n"
    "  var c: U64 = 1\n"
    "  fun ref f[T: other.Box ref](o: T) =>\n"
    "    c = (consume c) + o.c\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  add_module("other", other_src);
  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCrossPackageSameNameArrow)
{
  const char* other_src =
    "class Box\n"
    "  var c: U64 = 1";

  const char* src =
    "use other = \"other\"\n"

    "class Holder\n"
    "  var b: other.Box\n"
    "  new create(b': other.Box) => b = b'\n"
    "  fun box read(v: U64): U64 => v + this.b.c\n"

    "class Box\n"
    "  var c: U64 = 1\n"
    "  fun ref f(h: Holder box) =>\n"
    "    c = h.read(consume c)\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  add_module("other", other_src);
  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCrossPackageSameNameParentConsume)
{
  const char* other_src =
    "class OtherInner\n"

    "class Box\n"
    "  var inner: OtherInner = OtherInner\n"
    "  fun ref swap() =>\n"
    "    inner = consume inner";

  const char* src =
    "use other = \"other\"\n"

    "class Inner\n"
    "  var c: U64 = 1\n"

    "class Box\n"
    "  var inner: Inner = Inner\n"
    "  fun ref f(o: other.Box) =>\n"
    "    inner.c = helper(consume inner.c, o)\n"
    "  fun helper(v: U64, o: other.Box): U64 =>\n"
    "    o.swap()\n"
    "    v\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  add_module("other", other_src);
  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldGenericSameEntityRead)
{
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"

    "class Box[A: Any val]\n"
    "  var c: C iso = recover C end\n"
    "  fun ref helper[B: Any val](b: Box[B] ref, z: C iso): C iso^ =>\n"
    "    b.c\n"
    "    consume z\n"
    "  fun ref f(other_box: Box[U32] ref) =>\n"
    "    c = helper[U32](other_box, consume c)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Box[U8].f(Box[U32])";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldSameEntityParentConsume)
{
  const char* src =
    "class Inner\n"
    "  var c: U64 = 1\n"

    "class Box\n"
    "  var inner: Inner = Inner\n"
    "  fun ref swap() =>\n"
    "    inner = consume inner\n"
    "  fun ref helper(v: U64): U64 =>\n"
    "    swap()\n"
    "    v\n"
    "  fun ref f() =>\n"
    "    inner.c = helper(consume inner.c)\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "Cannot consume parent object of a consumed field in function call tree.");
  DO(check_error_info(0, 6, 13, "'inner.c' is consumed here", 11, 22));
}

TEST_F(VerifyTest, ConsumeVarFieldCrossPackageSameEntityCalleeRead)
{
  const char* other_src =
    "class Box\n"
    "  var c: U64 = 1\n"
    "  fun read(): U64 => c";

  const char* src =
    "use other = \"other\"\n"

    "class Holder\n"
    "  var b: other.Box = other.Box\n"
    "  fun helper(v: U64, o: other.Box): U64 => v + o.read()\n"
    "  fun ref f(o: other.Box) =>\n"
    "    b.c = helper(consume b.c, o)\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  add_module("other", other_src);
  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeVarFieldConsumedSideTypeAliasRead)
{
  const char* other_src =
    "class Box\n"
    "  var c: U64 = 1";

  const char* src =
    "use other = \"other\"\n"

    "type RenamedBox is other.Box\n"

    "class Holder\n"
    "  fun ref f(b: RenamedBox, o: other.Box) =>\n"
    "    b.c = (consume b.c) + o.c\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  add_module("other", other_src);
  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeParentReassignFieldWithoutConsume)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  var stashed: (Inner | None) = None\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal(consume inner.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    stashed = inner\n"
    "    inner = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentDestructiveReadIsoField)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor Receiver\n"
    "  new create(i: Inner iso) => None\n"

    "actor Main\n"
    "  var inner: Inner iso = Inner\n"
    "  var repl: (Inner iso | None) = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal(consume inner.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    match (repl = None)\n"
    "    | let r: Inner iso =>\n"
    "      Receiver(inner = consume r)\n"
    "    end\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentDestructiveReadTrnField)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new trn create() => c = recover Cell end\n"

    "actor Receiver\n"
    "  new create(i: Inner val) => None\n"

    "actor Main\n"
    "  var inner: Inner trn = Inner\n"
    "  var repl: (Inner trn | None) = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal(consume inner.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    match (repl = None)\n"
    "    | let r: Inner trn =>\n"
    "      Receiver(inner = consume r)\n"
    "    end\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentLocalVarReassignSameExpr)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var stashed: (Inner | None) = None\n"

    "  new create(env: Env) =>\n"
    "    var local_inner = Inner\n"
    "    let repl = Inner\n"
    "    local_inner.c = steal(consume local_inner.c,\n"
    "      (stashed = (local_inner = repl)))\n"

    "  fun ref steal(c: Cell iso, unused: (Inner | None)): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentConsumeLetRootInOtherBranchCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "primitive Steal\n"
    "  fun apply(c: Cell iso): Cell iso^ => consume c\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor ReceiverB\n"
    "  new create(i: Inner iso) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"

    "  fun ref run(cond: Bool) =>\n"
    "    let l: Inner iso = Inner\n"
    "    l.c = if cond then\n"
    "      ReceiverB(consume l)\n"
    "      return\n"
    "    else\n"
    "      Steal(consume l.c)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentConsumeVarRootInOtherBranchCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "primitive Steal\n"
    "  fun apply(c: Cell iso): Cell iso^ => consume c\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor ReceiverB\n"
    "  new create(i: Inner iso) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"

    "  fun ref run(cond: Bool) =>\n"
    "    var l: Inner iso = Inner\n"
    "    l.c = if cond then\n"
    "      ReceiverB(consume l)\n"
    "      return\n"
    "    else\n"
    "      Steal(consume l.c)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentConsumeParamRootInOtherBranchCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "primitive Steal\n"
    "  fun apply(c: Cell iso): Cell iso^ => consume c\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor ReceiverB\n"
    "  new create(i: Inner iso) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(Inner, true)\n"

    "  fun ref run(p: Inner iso, cond: Bool) =>\n"
    "    p.c = if cond then\n"
    "      ReceiverB(consume p)\n"
    "      return\n"
    "    else\n"
    "      Steal(consume p.c)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentConsumeThisRootInOtherBranchCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "primitive Steal\n"
    "  fun apply(c: Cell iso): Cell iso^ => consume c\n"

    "actor ReceiverB\n"
    "  new create(i: Inner iso) => None\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "  fun iso run(cond: Bool) =>\n"
    "    c = if cond then\n"
    "      ReceiverB(consume this)\n"
    "      return\n"
    "    else\n"
    "      Steal(consume c)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Inner.run(true)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentThroughParamConsume)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner iso = Inner\n"
    "  var other: Inner iso = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal(this, consume inner.c)\n"

    "  fun ref steal(m: Main ref, c: Cell iso): Cell iso^ =>\n"
    "    (m.inner, m.other) = (consume m.other, consume m.inner)\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot consume parent object of a consumed field in function call tree.");
}

TEST_F(VerifyTest, ConsumeParentThroughParamReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal(this, consume inner.c)\n"

    "  fun ref steal(m: Main ref, c: Cell iso): Cell iso^ =>\n"
    "    m.inner = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentReverseConsume)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "class Holder\n"
    "  var inner: Inner iso = Inner\n"
    "  var other: Inner iso = Inner\n"
    "  new ref create() => None\n"
    "  fun ref swap() =>\n"
    "    (inner, other) = (consume other, consume inner)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let m: Holder ref = Holder\n"
    "    m.inner.c = steal(m, consume m.inner.c)\n"

    "  fun ref steal(m: Holder ref, c: Cell iso): Cell iso^ =>\n"
    "    m.swap()\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot consume parent object of a consumed field in function call tree.");
}

TEST_F(VerifyTest, ConsumeParentReverseReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Holder\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  fun ref swap() =>\n"
    "    inner = repl\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let m: Holder ref = Holder\n"
    "    m.inner.c = steal(m, consume m.inner.c)\n"

    "  fun ref steal(m: Holder ref, c: Cell iso): Cell iso^ =>\n"
    "    m.swap()\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentIntermediateOwnerConsume)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "class Mid\n"
    "  var b: Inner iso = Inner\n"
    "  var other: Inner iso = Inner\n"
    "  new ref create() => None\n"
    "  fun ref swap() =>\n"
    "    (b, other) = (consume other, consume b)\n"

    "actor Main\n"
    "  var a: Mid = Mid\n"

    "  new create(env: Env) =>\n"
    "    a.b.c = steal(consume a.b.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    a.swap()\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot consume parent object of a consumed field in function call tree.");
}

TEST_F(VerifyTest, ConsumeParentIntermediateOwnerReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Mid\n"
    "  var b: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  fun ref swap() =>\n"
    "    b = repl\n"

    "actor Main\n"
    "  var a: Mid = Mid\n"

    "  new create(env: Env) =>\n"
    "    a.b.c = steal(consume a.b.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    a.swap()\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentAliasedPathConsume)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "class Holder\n"
    "  var inner: Inner iso = Inner\n"
    "  var other: Inner iso = Inner\n"
    "  new ref create() => None\n"

    "actor Main\n"
    "  var a: Holder\n"
    "  var b: Holder\n"

    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    a = h\n"
    "    b = h\n"
    "    a.inner.c = steal(consume a.inner.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    (b.inner, b.other) = (consume b.other, consume b.inner)\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot consume parent object of a consumed field in function call tree.");
}

TEST_F(VerifyTest, ConsumeParentAliasedPathReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Holder\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "actor Main\n"
    "  var a: Holder\n"
    "  var b: Holder\n"

    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    a = h\n"
    "    b = h\n"
    "    a.inner.c = steal(consume a.inner.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    b.inner = b.repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentThroughLetIntermediate)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Outer\n"
    "  let b: Inner = Inner\n"

    "actor Main\n"
    "  var a: Outer = Outer\n"
    "  var repl: Outer = Outer\n"

    "  new create(env: Env) =>\n"
    "    a.b.c = steal(consume a.b.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    a = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentThroughEmbedIntermediate)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Outer\n"
    "  embed b: Inner = Inner\n"

    "actor Main\n"
    "  var a: Outer = Outer\n"
    "  var repl: Outer = Outer\n"

    "  new create(env: Env) =>\n"
    "    a.b.c = steal(consume a.b.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    a = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentLambdaCalledMutatesParent)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal(consume inner.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    let m: Main ref = this\n"
    "    let f = {ref () => m.inner = m.repl }\n"
    "    f()\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentTupleAssignInCallee)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal(consume inner.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    (_, (_, inner)) = (U64(2), (U64(1), repl))\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsParentField)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    (inner, inner.c) = (repl, steal(consume inner.c))\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsNestedParentField)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  var other: U64 = 0\n"

    "  new create(env: Env) =>\n"
    "    ((other, inner), inner.c) = ((1, repl), steal(consume inner.c))\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsLocalVar)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var local_inner = Inner\n"
    "    let repl = Inner\n"
    "    (local_inner, local_inner.c) = (repl, steal(consume local_inner.c))\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsReceiverMutatesParent)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    (mutate_inner().x, inner.c) = (1, steal(consume inner.c))\n"

    "  fun ref mutate_inner(): Dummy ref =>\n"
    "    inner = repl\n"
    "    dummy\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsReceiverReadsConsumedField)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    (read_inner_c().x, inner.c) = (1, steal(consume inner.c))\n"

    "  fun ref read_inner_c(): Dummy ref =>\n"
    "    let addr = digestof inner.c\n"
    "    dummy\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsPrecedingSameTypeField)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var other: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    (other.c, inner.c) = (recover Cell end, steal(consume inner.c))\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeParentTypeAliasReceiver)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Holder\n"
    "  var inner: Inner = Inner\n"

    "type HolderAlias is Holder\n"

    "actor Main\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    let h: Holder = Holder\n"
    "    h.inner.c = steal(h, consume h.inner.c)\n"

    "  fun ref steal(h: HolderAlias, c: Cell iso): Cell iso^ =>\n"
    "    h.inner = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentConsumedSideTypeAlias)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Holder\n"
    "  var inner: Inner = Inner\n"

    "type HolderAlias is Holder\n"

    "actor Main\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    let h: HolderAlias = Holder\n"
    "    h.inner.c = steal(h, consume h.inner.c)\n"

    "  fun ref steal(h: Holder, c: Cell iso): Cell iso^ =>\n"
    "    h.inner = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentGenericSameEntityReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Box[A: Any val]\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  fun ref swap[B: Any val](b: Box[B] ref, c: Cell iso): Cell iso^ =>\n"
    "    b.inner = b.repl\n"
    "    consume c\n"
    "  fun ref f(other_box: Box[U32] ref) =>\n"
    "    inner.c = swap[U32](other_box, consume inner.c)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Box[U8].f(Box[U32])";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentPrefixNameConsumeAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class iso Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor Main\n"
    "  var ab: Inner iso = Inner\n"
    "  var a: Cell iso = recover Cell end\n"

    "  new create(env: Env) =>\n"
    "    ab.c = helper(consume ab.c)\n"

    "  fun ref helper(c: Cell iso): Cell iso^ =>\n"
    "    a = consume a\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentPrefixNameReassignAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var ab: Inner = Inner\n"
    "  var a: U64 = 1\n"

    "  new create(env: Env) =>\n"
    "    ab.c = helper(consume ab.c)\n"

    "  fun ref helper(c: Cell iso): Cell iso^ =>\n"
    "    a = 2\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentUnrelatedSiblingFieldWriteAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Mid\n"
    "  var b: Inner = Inner\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var a: Mid = Mid\n"

    "  new create(env: Env) =>\n"
    "    a.b.c = helper(consume a.b.c)\n"

    "  fun ref helper(c: Cell iso): Cell iso^ =>\n"
    "    a.x = 5\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleLhsAfterTargetAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    (inner.c, inner) = (steal(consume inner.c), repl)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleLhsParenthesizedTargetAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    ((inner.c), inner) = (steal(consume inner.c), repl)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentUncalledLambdaAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = helper(consume inner.c)\n"

    "  fun ref helper(c: Cell iso): Cell iso^ =>\n"
    "    let m: Main ref = this\n"
    "    let f = {ref () => m.inner = m.repl }\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentCrossPackageSameNameReassignAllowed)
{
  const char* other_src =
    "class OtherInner\n"

    "class Box\n"
    "  var inner: OtherInner = OtherInner\n"
    "  var repl: OtherInner = OtherInner\n"
    "  fun ref swap() =>\n"
    "    inner = repl";

  const char* src =
    "use other = \"other\"\n"

    "class Inner\n"
    "  var c: U64 = 1\n"

    "class Box\n"
    "  var inner: Inner = Inner\n"
    "  fun ref f(o: other.Box) =>\n"
    "    inner.c = helper(consume inner.c, o)\n"
    "  fun helper(v: U64, o: other.Box): U64 =>\n"
    "    o.swap()\n"
    "    v\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  add_module("other", other_src);
  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentConsumeLetRootInLaterBranchCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor ReceiverB\n"
    "  new create(i: Inner iso) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"

    "  fun ref run(cond: Bool) =>\n"
    "    let l: Inner iso = Inner\n"
    "    l.c = if cond then\n"
    "      steal(consume l.c)\n"
    "    else\n"
    "      ReceiverB(consume l)\n"
    "      return\n"
    "    end\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentUnrelatedLocalConsumeBeforeFieldAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    let x: Cell iso = recover Cell end\n"
    "    inner.c = helper(consume x, consume inner.c)\n"

    "  fun ref helper(a: Cell iso, b: Cell iso): Cell iso^ =>\n"
    "    consume b";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentUnrelatedLocalConsumeAfterFieldAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    let x: Cell iso = recover Cell end\n"
    "    inner.c = helper(consume inner.c, consume x)\n"

    "  fun ref helper(a: Cell iso, b: Cell iso): Cell iso^ =>\n"
    "    consume a";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeVarFieldCombinedLocalPartialCallRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "actor Main\n"
    "  var c: Cell iso = recover Cell end\n"

    "  new create(env: Env) =>\n"
    "    run()\n"

    "  fun ref run() =>\n"
    "    var lv: Cell iso = recover Cell end\n"
    "    try\n"
    "      (c, lv) = (partial(consume c)?, consume lv)\n"
    "    end\n"

    "  fun ref partial(x: Cell iso): Cell iso^ ? =>\n"
    "    error";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c' while 'c' is consumed");
}

TEST_F(VerifyTest, ConsumeParentArrayLiteralWrapperReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal([as Cell iso: consume inner.c])\n"

    "  fun ref steal(arr: Array[Cell iso]): Cell iso^ =>\n"
    "    inner = repl\n"
    "    recover Cell end";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentLambdaExplicitCaptureReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal({() (x: Cell iso = consume inner.c): Cell iso^ =>\n"
    "      recover Cell end\n"
    "    })\n"

    "  fun ref steal(f: {(): Cell iso^}): Cell iso^ =>\n"
    "    inner = repl\n"
    "    recover Cell end";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentPartialApplicationReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = steal(this~hold(consume ref inner.c))\n"

    "  fun ref hold(c: Cell ref) =>\n"
    "    None\n"

    "  fun ref steal(f: {ref ()}): Cell iso^ =>\n"
    "    inner = repl\n"
    "    recover Cell end";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentNestedFieldAssignInOuterFieldAssignAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  var y: U64 = 0\n"

    "  new create(env: Env) =>\n"
    "    run()\n"

    "  fun ref run() =>\n"
    "    y = (inner.c = id(consume inner.c); inner = repl; id_u(consume y))\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c\n"

    "  fun ref id_u(u: U64): U64 =>\n"
    "    u";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentNestedFieldAssignInTupleWithParentAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  var y: U64 = 0\n"

    "  new create(env: Env) =>\n"
    "    run()\n"

    "  fun ref run() =>\n"
    "    (inner, y) = (repl,\n"
    "      (inner.c = id(consume inner.c); id_u(consume y)))\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c\n"

    "  fun ref id_u(u: U64): U64 =>\n"
    "    u";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleElemFieldAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var pair: (Inner, U64) = (Inner, 1)\n"

    "  new create(env: Env) =>\n"
    "    pair._1.c = id(consume pair._1.c)\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleElemFieldTupleLhsAfterTargetAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var pair: (Inner, U64) = (Inner, 1)\n"
    "  var repl: (Inner, U64) = (Inner, 2)\n"

    "  new create(env: Env) =>\n"
    "    (pair._1.c, pair) = (id(consume pair._1.c), repl)\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleElemFieldReassignParentRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var pair: (Inner, U64) = (Inner, 1)\n"
    "  var repl: (Inner, U64) = (Inner, 2)\n"

    "  new create(env: Env) =>\n"
    "    pair._1.c = steal(consume pair._1.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    pair = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentTupleElemLocalVarReassignRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var local_pair: (Inner, U64) = (Inner, 1)\n"
    "    let repl: (Inner, U64) = (Inner, 2)\n"
    "    local_pair._1.c = steal(consume local_pair._1.c,\n"
    "      (local_pair = repl))\n"

    "  fun ref steal(c: Cell iso, unused: (Inner, U64)): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentTupleElemLocalLetConsumeInOtherBranchCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "primitive Steal\n"
    "  fun apply(c: Cell iso): Cell iso^ => consume c\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor ReceiverB\n"
    "  new create(p: (Inner iso, U64)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"

    "  fun ref run(cond: Bool) =>\n"
    "    let local_pair: (Inner iso, U64) = (Inner, 1)\n"
    "    local_pair._1.c = if cond then\n"
    "      ReceiverB(consume local_pair)\n"
    "      return\n"
    "    else\n"
    "      Steal(consume local_pair._1.c)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentMultiHopLocalVarThroughVar)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Outer\n"
    "  var b: Inner = Inner\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var local_outer: Outer ref = Outer\n"
    "    let repl: Outer ref = Outer\n"
    "    local_outer.b.c = steal(consume local_outer.b.c,\n"
    "      (local_outer = repl))\n"

    "  fun ref steal(c: Cell iso, unused: Outer ref): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentMultiHopLocalVarThroughLet)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Outer\n"
    "  let b: Inner = Inner\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var local_outer: Outer ref = Outer\n"
    "    let repl: Outer ref = Outer\n"
    "    local_outer.b.c = steal(consume local_outer.b.c,\n"
    "      (local_outer = repl))\n"

    "  fun ref steal(c: Cell iso, unused: Outer ref): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentMultiHopLocalVarThroughEmbed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Outer\n"
    "  embed b: Inner = Inner\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var local_outer: Outer ref = Outer\n"
    "    let repl: Outer ref = Outer\n"
    "    local_outer.b.c = steal(consume local_outer.b.c,\n"
    "      (local_outer = repl))\n"

    "  fun ref steal(c: Cell iso, unused: Outer ref): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentMultiHopConsumeLetRootInOtherBranchCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "primitive Steal\n"
    "  fun apply(c: Cell iso): Cell iso^ => consume c\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "class Outer\n"
    "  var b: Inner iso\n"
    "  new iso create() => b = Inner\n"

    "actor ReceiverB\n"
    "  new create(o: Outer iso) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"

    "  fun ref run(cond: Bool) =>\n"
    "    let l: Outer iso = Outer\n"
    "    l.b.c = if cond then\n"
    "      ReceiverB(consume l)\n"
    "      return\n"
    "    else\n"
    "      Steal(consume l.b.c)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentMultiHopConsumeThisRootInOtherBranchCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "primitive Steal\n"
    "  fun apply(c: Cell iso): Cell iso^ => consume c\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor ReceiverB\n"
    "  new create(o: Outer iso) => None\n"

    "class Outer\n"
    "  var b: Inner iso\n"
    "  new iso create() => b = Inner\n"

    "  fun iso run(cond: Bool) =>\n"
    "    b.c = if cond then\n"
    "      ReceiverB(consume this)\n"
    "      return\n"
    "    else\n"
    "      Steal(consume b.c)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Outer.run(true)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentGrandparentVarReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Mid\n"
    "  var b: Inner = Inner\n"

    "actor Main\n"
    "  var a: Mid = Mid\n"
    "  var repl: Mid = Mid\n"

    "  new create(env: Env) =>\n"
    "    a.b.c = steal(consume a.b.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    a = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentGrandparentVarConsume)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "class Mid\n"
    "  var b: Inner iso\n"
    "  new iso create() => b = Inner\n"

    "actor Main\n"
    "  var a: Mid iso = Mid\n"
    "  var other: Mid iso = Mid\n"

    "  new create(env: Env) =>\n"
    "    a.b.c = steal(consume a.b.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    (a, other) = (consume other, consume a)\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot consume parent object of a consumed field in function call tree.");
}

TEST_F(VerifyTest, ConsumeParentUnrelatedLocalVarReassignAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var local_inner = Inner\n"
    "    var other_inner = Inner\n"
    "    let repl = Inner\n"
    "    local_inner.c = helper(consume local_inner.c, (other_inner = repl))\n"

    "  fun ref helper(c: Cell iso, unused: Inner): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentUnrelatedLocalLetConsumeAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: Inner iso = Inner\n"
    "    let other_l: Inner iso = Inner\n"
    "    l.c = helper(consume l.c, consume other_l)\n"

    "  fun ref helper(c: Cell iso, unused: Inner iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentUnrelatedParamConsumeAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(Inner, Inner)\n"

    "  fun ref run(p: Inner iso, other_p: Inner iso) =>\n"
    "    p.c = helper(consume p.c, consume other_p)\n"

    "  fun ref helper(c: Cell iso, unused: Inner iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleLhsUnrelatedLocalVarAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var local_inner = Inner\n"
    "    var other_inner = Inner\n"
    "    let repl = Inner\n"
    "    (other_inner, local_inner.c) = (repl, helper(consume local_inner.c))\n"

    "  fun ref helper(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentCalleeConsumeOwnThisAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Helper\n"
    "  new iso create() => None\n"
    "  fun iso finish(c: Cell iso): Cell iso^ =>\n"
    "    let self: Helper iso = consume this\n"
    "    consume c\n"

    "actor Main\n"
    "  var c: Cell iso = recover Cell end\n"

    "  new create(env: Env) =>\n"
    "    c = Helper.finish(consume c)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentRecursiveCalleeLocalVarNotFlaggedAsParent)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(1, Inner, Inner, recover Cell end)\n"

    "  fun ref run(depth: U64, a: Inner, b: Inner, c: Cell iso): Cell iso^ =>\n"
    "    var local_inner: Inner = a\n"
    "    if depth == 0 then\n"
    "      local_inner = b\n"
    "      return consume c\n"
    "    end\n"
    "    local_inner.c = run(depth - 1, a, b, consume local_inner.c)\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume"
    " or in any function called.");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsAfterTargetThroughLetAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Outer\n"
    "  let b: Inner = Inner\n"

    "actor Main\n"
    "  var a: Outer = Outer\n"
    "  var repl: Outer = Outer\n"

    "  new create(env: Env) =>\n"
    "    (a.b.c, a) = (id(consume a.b.c), repl)\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleLhsAfterTargetThroughEmbedAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Outer\n"
    "  embed b: Inner = Inner\n"

    "actor Main\n"
    "  var a: Outer = Outer\n"
    "  var repl: Outer = Outer\n"

    "  new create(env: Env) =>\n"
    "    (a.b.c, a) = (id(consume a.b.c), repl)\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleLhsNestedAfterTargetAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  var other: U64 = 0\n"

    "  new create(env: Env) =>\n"
    "    ((other, inner.c), inner) = ((1, id(consume inner.c)), repl)\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleLhsHarmlessPrecedingTargetsAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    (_, dummy.x, inner.c) = (U64(1), U64(2), id(consume inner.c))\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleLhsLocalVarAfterTargetAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var local_inner = Inner\n"
    "    let repl = Inner\n"
    "    (local_inner.c, local_inner) = (id(consume local_inner.c), repl)\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentTupleElemIndexMismatchRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Other\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var pair: (Inner, Other) = (Inner, Other)\n"
    "  var repl: (Inner, Other) = (Inner, Other)\n"

    "  new create(env: Env) =>\n"
    "    (pair._2.c, pair, pair._1.c) =\n"
    "      (recover Cell end, repl, id(consume pair._1.c))\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentLhsReceiverConsumeNestedFieldRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    get_dummy(consume inner.c).x = 1\n"

    "  fun ref get_dummy(c: Cell iso): Dummy ref =>\n"
    "    dummy";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeParentLhsReceiverConsumeDirectFieldRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var c: Cell iso = recover Cell end\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    run()\n"

    "  fun ref run() =>\n"
    "    get_dummy(consume c).x = 1\n"

    "  fun ref get_dummy(x: Cell iso): Dummy ref =>\n"
    "    dummy";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsConsumeAfterTargetRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    (inner.c, get_dummy(consume inner.c).x) = (recover Cell end, 1)\n"

    "  fun ref get_dummy(c: Cell iso): Dummy ref =>\n"
    "    dummy";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsConsumeBeforeTargetRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    (get_dummy(consume inner.c).x, inner.c) = (1, recover Cell end)\n"

    "  fun ref get_dummy(c: Cell iso): Dummy ref =>\n"
    "    dummy";

  TEST_ERRORS_1(src,
    "Cannot consume a field on the left-hand side of an assignment.");
}

TEST_F(VerifyTest, ConsumeParentNestedTupleLhsConsumeBeforeTargetRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    var a: U64 = 0\n"
    "    (a, (get_dummy(consume inner.c).x, inner.c)) =\n"
    "      (1, (2, recover Cell end))\n"

    "  fun ref get_dummy(c: Cell iso): Dummy ref =>\n"
    "    dummy";

  TEST_ERRORS_1(src,
    "Cannot consume a field on the left-hand side of an assignment.");
}

TEST_F(VerifyTest, ConsumeParentOuterConsumeNestedTargetLhsRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    var a: U64 = 0\n"
    "    (get_dummy(consume inner.c).x, (a, inner.c)) =\n"
    "      (1, (2, recover Cell end))\n"

    "  fun ref get_dummy(c: Cell iso): Dummy ref =>\n"
    "    dummy";

  TEST_ERRORS_1(src,
    "Cannot consume a field on the left-hand side of an assignment.");
}

TEST_F(VerifyTest, ConsumeThisFieldTupleLhsConsumeAfterTargetRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var f: Cell iso = recover Cell end\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    (f, get_dummy(consume f).x) = (recover Cell end, 1)\n"

    "  fun ref get_dummy(c: Cell iso): Dummy ref =>\n"
    "    dummy";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeThisFieldTupleLhsConsumeBeforeBareTargetRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var f: Cell iso = recover Cell end\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    run()\n"

    "  fun ref run() =>\n"
    "    (get_dummy(consume f).x, f) = (1, recover Cell end)\n"

    "  fun ref get_dummy(c: Cell iso): Dummy ref =>\n"
    "    dummy";

  TEST_ERRORS_1(src,
    "Cannot consume a field on the left-hand side of an assignment.");
}

TEST_F(VerifyTest, ConsumeThisFieldTupleLhsConsumeBeforeExplicitTargetRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Dummy\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  var f: Cell iso = recover Cell end\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    run()\n"

    "  fun ref run() =>\n"
    "    (get_dummy(consume this.f).x, this.f) = (1, recover Cell end)\n"

    "  fun ref get_dummy(c: Cell iso): Dummy ref =>\n"
    "    dummy";

  TEST_ERRORS_1(src,
    "Cannot consume a field on the left-hand side of an assignment.");
}

TEST_F(VerifyTest, ConsumeParentReassignWrongTargetSameFieldNameRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Dummy\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var c: Cell iso = recover Cell end\n"
    "  var dummy: Dummy = Dummy\n"

    "  new create(env: Env) =>\n"
    "    run()\n"

    "  fun ref run() =>\n"
    "    dummy.c = id(consume c)\n"

    "  fun ref id(x: Cell iso): Cell iso^ =>\n"
    "    consume x";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in the same"
    " expression");
}

TEST_F(VerifyTest, ConsumeParentGrandparentVarThroughLetAndVar)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Mid\n"
    "  var d: Inner = Inner\n"

    "class Outer\n"
    "  let b: Mid = Mid\n"

    "actor Main\n"
    "  var a: Outer = Outer\n"
    "  var repl: Outer = Outer\n"

    "  new create(env: Env) =>\n"
    "    a.b.d.c = steal(consume a.b.d.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    a = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentGrandparentVarThroughEmbedAndVar)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Mid\n"
    "  var d: Inner = Inner\n"

    "class Outer\n"
    "  embed b: Mid = Mid\n"

    "actor Main\n"
    "  var a: Outer = Outer\n"
    "  var repl: Outer = Outer\n"

    "  new create(env: Env) =>\n"
    "    a.b.d.c = steal(consume a.b.d.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    a = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentGrandparentVarThroughTupleElemAndVar)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Mid\n"
    "  var d: Inner = Inner\n"

    "actor Main\n"
    "  var pair: (Mid, U64) = (Mid, 1)\n"
    "  var repl: (Mid, U64) = (Mid, 2)\n"

    "  new create(env: Env) =>\n"
    "    pair._1.d.c = steal(consume pair._1.d.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    pair = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentUnrelatedTupleAssignInCalleeAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var x: U64 = 0\n"
    "  var y: U64 = 0\n"

    "  new create(env: Env) =>\n"
    "    inner.c = helper(consume inner.c)\n"

    "  fun ref helper(c: Cell iso): Cell iso^ =>\n"
    "    (x, y) = (U64(1), U64(2))\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentSameFieldNameOuterAncestorReassign)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Mid\n"
    "  var x: Inner = Inner\n"

    "actor Main\n"
    "  var x: Mid = Mid\n"
    "  var repl: Mid = Mid\n"

    "  new create(env: Env) =>\n"
    "    x.x.c = steal(consume x.x.c)\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    x = repl\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentConsumeFieldBeforeConsumeCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new iso create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner iso = Inner\n"

    "  new create(env: Env) =>\n"
    "    run()\n"

    "  fun ref run() =>\n"
    "    inner.c = (inner = consume inner; id(consume inner.c))\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentReassignFieldBeforeConsumeCompiles)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = (inner = repl; id(consume inner.c))\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentMultipleFieldConsumesAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Other\n"
    "  var x: U64 = 1\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var other: Other = Other\n"

    "  new create(env: Env) =>\n"
    "    (other.x, inner.c) = (id_u(consume other.x), id(consume inner.c))\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c\n"

    "  fun ref id_u(u: U64): U64 =>\n"
    "    u";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentMultipleFieldConsumesSecondFails)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Other\n"
    "  var x: U64 = 1\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  var other: Other = Other\n"

    "  new create(env: Env) =>\n"
    "    (other.x, inner.c) = (id_u(consume other.x), steal(consume inner.c))\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    inner = repl\n"
    "    consume c\n"

    "  fun ref id_u(u: U64): U64 =>\n"
    "    u";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentNestedFieldAssignInOuterFieldAssignRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"
    "  var repl: Inner = Inner\n"
    "  var y: U64 = 0\n"

    "  new create(env: Env) =>\n"
    "    run()\n"

    "  fun ref run() =>\n"
    "    y = (inner.c = steal(consume inner.c); id_u(consume y))\n"

    "  fun ref steal(c: Cell iso): Cell iso^ =>\n"
    "    inner = repl\n"
    "    consume c\n"

    "  fun ref id_u(u: U64): U64 =>\n"
    "    u";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentTupleLhsDistinctLocalVarPathRejected)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "class Other\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var local_inner = Inner\n"
    "    var other_local = Other\n"
    "    let repl = Inner\n"
    "    (other_local.c, local_inner, local_inner.c) =\n"
    "      (recover Cell end, repl, id(consume local_inner.c))\n"

    "  fun ref id(c: Cell iso): Cell iso^ =>\n"
    "    consume c";

  TEST_ERRORS_1(src,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.");
}

TEST_F(VerifyTest, ConsumeParentArrayLiteralWrapperAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = helper([as Cell iso: consume inner.c])\n"

    "  fun ref helper(arr: Array[Cell iso]): Cell iso^ =>\n"
    "    recover Cell end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentLambdaExplicitCaptureAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = helper({() (x: Cell iso = consume inner.c): Cell iso^ =>\n"
    "      recover Cell end\n"
    "    })\n"

    "  fun ref helper(f: {(): Cell iso^}): Cell iso^ =>\n"
    "    recover Cell end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeParentPartialApplicationAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U64 = 1\n"

    "class Inner\n"
    "  var c: Cell iso\n"
    "  new create() => c = recover Cell end\n"

    "actor Main\n"
    "  var inner: Inner = Inner\n"

    "  new create(env: Env) =>\n"
    "    inner.c = helper(this~hold(consume ref inner.c))\n"

    "  fun ref hold(c: Cell ref) =>\n"
    "    None\n"

    "  fun ref helper(f: {ref ()}): Cell iso^ =>\n"
    "    recover Cell end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedInTopLevelLoopCondition)
{
  // A loop's condition runs on each iteration, like its body.
  const char* src =
    "class C\n"
    "  let f: USize\n"
    "  new create(b: Bool) =>\n"
    "    while (f = 0; b) do None end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest, LetFieldAssignedInTopLevelLoopElse)
{
  // A loop's else clause runs at most once.
  const char* src =
    "class C\n"
    "  let f: USize\n"
    "  new create(b: Bool) ? =>\n"
    "    while b do error else f = 1 end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, EmbedFieldAssignedInTopLevelLoopCondition)
{
  const char* src =
    "class E\n"
    "  new create() => None\n"
    "class C\n"
    "  embed e: E\n"
    "  new create(b: Bool) =>\n"
    "    while (e = E; b) do None end";

  TEST_ERRORS_1(src, "can't assign to embed field 'e' in a loop");
}

TEST_F(VerifyTest, BreakInWhileConditionLeavesFieldUndefined)
{
  const char* src =
    "class C\n"
    "  var s: String\n"
    "  new create(c: Bool) =>\n"
    "    while (if c then break end; s = \"\"; false) do None end";

  TEST_ERRORS_1(src, "field left undefined in constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInTopLevelRepeatCondition)
{
  const char* src =
    "class C\n"
    "  let f: USize\n"
    "  new create(b: Bool) =>\n"
    "    repeat None until (f = 0; b) end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest, LoneSpecializationJoinsInheritedDefault)
{
  // The trait provides the default, and the class adds a specialization.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "class C[A: Any val] is T[A]\n"
    "  fun f(): U8 iftype A <: U8 => 1";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LoneSpecializationOfAbstractInheritedMethod)
{
  const char* src =
    "trait T\n"
    "  fun f(): U8\n"
    "class C[A: Any val] is T\n"
    "  fun f(): U8 iftype A <: U8 => 1";

  TEST_ERRORS_1(src, "no body found for method 'f'");
}

TEST_F(VerifyTest, LoneSpecializationWithTwoInheritedDefaults)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U8 => 0\n"
    "trait T2\n"
    "  fun f(): U8 => 3\n"
    "class C[A: Any val] is (T1 & T2)\n"
    "  fun f(): U8 iftype A <: U8 => 1";

  TEST_ERRORS_1(src, "multiple possible bodies for method f");
}

TEST_F(VerifyTest, TraitSpecializationJoinsParentTraitDefault)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "trait T2[A: Any val] is T[A]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "class C[A: Any val] is T2[A]";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, BreakWithValueInConstructorLoopSkipsFieldAssignment)
{
  const char* src =
    "class C\n"
    "  var f: String\n"
    "  new create(c: Bool) =>\n"
    "    let r = while true do\n"
    "      if c then break USize(1) end\n"
    "      f = \"x\"\n"
    "      break USize(0)\n"
    "    else\n"
    "      f = \"e\"\n"
    "      USize(0)\n"
    "    end";

  TEST_ERRORS_1(src,
    "field left undefined in constructor");
}

TEST_F(VerifyTest, BreakWithValueInConstructorLoopAfterFieldAssignment)
{
  const char* src =
    "class C\n"
    "  var f: String\n"
    "  new create(c: Bool) =>\n"
    "    let r = while true do\n"
    "      f = \"x\"\n"
    "      if c then break USize(1) end\n"
    "      break USize(0)\n"
    "    else\n"
    "      f = \"e\"\n"
    "      USize(0)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ForLoopWithPartialHasNext)
{
  const char* src =
    "class Iter\n"
    "  fun ref has_next(): Bool ? => error\n"
    "  fun ref next(): U8 => 1\n"
    "class C\n"
    "  fun f() ? =>\n"
    "    for x in Iter do None end";

  TEST_ERRORS_1(src,
    "a for loop calls has_next() without a question mark, "
    "so has_next can't be partial");
}

TEST_F(VerifyTest, ForLoopWithPartialHasNextInTry)
{
  // An enclosing try doesn't make the unmarked call valid.
  const char* src =
    "class Iter\n"
    "  fun ref has_next(): Bool ? => error\n"
    "  fun ref next(): U8 => 1\n"
    "class C\n"
    "  fun f() =>\n"
    "    try\n"
    "      for x in Iter do None end\n"
    "    end";

  TEST_ERRORS_1(src,
    "a for loop calls has_next() without a question mark, "
    "so has_next can't be partial");
}

TEST_F(VerifyTest, ForLoopWithNonPartialNext)
{
  // The loop calls next() with a question mark, which a method that can't
  // raise an error still accepts.
  const char* src =
    "class Iter\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): U8 => 1\n"
    "class C\n"
    "  fun f() =>\n"
    "    for x in Iter do None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ForLoopWithPartialNext)
{
  const char* src =
    "class Iter\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): U8 ? => error\n"
    "class C\n"
    "  fun f() =>\n"
    "    for x in Iter do None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ForLoopOverTupleWithPartialHasNext)
{
  const char* src =
    "class Iter\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): U8 => 1\n"
    "class BadIter\n"
    "  fun ref has_next(): Bool ? => error\n"
    "  fun ref next(): U8 => 1\n"
    "class C\n"
    "  fun f() ? =>\n"
    "    for (a, b) in (Iter, BadIter) do None end";

  TEST_ERRORS_1(src,
    "a for loop calls has_next() without a question mark, "
    "so has_next can't be partial");
}

TEST_F(VerifyTest, UserCallToPartialHasNextWithoutQuestion)
{
  // Only the for loop's own call gets the for loop's message.
  const char* src =
    "class Iter\n"
    "  fun ref has_next(): Bool ? => error\n"
    "class C\n"
    "  fun f() ? =>\n"
    "    Iter.has_next()";

  TEST_ERRORS_1(src, "call is not partial but the method is");
}

static const char* partial_send_msg =
  "call is partial but the method is not - "
  "this question mark should be removed";

TEST_F(VerifyTest, BehaviourCallWithQuestionMark)
{
  const char* src =
    "actor A\n"
    "  be f() => None\n"
    "  fun g() =>\n"
    "    this.f()?";

  TEST_ERRORS_1(src, partial_send_msg);
}

TEST_F(VerifyTest, BehaviourChainWithQuestionMark)
{
  const char* src =
    "actor A\n"
    "  be f() => None\n"
    "  fun g() =>\n"
    "    this.>f()?";

  TEST_ERRORS_1(src, partial_send_msg);
}

TEST_F(VerifyTest, QualifiedBehaviourCallWithQuestionMark)
{
  const char* src =
    "actor A\n"
    "  be f[X]() => None\n"
    "  fun g() =>\n"
    "    this.f[U8]()?";

  TEST_ERRORS_1(src, partial_send_msg);
}

TEST_F(VerifyTest, TraitBehaviourCallWithQuestionMark)
{
  const char* src =
    "trait T\n"
    "  be f()\n"
    "actor A\n"
    "  fun g(t: T tag) =>\n"
    "    t.f()?";

  TEST_ERRORS_1(src, partial_send_msg);
}

TEST_F(VerifyTest, ActorConstructorCallWithQuestionMark)
{
  const char* src =
    "actor A\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun g() =>\n"
    "    A.create()?";

  TEST_ERRORS_1(src, partial_send_msg);
}

TEST_F(VerifyTest, PartialApplicationOfBehaviour)
{
  const char* src =
    "actor A\n"
    "  be f(x: U8) => None\n"
    "  fun g() =>\n"
    "    let h = this~f()\n"
    "    h(1)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ForLoopWithBehaviourNext)
{
  // The loop calls next() with a question mark, which a behaviour accepts.
  const char* src =
    "actor A\n"
    "  fun box has_next(): Bool => false\n"
    "  be next() => None\n"
    "  fun ref g() =>\n"
    "    for x in this do None end";

  TEST_COMPILE(src);
}

#define DEFAULT_CANT_RAISE "a default argument can't raise an error"

static const char* partial_default_hdr =
  "primitive Q\n"
  "  fun v(): U8 ? => error\n"
  "  fun u(): (U8 | None) => None\n";

TEST_F(VerifyTest, DefaultArgumentCantRaiseError)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = Q.v()?): U8 => a";

  const char* errs[] = {DEFAULT_CANT_RAISE, NULL};
  const char* frame[] = {"an error can be raised here", NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src.c_str(), "verify", errs, frames));
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorInPartialMethod)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = Q.v()?): U8 ? => Q.v()?";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorInConstructor)
{
  std::string src = std::string(partial_default_hdr) +
    "class C\n"
    "  new create(a: U8 = Q.v()?) => None";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorInBehaviour)
{
  std::string src = std::string(partial_default_hdr) +
    "actor A\n"
    "  be f(a: U8 = Q.v()?) => None";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorInBareMethod)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun @f(a: U8 = Q.v()?): U8 => a";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorInLambda)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f() =>\n"
    "    {(a: U8 = Q.v()?): U8 => a}";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorInObjectLiteralMethod)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(a: U8 = Q.v()?): U8 => a\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorInTraitMethodWithoutBody)
{
  std::string src = std::string(partial_default_hdr) +
    "trait T\n"
    "  fun f(a: U8 = Q.v()?): U8";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorInInterfaceMethod)
{
  std::string src = std::string(partial_default_hdr) +
    "interface I\n"
    "  fun f(a: U8 = Q.v()?): U8";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorReportedOnceForProvidedMethod)
{
  // The default is checked in the trait, not in each class that gets the
  // method.
  std::string src = std::string(partial_default_hdr) +
    "trait T\n"
    "  fun f(a: U8 = Q.v()?): U8 => a\n"
    "class C1 is T\n"
    "class C2 is T";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorInIftypeSpecialization)
{
  std::string src = std::string(partial_default_hdr) +
    "class C[A]\n"
    "  fun f(a: U8 = 0): U8 => a\n"
    "  fun f(a: U8 = Q.v()?): U8 iftype A <: U8 => a";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorFromAs)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = Q.u() as U8): U8 => a";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorFromErrorInBranch)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = if Q.u() is None then error else 1 end): U8 => a";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorFromTryElse)
{
  // The note is on the call in the else clause, at column 34. The try handles
  // the error of the call in its body, at column 22.
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = try Q.v()? else Q.v()? end): U8 => a";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);

  errormsg_t* note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE(note, (void*)NULL);
  ASSERT_STREQ(note->msg, "an error can be raised here");
  ASSERT_EQ(note->pos, (size_t)34);
  ASSERT_EQ(note->frame, (void*)NULL);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorFromObjectLiteralField)
{
  // A field initialiser of an object literal runs where the literal is
  // written.
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: Any = object let x: U8 = Q.v()? end): U8 => 0";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorFromLambdaCapture)
{
  // A lambda's capture value is evaluated where the lambda is written.
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: Any = {()(x: U8 = Q.v()?) => x}): U8 => 0";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorWhenNoCallUsesIt)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = Q.v()?): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 => P.f(1)";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorWithACallerInTry)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/7242
  // The caller's try gets no error of its own.
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = Q.v()?): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 =>\n"
    "    try P.f() else 0 end";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorWithAPartialCaller)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = Q.v()?): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 ? => P.f()";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorWithACallerDeclaredFirst)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive R\n"
    "  fun g(): U8 ? => P.f()\n"
    "primitive P\n"
    "  fun f(a: U8 = Q.v()?): U8 => a";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorWithACallerThatDoesntHandleIt)
{
  // The copy of the default argument in the call can raise an error, so the
  // caller is checked as it is for any other error it doesn't handle.
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = Q.v()?): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 => P.f()";

  TEST_ERRORS_2(src.c_str(), DEFAULT_CANT_RAISE,
    "function signature is not marked as partial but the function body can "
    "raise an error");
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorWithANamedArgumentCall)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = 0, b: U8 = Q.v()?, c: U8 = 0): U8 => b\n"
    "primitive R\n"
    "  fun g(): U8 ? => P.f(where c = 1)";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorWithAnApplySugarCall)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun apply(a: U8 = Q.v()?): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 ? => P()";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorForForLoopHasNext)
{
  std::string src = std::string(partial_default_hdr) +
    "class It\n"
    "  fun ref has_next(n: U8 = Q.v()?): Bool => false\n"
    "  fun ref next(): U8 => 1\n"
    "primitive R\n"
    "  fun g() ? =>\n"
    "    for x in It do None end";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorReportedForEachDefault)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = Q.v()?, b: U8 = Q.v()?): U8 => a\n"
    "  fun g(a: U8 = Q.v()?): U8 => a";

  TEST_ERRORS_3(src.c_str(), DEFAULT_CANT_RAISE, DEFAULT_CANT_RAISE,
    DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentThatUsesADefaultThatCanRaiseAnError)
{
  // f's default argument leaves out g's argument, and g's default argument
  // can raise an error. So f's default argument can raise that error too.
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun g(b: U8 = Q.v()?): U8 => b\n"
    "  fun f(a: U8 = P.g()): U8 => a";

  TEST_ERRORS_2(src.c_str(), DEFAULT_CANT_RAISE, DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, PartialArgumentPassedForAParameterWithADefault)
{
  // A written argument is an error point of the caller.
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = 0): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 => P.f(Q.v()?)";

  TEST_ERRORS_1(src.c_str(),
    "function signature is not marked as partial but the function body can "
    "raise an error");
}

TEST_F(VerifyTest, DefaultArgumentCantRaiseErrorWithPartialApplication)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/7244
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = Q.v()?): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 =>\n"
    "    let h = P~f()\n"
    "    h()";

  // `h()` leaves the argument out, so it can raise the default's error, and
  // `g` is not partial. The direct call `P.f()` gets the same two errors.
  TEST_ERRORS_2(src.c_str(), DEFAULT_CANT_RAISE,
    "function signature is not marked as partial but the function body can "
    "raise an error");
}

TEST_F(VerifyTest, DefaultArgumentHandlesItsError)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = try Q.v()? else 0 end): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 => P.f()";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, DefaultArgumentHandlesItsErrorWithPartialApplication)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = try Q.v()? else 0 end): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 =>\n"
    "    let h = P~f()\n"
    "    h()";

  TEST_COMPILE(src.c_str());
}

// Defaults that the expr pass rewrites when it types them: a literal with an
// operator, and a lambda that returns one. Typing such a default a second time
// fails.
static const char* retyped_default_hdr =
  "primitive NegDefault\n"
  "  fun apply(prec: I64 = -1): I64 => prec\n"
  "primitive BinopDefault\n"
  "  fun apply(x: I64 = 0 + 1): I64 => x\n"
  "primitive GenericNegDefault\n"
  "  fun apply[A: Any val](x: I64 = -1): I64 => x\n"
  "class val LiteralDefaultConstructor\n"
  "  let value: I64\n"
  "  new val create(prec: I64 = -1) =>\n"
  "    value = prec\n"
  "primitive LambdaDefault\n"
  "  fun apply(a: {(): I64} val = {(): I64 => -1}): I64 => a()\n";

TEST_F(VerifyTest, DefaultIsNotRetypedByDirectCall)
{
  // Makes directly each call that DefaultIsNotRetypedByPartialApplication
  // makes through a partial application.
  std::string src = std::string(retyped_default_hdr) +
    "primitive Direct\n"
    "  fun in_default(x: I64 = NegDefault()): I64 => x\n"
    "  fun apply(): I64 =>\n"
    "    let a = NegDefault()\n"
    "    let b = BinopDefault()\n"
    "    let c = GenericNegDefault[U8]()\n"
    "    let d = LiteralDefaultConstructor.value\n"
    "    let e = LambdaDefault()\n"
    "    let l = {()(x: I64 = NegDefault()): I64 => x}\n"
    "    let o = object let x: I64 = NegDefault() end\n"
    "    a + b + c + d + e + l() + o.x + in_default()";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, DefaultIsNotRetypedByPartialApplication)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/2480
  std::string src = std::string(retyped_default_hdr) +
    "primitive Partial\n"
    "  fun in_default(x: I64 = (NegDefault~apply())()): I64 => x\n"
    "  fun apply(): I64 =>\n"
    "    let f = NegDefault~apply()\n"
    "    let a = f()\n"
    "    let g = BinopDefault~apply()\n"
    "    let b = g()\n"
    "    let h = GenericNegDefault~apply[U8]()\n"
    "    let c = h()\n"
    "    let i = LiteralDefaultConstructor~create()\n"
    "    let d = i().value\n"
    "    let j = LambdaDefault~apply()\n"
    "    let e = j()\n"
    "    let l = {()(x: I64 = f()): I64 => x}\n"
    "    let o = object let x: I64 = f() end\n"
    "    let m = Partial~in_default()\n"
    "    a + b + c + d + e + l() + o.x + in_default() + m()";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, DefaultArgumentThatHandlesItsErrorIsNotAnErrorPointOfATry)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = try Q.v()? else 0 end): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 =>\n"
    "    try P.f() else 0 end";

  TEST_ERRORS_1(src.c_str(), "try expression never results in an error");
}

TEST_F(VerifyTest, DefaultArgumentThatHandlesItsErrorDoesntMakeACallerPartial)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: U8 = try Q.v()? else 0 end): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 ? => P.f()";

  TEST_ERRORS_1(src.c_str(),
    "function signature is marked as partial but the function body cannot "
    "raise an error");
}

TEST_F(VerifyTest, DefaultArgumentIsAForLoopOverAPartialNext)
{
  // A for loop ends when next raises an error.
  std::string src = std::string(partial_default_hdr) +
    "class It\n"
    "  fun ref has_next(): Bool => true\n"
    "  fun ref next(): U8 ? => Q.v()?\n"
    "primitive P\n"
    "  fun f(a: U8 = for x in It do x else 0 end): U8 => a\n"
    "primitive R\n"
    "  fun g(): U8 => P.f()";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, DefaultArgumentIsALambdaWithADefaultThatCanRaiseAnError)
{
  // The error is the lambda parameter's. The outer default and the caller
  // get none.
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: Any = {(b: U8 = Q.v()?): U8 => b}): U8 => 0\n"
    "primitive R\n"
    "  fun g(): U8 => P.f()";

  TEST_ERRORS_1(src.c_str(), DEFAULT_CANT_RAISE);
}

TEST_F(VerifyTest, DefaultArgumentIsALambdaWithAPartialBody)
{
  // An error in a lambda's body is raised when the lambda is called.
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: {(): U8 ?} val = {(): U8 ? => Q.v()?}): U8 => 0\n"
    "primitive R\n"
    "  fun g(): U8 => P.f()";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, DefaultArgumentIsAnObjectLiteralWithAPartialMethod)
{
  std::string src = std::string(partial_default_hdr) +
    "primitive P\n"
    "  fun f(a: Any = object fun m(): U8 ? => Q.v()? end): U8 => 0\n"
    "primitive R\n"
    "  fun g(): U8 => P.f()";

  TEST_COMPILE(src.c_str());
}

// Checks that follow a call cover every iftype specialization the call can
// run. See ponylang/ponyc#6941 and ponylang/ponyc#7002.

TEST_F(VerifyTest, ConsumedFieldReadInUndecidedSpecialization)
{
  // Generic[T] can run the specialization, which reads the consumed field.
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"
    "class Generic[A]\n"
    "  fun ref read_it(m: Main ref, c: C iso): C iso^ iftype A <: U32 =>\n"
    "    let x = m\n"
    "    x.read_c()\n"
    "    consume c\n"
    "  fun ref read_it(m: Main ref, c: C iso): C iso^ =>\n"
    "    consume c\n"
    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  fun ref read_c() =>\n"
    "    c\n"
    "  fun ref run[T]() =>\n"
    "    let g: Generic[T] ref = Generic[T]\n"
    "    c = g.read_it(this, consume c)\n"
    "  new create(env: Env) =>\n"
    "    run[U32]()";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type after consume");
}

TEST_F(VerifyTest, ConsumedFieldReadOnlyInUnreachableDefault)
{
  // read_it[U32] runs the specialization, not the default that reads the
  // consumed field.
  const char* src =
    "class C\n"
    "  var x: U32 = 1\n"
    "class Reader\n"
    "  fun ref read_it[T: Any val](m: Main ref, c: C iso): C iso^\n"
    "    iftype T <: U32\n"
    "  =>\n"
    "    consume c\n"
    "  fun ref read_it[T: Any val](m: Main ref, c: C iso): C iso^ =>\n"
    "    let x = m\n"
    "    x.read_c()\n"
    "    consume c\n"
    "actor Main\n"
    "  var c: C iso = recover C end\n"
    "  fun ref read_c() =>\n"
    "    c\n"
    "  fun ref run() =>\n"
    "    c = Reader.read_it[U32](this, consume c)\n"
    "  new create(env: Env) =>\n"
    "    run()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RuntimeOverrideDefaultsCallsSpecializationOnNonPrimitive)
{
  const char* src =
    "class NonPrim\n"
    "  new create(rto: RuntimeOptions) => None\n"
    "primitive Helper\n"
    "  fun configure[T: Any val](rto: RuntimeOptions) => None\n"
    "  fun configure[T: Any val](rto: RuntimeOptions) iftype T <: U8 =>\n"
    "    NonPrim(rto)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    Helper.configure[U8](rto)";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(VerifyTest, RuntimeOverrideDefaultsSkipsUnreachableDefault)
{
  // configure[U8] runs the specialization, not the default that constructs
  // a class.
  const char* src =
    "class NonPrim\n"
    "  new create(rto: RuntimeOptions) => None\n"
    "primitive Helper\n"
    "  fun configure[T: Any val](rto: RuntimeOptions) => NonPrim(rto)\n"
    "  fun configure[T: Any val](rto: RuntimeOptions) iftype T <: U8 =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    Helper.configure[U8](rto)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RuntimeOverrideDefaultsCallsUnionWithoutCommonSignature)
{
  // `lookup` finds no method for the union, because A's doesn't agree with C's.
  // The call uses B's.
  const char* src =
    "interface val A\n"
    "  fun m(x: (U8 | None)): (U8 | None)\n"
    "  fun one()\n"

    "interface val B\n"
    "  fun m(x: U8): U8\n"
    "  fun two()\n"

    "interface val C\n"
    "  fun m(x: U8): U8\n"
    "  fun three()\n"

    "interface val D\n"
    "  fun four()\n"

    "primitive P\n"
    "  fun apply[X: (((A & B) | C) & D)](x: X): U8 => x.m(9)\n"

    "primitive Q\n"
    "  fun m(x: (U8 | None)): U8 => 8\n"
    "  fun one() => None\n"
    "  fun two() => None\n"
    "  fun three() => None\n"
    "  fun four() => None\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) => P[Q](Q)";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(VerifyTest, RuntimeOverrideDefaultsCallsUnionMemberOnNonPrimitive)
{
  // x can be a P2, whose m constructs a class.
  const char* src =
    "class NonPrim\n"
    "  new create(rto: RuntimeOptions) => None\n"
    "primitive P1\n"
    "  fun m(rto: RuntimeOptions) => None\n"
    "primitive P2\n"
    "  fun m(rto: RuntimeOptions) => NonPrim(rto)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    let x: (P1 | P2) = P2\n"
    "    x.m(rto)";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(VerifyTest, RepeatLetFieldInitInElseAfterTrailingValuelessBreak)
{
  const char* src =
    "class C\n"
    "  let _s: String\n"
    "  new create() =>\n"
    "    repeat\n"
    "      break\n"
    "    until true else\n"
    "      _s = \"ok\"\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatFieldInitInMultipleValuelessAndValueBreaks)
{
  const char* src =
    "class C\n"
    "  var _s: String\n"
    "  var _t: String\n"
    "  new create(c: Bool) =>\n"
    "    repeat\n"
    "      if c then\n"
    "        _s = \"a\"\n"
    "        break\n"
    "      else\n"
    "        _s = \"b\"\n"
    "        break\n"
    "      end\n"
    "    until true else\n"
    "      let r: String = _s\n"
    "      None\n"
    "    end\n"
    "    let x = repeat\n"
    "      if c then\n"
    "        _t = \"x\"\n"
    "        break USize(0)\n"
    "      else\n"
    "        _t = \"y\"\n"
    "        break USize(1)\n"
    "      end\n"
    "    until true end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatJumpsAwayHasNullType)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): USize =>\n"
    "    repeat\n"
    "      return USize(1)\n"
    "    until (if c then break else true end) end";

  TEST_COMPILE(src);

  ast_t* fun = lookup_member("C", "f");
  ASSERT_NE(fun, nullptr);
  ast_t* body = ast_childidx(fun, 7);
  ASSERT_NE(body, nullptr);
  ast_t* repeat_ast = ast_child(body);
  ASSERT_NE(repeat_ast, nullptr);
  ASSERT_EQ(ast_id(repeat_ast), TK_REPEAT);
  ASSERT_TRUE(ast_checkflag(repeat_ast, AST_FLAG_JUMPS_AWAY));
  ASSERT_EQ(ast_type(repeat_ast), nullptr);
}

TEST_F(VerifyTest, RepeatJumpsAwayWithExplicitElseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): USize =>\n"
    "    repeat\n"
    "      return USize(1)\n"
    "    until (if c then break else true end) else\n"
    "      \"dead\"\n"
    "    end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, RepeatElseThatNothingRunsErrorPosition)
{
  // The continue is in a condition that can't run.
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      return\n"
    "    until\n"
    "      if c then continue else true end\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "unreachable code");
  DO(check_error_info(0, 8, 7,
    "the else clause of this loop runs only after a continue, or a break "
    "without a value, in the loop's body or in a condition that can run",
    3, 5));
}

TEST_F(VerifyTest, RepeatDeadConditionErrorIsNoErrorPoint)
{
  const char* head =
    "primitive P\n"
    "  fun g(): Bool ? => error\n";

  struct
  {
    const char* method;
    // nullptr if it compiles.
    const char* dead;
    const char* live;
  } cases[] = {
    {"  fun f(c: Bool): U8 =>\n"
     "    try repeat %s return 1 until g()? else 2 end else 3 end",
     "try expression never results in an error", nullptr},
    {"  fun f(c: Bool): U8 ? =>\n"
     "    repeat %s return 1 until g()? else 2 end",
     "function signature is marked as partial but the function body cannot "
     "raise an error", nullptr},
    {"  fun f(c: Bool): U8 =>\n"
     "    repeat %s return 1 until g()? else 2 end",
     nullptr, "function signature is not marked as partial but the function "
     "body can raise an error"},
    {"  fun f(c: Bool): U8 ? =>\n"
     "    repeat %s break f(c)? until (if c then error end; true) else 2 end",
     // The call of f itself doesn't count.
     "function signature is marked as partial but the function body cannot "
     "raise an error", nullptr}
  };

  for(auto& c : cases)
  {
    for(bool live : {false, true})
    {
      TearDown();
      SetUp();
      std::string src = std::string(head) + c.method;

      // Without the else, nothing runs the condition.
      if(live)
      {
        src.replace(src.find("%s"), 2, "if c then continue end;");
      } else {
        src.replace(src.find("%s"), 2, "");
        src.erase(src.find(" else 2"), 7);
      }

      SCOPED_TRACE(src);
      const char* err = live ? c.live : c.dead;

      if(err == nullptr)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), err);
      }
    }
  }
}

TEST_F(VerifyTest, RepeatDeadConditionErrorIsntShownAsErrorPoint)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U8 =>\n"
    "    repeat\n"
    "      if c then error end\n"
    "      return 1\n"
    "    until\n"
    "      (if c then error end; true)\n"
    "    end";

  TEST_ERRORS_1(src,
    "function signature is not marked as partial but the function body can "
    "raise an error");

  size_t points = 0;

  for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
    f = f->frame)
  {
    if(strcmp(f->msg, "an error can be raised here") == 0)
    {
      points++;
      EXPECT_EQ(f->line, 4u);
    }
  }

  EXPECT_EQ(points, 1u);
}

TEST_F(VerifyTest, RepeatUnreachableCondValuelessBreakJumpsAway)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      return\n"
    "    until (if c then break else true end) end\n"
    "    c";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, RepeatUnreachableCondValueBreakJumpsAway)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      return\n"
    "    until (if c then break USize(0) else true end) end\n"
    "    c";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, RepeatUnreachableCondContinueJumpsAway)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      return\n"
    "    until (if c then continue else true end) end\n"
    "    c";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, RepeatUnreachableCondBareLiteralBreakInIfBranch)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): String =>\n"
    "    if c then\n"
    "      repeat\n"
    "        return \"a\"\n"
    "      until (if c then break 0 else true end) end\n"
    "    else\n"
    "      \"b\"\n"
    "    end";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(VerifyTest, RepeatUnreachableCondBareLiteralBreakStandalone)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): USize =>\n"
    "    repeat\n"
    "      if c then break USize(0) else return USize(1) end\n"
    "    until (if c then break 0 else true end) end";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(VerifyTest, RepeatUnreachableCondJumpsDoNotPolluteLoopType)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): USize =>\n"
    "    repeat\n"
    "      if c then break USize(0) else return USize(1) end\n"
    "    until (if c then break \"str\" else true end) end\n"
    "  fun g(c: Bool): USize =>\n"
    "    repeat\n"
    "      if c then break USize(0) else return USize(1) end\n"
    "    until (if c then break else true end) end\n"
    "  fun h(c: Bool): USize =>\n"
    "    repeat\n"
    "      if c then break USize(0) else return USize(1) end\n"
    "    until (if c then continue else true end) end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatBodyContinueReachesCondLiteralBreak)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): USize =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      return USize(0)\n"
    "    until (if c then break 0 else true end) else\n"
    "      USize(1)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatBodyContinueReachesCondMismatchedBreakType)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): USize =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      return USize(0)\n"
    "    until (if c then break \"str\" else true end) else\n"
    "      USize(1)\n"
    "    end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(VerifyTest, RepeatEmbedInitSkipsUnreachableCondAndOmittedElse)
{
  const char* src =
    "class Inner\n"
    "  new create() => None\n"
    "class Outer\n"
    "  embed _a: Inner\n"
    "  embed _b: Inner\n"
    "  embed _c: Inner\n"
    "  new create(c: Bool, existing: Inner) =>\n"
    "    (_a, _b) = repeat\n"
    "      break (Inner, Inner)\n"
    "    until (if c then break (existing, existing) else true end) end\n"
    "    _c = repeat\n"
    "      break Inner\n"
    "    until (if c then break existing else true end) end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, RepeatEmbedInitRejectsNonConstructorInReachableCond)
{
  const char* src =
    "class Inner\n"
    "  new create() => None\n"
    "class Outer\n"
    "  embed _a: Inner\n"
    "  new create(c: Bool, existing: Inner) =>\n"
    "    _a = repeat\n"
    "      if c then continue end\n"
    "      break Inner\n"
    "    until (if c then break existing else true end) else\n"
    "      Inner\n"
    "    end";

  TEST_ERRORS_1(src, "an embedded field must be assigned using a constructor");
}

TEST_F(VerifyTest, RepeatEmbedInitRejectsNonConstructorInExplicitElse)
{
  const char* src =
    "class Inner\n"
    "  new create() => None\n"
    "class Outer\n"
    "  embed _a: Inner\n"
    "  new create(c: Bool, existing: Inner) =>\n"
    "    _a = repeat\n"
    "      if c then continue end\n"
    "      break Inner\n"
    "    until true else\n"
    "      existing\n"
    "    end";

  TEST_ERRORS_1(src, "an embedded field must be assigned using a constructor");
}


TEST_F(VerifyTest, ShortCircuitAndRhsAssignLeavesLocalUndefined)
{
  const char* src =
    "class C\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    cond and (x = 1; true)\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitOrRhsAssignLeavesLocalUndefined)
{
  const char* src =
    "class C\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    cond or (x = 1; false)\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitAndRhsFieldInitLeavesConstructorFieldUndefined)
{
  const char* src =
    "class C\n"
    "  var x: U32\n"
    "  new create(cond: Bool) =>\n"
    "    cond and (x = 1; true)";

  TEST_ERRORS_1(src, "field left undefined in constructor");
}

TEST_F(VerifyTest, ShortCircuitRhsRestoreLeavesConsumedLocalConsumed)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(cond: Bool): Box iso^ =>\n"
    "    var x: Box iso = Box\n"
    "    let y = consume x\n"
    "    let _ = consume y\n"
    "    cond and (x = Box; true)\n"
    "    consume x";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ShortCircuitRhsConsumeAndRestoreCompiles)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(cond: Bool): Box iso^ =>\n"
    "    var x: Box iso = Box\n"
    "    cond and (let y = consume x; let _ = consume y; x = Box; true)\n"
    "    consume x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldWithPartialCallThenReturnOutsideAssignment)
{
  // The error that leaves the assignment is reported, and the later return
  // isn't.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "  var d: U32 = 0\n"
    "primitive Foo\n"
    "  fun apply() ? => error\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    try i.c = (consume i.c; Foo()?; 1) end\n"
    "    if b then return end\n"
    "  fun g(i: Inner, b: Bool) =>\n"
    "    try\n"
    "      i.c = (consume i.c; if b then error end; 1)\n"
    "    else\n"
    "      return\n"
    "    end\n"
    "  fun h(i: Inner, b: Bool) =>\n"
    "    try i.c = (consume i.c; Foo()?; 1) end\n"
    "    i.d = (if b then return end; 1)\n"
    "  fun k(i: Inner, b: Bool) =>\n"
    "    try i.c = (consume i.c; Foo()?; 1) end\n"
    "    i.c = (if b then return end; 1)";

  const char* partial =
    "this error leaves the assignment to 'i.c' while 'i.c' is consumed";
  const char* errs[] = {partial, partial, partial, partial, NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, JumpInLoopInsideConsumingAssignmentCompiles)
{
  // The break and continue stay inside the assignment.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; while b do if b then break end; continue end; 1)\n"
    "  fun g(i: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      let x = i\n"
    "      x.c = (consume x.c\n"
    "        while b do if b then break end; continue end\n"
    "        1)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ErrorThroughThenClauseThatConsumesField)
{
  // The error runs a then clause that consumes the field.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive Use\n"
    "  fun apply(x: U32): U32 => x\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    try\n"
    "      i.c = try\n"
    "        if b then error end\n"
    "        1\n"
    "      else\n"
    "        error\n"
    "      then\n"
    "        Use(consume i.c)\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src,
    "an error that passes through the then clause of this try leaves the "
    "assignment to 'i.c' while 'i.c' is consumed");
}

TEST_F(VerifyTest, ShortCircuitConsumeThisFieldNamesFieldAtLoopExit)
{
  // `b and (...)` assigns the field on only one path, so the break leaves it
  // consumed.
  const char* src =
    "class C\n"
    "  var c: U32 = 0\n"
    "  fun ref f(b: Bool) =>\n"
    "    while b do\n"
    "      c = (consume c; b and (c = 2; true); if b then break end; 1)\n"
    "    end";

  TEST_ERRORS_2(src,
    "Cannot reference consumed field or a field of the same type after"
    " consume or in any function called.",
    "identifier 'c' is consumed when the loop exits");
}

TEST_F(VerifyTest, ShortCircuitRestoreInRhsBeforeReturnRejected)
{
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    i.c = (consume i.c; b and (i.c = 2; true); if b then return end; 1)";

  // The return leaves the assignment with i.c consumed. The write under `and`
  // is an error too.
  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 5, 33, "'i.c' is consumed here", 5, 12));
  DO(check_error_info(1, 5, 58, "the assignment to 'i.c' is here", 5, 9));
  DO(check_info_at(1, "'i.c' is consumed here", 5, 12));
}

TEST_F(VerifyTest, ShortCircuitReexecutedLoopCondDeclReadsNewField)
{
  // Each run of a loop condition declares a new `o`, so the read of `o.f`
  // before the consume is not an error. The expected errors come from the
  // write under `and` and from the `continue`.
  const char* src =
    "class Inner\n"
    "class Outer\n"
    "  var f: Inner iso\n"
    "  new create() => f = recover Inner end\n"
    "class C\n"
    "  fun f1(c: Bool) =>\n"
    "    while\n"
    "      var o: Outer = Outer.create()\n"
    "      let x: Inner tag = o.f\n"
    "      o.f = (\n"
    "        consume o.f\n"
    "        c and (o.f = recover Inner end; true)\n"
    "        if c then continue end\n"
    "        recover Inner end\n"
    "      )\n"
    "      c\n"
    "    do\n"
    "      None\n"
    "    end\n"
    "  fun f2(c: Bool) =>\n"
    "    while\n"
    "      let o: Outer = Outer.create()\n"
    "      let x: Inner tag = o.f\n"
    "      o.f = (\n"
    "        consume o.f\n"
    "        c and (o.f = recover Inner end; true)\n"
    "        if c then continue end\n"
    "        recover Inner end\n"
    "      )\n"
    "      c\n"
    "    do\n"
    "      None\n"
    "    end\n"
    "  fun f3(c: Bool) =>\n"
    "    repeat\n"
    "      None\n"
    "    until\n"
    "      match Outer.create()\n"
    "      | let o: Outer =>\n"
    "        let x: Inner tag = o.f\n"
    "        o.f = (\n"
    "          consume o.f\n"
    "          c and (o.f = recover Inner end; true)\n"
    "          if c then continue end\n"
    "          recover Inner end\n"
    "        )\n"
    "      end\n"
    "      c\n"
    "    end";

  const char* consumed_ref =
    "Cannot reference consumed field or a field of the same type after"
    " consume or in any function called.";
  const char* loop_exit = "identifier 'o.f' is consumed when the loop exits";
  const char* errs[] = {
    consumed_ref,
    loop_exit,
    consumed_ref,
    loop_exit,
    consumed_ref,
    loop_exit,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, ShortCircuitConsumeLoopLocalFieldNamesPathAtLoopExit)
{
  // `b and (...)` assigns the field on only one path, so the break leaves it
  // consumed.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, b: Bool) =>\n"
    "    while b do\n"
    "      let x = i\n"
    "      x.c = (consume x.c; b and (x.c = 2; true); if b then break end; 1)\n"
    "    end";

  TEST_ERRORS_2(src,
    "Cannot reference consumed field or a field of the same type after"
    " consume or in any function called.",
    "identifier 'x.c' is consumed when the loop exits");
}

TEST_F(VerifyTest, ShortCircuitTryElseSeesUnrestoredConsume)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun may_fail() ? => error\n"
    "  fun f(cond: Bool) =>\n"
    "    var x: Box iso = Box\n"
    "    try\n"
    "      let y = consume x\n"
    "      let _ = consume y\n"
    "      cond and (x = Box; true)\n"
    "      may_fail()?\n"
    "    else\n"
    "      let z: Box iso = consume x\n"
    "      let _ = consume z\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ShortCircuitTryErrorBeforeConsumeCompiles)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun may_fail() ? => error\n"
    "  fun f(cond: Bool) =>\n"
    "    var x: Box iso = Box\n"
    "    try\n"
    "      may_fail()?\n"
    "      let y = consume x\n"
    "      let _ = consume y\n"
    "      cond and true\n"
    "    else\n"
    "      let z = consume x\n"
    "      let _ = consume z\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitTryThenDefinesConstructorFieldOnReturn)
{
  const char* src =
    "class C\n"
    "  var x: U32\n"
    "  new create(cond: Bool) =>\n"
    "    try\n"
    "      cond and (x = 1; true)\n"
    "      return\n"
    "    then\n"
    "      x = 2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitTryReturnWithoutThenDefRejected)
{
  const char* src =
    "class C\n"
    "  var x: U32\n"
    "  new create(cond: Bool) =>\n"
    "    try\n"
    "      cond and (x = 1; true)\n"
    "      return\n"
    "    then\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "all fields must be defined before constructor returns");
}

TEST_F(VerifyTest, ShortCircuitTryElseErrorRunsThenAndPropagatesToOuterTry)
{
  const char* src =
    "class C\n"
    "  fun may_fail() ? => error\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    try\n"
    "      try\n"
    "        cond and (x = 1; true)\n"
    "        may_fail()?\n"
    "      else\n"
    "        may_fail()?\n"
    "      then\n"
    "        x = 2\n"
    "      end\n"
    "    else\n"
    "      x\n"
    "    end\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitTryElseErrorWithoutThenDefRejected)
{
  const char* src =
    "class C\n"
    "  fun may_fail() ? => error\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    try\n"
    "      try\n"
    "        cond and (x = 1; true)\n"
    "        may_fail()?\n"
    "      else\n"
    "        may_fail()?\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      U32(0)\n"
    "    else\n"
    "      x\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitWhileBodyAssignAndElseLeavesUndefined)
{
  const char* src =
    "class C\n"
    "  fun f(flag: Bool, cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    while flag do\n"
    "      cond and (x = 1; true)\n"
    "    else\n"
    "      x = 2\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitRepeatBodyAssignAndElseLeavesUndefined)
{
  const char* src =
    "class C\n"
    "  fun f(done: Bool, cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      if cond then continue end\n"
    "      cond and (x = 1; true)\n"
    "    until done\n"
    "    else\n"
    "      x = 2\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitWhileCondConsumeRejected)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(flag: Bool) =>\n"
    "    var x: Box iso = Box\n"
    "    while (let y = consume x; let _ = consume y; flag and (x = Box; true)) do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'x' is consumed when the loop exits");
}

TEST_F(VerifyTest, ShortCircuitRepeatCondConsumeRejected)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(cond: Bool) =>\n"
    "    var x: Box iso = Box\n"
    "    repeat\n"
    "      None\n"
    "    until (let y = consume x; let _ = consume y; cond and (x = Box; true)) end";

  TEST_ERRORS_1(src, "identifier 'x' is consumed when the loop exits");
}

TEST_F(VerifyTest, ShortCircuitWhileRhsLocalDeclCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(active: Bool, count: U32) =>\n"
    "    while active and (var x: U32; x = count; x == 0) do\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitPreLoopConsumedOuterVariableCompiles)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(flag: Bool, cond: Bool) =>\n"
    "    let x: Box iso = Box\n"
    "    let y = consume x\n"
    "    let _ = consume y\n"
    "    while flag do\n"
    "      cond and true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitNestedLoopBreakInsideTryAndElse)
{
  const char* src =
    "class C\n"
    "  fun f(outer: Bool, inner: Bool, cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    while outer do\n"
    "      try\n"
    "        cond and (x = 1; true)\n"
    "        while inner do\n"
    "          break\n"
    "        else\n"
    "          break U32(0)\n"
    "        end\n"
    "      then\n"
    "        x = 2\n"
    "      end\n"
    "    else\n"
    "      x = 3\n"
    "      U32(0)\n"
    "    end\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitNestedLoopBreakInsideTryWithoutThenDefRejected)
{
  const char* src =
    "class C\n"
    "  fun f(outer: Bool, inner: Bool, cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    while outer do\n"
    "      try\n"
    "        cond and (x = 1; true)\n"
    "        while inner do\n"
    "          break\n"
    "        else\n"
    "          break U32(0)\n"
    "        end\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "    else\n"
    "      x = 3\n"
    "      U32(0)\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitConstructorIncompleteThisNonTagCallRejected)
{
  const char* src =
    "class C\n"
    "  var x: U32\n"
    "  new create(cond: Bool) =>\n"
    "    cond and (x = 1; true)\n"
    "    read_x()\n"
    "    x = 2\n"
    "  fun read_x(): U32 => x";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(VerifyTest, ShortCircuitConstructorIncompleteThisCapturedInObjectRejected)
{
  const char* src =
    "class C\n"
    "  var x: U32\n"
    "  new create(cond: Bool) =>\n"
    "    cond and (x = 1; true)\n"
    "    let o = object\n"
    "      let owner: C = this\n"
    "    end\n"
    "    let _ = o\n"
    "    x = 2";

  TEST_ERRORS_1(src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitConstructorIncompleteThisTagCallAllowed)
{
  const char* src =
    "class C\n"
    "  var x: U32\n"
    "  new create(cond: Bool) =>\n"
    "    cond and (x = 1; true)\n"
    "    ping()\n"
    "    x = 2\n"
    "  fun tag ping() => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIfdefAndDisposingBlock)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    ifdef debug then\n"
    "      with d = D do\n"
    "        cond and (x = 1; true)\n"
    "      end\n"
    "    else\n"
    "      x = 2\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, NonShortCircuitCustomOpAndAssignCompiles)
{
  const char* src =
    "class Logic\n"
    "  fun op_and(y: Bool): Bool => y\n"
    "class C\n"
    "  fun f(l: Logic): U32 =>\n"
    "    var x: U32\n"
    "    l and (x = 1; true)\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ExplicitBoolOpAndDoesNotShortCircuitAssignCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    cond.op_and((x = 1; true))\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitParamDefaultChecked)
{
  const char* src =
    "class C\n"
    "  fun f(a: U32 = (var x: U32; false and (x = 1; true); x)): U32 => a\n"
    "  fun call(): U32 => f()";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitParamDefaultValidCallCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(a: U32 = (var x: U32 = 1; false and (x = 2; true); x)): U32 => a\n"
    "  fun call(): U32 => f()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisFunchainLeakRejected)
{
  const char* src =
    "class C\n"
    "  var s: String\n"
    "  new create(flag: Bool) =>\n"
    "    flag and (s = \"hi\"; true)\n"
    "    let r: C ref = (this .> noop())\n"
    "    let _ = r.s\n"
    "    s = \"ok\"\n"
    "  fun tag noop() => None";

  TEST_ERRORS_1(src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisBechainLeakRejected)
{
  const char* src =
    "actor A\n"
    "  var s: String\n"
    "  new create(flag: Bool) =>\n"
    "    flag and (s = \"hi\"; true)\n"
    "    let r: A ref = (this .> ping())\n"
    "    let _ = r.s\n"
    "    s = \"ok\"\n"
    "  be ping() => None";

  TEST_ERRORS_1(src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisFunchainUnusedAllowed)
{
  const char* src =
    "class C\n"
    "  var s: String\n"
    "  new create(flag: Bool) =>\n"
    "    flag and (s = \"hi\"; true)\n"
    "    this .> noop()\n"
    "    s = \"ok\"\n"
    "  fun tag noop() => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisTagUsesAllowed)
{
  const char* src =
    "primitive Helper\n"
    "  fun accept(c: C tag) => None\n"
    "class C\n"
    "  var s: String\n"
    "  new create(flag: Bool) =>\n"
    "    flag and (s = \"hi\"; true)\n"
    "    let t1: C tag = this\n"
    "    let t2: C tag = (this .> noop())\n"
    "    let _ = this\n"
    "    Helper.accept(this)\n"
    "    let arr: Array[C tag] = [this]\n"
    "    let pair: (C tag, U64) = (this, 1)\n"
    "    let _ = (t1, t2, arr, pair)\n"
    "    s = \"ok\"\n"
    "  fun tag noop() => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisInferredRefAssignRejected)
{
  const char* src =
    "class C\n"
    "  var s: String\n"
    "  new create(flag: Bool) =>\n"
    "    flag and (s = \"hi\"; true)\n"
    "    let t = this\n"
    "    let _ = t\n"
    "    s = \"ok\"";

  TEST_ERRORS_1(src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisFunchainChainedRefMethodRejected)
{
  const char* src =
    "class C\n"
    "  var s: String\n"
    "  new create(flag: Bool) =>\n"
    "    flag and (s = \"hi\"; true)\n"
    "    (this .> noop()) .> read_s()\n"
    "    s = \"ok\"\n"
    "  fun tag noop() => None\n"
    "  fun ref read_s(): String => s";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(VerifyTest, ShortCircuitMatchGuardConsumeFallthroughToCaseRejected)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun take(b: Box iso) => let _ = consume b\n"
    "  fun f(cond: Bool) =>\n"
    "    var s: Box iso = Box\n"
    "    match U64(1)\n"
    "    | let x: U64 if\n"
    "        take(consume s)\n"
    "        let _ = cond and (s = Box; true)\n"
    "        false\n"
    "    =>\n"
    "      None\n"
    "    | let y: U64 =>\n"
    "      take(consume s)\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ShortCircuitMatchGuardConsumeFallthroughToElseRejected)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun take(b: Box iso) => let _ = consume b\n"
    "  fun f(cond: Bool) =>\n"
    "    var s: Box iso = Box\n"
    "    match U64(1)\n"
    "    | let x: U64 if\n"
    "        take(consume s)\n"
    "        let _ = cond and (s = Box; true)\n"
    "        false\n"
    "    =>\n"
    "      None\n"
    "    else\n"
    "      take(consume s)\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ShortCircuitParenthesizedCtorReceiverChecked)
{
  const char* src =
    "class Box\n"
    "  new create() => None\n"
    "class C\n"
    "  fun f(cond: Bool): Box =>\n"
    "    var x: Box\n"
    "    cond and (x = Box; true)\n"
    "    (x).create()";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDirectLocalCtorReceiverAllowed)
{
  const char* src =
    "class Box\n"
    "  new create() => None\n"
    "class C\n"
    "  fun f(cond: Bool): Box =>\n"
    "    let x: Box = (cond and true; x.create())\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitWhileCondLocalConsumeCompiles)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(cond: Bool) =>\n"
    "    while (var x: Box iso = Box; let y = consume x; let _ = consume y;"
    "      cond and true) do\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitRepeatLocalConsumedInBodyCompiles)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(done: Bool, cond: Bool) =>\n"
    "    repeat\n"
    "      var x: Box iso = Box\n"
    "      let y = consume x\n"
    "      let _ = consume y\n"
    "      cond and (x = Box; true)\n"
    "    until done end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDisposingBlockErrorChecked)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun may_fail() ? => error\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    try\n"
    "      with d = D do\n"
    "        cond and (x = 1; true)\n"
    "        may_fail()?\n"
    "        U32(0)\n"
    "      end\n"
    "    else\n"
    "      x\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDisposingBlockBreakChecked)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f(flag: Bool, cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    while flag do\n"
    "      with d = D do\n"
    "        cond and (x = 1; true)\n"
    "        break U32(0)\n"
    "      end\n"
    "    else\n"
    "      x = 2\n"
    "      U32(0)\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDisposingBlockReturnChecked)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  var x: U32\n"
    "  new create(flag: Bool, cond: Bool) =>\n"
    "    with d = D do\n"
    "      cond and (x = 1; true)\n"
    "      if flag then return end\n"
    "    end\n"
    "    x = 2";

  TEST_ERRORS_1(src, "all fields must be defined before constructor returns");
}

TEST_F(VerifyTest, ShortCircuitRepeatContinueReachesCond)
{
  const char* src =
    "class C\n"
    "  fun f(flag: Bool, cond: Bool) =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      if flag then\n"
    "        cond and (x = 1; true)\n"
    "        continue\n"
    "      end\n"
    "      x = 2\n"
    "    until (let _ = x; true)\n"
    "    else\n"
    "      x = 3\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitRepeatContinueConsumeRejected)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun take(b: Box iso) => let _ = consume b\n"
    "  fun f(flag: Bool, cond: Bool) =>\n"
    "    var x: Box iso = Box\n"
    "    repeat\n"
    "      if flag then\n"
    "        take(consume x)\n"
    "        cond and (x = Box; true)\n"
    "        continue\n"
    "      end\n"
    "    until true\n"
    "    else\n"
    "      take(consume x)\n"
    "    end";

  // The continue path leaves x consumed when `cond` is false, and the else
  // clause consumes it again.
  TEST_ERRORS_2(src,
    "identifier 'x' is consumed when the loop exits",
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ShortCircuitRepeatContinueReachesElse)
{
  const char* src =
    "class C\n"
    "  fun f(flag: Bool, cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      if flag then\n"
    "        continue\n"
    "      end\n"
    "      x = 2\n"
    "    until true\n"
    "    else\n"
    "      cond and (x = 3; true)\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitWhileValueBreakSkipsElse)
{
  const char* src =
    "class C\n"
    "  fun f(flag: Bool, cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    while flag do\n"
    "      cond and (x = 1; true)\n"
    "      break U32(0)\n"
    "    else\n"
    "      x = 2\n"
    "      U32(0)\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitIftypeSetMergesBranches)
{
  const char* src =
    "class C\n"
    "  fun f[A](cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    iftype A <: U32 then\n"
    "      cond and (x = 1; true)\n"
    "    else\n"
    "      x = 2\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitAssignResultNeededReadsOldLhs)
{
  const char* src =
    "class C\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    cond and (x = 1; true)\n"
    "    let old: U32 = (x = 2)\n"
    "    old";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedLetDeclarationAsArgumentRejected)
{
  const char* src =
    "class C\n"
    "  fun g(a: U32): U32 => a\n"
    "  fun f(): U32 =>\n"
    "    g(let x: U32 = 1)";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedVarDeclarationNamesDeclaration)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    var x: U32 = 1";

  DO(test_expected_error_with_frame(src, "verify",
    "the left side is undefined but its value is used",
    "the previous value of 'x' is used because you are trying to use the "
    "resulting value of this var declaration"));
}

TEST_F(VerifyTest, AssignValueUsedLetDeclarationNamesDeclaration)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    let x: U32 = 1";

  DO(test_expected_error_with_frame(src, "verify",
    "the left side is undefined but its value is used",
    "the previous value of 'x' is used because you are trying to use the "
    "resulting value of this let declaration"));
}

TEST_F(VerifyTest, AssignValueUnusedDeclarationAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    var x: U32 = 1\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, AssignValueUsedUnassignedLocalRejected)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    var x: U32\n"
    "    let old: U32 = (x = 1)\n"
    "    old";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedAssignedLocalAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    var x: U32\n"
    "    x = 1\n"
    "    let old: U32 = (x = 2)\n"
    "    old";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, AssignValueUnusedUnassignedLocalAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    var x: U32\n"
    "    (x = 1; x)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, AssignValueUsedUnassignedFieldRejected)
{
  const char* src =
    "class C\n"
    "  var f: U32\n"
    "  new create() =>\n"
    "    let old: U32 = (f = 1)";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedUnassignedFieldThroughThisRejected)
{
  const char* src =
    "class C\n"
    "  var f: U32\n"
    "  new create() =>\n"
    "    let old: U32 = (this.f = 1)";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedFieldAssignedOnOnePathRejected)
{
  const char* src =
    "class C\n"
    "  var f: U32\n"
    "  new create(c: Bool) =>\n"
    "    if c then f = 1 end\n"
    "    let old: U32 = (f = 2)";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedAssignedFieldAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U32\n"
    "  new create() =>\n"
    "    f = 1\n"
    "    let old: U32 = (f = 2)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, AssignValueUsedTupleOfUnassignedFieldsRejected)
{
  const char* src =
    "class C\n"
    "  var f: U32\n"
    "  var g: U32\n"
    "  new create() =>\n"
    "    (let a: U32, let b: U32) = ((f, g) = (1, 2))";

  TEST_ERRORS_2(src, "the left side is undefined but its value is used",
    "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedLocalAfterExhaustiveMatchAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(b: Bool): U32 =>\n"
    "    var x: U32\n"
    "    match b\n"
    "    | true => x = 1\n"
    "    | false => x = 2\n"
    "    end\n"
    "    let old: U32 = (x = 3)\n"
    "    old";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, AssignValueUsedFieldAfterExhaustiveMatchAllowed)
{
  const char* src =
    "class C\n"
    "  var g: U32\n"
    "  new create(b: Bool) =>\n"
    "    match b\n"
    "    | true => g = 1\n"
    "    | false => g = 2\n"
    "    end\n"
    "    let old: U32 = (this.g = 3)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, AssignValueUsedLocalAfterRepeatWithContinueAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U32 =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      x = 1\n"
    "      if c then continue end\n"
    "    until c end\n"
    "    let old: U32 = (x = 2)\n"
    "    old";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, AssignValueUsedDeclarationInLambdaBodyRejected)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let l = {(): U32 => var x: U32 = 1 }";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedDeclarationInObjectLiteralMethodRejected)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let o = object\n"
    "      fun m(): U32 => let x: U32 = 1\n"
    "    end";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedDeclarationInObjectLiteralFieldRejected)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let o = object\n"
    "      let fld: U32 = (var x: U32 = 1)\n"
    "    end";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedDeclarationInDefaultArgumentRejected)
{
  const char* src =
    "class C\n"
    "  fun f(a: U32 = (var x: U32 = 1)) => None";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedDeclarationInTraitDefaultBodyRejected)
{
  const char* src =
    "trait T\n"
    "  fun f(): U32 => var x: U32 = 1\n"
    "class C is T";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedUnassignedLocalInBehaviourRejected)
{
  const char* src =
    "actor A\n"
    "  be b() =>\n"
    "    var y: U32\n"
    "    let old: U32 = (y = 1)";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedUnassignedLetFieldRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create() =>\n"
    "    let old: U32 = (f = 1)";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedUnassignedEmbedFieldRejected)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  embed e: Item\n"
    "  new create() =>\n"
    "    let old: Item = (e = Item)";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedTupleOfDeclarationsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(): (U32, U32) =>\n"
    "    (var x: U32, var y: U32) = (1, 2)";

  TEST_ERRORS_2(src, "the left side is undefined but its value is used",
    "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedLocalNotReportedAgainAtScopeExit)
{
  // The else path leaves x unassigned at the end of the method. The local
  // already has an error, so the scope exit adds none.
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var x: U32\n"
    "    if c then\n"
    "      let old: U32 = (x = 1)\n"
    "    end";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedDeclarationInThenClauseReportedOnce)
{
  // The return and the error reach the then clause with different states of
  // y.
  const char* src =
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var y: U32\n"
    "    try\n"
    "      if c then Q()? end\n"
    "      y = 1\n"
    "      if c then return end\n"
    "    then\n"
    "      let old: U32 = (var z: U32 = 1)\n"
    "    end\n"
    "    y = 1";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedFieldInThenClauseReportedOnce)
{
  // The return and the error reach the then clause with different states of
  // h, and both leave g unassigned.
  const char* src =
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class C\n"
    "  var g: U32\n"
    "  var h: U32\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then Q()? end\n"
    "      h = 1\n"
    "      if c then return end\n"
    "    then\n"
    "      let old: U32 = (g = 1)\n"
    "      h = 2\n"
    "    end";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedDeclarationReportedAtName)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 => var x: U32 = 1";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)2, e->line);
  EXPECT_EQ((size_t)23, e->pos);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)19, e->frame->pos);
}

TEST_F(VerifyTest, AssignValueUsedFieldThroughThisReportedAtFieldName)
{
  const char* src =
    "class C\n"
    "  var f: U32\n"
    "  new create() =>\n"
    "    let old: U32 = (this.f = 1)";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)4, e->line);
  EXPECT_EQ((size_t)26, e->pos);
}

TEST_F(VerifyTest, AssignValueUsedTupleOfUnassignedLocalsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(): (U32, U32) =>\n"
    "    var x: U32\n"
    "    var y: U32\n"
    "    (x, y) = (1, 2)";

  TEST_ERRORS_2(src, "the left side is undefined but its value is used",
    "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedTupleWithOneUnassignedLocalRejectedOnce)
{
  const char* src =
    "class C\n"
    "  fun f(): (U32, U32) =>\n"
    "    var x: U32 = 0\n"
    "    var y: U32\n"
    "    (x, y) = (1, 2)";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedFieldNotReportedAgainAtConstructorEnd)
{
  // The else path leaves f unassigned at the end of the constructor. The
  // constructor already has an error, so its end adds none.
  const char* src =
    "class C\n"
    "  var f: U32\n"
    "  new create(c: Bool) =>\n"
    "    if c then\n"
    "      let old: U32 = (f = 1)\n"
    "    end";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, AssignValueUsedLocalInThenClauseReportedOnce)
{
  // The return and the error reach the then clause with different states of
  // y, and both leave x unassigned.
  const char* src =
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var x: U32\n"
    "    var y: U32\n"
    "    try\n"
    "      if c then Q()? end\n"
    "      y = 1\n"
    "      if c then return end\n"
    "    then\n"
    "      let old: U32 = (x = 1)\n"
    "    end\n"
    "    x = 1\n"
    "    y = 1";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, ShortCircuitNamedArgOrderChecked)
{
  const char* src =
    "class C\n"
    "  fun g(a: U32, b: U32): U32 => a\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    g(where b = (cond and (x = 1; true); U32(2)), a = x)";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitNamedArgOrderWrittenDefCompiles)
{
  const char* src =
    "class C\n"
    "  fun g(a: U32, b: U32): U32 => a\n"
    "  fun f(cond: Bool): U32 =>\n"
    "    var x: U32\n"
    "    g(where b = (x = 1; U32(2)), a = (cond and true; x))";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitUninitVarInWhileCondRejected)
{
  const char* src =
    "class C\n"
    "  fun f(cond: Bool) =>\n"
    "    while var x: U32; cond and (x = 1; true); x == 1 do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitWhileCondInitBreakLeavesVarUndefinedInElse)
{
  const char* src =
    "class C\n"
    "  fun f(cond: Bool, c2: Bool): U32 =>\n"
    "    while\n"
    "      var x: U32 = if c2 then break else 1 end\n"
    "      cond\n"
    "    do\n"
    "      x\n"
    "    else\n"
    "      cond and (x = 2; true)\n"
    "      x\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitPartialCallInRhsRoutesError)
{
  const char* src =
    "class C\n"
    "  fun may_fail(): Bool ? => error\n"
    "  fun f(c1: Bool, c2: Bool): U32 =>\n"
    "    var x: U32\n"
    "    try\n"
    "      c1 and (x = 1; true)\n"
    "      c2 and may_fail()?\n"
    "      x = 2\n"
    "      x\n"
    "    else\n"
    "      x\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitWhileCondBreakAfterLocalConsumeCompiles)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    let b = true and true\n"
    "    let _ = b\n"
    "    while (if c then (let k: Box iso = Box; let _ = consume k; break)"
    "      else false end) do\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitRepeatCondBreakAfterOuterConsumeRejected)
{
  const char* src =
    "class Box\n"
    "  var v: U32 = 0\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(flag: Bool) =>\n"
    "    var x: Box iso = Box\n"
    "    repeat\n"
    "      None\n"
    "    until\n"
    "      if true then\n"
    "        let y: Box iso = consume x\n"
    "        let _ = consume y\n"
    "        let _ = flag and (x = Box; true)\n"
    "        break\n"
    "      else\n"
    "        true\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'x' is consumed when the loop exits");
}

TEST_F(VerifyTest, ShortCircuitConsumedLocalFieldCtorReceiverRejected)
{
  const char* src =
    "class Inner\n"
    "  new create() => None\n"
    "class Outer\n"
    "  var f: Inner = Inner\n"
    "  new iso create() => None\n"
    "class C\n"
    "  fun f(flag: Bool): Inner =>\n"
    "    var o: Outer iso = Outer\n"
    "    let sink = consume o\n"
    "    let _ = consume sink\n"
    "    flag and (o = Outer; true)\n"
    "    o.f.create()";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisTupleArgNestedAndIfTagAllowed)
{
  const char* src =
    "class C\n"
    "  var a: U32\n"
    "  new create(cond: Bool, other: C tag) =>\n"
    "    cond and (a = 1; true)\n"
    "    _take((U32(1), this))\n"
    "    let nested: (U32, (U32, C tag)) = (U32(1), (U32(2), this))\n"
    "    let branched: C tag = if cond then this else other end\n"
    "    let matched: C tag = match cond | true => this else other end\n"
    "    let _ = (nested, branched, matched)\n"
    "    a = 2\n"
    "  fun tag _take(p: (U32, C tag)) => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisIfRefRejected)
{
  const char* src =
    "class C\n"
    "  var a: U32\n"
    "  new create(cond: Bool, other: C ref) =>\n"
    "    cond and (a = 1; true)\n"
    "    let bad: C ref = if cond then this else other end\n"
    "    let _ = bad\n"
    "    a = 2";

  TEST_ERRORS_1(src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitPreLoopConsumeThisCompiles)
{
  const char* src =
    "class C\n"
    "  var v: U32 = 0\n"
    "  fun iso f(flag: Bool, cond: Bool) =>\n"
    "    let _ = consume this\n"
    "    while flag do\n"
    "      cond and true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitRepeatDeadCondDoesNotPolluteOuterTry)
{
  // The condition can consume k, but it can't run, so its error doesn't reach
  // the try's else clause.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(b: Bool) =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      repeat\n"
    "        k = K\n"
    "        error\n"
    "      until\n"
    "        let b1 = b and (Sink(consume k); true)\n"
    "        let b2 = b and (k = K; true)\n"
    "        if b then error end\n"
    "        true\n"
    "      end\n"
    "    else\n"
    "      let x: K tag = k\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisControlFlowAndTupleTagAllowed)
{
  const char* src =
    "class Bar\n"
    "type CPair is (C tag, U32)\n"
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool) =>\n"
    "    b and (a = 1; true)\n"
    "    while b do this end\n"
    "    repeat this until true end\n"
    "    let t1: C tag = while b do this else this end\n"
    "    let t2: C tag = while true do break this else this end\n"
    "    let t3: C tag = recover this.>noop() end\n"
    "    let rpair: (C tag, Bar iso) = recover (this.>noop(), Bar) end\n"
    "    let p1: (C tag, U32) = if b then (this, 1) else (this, 2) end\n"
    "    let p2: (C tag, U32) = (let k: U32 = 1; (this, k))\n"
    "    let p3: CPair = (this, 1)\n"
    "    let p4: ((C tag, U32) | None) = (this, 1)\n"
    "    _ = (this, U32(1))\n"
    "    let _ = (t1, t2, t3, consume rpair, p1, p2, p3, p4)\n"
    "    a = 2\n"
    "  fun tag noop() => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisTupleUnionRefRejected)
{
  const char* src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool) =>\n"
    "    b and (a = 1; true)\n"
    "    let bad: ((C tag, U32) | (C ref, String)) = (this, \"hi\")\n"
    "    let _ = bad\n"
    "    a = 2";

  TEST_ERRORS_1(src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisMultiThisTupleUnionRejected)
{
  const char* src =
    "class C\n"
    "  var s: String\n"
    "  new create(b: Bool) =>\n"
    "    b and (s = \"ok\"; true)\n"
    "    let pair: ((C tag, C ref) | (C ref, C tag)) = (this, this)\n"
    "    let _ = pair\n"
    "    s = \"done\"";

  TEST_ERRORS_2(src,
    "can't use 'this' before all fields are defined",
    "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisBreakInInnerLoopElseRejected)
{
  const char* src =
    "class C\n"
    "  var s: String\n"
    "  new create(b: Bool) =>\n"
    "    b and (s = \"ok\"; true)\n"
    "    let r: C ref =\n"
    "      while true do\n"
    "        while false do\n"
    "          None\n"
    "        else\n"
    "          break this\n"
    "        end\n"
    "        C.other()\n"
    "      else\n"
    "        C.other()\n"
    "      end\n"
    "    let _ = r\n"
    "    s = \"done\"\n"
    "  new other() => s = \"other\"";

  TEST_ERRORS_1(src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisRecoverPairAllowed)
{
  const char* src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool) =>\n"
    "    b and (a = 1; true)\n"
    "    let p1: (C tag, C tag) = recover (this.>noop(), this.>noop()) end\n"
    "    let p2: (C tag, C tag) = (this, recover this.>noop() end)\n"
    "    let _ = (p1, p2)\n"
    "    a = 2\n"
    "  fun tag noop() => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisCoercedTraitTupleUnionRejected)
{
  const char* src =
    "trait T\n"
    "  fun ref ping(): U32\n"
    "class C is T\n"
    "  var s: U32\n"
    "  new create(b: Bool) =>\n"
    "    b and (s = 1; true)\n"
    "    let pair:\n"
    "      (((T ref | U32), (T ref | U32))\n"
    "      | ((T tag | U32), (T ref | U32))\n"
    "      | ((T ref | U32), (T tag | U32))) = (this, this)\n"
    "    let _ = pair\n"
    "    s = 2\n"
    "  fun ref ping(): U32 => s";

  TEST_ERRORS_2(src,
    "can't use 'this' before all fields are defined",
    "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisNestedBreakTupleUnionRejected)
{
  const char* src =
    "class C\n"
    "  var s: String\n"
    "  new create(b1: Bool, b2: Bool) =>\n"
    "    b1 and (s = \"ok\"; true)\n"
    "    let pair: ((C tag, C ref) | (C ref, C tag)) = (\n"
    "      while true do\n"
    "        break (if b2 then break this else C.other() end)\n"
    "      else\n"
    "        C.other()\n"
    "      end,\n"
    "      while true do\n"
    "        break (if b2 then break this else C.other() end)\n"
    "      else\n"
    "        C.other()\n"
    "      end)\n"
    "    let _ = pair\n"
    "    s = \"done\"\n"
    "  new other() => s = \"other\"";

  TEST_ERRORS_2(src,
    "can't use 'this' before all fields are defined",
    "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisSiblingSeqAndIfTupleAllowed)
{
  const char* src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool, other: C ref) =>\n"
    "    b and (a = 1; true)\n"
    "    let p1: (C tag, (C tag, C ref)) =\n"
    "      (this, (let k: U32 = 1; (this, other)))\n"
    "    let p2: (C tag, (C tag, C ref)) =\n"
    "      (this, if b then (this, other) else (this, other) end)\n"
    "    let _ = (p1, p2)\n"
    "    a = 2";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisTupleBranchUnionBypassRejected)
{
  const char* src =
    "class C\n"
    "  var s: U32\n"
    "  new create(b1: Bool, b2: Bool) =>\n"
    "    b1 and (s = 1; true)\n"
    "    let bad: ((C tag, U32) | ((C ref | U32), U32)) =\n"
    "      (if b2 then this else U32(1) end, U32(2))\n"
    "    let _ = bad\n"
    "    s = 2";

  TEST_ERRORS_1(src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisRepeatUnreachedElseAndSeqInit)
{
  const char* src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool) =>\n"
    "    b and (a = 1; true)\n"
    "    let p1: (C tag, C tag) = (this, repeat this until true end)\n"
    "    let p2: (C tag, C ref) = (this, (a = 2; this))\n"
    "    let _ = (p1, p2)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisRepeatUnreachedCondition)
{
  // The match always jumps away, so the type of the loop is that of `this`, and
  // not of the break in the condition.
  const char* src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool, c: Bool) =>\n"
    "    b and (a = 1; true)\n"
    "    let p: (C tag, C tag) = (this,\n"
    "      repeat\n"
    "        match b\n"
    "        | true => break this\n"
    "        | false => a = 3; return\n"
    "        end\n"
    "      until\n"
    "        if c then break U8(1) else true end\n"
    "      end)\n"
    "    a = 2\n"
    "    let _ = p";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisTryThenUnreachedElse)
{
  // Nothing reaches the else None of the try, so its type is only that of
  // `this`.
  const char* src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool) =>\n"
    "    b and (a = 1; true)\n"
    "    let p: (C tag, C tag) = (this, try this then None end)\n"
    "    a = 2\n"
    "    let _ = p";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisBechainSiblingTupleRejected)
{
  const char* src =
    "actor A\n"
    "  var a: U32\n"
    "  new create(b: Bool) =>\n"
    "    b and (a = 1; true)\n"
    "    let pair: ((A tag, A ref) | (A ref, A tag)) =\n"
    "      (this, this.>ping())\n"
    "    let _ = pair\n"
    "    a = 2\n"
    "  be ping() => None";

  TEST_ERRORS_2(src,
    "can't use 'this' before all fields are defined",
    "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisSiblingExprFormsRejected)
{
  const char* src =
    "class Disposer\n"
    "  new ref create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  var a: U32\n"
    "  new create[A: Any #read](b: Bool, x: U32) =>\n"
    "    b and (a = 1; true)\n"
    "    let t_nested: (((C tag, U32), (C ref, U32))\n"
    "      | ((C ref, U32), (C tag, U32))) =\n"
    "      ((this, U32(1)), (this, U32(2)))\n"
    "    let t_if: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, if b then this else C.other() end)\n"
    "    let t_iftype: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, iftype A <: U32 then this else this end)\n"
    "    let t_match: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, match x | 0 => this else C.other() end)\n"
    "    let t_try: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, try error else this end)\n"
    "    let t_with: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, with d = Disposer do this end)\n"
    "    let t_repeat: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, repeat this until true end)\n"
    "    let t_while_body: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, while b do this else C.other() end)\n"
    "    let t_while_else: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, while b do C.other() else this end)\n"
    "    let t_seq: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, (let k: U32 = 1; this))\n"
    "    let t_chain: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, this.>noop())\n"
    "    let t_elem: ((C tag, C ref) | (C ref, C tag)) =\n"
    "      (this, (this, U32(1))._1)\n"
    "    let _ = (t_nested, t_if, t_iftype, t_match, t_try, t_with,\n"
    "      t_repeat, t_while_body, t_while_else, t_seq, t_chain, t_elem)\n"
    "    a = 2\n"
    "  new other() => a = 0\n"
    "  fun tag noop() => None";

  const char* msg = "can't use 'this' before all fields are defined";
  const char* errs[] = {
    msg, msg, msg, msg, msg, msg, msg, msg, msg, msg,
    msg, msg, msg, msg, msg, msg, msg, msg, msg, msg,
    msg, msg, msg, msg, msg, NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisTupleElemRefAllowed)
{
  const char* ok_src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool, other: C ref) =>\n"
    "    b and (a = 1; true)\n"
    "    let x: C tag = (this, U32(1))._1\n"
    "    let y: U32 = (this, U32(1))._2\n"
    "    (this, other)._2.touch()\n"
    "    ((this, other), U32(1))._1._2.touch()\n"
    "    (let k: U32 = 1; (this, other))._2.touch()\n"
    "    let _ = (x, y)\n"
    "    a = 2\n"
    "  fun ref touch() => a = 3";

  TEST_COMPILE(ok_src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisTupleElemRefRejected)
{
  const char* bad_src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool) =>\n"
    "    b and (a = 1; true)\n"
    "    let x: C ref = (this, U32(1))._1\n"
    "    let _ = x\n"
    "    a = 2";

  TEST_ERRORS_1(bad_src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisNestedTupleElemRefCallRejected)
{
  const char* bad_src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool, other: C ref) =>\n"
    "    b and (a = 1; true)\n"
    "    ((this, other), U32(1))._1._1.touch()\n"
    "    a = 2\n"
    "  fun ref touch() => a = 3";

  TEST_ERRORS_1(bad_src, "receiver type is not a subtype of target type");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisTupleElemRefUnionRejected)
{
  const char* bad_union_src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool, other: C ref) =>\n"
    "    b and (a = 1; true)\n"
    "    let x: C ref =\n"
    "      (if b then (this, other) else (other, this) end)._1\n"
    "    let _ = x\n"
    "    a = 2";

  TEST_ERRORS_2(bad_union_src,
    "can't use 'this' before all fields are defined",
    "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisConsumeAllowed)
{
  const char* ok_src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool) ? =>\n"
    "    b and (a = 1; true)\n"
    "    if b then\n"
    "      let x: C tag = consume this\n"
    "      let _ = x\n"
    "      error\n"
    "    end\n"
    "    a = 2";

  TEST_COMPILE(ok_src);
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisConsumeCapRejected)
{
  const char* bad_cap_src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool) ? =>\n"
    "    b and (a = 1; true)\n"
    "    if b then\n"
    "      consume ref this\n"
    "      error\n"
    "    end\n"
    "    a = 2";

  TEST_ERRORS_1(bad_cap_src, "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitIncompleteThisConsumeAssignRefRejected)
{
  const char* bad_assign_src =
    "class C\n"
    "  var a: U32\n"
    "  new create(b: Bool) ? =>\n"
    "    b and (a = 1; true)\n"
    "    if b then\n"
    "      let x: C ref = consume this\n"
    "      let _ = x\n"
    "      error\n"
    "    end\n"
    "    a = 2";

  TEST_ERRORS_1(bad_assign_src,
    "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignAndRhsOnlyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: U8\n"
    "    let b = c and (k = 1; true)";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignOrRhsOnlyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: U8\n"
    "    let b = c or (k = 1; false)";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignAndRhsAssignAndConsumeRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    let b = c and (k = K; Sink(consume k); true)";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignOrRhsAssignAndConsumeRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    let b = c or (k = K; Sink(consume k); false)";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignAndRhsAssignAndConsumeThenReadRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool, c2: Bool) =>\n"
    "    var k: K iso\n"
    "    let b1 = c and (k = K; Sink(consume k); true)\n"
    "    let b2 = c2 and (k = K; true)\n"
    "    let x: K tag = k";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignAndRhsAssignAndConsumeThenReassignCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso\n"
    "    let b = c and (k = K; Sink(consume k); true)\n"
    "    k = K";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignIfBranchAndConsumeElseAssignRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso\n"
    "    if c1 then\n"
    "      let b = c2 and (k = K; Sink(consume k); true)\n"
    "    else\n"
    "      k = K\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileOuterUninitConsumeAndRestoreRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool, c3: Bool) =>\n"
    "    var k: K iso\n"
    "    while c1 do\n"
    "      let b1 = c2 and (k = K; Sink(consume k); true)\n"
    "      let b2 = c3 and (k = K; true)\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignInnerIfBranchScopeRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    if c1 then\n"
    "      var k: U8\n"
    "      let b = c2 and (k = 1; true)\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignNestedAndRhsSubexprScopeRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    let b = c1 and (var k: U8; c2 and (k = 1; true))";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignDefaultArgScopeRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: Bool = (var k: U8; true and (k = 1; true))) => None";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignIfConditionVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    if var k: U8; c1 then\n"
    "      let b = c2 and (k = 1; true)\n"
    "    else\n"
    "      k = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignElseIfConditionVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    if c1 then\n"
    "      None\n"
    "    elseif var k: U8; c2 and (k = 1; true) then\n"
    "      None\n"
    "    else\n"
    "      k = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignWhileCondVarInCondRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while var k: U8; c and (k = 1; true) do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignWhileCondVarInBodyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    while var k: U8; c1 do\n"
    "      let b = c2 and (k = 1; true)\n"
    "    else\n"
    "      k = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignWhileCondVarInElseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    while var k: U8; c1 do\n"
    "      k = 1\n"
    "    else\n"
    "      let b = c2 and (k = 2; true)\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignWhileCondVarInValueBreakRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    while var k: U8; c1 do\n"
    "      if c2 then\n"
    "        let b = c1 and (k = 1; true)\n"
    "        break U8(0)\n"
    "      end\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    end\n"
    "    3";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignWhileCondVarBodyAndElseCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    let b = c and true\n"
    "    while var k: U8; c do\n"
    "      k = 1\n"
    "    else\n"
    "      k = 2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignNestedWhileCondVarsCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    let b = c1 and true\n"
    "    while var x: U8; "
    "(while var y: U8; c2 do y = 1 else y = 2 end; c1) do\n"
    "      x = 1\n"
    "    else\n"
    "      x = 2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignNestedWhileCondVarInnerRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    while var x: U8; "
    "(while var y: U8; c2 do "
    "let b = c1 and (y = 1; true) else y = 2 end; c1) do\n"
    "      x = 1\n"
    "    else\n"
    "      x = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable y is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignWhileCondInitVarWithBreakCompiles)
{
  const char* src =
    "class C\n"
    "  fun f1(c: Bool): String =>\n"
    "    let b = c and true\n"
    "    while if c then break end; var s: String = \"x\"; false do\n"
    "      s\n"
    "    else\n"
    "      \"fallback\"\n"
    "    end\n"
    "  fun f2(c: Bool): String =>\n"
    "    let b = c and true\n"
    "    while if c then break \"early\" end; var s: String = \"x\"; false do\n"
    "      s\n"
    "    else\n"
    "      s\n"
    "    end\n"
    "  fun f3(c: Bool): String =>\n"
    "    let b = c and true\n"
    "    while\n"
    "      var s: String = if c then break \"early\" else \"x\" end\n"
    "      false\n"
    "    do\n"
    "      s\n"
    "    else\n"
    "      s\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileCondUninitVarAfterBreakCompiles)
{
  const char* src =
    "class C\n"
    "  fun f1(c: Bool): String =>\n"
    "    let b = c and true\n"
    "    while if c then break end; var s: U8; s = 1; false do\n"
    "      \"a\"\n"
    "    else\n"
    "      s = 2\n"
    "      \"b\"\n"
    "    end\n"
    "  fun f2(c: Bool): String =>\n"
    "    let b = c and true\n"
    "    while if c then break \"early\" end; var s: U8; false do\n"
    "      s = 1\n"
    "      \"a\"\n"
    "    else\n"
    "      s = 2\n"
    "      \"b\"\n"
    "    end\n"
    "  fun f3(a: Bool, b: Bool): String =>\n"
    "    let t = a and true\n"
    "    while\n"
    "      if a then break \"early\" end\n"
    "      var s: U8\n"
    "      s = 1\n"
    "      if b then break \"late\" end\n"
    "      false\n"
    "    do\n"
    "      \"a\"\n"
    "    else\n"
    "      \"b\"\n"
    "    end\n"
    "  fun f4(a: Bool): String =>\n"
    "    let t = a and true\n"
    "    while if a then break \"early\" end; var s: U8; s = 1; false do\n"
    "      return \"a\"\n"
    "    else\n"
    "      return \"b\"\n"
    "    end\n"
    "  fun f5(a: Bool, b: Bool): U8 =>\n"
    "    let t = a and true\n"
    "    while if a then break 0 end; var s: U8; b do\n"
    "      if a then continue end\n"
    "      s = 1\n"
    "      1\n"
    "    else\n"
    "      s = 2\n"
    "      2\n"
    "    end\n"
    "  fun f6(a: Bool): U8 =>\n"
    "    let t = a and true\n"
    "    while\n"
    "      var s: U8\n"
    "      try if a then break 0 end then s = 1 end\n"
    "      s = 2\n"
    "      false\n"
    "    do\n"
    "      1\n"
    "    else\n"
    "      2\n"
    "    end\n"
    "  fun f7(a: Bool): U8 =>\n"
    "    let t = a and true\n"
    "    while var s: U8; a do\n"
    "      s = 1\n"
    "      1\n"
    "    else\n"
    "      return 2\n"
    "    end\n"
    "  fun f8(a: Bool): U8 =>\n"
    "    let t = a and true\n"
    "    while var s: U8; a do\n"
    "      return 1\n"
    "    else\n"
    "      s = 2\n"
    "      2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileCondUninitVarBeforeValuelessBreakRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, c2: Bool): String =>\n"
    "    while var s: U8; if c then break end; false do\n"
    "      s = 1\n"
    "      \"a\"\n"
    "    else\n"
    "      let b = c2 and (s = 2; true)\n"
    "      \"b\"\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable s is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileCondUninitVarBeforeValueBreakRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, c2: Bool): String =>\n"
    "    while var s: U8; (c2 and (s = 1; true)); "
    "if c then break \"early\" end; false do\n"
    "      return \"a\"\n"
    "    else\n"
    "      return \"b\"\n"
    "    end\n"
    "    \"c\"";

  TEST_ERRORS_1(src,
    "Local variable s is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileCondValuelessBreakShortCircuitElseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, c2: Bool): String =>\n"
    "    while var s: U8; (if c then break end); s = 2; false do\n"
    "      \"a\"\n"
    "    else\n"
    "      let _ = c2 and (s = 3; true)\n"
    "      \"b\"\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable s is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileCondValueBreakShortCircuitRhsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, c2: Bool): String =>\n"
    "    while var s: U8; "
    "(if c then let _ = c2 and (s = 1; true); break \"early\" end); "
    "s = 2; false do\n"
    "      \"a\"\n"
    "    else\n"
    "      \"b\"\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable s is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileBodyValueBreakShortCircuitRhsRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool, c3: Bool): U8 =>\n"
    "    while var k: U8; c1 do\n"
    "      if c2 then\n"
    "        let _ = c3 and (k = 1; true)\n"
    "        break 0\n"
    "      end\n"
    "      k = 2\n"
    "      1\n"
    "    else\n"
    "      k = 3\n"
    "      2\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileCondTryValueBreakShortCircuitThenRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    while\n"
    "      var k: U8\n"
    "      try\n"
    "        if c1 then break 0 end\n"
    "      then\n"
    "        let _ = c2 and (k = 1; true)\n"
    "      end\n"
    "      k = 2\n"
    "      false\n"
    "    do\n"
    "      1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileCondUninitVarAfterBreakReadInElseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, c2: Bool): U8 =>\n"
    "    while if c then break end; var s: U8; s = 1; false do\n"
    "      0\n"
    "    else\n"
    "      let b = c2 and (s = 2; true)\n"
    "      s\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchGuardVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(n: U8, c: Bool) =>\n"
    "    match n\n"
    "    | let v: U8 if var k: U8; c and (k = 1; true) =>\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignMatchGuardVarAssignedInBodyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(n: U8, c: Bool) =>\n"
    "    match n\n"
    "    | let v: U8 if var k: U8; c and (k = 1; true) =>\n"
    "      k = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchCaseBodyVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(n: U8, c: Bool) =>\n"
    "    match n\n"
    "    | 1 =>\n"
    "      var k: U8\n"
    "      let b = c and (k = 1; true)\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignRecoverBlockVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    recover\n"
    "      var k: U8\n"
    "      let b = c and (k = 1; true)\n"
    "      U8(0)\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignWithBlockVarRejected)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    with d = D do\n"
    "      var k: U8\n"
    "      let b = c and (k = 1; true)\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignRepeatBodyVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      var k: U8\n"
    "      let b = c and (k = 1; true)\n"
    "    until true end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignRepeatElseVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "    until true\n"
    "    else\n"
    "      var k: U8\n"
    "      let b = c and (k = 1; true)\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeadRepeatCondUnassignedVarCompiles)
{
  // Nothing runs the condition, so its variables aren't checked.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    repeat\n"
    "      break 0\n"
    "    until\n"
    "      var k: U8\n"
    "      c and (k = 1; true)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignContinueReachedRepeatCondUnassignedVarRejected)
{
  // A continue runs the condition.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      break 0\n"
    "    until\n"
    "      var k: U8\n"
    "      c and (k = 1; true)\n"
    "    else\n"
    "      1\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeadRepeatCondReadsBodyAssignedCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    repeat\n"
    "      k = 1\n"
    "      break 0\n"
    "    until\n"
    "      let x = k\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeadRepeatCondReadsShortCircuitVarRejected)
{
  // Nothing runs the condition, so the read in it isn't an error of its own.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    repeat\n"
    "      let b = c and (k = 1; true)\n"
    "      break 0\n"
    "    until\n"
    "      let x = k\n"
    "      true\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignContinueReachedRepeatCondReadsShortCircuitVarRejected)
{
  // A continue runs the condition.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    repeat\n"
    "      let b = c and (k = 1; true)\n"
    "      if c then continue end\n"
    "      break 0\n"
    "    until\n"
    "      let x = k\n"
    "      true\n"
    "    else\n"
    "      1\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignClassFieldInitVarRejected)
{
  const char* src =
    "class C\n"
    "  let f: Bool = (var k: U8; true and (k = 1; true))\n"
    "  new create() => None";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignObjectLiteralFieldInitVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    let o = object\n"
    "      let x: Bool = (var k: U8; c and (k = 1; true))\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignLambdaBodyVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    let g = {() =>\n"
    "      var k: U8\n"
    "      let b = c and (k = 1; true)\n"
    "    }\n"
    "    g()";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignAllJumpingIfUnassignedRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: U8\n"
    "    let b = c1 and (k = 1; true)\n"
    "    if c2 then return else return end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignAllJumpingIfAssignedBeforeCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: U8\n"
    "    k = 1\n"
    "    let b = c1 and true\n"
    "    if c2 then return else return end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignIfCondVarBothReturnRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    if var x: U8; c and (x = 1; true) then return 1 else return 2 end";

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignIfCondVarAssignedBothReturnCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    if var x: U8; x = 1; c and true then return 1 else return 2 end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignTryReturnThenAssignCompiles)
{
  const char* src =
    "class C\n"
    "  fun f1(c: Bool) =>\n"
    "    var k: U8\n"
    "    try\n"
    "      let b = c and (k = 1; true)\n"
    "      return\n"
    "    then\n"
    "      k = 2\n"
    "    end\n"
    "  fun f2(c: Bool) =>\n"
    "    var k: U8\n"
    "    try\n"
    "      if c then error end\n"
    "      let b = c and (k = 1; true)\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    then\n"
    "      k = 2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignTryReturnThenShortCircuitRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: U8\n"
    "    try\n"
    "      let b1 = c1 and (k = 1; true)\n"
    "      return\n"
    "    then\n"
    "      let b2 = c2 and (k = 2; true)\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignTryAllJumpingAssignedBeforeCompiles)
{
  const char* src =
    "class C\n"
    "  fun f1(c: Bool) =>\n"
    "    var k: U8\n"
    "    k = 1\n"
    "    let b = c and true\n"
    "    try\n"
    "      if c then return else error end\n"
    "    else\n"
    "      return\n"
    "    end\n"
    "  fun f2(c: Bool) =>\n"
    "    var k: U8\n"
    "    k = 1\n"
    "    let b = c and true\n"
    "    try\n"
    "      if c then return else error end\n"
    "    else\n"
    "      return\n"
    "    then\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignTryNormalExitThenAssignCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: U8\n"
    "    try\n"
    "      let b = c1 and (k = 1; true)\n"
    "    then\n"
    "      k = 2\n"
    "      if c2 then return end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignTryThenDeduplicatesError)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var y: U8\n"
    "    try\n"
    "      if c1 then return end\n"
    "      y = 1\n"
    "    then\n"
    "      var k: U8\n"
    "      let b = c2 and (k = 1; true)\n"
    "      y = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignEarlyReturnBranchThenAssignCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: U8\n"
    "    if c1 then\n"
    "      let b = c2 and (k = 1; true)\n"
    "      return\n"
    "    end\n"
    "    k = 2";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeclaredAfterTryReturnThenUnreachable)
{
  const char* src =
    "class C\n"
    "  fun f2(c: Bool) =>\n"
    "    let b = c and true\n"
    "    try\n"
    "      return\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "    var k: U8\n"
    "    k = 1";

  TEST_ERRORS_1(src, "unreachable code");
}
TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignTryReturnThenLeavesUnassignedRejected)
{
  // Every path that runs leaves the method with k unassigned.
  const char* src =
    "class C\n"
    "  fun f1(c: Bool) =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    try\n"
    "      return\n"
    "    then\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}


TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignTrailingCodeAfterTryReturnThenUnreachable)
{
  // Every path jumps away before the trailing code.
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    try\n"
    "      return\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "    if c then\n"
    "      var k: U8\n"
    "      let b = c and (k = 1; true)\n"
    "    end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhilePreDeclBreakWithJumpingBodyAndElseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(a: Bool, b: Bool): U8 =>\n"
    "    while\n"
    "      if b then break 0 end\n"
    "      var k: U8\n"
    "      let t = a and (k = 1; true)\n"
    "      false\n"
    "    do\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhilePostDeclAssignedBreakJumpingBodyElseCompiles)
{
  const char* src =
    "class C\n"
    "  fun f(a: Bool, b: Bool): U8 =>\n"
    "    let t = a and true\n"
    "    while\n"
    "      var k: U8\n"
    "      if b then k = 2; break 0 end\n"
    "      false\n"
    "    do\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignTryElseClauseVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    try\n"
    "      if c then error end\n"
    "      0\n"
    "    else\n"
    "      var k: U8\n"
    "      let b = c and (k = 1; true)\n"
    "      1\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignDeadTryThenCompileErrorCompiles)
{
  const char* src =
    "class C\n"
    "  fun f1(c: Bool) =>\n"
    "    ifdef \"nonexistent_flag_7804\" then\n"
    "      var k: U8\n"
    "      let b = c and true\n"
    "      try\n"
    "        if c then error end\n"
    "        ifdef \"nonexistent_flag_7804_a\" then\n"
    "          compile_error \"dead1\"\n"
    "        else\n"
    "          compile_error \"dead2\"\n"
    "        end\n"
    "      else\n"
    "        ifdef \"nonexistent_flag_7804_b\" then\n"
    "          compile_error \"dead3\"\n"
    "        else\n"
    "          compile_error \"dead4\"\n"
    "        end\n"
    "      then\n"
    "        k = 1\n"
    "      end\n"
    "    end\n"
    "  fun f2(c: Bool) =>\n"
    "    ifdef \"nonexistent_flag_7804\" then\n"
    "      var m: U8\n"
    "      m = 1\n"
    "      let b = c and true\n"
    "      try\n"
    "        if c then error end\n"
    "        ifdef \"nonexistent_flag_7804_a\" then\n"
    "          compile_error \"dead1\"\n"
    "        else\n"
    "          compile_error \"dead2\"\n"
    "        end\n"
    "      else\n"
    "        ifdef \"nonexistent_flag_7804_b\" then\n"
    "          compile_error \"dead3\"\n"
    "        else\n"
    "          compile_error \"dead4\"\n"
    "        end\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignDeadTryThenCompileErrorRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    ifdef \"nonexistent_flag_7804\" then\n"
    "      try\n"
    "        if c then error end\n"
    "        ifdef \"nonexistent_flag_7804_a\" then\n"
    "          compile_error \"dead1\"\n"
    "        else\n"
    "          compile_error \"dead2\"\n"
    "        end\n"
    "      else\n"
    "        ifdef \"nonexistent_flag_7804_b\" then\n"
    "          compile_error \"dead3\"\n"
    "        else\n"
    "          compile_error \"dead4\"\n"
    "        end\n"
    "      then\n"
    "        var k: U8\n"
    "        let b = c and (k = 1; true)\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchOperandVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(n: U8, c: Bool) =>\n"
    "    match var k: U8; c and (k = 1; true); n\n"
    "    | 1 => None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignAllJumpingMatchCompilesAndRejects)
{
  const char* ok_src =
    "class C\n"
    "  fun f(n: U8, c: Bool) =>\n"
    "    var k: U8\n"
    "    k = 1\n"
    "    let b = c and true\n"
    "    match n\n"
    "    | 1 => return\n"
    "    else return\n"
    "    end";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class C\n"
    "  fun f(n: U8, c: Bool) =>\n"
    "    var k: U8\n"
    "    let b = c and (k = 1; true)\n"
    "    match n\n"
    "    | 1 => return\n"
    "    else return\n"
    "    end";

  TEST_ERRORS_1(bad_src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignAllJumpingWhileCompilesAndRejects)
{
  const char* ok_src =
    "class C\n"
    "  fun f1(c: Bool) =>\n"
    "    var k: U8\n"
    "    k = 1\n"
    "    let b = c and true\n"
    "    while c do return else return end\n"
    "  fun f2(c: Bool) =>\n"
    "    while var k: U8; k = 1; c and true do return else return end";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while var k: U8; c and (k = 1; true) do return else return end";

  TEST_ERRORS_1(bad_src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignAllJumpingRepeatCompilesAndRejects)
{
  const char* ok_src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: U8\n"
    "    k = 1\n"
    "    let b = c and true\n"
    "    repeat return until true end";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: U8\n"
    "    let b = c and (k = 1; true)\n"
    "    repeat return until true end";

  TEST_ERRORS_1(bad_src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignPreLoopUndefinedConsumedCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso\n"
    "    let b = c1 and (k = K; Sink(consume k); true)\n"
    "    while c2 do\n"
    "      None\n"
    "    end\n"
    "    k = K";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignPreLoopUndefinedConsumedOnlyScopeError)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso\n"
    "    let b = c1 and (k = K; Sink(consume k); true)\n"
    "    while c2 do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignTupleInitVarWithBreakCompiles)
{
  const char* src =
    "class C\n"
    "  fun f1(c: Bool): (U8, U8) =>\n"
    "    let b = c and true\n"
    "    while\n"
    "      (var x: U8, var y: U8) = if c then break (0, 0) else (1, 2) end\n"
    "      false\n"
    "    do\n"
    "      (x, y)\n"
    "    else\n"
    "      (x, y)\n"
    "    end\n"
    "  fun f2(c: Bool): U8 =>\n"
    "    let b = c and true\n"
    "    while\n"
    "      (var x: U8) = if c then break 0 else 1 end\n"
    "      false\n"
    "    do\n"
    "      x\n"
    "    else\n"
    "      x\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignAllJumpingWithCompilesAndRejects)
{
  const char* ok_src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: U8\n"
    "    k = 1\n"
    "    let b = c and true\n"
    "    with d = D do\n"
    "      if c then return else return end\n"
    "    end";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: U8\n"
    "    let b = c and (k = 1; true)\n"
    "    with d = D do\n"
    "      if c then return else return end\n"
    "    end";

  TEST_ERRORS_1(bad_src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignTryNonReturnJumpThenAssignCompiles)
{
  const char* src =
    "class C\n"
    "  fun f1(c: Bool): U8 =>\n"
    "    while c do\n"
    "      var k: U8\n"
    "      try\n"
    "        if c then error end\n"
    "        let b = c and (k = 1; true)\n"
    "        break 0\n"
    "      else\n"
    "        break 1\n"
    "      then\n"
    "        k = 2\n"
    "      end\n"
    "    else\n"
    "      1\n"
    "    end\n"
    "  fun f2(c: Bool) ? =>\n"
    "    var k: U8\n"
    "    try\n"
    "      let b = c and (k = 1; true)\n"
    "      error\n"
    "    else\n"
    "      error\n"
    "    then\n"
    "      k = 2\n"
    "    end\n"
    "  fun f3(c: Bool) =>\n"
    "    while c do\n"
    "      var k: U8\n"
    "      try\n"
    "        if c then error end\n"
    "        let b = c and (k = 1; true)\n"
    "        break\n"
    "      else\n"
    "        break\n"
    "      then\n"
    "        k = 2\n"
    "      end\n"
    "    end\n"
    "  fun f4(c: Bool) =>\n"
    "    while c do\n"
    "      var k: U8\n"
    "      try\n"
    "        if c then error end\n"
    "        let b = c and (k = 1; true)\n"
    "        continue\n"
    "      else\n"
    "        continue\n"
    "      then\n"
    "        k = 2\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignRepeatContinueLiveCondCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool, c3: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      if c1 then continue end\n"
    "      let b1 = c2 and (Sink(consume k); true)\n"
    "      let b2 = c3 and (k = K; true)\n"
    "      return 0\n"
    "    until\n"
    "      let x: K tag = k\n"
    "      true\n"
    "    else\n"
    "      1\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignReportedVarSetGrowthDeduplicates)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var y: U8\n"
    "    try\n"
    "      if c1 then return end\n"
    "      y = 1\n"
    "    then\n"
    "      var a: U8\n"
    "      var b: U8\n"
    "      var d: U8\n"
    "      var e: U8\n"
    "      var g: U8\n"
    "      let t = c2 and (a = 1; b = 1; d = 1; e = 1; g = 1; true)\n"
    "      y = 2\n"
    "    end";

  const char* errs[] = {
    "Local variable",
    "Local variable",
    "Local variable",
    "Local variable",
    "Local variable",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignErrorTryElseAssignAfterErrorRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    try\n"
    "      if c then error end\n"
    "      k = 1\n"
    "      0\n"
    "    else\n"
    "      let b = c and (k = 2; true)\n"
    "      let x = k\n"
    "      k = 3\n"
    "      1\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignTryAllFiveJumpKindsPreAssignedCompiles)
{
  const char* src =
    "class C\n"
    "  fun f1(c: Bool) ? =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    try\n"
    "      k = 1\n"
    "      error\n"
    "    else\n"
    "      k = 2\n"
    "      error\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "  fun f2(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    try\n"
    "      if c then error end\n"
    "      k = 1\n"
    "      return 0\n"
    "    else\n"
    "      k = 2\n"
    "      return 1\n"
    "    then\n"
    "      let x = k\n"
    "    end\n"
    "  fun f3(c: Bool): U8 =>\n"
    "    while c do\n"
    "      var k: U8\n"
    "      let b = c and true\n"
    "      try\n"
    "        if c then error end\n"
    "        k = 1\n"
    "        break 0\n"
    "      else\n"
    "        k = 2\n"
    "        break 1\n"
    "      then\n"
    "        let x = k\n"
    "      end\n"
    "    else\n"
    "      2\n"
    "    end\n"
    "  fun f4(c: Bool) =>\n"
    "    while c do\n"
    "      var k: U8\n"
    "      let b = c and true\n"
    "      try\n"
    "        if c then error end\n"
    "        k = 1\n"
    "        break\n"
    "      else\n"
    "        k = 2\n"
    "        break\n"
    "      then\n"
    "        let x = k\n"
    "      end\n"
    "    end\n"
    "  fun f5(c: Bool) =>\n"
    "    while c do\n"
    "      var k: U8\n"
    "      let b = c and true\n"
    "      try\n"
    "        if c then error end\n"
    "        k = 1\n"
    "        continue\n"
    "      else\n"
    "        k = 2\n"
    "        continue\n"
    "      then\n"
    "        let x = k\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignErrorThroughInnerTryThenConsumedRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      try\n"
    "        if c1 then error end\n"
    "        return 0\n"
    "      else\n"
    "        error\n"
    "      then\n"
    "        let b1 = c1 and (Sink(consume k); true)\n"
    "        let b2 = c2 and (k = K; true)\n"
    "      end\n"
    "    else\n"
    "      let x: K tag = k\n"
    "      1\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeadValueBreakAndUnreachedElseRejected)
{
  // In f1 and f3 the outer else clause can't run either.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(c: Bool): U8 =>\n"
    "    var m: K iso = K\n"
    "    let b = c and true\n"
    "    let r: U8 = repeat\n"
    "      repeat None until true else break U8(0) end\n"
    "      return 1\n"
    "    until true\n"
    "    else\n"
    "      Sink(consume m)\n"
    "      2\n"
    "    end\n"
    "    let x: K tag = m\n"
    "    r\n"
    "  fun f3(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    repeat\n"
    "      k = 1\n"
    "      repeat None until true else break U8(0) end\n"
    "      return 1\n"
    "    until true\n"
    "    else\n"
    "      return 2\n"
    "    end\n"
    "    k\n"
    "  fun f4(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    repeat\n"
    "      k = 1\n"
    "      repeat None until true else break end\n"
    "      return 1\n"
    "    until true\n"
    "    else\n"
    "      k\n"
    "    end";

  const char* errs[] = {
    "unreachable code",
    "unreachable code",
    "unreachable code",
    "unreachable code",
    "unreachable code",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeadClauseDoesNotPolluteLivePathsCompiles)
{
  // The condition can't run, so its error doesn't reach the else clause.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    try\n"
    "      repeat\n"
    "        break\n"
    "      until\n"
    "        let b = c and (k = 1; true)\n"
    "        if c then error end\n"
    "        true\n"
    "      end\n"
    "      k = 2\n"
    "      if c then error end\n"
    "      0\n"
    "    else\n"
    "      k\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignTryMultiJumpMergeElseUndefRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 ? =>\n"
    "    var k: U8\n"
    "    try\n"
    "      if c then error end\n"
    "      k = 1\n"
    "      return 0\n"
    "    else\n"
    "      let b = c and (k = 2; true)\n"
    "      error\n"
    "    then\n"
    "      let y: U8 = 0\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignTryMultiJumpMergeReturnUndefRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 ? =>\n"
    "    var k: U8\n"
    "    try\n"
    "      if c then error end\n"
    "      let b = c and (k = 1; true)\n"
    "      return 0\n"
    "    else\n"
    "      k = 2\n"
    "      error\n"
    "    then\n"
    "      let y: U8 = 0\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}


TEST_F(VerifyTest, ShortCircuitDefiniteAssignTryThenSingleDiagnosticRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) ? =>\n"
    "    ifdef \"nonexistent_flag_7804\" then\n"
    "      var k: U8\n"
    "      try\n"
    "        if c then error end\n"
    "        ifdef \"nonexistent_flag_7804_a\" then\n"
    "          compile_error \"dead1\"\n"
    "        else\n"
    "          compile_error \"dead2\"\n"
    "        end\n"
    "      else\n"
    "        error\n"
    "      then\n"
    "        let b = c and (k = 1; true)\n"
    "        let x = k\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReturnThroughTryThenConsumedRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      if c1 then error end\n"
    "      return 0\n"
    "    else\n"
    "      let b1 = c1 and (Sink(consume k); true)\n"
    "      let b2 = c2 and (k = K; true)\n"
    "      return 1\n"
    "    then\n"
    "      let x: K tag = k\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignDeadRepeatCondAndElseRejected)
{
  const char* src =
    "class C\n"
    "  fun f2(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    repeat\n"
    "      k = 1\n"
    "      repeat None until true else break end\n"
    "    until true\n"
    "    else\n"
    "      let x = k\n"
    "      U8(1)\n"
    "    end\n"
    "    k\n"
    "  fun f3(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    if c then\n"
    "      repeat\n"
    "        k = 1\n"
    "        repeat None until true else break end\n"
    "        return 0\n"
    "      until true\n"
    "      else\n"
    "        let x = k\n"
    "        return 1\n"
    "      end\n"
    "    end\n"
    "    k = 2\n"
    "    k\n"
    "  fun f4(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    repeat\n"
    "      repeat None until true else continue end\n"
    "      k = 1\n"
    "      return 0\n"
    "    until\n"
    "      let x = k\n"
    "      true\n"
    "    else\n"
    "      k = 2\n"
    "      1\n"
    "    end";

  TEST_ERRORS_3(src,
    "unreachable code",
    "unreachable code",
    "unreachable code");
}
TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeadRepeatCondSingleDiagnosticRejected)
{
  // Nothing runs the condition, so the read in it isn't an error of its own.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    repeat\n"
    "      return 0\n"
    "    until\n"
    "      let b = c and (k = 1; true)\n"
    "      let x = k\n"
    "      true\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignContinueReachedRepeatCondSingleDiagnosticRejected)
{
  // A continue runs the condition.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      return 0\n"
    "    until\n"
    "      let b = c and (k = 1; true)\n"
    "      let x = k\n"
    "      true\n"
    "    else\n"
    "      1\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignDeadErrorReachesOuterElse)
{
  // The compile_error jumps away, so nothing runs the then clause or, after it,
  // the outer else.
  const char* rejected =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    ifdef \"never\" then\n"
    "      var k: U8\n"
    "      try\n"
    "        try\n"
    "          ifdef \"n\" then compile_error \"a\" else compile_error \"b\" end\n"
    "        then\n"
    "          if c then error end\n"
    "        end\n"
    "      else\n"
    "        k\n"
    "      end\n"
    "    else\n"
    "      1\n"
    "    end";

  TEST_ERRORS_1(rejected, "can't use an undefined variable in an expression");

  TearDown();
  SetUp();
  std::string assigned = rejected;
  assigned.replace(assigned.find("error end\n        end"), 5,
    "k = 1; error");
  TEST_COMPILE(assigned.c_str());
}

TEST_F(VerifyTest, ReturnInDeadRepeatConditionDoesntReachThenClause)
{
  // The body always breaks, so nothing runs the return, and x has a value on
  // every path to the then clause.
  const char* src =
    "primitive P\n"
    "  fun f() ? => error\n"
    "  fun g(c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      repeat\n"
    "        if c then x = 1; break else x = 2; break end\n"
    "      until\n"
    "        if c then return 0 end\n"
    "        true\n"
    "      end\n"
    "      P.f()?\n"
    "    then\n"
    "      let y: U8 = x\n"
    "    end\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConstructorReturnInDeadThenClauseCompiles)
{
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  new create(c: Bool) =>\n"
    "    ifdef \"never\" then\n"
    "      try\n"
    "        ifdef \"n\" then compile_error \"a\" else compile_error \"b\" end\n"
    "      then\n"
    "        if c then return end\n"
    "      end\n"
    "    end\n"
    "    x = 1";

  TEST_COMPILE(src);
}

// Each try clause here is walked again for the paths that can't run. Without
// a cache shared between those walks, the time to compile doubles with each
// level, so this depth would not finish.
TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignNestedDeadCleanupCacheLinearCompiles)
{
  // The compile_error jumps away, so nothing runs the return after it.
  std::string src =
    "class C\n"
    "  fun f(c: Bool) ? =>\n"
    "    ifdef \"never\" then\n"
    "    let t = c and true\n"
    "    while c do\n";
  const int depth = 40;

  for(int i = 0; i < depth; i++)
  {
    src +=
      "      try\n"
      "        if c then break None\n"
      "        elseif c then break\n"
      "        elseif c then continue\n"
      "        elseif c then error end\n"
      "        if c then\n"
      "          try\n"
      "            ifdef \"n\" then compile_error \"a\"\n"
      "            else compile_error \"b\" end\n"
      "          then\n"
      "            if c then return end\n"
      "          end\n"
      "        end\n"
      "      else\n"
      "        error\n"
      "      then\n";
  }

  src += "        None\n";

  for(int i = 0; i < depth; i++)
    src += "      end\n";

  src += "    end\n    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignConstructorDeadReturnThroughTryThenCompiles)
{
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then error end\n"
    "      repeat\n"
    "        break\n"
    "      until\n"
    "        let b = c and (x = 1; true)\n"
    "        if c then return end\n"
    "        true\n"
    "      end\n"
    "      x = 2\n"
    "      return\n"
    "    else\n"
    "      x = 3\n"
    "    then\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignUnreachedRepeatCondJumpsRejected)
{
  // In each function the else clauses of both loops can't run.
  const char* src =
    "class C\n"
    "  fun f1(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    repeat\n"
    "      repeat None until true else\n"
    "        k = 1\n"
    "        break U8(0)\n"
    "      end\n"
    "      return 0\n"
    "    until\n"
    "      if c then break U8(1) end\n"
    "      true\n"
    "    else\n"
    "      U8(0)\n"
    "    end\n"
    "    k\n"
    "  fun f2(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    repeat\n"
    "      repeat None until true else\n"
    "        k = 1\n"
    "        break U8(0)\n"
    "      end\n"
    "      return 0\n"
    "    until\n"
    "      if c then break end\n"
    "      true\n"
    "    else\n"
    "      U8(0)\n"
    "    end\n"
    "    k\n"
    "  fun f3(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b = c and true\n"
    "    repeat\n"
    "      repeat None until true else\n"
    "        k = 1\n"
    "        break U8(0)\n"
    "      end\n"
    "      return 0\n"
    "    until\n"
    "      if c then continue end\n"
    "      true\n"
    "    else\n"
    "      U8(0)\n"
    "    end\n"
    "    k";

  const char* errs[] = {
    "unreachable code",
    "unreachable code",
    "unreachable code",
    "unreachable code",
    "unreachable code",
    "unreachable code",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignNoThenTryAndWithInRepeatBodyCompiles)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f1(a: Bool, b: Bool, c: Bool, x: U8) =>\n"
    "    let dummy = a and b\n"
    "    repeat\n"
    "      try\n"
    "        if c then error end\n"
    "        let z: U8 = consume x\n"
    "        return\n"
    "      else\n"
    "        return\n"
    "      end\n"
    "    until\n"
    "      let u: U8 = x\n"
    "      true\n"
    "    end\n"
    "  fun f2(a: Bool, b: Bool, c: Bool, x: U8) =>\n"
    "    let dummy = a and b\n"
    "    repeat\n"
    "      with d = D do\n"
    "        if c then\n"
    "          let z: U8 = consume x\n"
    "          return\n"
    "        else\n"
    "          return\n"
    "        end\n"
    "      end\n"
    "    until\n"
    "      let u: U8 = x\n"
    "      true\n"
    "    end\n"
    "  fun f3(a: Bool, b: Bool, c: Bool, x: U8) ? =>\n"
    "    let dummy = a and b\n"
    "    repeat\n"
    "      with d = D do\n"
    "        if c then\n"
    "          let z: U8 = consume x\n"
    "          error\n"
    "        else\n"
    "          error\n"
    "        end\n"
    "      end\n"
    "    until\n"
    "      let u: U8 = x\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileCondJumpVsBodyConsumeCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(c1: Bool, c2: Bool, c3: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while\n"
    "      if c1 then break U8(0)\n"
    "      elseif c2 then break\n"
    "      elseif c3 then continue end\n"
    "      k = K\n"
    "      c1 and true\n"
    "    do\n"
    "      let x: K tag = k\n"
    "      U8(1)\n"
    "    else\n"
    "      U8(2)\n"
    "    end\n"
    "  fun f2(c1: Bool, c2: Bool, c3: Bool): U8 =>\n"
    "    while\n"
    "      var k: U8 = 1\n"
    "      if c1 then\n"
    "        let z: U8 = consume k\n"
    "        break U8(0)\n"
    "      elseif c2 then\n"
    "        let z: U8 = consume k\n"
    "        break\n"
    "      elseif c3 then\n"
    "        let z: U8 = consume k\n"
    "        continue\n"
    "      end\n"
    "      c1 and true\n"
    "    do\n"
    "      U8(1)\n"
    "    else\n"
    "      U8(2)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileBodyConsumesCondVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    while\n"
    "      var k: U8 = 1\n"
    "      d\n"
    "    do\n"
    "      let z: U8 = consume k\n"
    "      let b = c and ((k = 2); true)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileCondContinueConsumesOuterVarRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool, c3: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while\n"
    "      k = K\n"
    "      if c3 then\n"
    "        let b1 = c1 and (Sink(consume k); true)\n"
    "        let b2 = c2 and (k = K; true)\n"
    "        continue\n"
    "      end\n"
    "      c1\n"
    "    do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignExplicitNoneCreateAndQualifiedNoneThenCompiles)
{
  const char* src =
    "use b = \"builtin\"\n"
    "class C\n"
    "  fun f1(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let t = c and true\n"
    "    try\n"
    "      if c then error end\n"
    "      k = 1\n"
    "      return 0\n"
    "    else\n"
    "      k = 2\n"
    "      return 1\n"
    "    then\n"
    "      None.create()\n"
    "    end\n"
    "  fun f2(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let t = c and true\n"
    "    try\n"
    "      if c then error end\n"
    "      k = 1\n"
    "      return 0\n"
    "    else\n"
    "      k = 2\n"
    "      return 1\n"
    "    then\n"
    "      b.None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignIncompleteThisInIfdefCompilesAndRejects)
{
  const char* ok_src =
    "class C\n"
    "  var x: U8\n"
    "  new create(b: Bool) =>\n"
    "    let _ = b and (x = 1; true)\n"
    "    let t: C tag = ifdef debug then this else this end\n"
    "    x = 2";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class C\n"
    "  var x: U8\n"
    "  new create(b: Bool) =>\n"
    "    let _ = b and (x = 1; true)\n"
    "    let r: C ref = ifdef debug then this else this end\n"
    "    x = 2";

  TEST_ERRORS_2(bad_src,
    "can't use 'this' before all fields are defined",
    "can't use 'this' before all fields are defined");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatCondContinueConsumedRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      if c1 then continue end\n"
    "      return\n"
    "    until\n"
    "      if c1 then\n"
    "        Sink(consume k)\n"
    "        let b = c2 or (k = K; true)\n"
    "        continue\n"
    "      end\n"
    "      true\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatCondContinuePreLoopConsumedReassignedRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      k = K\n"
    "      if c1 then continue end\n"
    "      return\n"
    "    until\n"
    "      if c1 then\n"
    "        Sink(consume k)\n"
    "        let b = c2 and (k = K; true)\n"
    "        continue\n"
    "      end\n"
    "      Sink(consume k)\n"
    "      k = K\n"
    "      true\n"
    "    else\n"
    "      k = K\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileBodyContinueConsumesCondVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    while var k: U8 = 1; d do\n"
    "      if c then\n"
    "        let z: U8 = consume k\n"
    "        let b = d and ((k = 2); true)\n"
    "        continue\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileBodyBreakConsumesCondVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    while var k: U8 = 1; d do\n"
    "      if c then\n"
    "        let z: U8 = consume k\n"
    "        let b = d and ((k = 2); true)\n"
    "        break\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileBodyBreakValConsumesCondVarRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool): U8 =>\n"
    "    while var k: U8 = 1; d do\n"
    "      if c then\n"
    "        let z: U8 = consume k\n"
    "        let b = d and ((k = 2); true)\n"
    "        break U8(0)\n"
    "      end\n"
    "      U8(1)\n"
    "    else\n"
    "      U8(2)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeadRepeatCondNormalExitConsumedCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      return 0\n"
    "    until\n"
    "      let b1 = c1 and (Sink(consume k); true)\n"
    "      let b2 = c2 and (k = K; true)\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignUnreachedRepeatCondAbsorbedBreakConsumedCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      return 0\n"
    "    until\n"
    "      if c1 then\n"
    "        let b1 = c1 and (Sink(consume k); true)\n"
    "        let b2 = c2 and (k = K; true)\n"
    "        break U8(1)\n"
    "      end\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignUnreachedRepeatCondAbsorbedContinueConsumedCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      return 0\n"
    "    until\n"
    "      if c1 then\n"
    "        let b1 = c1 and (Sink(consume k); true)\n"
    "        let b2 = c2 and (k = K; true)\n"
    "        continue\n"
    "      end\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignUnreachedRepeatCondAbsorbedBreakNoValCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      return 0\n"
    "    until\n"
    "      if c1 then\n"
    "        let b1 = c1 and (Sink(consume k); true)\n"
    "        let b2 = c2 and (k = K; true)\n"
    "        break\n"
    "      end\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignDeadWhileCondJumpsRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(c1: Bool, c2: Bool): U8 =>\n"
    "    while\n"
    "      var k: K iso = K\n"
    "      repeat None until true else\n"
    "        let b1 = c1 and (Sink(consume k); true)\n"
    "        let b2 = c2 and (k = K; true)\n"
    "        continue\n"
    "      end\n"
    "      c1\n"
    "    do\n"
    "      U8(1)\n"
    "    else\n"
    "      U8(2)\n"
    "    end";

  TEST_ERRORS_1(src, "unreachable code");
}
TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWhileBodyLiveConsumesRestoredOuterRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while k = K; c1 do\n"
    "      let b1 = c1 and (Sink(consume k); true)\n"
    "      let b2 = c2 and (k = K; true)\n"
    "      U8(1)\n"
    "    else\n"
    "      U8(2)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatDirectBreakSingleDiagnosticRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      let b1 = c1 and (Sink(consume k); true)\n"
    "      let b2 = c2 and (k = K; true)\n"
    "      break U8(0)\n"
    "    until true\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatBodyFallthroughCondContinueConsumedRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      k = K\n"
    "    until\n"
    "      if c1 then\n"
    "        Sink(consume k)\n"
    "        let b = c2 and (k = K; true)\n"
    "        continue\n"
    "      end\n"
    "      true\n"
    "    else\n"
    "      k = K\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatCondBreakAndNormalConsumedRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      k = K\n"
    "    until\n"
    "      if c1 then\n"
    "        Sink(consume k)\n"
    "        let b = c2 and (k = K; true)\n"
    "        break\n"
    "      end\n"
    "      true\n"
    "    else\n"
    "      k = K\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatContinueCondNormalConsumedRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      k = K\n"
    "      continue\n"
    "    until\n"
    "      Sink(consume k)\n"
    "      let b = c2 and (k = K; true)\n"
    "      true\n"
    "    else\n"
    "      k = K\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWithTopLevelConsumeInRepeatBodyCompiles)
{
  // Nothing runs the condition, so its variables aren't checked.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      with d = D do\n"
    "        Sink(consume k)\n"
    "        let b = c and (k = K; true)\n"
    "        return\n"
    "      end\n"
    "    until\n"
    "      let x: K tag = k\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWithTopLevelConsumeInRepeatBodyWithContinueRejected)
{
  // A continue runs the condition.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      with d = D do\n"
    "        Sink(consume k)\n"
    "        let b = c and (k = K; true)\n"
    "        if c then continue else return end\n"
    "      end\n"
    "    until\n"
    "      let x: K tag = k\n"
    "      true\n"
    "    end";

  TEST_ERRORS_2(src,
    "identifier 'k' is consumed when the loop exits",
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatCondOnlyContinueReachesLiveElseRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso = K\n"
    "    var first: Bool = true\n"
    "    repeat\n"
    "      None\n"
    "    until\n"
    "      if first then\n"
    "        first = false\n"
    "        continue\n"
    "      end\n"
    "      true\n"
    "    else\n"
    "      let _ = c1 and (Sink(consume k); true)\n"
    "      let _ = c2 and (k = K; true)\n"
    "    end\n"
    "    let x: K tag = k";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatBodyAndCondContinueMergesElseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c1: Bool, c2: Bool, c3: Bool): U8 =>\n"
    "    var k: U8\n"
    "    var first: Bool = true\n"
    "    repeat\n"
    "      if c1 then\n"
    "        k = 1\n"
    "        continue\n"
    "      end\n"
    "      let _ = c2 and (k = 2; true)\n"
    "    until\n"
    "      if first then\n"
    "        first = false\n"
    "        continue\n"
    "      end\n"
    "      true\n"
    "    else\n"
    "      let _ = c3 and (k = 4; true)\n"
    "      return k\n"
    "    end\n"
    "    k = 5\n"
    "    k";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatBodyConsumeRestoredInCondRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      let b1 = c1 and (Sink(consume k); true)\n"
    "      let b2 = c2 and (k = K; true)\n"
    "    until\n"
    "      k = K\n"
    "      true\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWithPreJumpDefinitionCompilesAndRejects)
{
  const char* ok_src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f1(b: Bool): U32 ? =>\n"
    "    var x: U32\n"
    "    let _ = b and true\n"
    "    with d = D do\n"
    "      x = 1\n"
    "      error\n"
    "    end\n"
    "  fun f2(b: Bool): U32 =>\n"
    "    var x: U32\n"
    "    let _ = b and true\n"
    "    with d = D do\n"
    "      x = 1\n"
    "      if b then return x else return x end\n"
    "    end";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f(b: Bool): U32 ? =>\n"
    "    var x: U32\n"
    "    with d = D do\n"
    "      let _ = b and (x = 1; true)\n"
    "      error\n"
    "    end";

  TEST_ERRORS_1(bad_src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatBodyPreRestoreJumpIsolatedFromCondCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(c1: Bool, c2: Bool): (U8 | None) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    let _ = c1 and true\n"
    "    let r: (U8 | None) =\n"
    "      repeat\n"
    "        if c1 then break U8(0) end\n"
    "        if c2 then break end\n"
    "        k = K\n"
    "        None\n"
    "      until\n"
    "        true\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    k = K\n"
    "    r\n"
    "  fun f2(c1: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    let _ = c1 and true\n"
    "    repeat\n"
    "      if c1 then continue end\n"
    "      k = K\n"
    "      None\n"
    "    until\n"
    "      true\n"
    "    end\n"
    "    k = K";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatCondBreakValueConsumesBodyRestoredRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): (U8 | None) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      k = K\n"
    "      None\n"
    "    until\n"
    "      if c1 then\n"
    "        Sink(consume k)\n"
    "        let b = c2 and (k = K; true)\n"
    "        break U8(0)\n"
    "      end\n"
    "      true\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'k' is consumed when the loop exits");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWithCompileErrorPreJumpDefinitionCompiles)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f(b: Bool): U32 =>\n"
    "    var x: U32\n"
    "    let _ = b and true\n"
    "    with d = D do\n"
    "      x = 1\n"
    "      ifdef \"never_a\" then\n"
    "        compile_error \"a\"\n"
    "      else\n"
    "        compile_error \"b\"\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWithCompileErrorTopLevelConsumeInRepeatCompiles)
{
  // Nothing runs the condition, so its variables aren't checked.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      with d = D do\n"
    "        Sink(consume k)\n"
    "        let b = c and (k = K; true)\n"
    "        ifdef \"never_a\" then\n"
    "          compile_error \"a\"\n"
    "        else\n"
    "          compile_error \"b\"\n"
    "        end\n"
    "      end\n"
    "    until\n"
    "      let x: K tag = k\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignWithCompileErrorTopLevelConsumeInRepeatWithContinueRejected)
{
  // A continue runs the condition.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      with d = D do\n"
    "        Sink(consume k)\n"
    "        let b = c and (k = K; true)\n"
    "        if c then continue end\n"
    "        ifdef \"never_a\" then\n"
    "          compile_error \"a\"\n"
    "        else\n"
    "          compile_error \"b\"\n"
    "        end\n"
    "      end\n"
    "    until\n"
    "      let x: K tag = k\n"
    "      true\n"
    "    end";

  TEST_ERRORS_2(src,
    "identifier 'k' is consumed when the loop exits",
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeadRepeatCondNormalConsumesBodyRestoredCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      k = K\n"
    "      return\n"
    "    until\n"
    "      Sink(consume k)\n"
    "      let b = c and (k = K; true)\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeadRepeatCondAbsorbedBreakConsumesRestoredCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): (U8 | None) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      k = K\n"
    "      return None\n"
    "    until\n"
    "      if c1 then\n"
    "        Sink(consume k)\n"
    "        let b = c2 and (k = K; true)\n"
    "        break U8(0)\n"
    "      end\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignUnreachedRepeatCondAbsorbedBreakPreLoopCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c1: Bool, c2: Bool): U8 =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      let b1 = c1 and (Sink(consume k); true)\n"
    "      let b2 = c2 and (k = K; true)\n"
    "      return 0\n"
    "    until\n"
    "      if c1 then break U8(1) end\n"
    "      k = K\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchGuardOrAssignInBodyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; c or ((k = 1); true) =>\n"
    "      k = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchGuardAndAssignConsumeRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: K iso\n"
    "      c and ((k = K); Sink(consume k); true) =>\n"
    "      k = K\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignMatchGuardAndAssignJumpingBodyRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; c and ((k = 1); true) =>\n"
    "      k = 2\n"
    "      return k\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchGuardOnlyCaseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | if var k: U8; c and ((k = 1); true) =>\n"
    "      k = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignMatchGuardSharedBodyFirstCaseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | 1 if var k: U8; c and ((k = 1); true)\n"
    "    | 2 if var k: U8 = 0; true =>\n"
    "      k = 2\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignMatchGuardAndBodyBothUnassignedReported)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; c and ((k = 1); true) =>\n"
    "      k = 2\n"
    "      var b: U8\n"
    "      let d = c and ((b = 1); true)\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_2(src,
    "Local variable k is not assigned a value in all code paths",
    "Local variable b is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchGuardMultipleVarsBothReported)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var a: U8; var b: U8\n"
    "      c and ((a = 1); (b = 2); true) =>\n"
    "      a = 3\n"
    "      b = 4\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_2(src,
    "is not assigned a value in all code paths",
    "is not assigned a value in all code paths");

  bool saw_a = false;
  bool saw_b = false;

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
  {
    if(strstr(e->msg, "Local variable a ") != NULL)
      saw_a = true;
    else if(strstr(e->msg, "Local variable b ") != NULL)
      saw_b = true;
  }

  ASSERT_TRUE(saw_a);
  ASSERT_TRUE(saw_b);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignMatchGuardMultipleVarsOnlyUnassignedReported)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var a: U8; var b: U8; a = 1\n"
    "      c and ((b = 2); true) =>\n"
    "      b = 3\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable b is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchGuardReadInBodySingleError)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; c and ((k = 1); true) =>\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchGuardInWhileCondRejected)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    while\n"
    "      match x\n"
    "      | let v: U8 if var k: U8; c and ((k = 1); true) =>\n"
    "        k = 2\n"
    "        false\n"
    "      else\n"
    "        false\n"
    "      end\n"
    "    do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable k is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchGuardValidAssignmentsCompile)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(x: U8, c: Bool): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; k = 1; c and true =>\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f2(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: K iso; k = K\n"
    "      c and (Sink(consume k); true) =>\n"
    "      k = K\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun f3(x: U8, c: Bool, b: Bool): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8\n"
    "      if c then return 0 else (b and true); k = 1; true end =>\n"
    "      k\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f4(x: U8, c: Bool) =>\n"
    "    while\n"
    "      match x\n"
    "      | let v: U8 if var k: U8; k = 1; c and true =>\n"
    "        k = 2\n"
    "        false\n"
    "      else\n"
    "        false\n"
    "      end\n"
    "    do\n"
    "      None\n"
    "    end\n"
    "  fun f5(x: U8, c: Bool): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if c and true =>\n"
    "      var b: U8\n"
    "      b = 1\n"
    "      b\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f6(x: U8, c: Bool): U8 =>\n"
    "    var outer: U8\n"
    "    match x\n"
    "    | let v: U8 if c and ((outer = 1); true) =>\n"
    "      outer = 2\n"
    "      outer\n"
    "    else\n"
    "      outer = 3\n"
    "      outer\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitJumpingScopeUninitVarAssignedOnAllPathsCompiles)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun err_fn() ? => error\n"
    "  fun f1(b: Bool, c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    if b and c then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f2(b: Bool, c: Bool): U8 =>\n"
    "    if var x: U8; b and c then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f3(b: Bool, c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    let t = b and c\n"
    "    try\n"
    "      if t then error end\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "  fun f4(b: Bool, c: Bool) =>\n"
    "    var x: U8\n"
    "    if b and c then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      x = 2\n"
    "      return\n"
    "    end\n"
    "  fun f5(a: Bool, b: Bool): U8 =>\n"
    "    if var x: U8; a and true then\n"
    "      x = 1\n"
    "      return x\n"
    "    elseif var y: U8; b and true then\n"
    "      x = 2\n"
    "      y = 2\n"
    "      return x + y\n"
    "    else\n"
    "      x = 3\n"
    "      y = 3\n"
    "      return x + y\n"
    "    end\n"
    "  fun f6(v: U8, b: Bool): U8 =>\n"
    "    match v\n"
    "    | 1 =>\n"
    "      var x: U8\n"
    "      if b and true then\n"
    "        x = 1\n"
    "        return x\n"
    "      else\n"
    "        x = 2\n"
    "        return x\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f7(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    let t = b and true\n"
    "    try\n"
    "      if t then error end\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    then\n"
    "      x = 3\n"
    "    end\n"
    "  fun f8(b: Bool): U8 ? =>\n"
    "    var x: U8\n"
    "    let t = b and true\n"
    "    try\n"
    "      error\n"
    "    else\n"
    "      error\n"
    "    then\n"
    "      x = 1\n"
    "    end\n"
    "  fun f9(a: Bool, v: (U8 | String)): U8 ? =>\n"
    "    let t = a and true\n"
    "    var x: U8\n"
    "    err_fn()?\n"
    "    let n = v as U8\n"
    "    x = n\n"
    "    if t then return x else return x end\n"
    "  fun f10(a: Bool, v: (U8 | String)): U8 ? =>\n"
    "    let t = a and true\n"
    "    var x: U8\n"
    "    try\n"
    "      error\n"
    "    else\n"
    "      err_fn()?\n"
    "      let n = v as U8\n"
    "      x = n\n"
    "      error\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "  fun f11(b: Bool): U8 =>\n"
    "    let t = b and true\n"
    "    var x: U8\n"
    "    repeat\n"
    "      x = 1\n"
    "      return x\n"
    "    until\n"
    "      if t then return 0 else true end\n"
    "    end\n"
    "  fun f12(b: Bool): U8 =>\n"
    "    while\n"
    "      if b and true then return 0 end\n"
    "      if b then break 0 end\n"
    "      var x: U8\n"
    "      if b then break end\n"
    "      if b then continue end\n"
    "      true\n"
    "    do\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f13(b: Bool): U8 =>\n"
    "    while b and true do\n"
    "      if b then continue end\n"
    "      try if b then break end then None end\n"
    "      var x: U8\n"
    "      if b then\n"
    "        x = 1\n"
    "        break x\n"
    "      else\n"
    "        x = 2\n"
    "        continue\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f14(b: Bool): U8 ? =>\n"
    "    let t = b and true\n"
    "    var x: U8\n"
    "    with d = D do\n"
    "      err_fn()?\n"
    "      x = 1\n"
    "      if t then error else return x end\n"
    "    end\n"
    "  fun f15(b: Bool): U8 =>\n"
    "    let t = b and true\n"
    "    var x: U8\n"
    "    try\n"
    "      with d = D do\n"
    "        if t then error end\n"
    "        x = 1\n"
    "        return x\n"
    "      end\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f16(b: Bool): U8 =>\n"
    "    while var x: U8; b and true do\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f17(b: Bool): U8 =>\n"
    "    while var x: U8; b and true do\n"
    "      x = 1\n"
    "      break x\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "  fun f18(a: Bool, b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    while b and true do\n"
    "      if a then break else continue end\n"
    "    end\n"
    "    x = 1\n"
    "    if a then return x else return x end\n"
    "  fun f19(a: Bool, b: Bool) =>\n"
    "    while b and true do\n"
    "      var x: U8\n"
    "      try\n"
    "        if b then error end\n"
    "        if a then break else continue end\n"
    "      else\n"
    "        return\n"
    "      then\n"
    "        x = 1\n"
    "      end\n"
    "    end\n"
    "  fun f20(b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    let _ = b and true\n"
    "    try\n"
    "      try\n"
    "        if b then error end\n"
    "        return 1\n"
    "      else\n"
    "        if b then error end\n"
    "        return 2\n"
    "      then\n"
    "        let _: U8 = 0\n"
    "      end\n"
    "    else\n"
    "      return 3\n"
    "    then\n"
    "      x = 4\n"
    "    end\n"
    "  fun f21(b: Bool): U8 =>\n"
    "    let _ = b and true\n"
    "    try\n"
    "      var x: U8\n"
    "      if b then\n"
    "        x = 1\n"
    "        error\n"
    "      else\n"
    "        x = 2\n"
    "        error\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f24(b: Bool): U8 =>\n"
    "    let _ = b and true\n"
    "    var x: U8\n"
    "    try\n"
    "      if b then x = 3; error end\n"
    "      repeat\n"
    "        x = 1\n"
    "        return x\n"
    "      until true end\n"
    "    else\n"
    "      return 0\n"
    "    end\n"
    "  fun f25(b: Bool): U8 =>\n"
    "    let _ = b and true\n"
    "    var x: U8\n"
    "    ifdef debug then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      compile_error \"nope\"\n"
    "    end\n"
    "  fun f26[T: Any #read](b: Bool): U8 =>\n"
    "    let _ = b and true\n"
    "    var x: U8\n"
    "    iftype T <: U8 then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f27(v: U8, b: Bool): U8 =>\n"
    "    let _ = b and true\n"
    "    var x: U8\n"
    "    match v\n"
    "    | 1 =>\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f28(b: Bool) =>\n"
    "    let _ = b and true\n"
    "    repeat\n"
    "      var x: U8\n"
    "      if b then\n"
    "        x = 1\n"
    "        continue\n"
    "      else\n"
    "        x = 2\n"
    "        return\n"
    "      end\n"
    "    until true\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun f32(b: Bool): U8 =>\n"
    "    while\n"
    "      if b and true then break end\n"
    "      var x: U8\n"
    "      x = 1\n"
    "      true\n"
    "    do\n"
    "      return x\n"
    "    else\n"
    "      x = 2\n"
    "      return x\n"
    "    end\n"
    "  fun f34(b: Bool) =>\n"
    "    let _ = b and true\n"
    "    var k: K iso\n"
    "    if b then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      return\n"
    "    else\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      return\n"
    "    end\n"
    "  fun f35(b: Bool) =>\n"
    "    let _ = b and true\n"
    "    var k: K iso\n"
    "    try\n"
    "      if b then error end\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    then\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end\n"
    "  fun f36(b: Bool): U8 =>\n"
    "    let _ = b and true\n"
    "    var x: U8\n"
    "    try\n"
    "      try\n"
    "        if b then error end\n"
    "        return 1\n"
    "      else\n"
    "        return 2\n"
    "      then\n"
    "        if b then error end\n"
    "        x = 3\n"
    "      end\n"
    "    else\n"
    "      x = 4\n"
    "      return x\n"
    "    end\n"
    "actor ActorJumping\n"
    "  let f: U8\n"
    "  new create(b: Bool) =>\n"
    "    let _ = b and true\n"
    "    var x: U8\n"
    "    f = 1\n"
    "    if b then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      x = 2\n"
    "      return\n"
    "    end\n"
    "  be msg(b: Bool) =>\n"
    "    let _ = b and true\n"
    "    var x: U8\n"
    "    if b then\n"
    "      x = 1\n"
    "      return\n"
    "    else\n"
    "      x = 2\n"
    "      return\n"
    "    end\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitAllJumpingWithAndTryPropagationCompiles)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(b: Bool) =>\n"
    "    let _ = b and true\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    with d = D do\n"
    "      k = K\n"
    "      if b then return else return end\n"
    "    end\n"
    "  fun f2(b: Bool) =>\n"
    "    let _ = b and true\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    if (if b then k = K; true else false end) then\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    end\n"
    "  fun f3(b: Bool) =>\n"
    "    let _ = b and true\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      try\n"
    "        if b then error end\n"
    "        return\n"
    "      else\n"
    "        return\n"
    "      then\n"
    "        Sink(consume k)\n"
    "      end\n"
    "    until\n"
    "      let r: K tag = k\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitJumpingScopeUninitVarRhsOnlyBeforeReturnRejected)
{
  const char* src =
    "class C\n"
    "  fun f1(a: Bool, b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    if a and (x = 1; true) then\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    end\n"
    "  fun f2(a: Bool, b: Bool): U8 =>\n"
    "    var y: U8\n"
    "    try\n"
    "      if b then error end\n"
    "      let _ = a and (y = 1; true)\n"
    "      return 1\n"
    "    else\n"
    "      y = 2\n"
    "      return y\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "  fun f3(a: Bool, b: Bool): U8 =>\n"
    "    if a then\n"
    "      var z: U8\n"
    "      if b then\n"
    "        z = 1\n"
    "      else\n"
    "        let _ = a and (z = 2; true)\n"
    "        return 0\n"
    "      end\n"
    "      return z\n"
    "    end\n"
    "    0";

  TEST_ERRORS_3(src,
    "Local variable x is not assigned a value in all code paths",
    "Local variable y is not assigned a value in all code paths",
    "Local variable z is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitJumpingScopeWhileElseJumpRejected)
{
  const char* src =
    "class C\n"
    "  fun f1(a: Bool): U8 =>\n"
    "    while if a then break 0 end; var s: U8; true do\n"
    "      let _ = a and (s = 2; true)\n"
    "      return 2\n"
    "    else\n"
    "      s = 3\n"
    "      return 3\n"
    "    end\n"
    "  fun f2(c: Bool): U8 =>\n"
    "    while var k: U8; c do\n"
    "      k = 1\n"
    "      return 1\n"
    "    else\n"
    "      let _ = c and (k = 2; true)\n"
    "      return 2\n"
    "    end\n"
    "  fun f3(b: Bool): U8 =>\n"
    "    while b and true do\n"
    "      while var w: U8; b do\n"
    "        w = 1\n"
    "        return w\n"
    "      else\n"
    "        let _ = b and (w = 2; true)\n"
    "        break 0\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f4(b: Bool): U8 =>\n"
    "    while var u: U8; b do\n"
    "      try\n"
    "        if b then u = 3; error end\n"
    "        repeat\n"
    "          let _ = b and (u = 1; true)\n"
    "          return 1\n"
    "        until true end\n"
    "      else\n"
    "        u = 1\n"
    "        return 0\n"
    "      end\n"
    "    else\n"
    "      u = 2\n"
    "      return 2\n"
    "    end";

  const char* errs[] = {
    "Local variable s is not assigned a value in all code paths",
    "Local variable k is not assigned a value in all code paths",
    "Local variable w is not assigned a value in all code paths",
    "Local variable u is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, ShortCircuitJumpingScopeCaseBodyAndTryElseErrorRejected)
{
  const char* src =
    "class C\n"
    "  fun f1(v: U8, b: Bool): U8 =>\n"
    "    match v\n"
    "    | 1 =>\n"
    "      var x: U8\n"
    "      if b and true then\n"
    "        let _ = b and (x = 1; true)\n"
    "        return 1\n"
    "      else\n"
    "        x = 2\n"
    "        return x\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f2(b: Bool): U8 ? =>\n"
    "    var z: U8\n"
    "    try\n"
    "      error\n"
    "    else\n"
    "      let _ = b and (z = 1; true)\n"
    "      error\n"
    "    then\n"
    "      None\n"
    "    end";

  TEST_ERRORS_2(src,
    "Local variable x is not assigned a value in all code paths",
    "Local variable z is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitJumpingScopeMatchGuardRejected)
{
  const char* src =
    "class C\n"
    "  fun f1(v: U8, b: Bool): U8 =>\n"
    "    match v\n"
    "    | let _: U8 if var g: U8; b and (g = 1; true) =>\n"
    "      g = 2\n"
    "      return g\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_ERRORS_1(src,
    "Local variable g is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitJumpingScopeLoopAndBranchEdgeCasesRejected)
{
  const char* src =
    "class C\n"
    "  fun f1(a: Bool, b: Bool): U8 =>\n"
    "    if var x: U8; a then\n"
    "      x = 1\n"
    "      return x\n"
    "    else\n"
    "      let _ = b and (x = 2; true)\n"
    "      return 0\n"
    "    end\n"
    "  fun f2(a: Bool, b: Bool): U8 =>\n"
    "    if a then\n"
    "      0\n"
    "    elseif var y: U8; b then\n"
    "      y = 1\n"
    "      return y\n"
    "    else\n"
    "      let _ = a and (y = 2; true)\n"
    "      return 0\n"
    "    end\n"
    "  fun f3(a: Bool, b: Bool) =>\n"
    "    while a do\n"
    "      var c: U8\n"
    "      if b then\n"
    "        c = 1\n"
    "        return\n"
    "      else\n"
    "        let _ = a and (c = 2; true)\n"
    "        continue\n"
    "      end\n"
    "    end\n"
    "  fun f4(a: Bool, b: Bool) =>\n"
    "    while a do\n"
    "      var d: U8\n"
    "      if b then\n"
    "        d = 1\n"
    "        return\n"
    "      else\n"
    "        let _ = a and (d = 2; true)\n"
    "        break\n"
    "      end\n"
    "    end\n"
    "  fun f8(b: Bool): U8 =>\n"
    "    try\n"
    "      var e: U8\n"
    "      if b then\n"
    "        e = 1\n"
    "        error\n"
    "      else\n"
    "        let _ = b and (e = 2; true)\n"
    "        error\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun f12(a: Bool, b: Bool): U8 =>\n"
    "    while\n"
    "      if b then break end\n"
    "      var v: U8\n"
    "      v = 1\n"
    "      true\n"
    "    do\n"
    "      return v\n"
    "    else\n"
    "      let _ = a and (v = 2; true)\n"
    "      return 0\n"
    "    end\n"
    "  fun f13(a: Bool, b: Bool): U8 =>\n"
    "    while\n"
    "      var s1: U8\n"
    "      if b then s1 = 1; break s1 end\n"
    "      var s2: U8\n"
    "      true\n"
    "    do\n"
    "      s2 = 1\n"
    "      return s2\n"
    "    else\n"
    "      let _ = a and (s2 = 2; true)\n"
    "      return 0\n"
    "    end\n"
    "  fun f14(a: Bool): U8 =>\n"
    "    repeat\n"
    "      if a then continue end\n"
    "      return 0\n"
    "    until true\n"
    "    else\n"
    "      var r: U8\n"
    "      let _ = a and (r = 1; true)\n"
    "      return 1\n"
    "    end";

  const char* errs[] = {
    "Local variable x is not assigned a value in all code paths",
    "Local variable y is not assigned a value in all code paths",
    "Local variable c is not assigned a value in all code paths",
    "Local variable d is not assigned a value in all code paths",
    "Local variable e is not assigned a value in all code paths",
    "Local variable v is not assigned a value in all code paths",
    "Local variable s2 is not assigned a value in all code paths",
    "Local variable r is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest, ShortCircuitJumpingScopeTryThenPartialAndEarlyJumpRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(a: Bool, b: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      if b then error end\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    then\n"
    "      let _ = a and (x = 3; true)\n"
    "    end\n"
    "  fun f2(a: Bool, b: Bool): U8 =>\n"
    "    var y: U8\n"
    "    try\n"
    "      if b then error end\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    then\n"
    "      if b then\n"
    "        let _ = a and (y = 2; true)\n"
    "        return 0\n"
    "      end\n"
    "      y = 3\n"
    "    end\n"
    "  fun f3(a: Bool, b: Bool) =>\n"
    "    while b do\n"
    "      var w: U8\n"
    "      try\n"
    "        if b then error end\n"
    "        if a then break else continue end\n"
    "      else\n"
    "        return\n"
    "      then\n"
    "        let _ = a and (w = 1; true)\n"
    "      end\n"
    "    end\n"
    "  fun f4(a: Bool, b: Bool): U8 ? =>\n"
    "    var u: U8\n"
    "    try\n"
    "      if b then error end\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    then\n"
    "      if b then\n"
    "        let _ = a and (u = 2; true)\n"
    "        error\n"
    "      end\n"
    "      u = 3\n"
    "    end\n"
    "  fun f5(a: Bool, b: Bool) =>\n"
    "    var k: K iso\n"
    "    try\n"
    "      if b then error end\n"
    "      return\n"
    "    else\n"
    "      return\n"
    "    then\n"
    "      let _ = a and (k = K; Sink(consume k); true)\n"
    "    end";

  const char* errs[] = {
    "Local variable x is not assigned a value in all code paths",
    "Local variable y is not assigned a value in all code paths",
    "Local variable w is not assigned a value in all code paths",
    "Local variable u is not assigned a value in all code paths",
    "Local variable k is not assigned a value in all code paths",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(VerifyTest,
  ShortCircuitAllJumpingWithAndTryPropagationDeadConditionCompiles)
{
  // Nothing runs the condition, so its variables aren't checked.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(a: Bool, b: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      let _ = a and (k = K; true)\n"
    "      with d = D do\n"
    "        k = K\n"
    "        if b then return else return end\n"
    "      end\n"
    "    until\n"
    "      let r: K tag = k\n"
    "      true\n"
    "    end\n"
    "  fun f2(a: Bool, b: Bool) =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      let _ = a and (x = 2; true)\n"
    "      try\n"
    "        if b then error end\n"
    "        return\n"
    "      else\n"
    "        return\n"
    "      then\n"
    "        x = 1\n"
    "      end\n"
    "    until\n"
    "      let y: U32 = x\n"
    "      true\n"
    "    end\n"
    "  fun f3(a: Bool, b: Bool) =>\n"
    "    var n: K iso = K\n"
    "    repeat\n"
    "      with d = D do\n"
    "        Sink(consume n)\n"
    "        let _ = a and (n = K; true)\n"
    "        if b then return else return end\n"
    "      end\n"
    "    until\n"
    "      let z: K tag = n\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitAllJumpingWithAndTryPropagationWithContinueRejected)
{
  // A continue runs each condition. In f1 and f2, the variable has a value
  // there.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f1(a: Bool, b: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    repeat\n"
    "      let _ = a and (k = K; true)\n"
    "      with d = D do\n"
    "        k = K\n"
    "        if b then return else continue end\n"
    "      end\n"
    "    until\n"
    "      let r: K tag = k\n"
    "      true\n"
    "    end\n"
    "  fun f2(a: Bool, b: Bool) =>\n"
    "    var x: U32\n"
    "    repeat\n"
    "      let _ = a and (x = 2; true)\n"
    "      try\n"
    "        if b then error end\n"
    "        return\n"
    "      else\n"
    "        continue\n"
    "      then\n"
    "        x = 1\n"
    "      end\n"
    "    until\n"
    "      let y: U32 = x\n"
    "      true\n"
    "    end\n"
    "  fun f3(a: Bool, b: Bool) =>\n"
    "    var n: K iso = K\n"
    "    repeat\n"
    "      with d = D do\n"
    "        Sink(consume n)\n"
    "        let _ = a and (n = K; true)\n"
    "        if b then return else continue end\n"
    "      end\n"
    "    until\n"
    "      let z: K tag = n\n"
    "      true\n"
    "    end";

  TEST_ERRORS_2(src,
    "identifier 'n' is consumed when the loop exits",
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ShortCircuitJumpingScopeNestedPassthroughAndCtorRejected)
{
  const char* src =
    "class C\n"
    "  fun f1(a: Bool, b: Bool): U8 =>\n"
    "    if var o1: U8; a then\n"
    "      o1 = 1\n"
    "      return o1\n"
    "    elseif var i1: U8; b then\n"
    "      let _ = a and (o1 = 2; true)\n"
    "      i1 = 1\n"
    "      return i1\n"
    "    else\n"
    "      o1 = 3\n"
    "      i1 = 3\n"
    "      return o1 + i1\n"
    "    end\n"
    "  fun f2(a: Bool, b: Bool): U8 ? =>\n"
    "    var o2: U8\n"
    "    if a then\n"
    "      var i2: U8\n"
    "      let _ = b and (o2 = 1; true)\n"
    "      i2 = 2\n"
    "      error\n"
    "    else\n"
    "      o2 = 3\n"
    "      return o2\n"
    "    end\n"
    "  fun f3(a: Bool, b: Bool) =>\n"
    "    while a do\n"
    "      var o3: U8\n"
    "      if b then\n"
    "        var i3: U8\n"
    "        let _ = a and (o3 = 1; true)\n"
    "        i3 = 2\n"
    "        break\n"
    "      else\n"
    "        o3 = 3\n"
    "        return\n"
    "      end\n"
    "    end\n"
    "  fun f4(a: Bool, b: Bool) =>\n"
    "    repeat\n"
    "      var o4: U8\n"
    "      if b then\n"
    "        var i4: U8\n"
    "        let _ = a and (o4 = 1; true)\n"
    "        i4 = 2\n"
    "        continue\n"
    "      else\n"
    "        o4 = 3\n"
    "        return\n"
    "      end\n"
    "    until true\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "class Ctor\n"
    "  let fld: U8\n"
    "  new create(b: Bool) =>\n"
    "    var v: U8\n"
    "    v = 1\n"
    "    if b then\n"
    "      let _ = b and (fld = 1; true)\n"
    "      return\n"
    "    else\n"
    "      fld = 1\n"
    "      return\n"
    "    end";

  const char* errs[] = {
    "Local variable o1 is not assigned a value in all code paths",
    "Local variable o2 is not assigned a value in all code paths",
    "Local variable o3 is not assigned a value in all code paths",
    "Local variable o4 is not assigned a value in all code paths",
    "all fields must be defined before constructor returns",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

// An actor's _event_notify receives a message the runtime builds, so it has
// one signature. Each test below changes one thing about it.

#define EVENT_NOTIFY_ACTOR(method) \
  "actor Foo\n" \
  "  " method " =>\n" \
  "    None"

TEST_F(VerifyTest, ActorEventNotifyExactSignature)
{
  TEST_COMPILE(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID, flags: U32, arg: U32)"));
}

TEST_F(VerifyTest, ActorEventNotifyAliasTargetSpelling)
{
  TEST_COMPILE(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: Pointer[AsioEvent] tag, flags: U32, arg: U32)"));
}

TEST_F(VerifyTest, ActorEventNotifyUserAlias)
{
  const char* src =
    "type MyID is AsioEventID\n"
    "type MyFlags is U32\n"
    "actor Foo\n"
    "  be _event_notify(event: MyID, flags: MyFlags, arg: U32) =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ActorEventNotifyFromTraitDefaultBody)
{
  const char* src =
    "trait tag Notified[A]\n"
    "  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>\n"
    "    None\n"
    "actor Foo is Notified[U8]";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ClassEventNotifyAnyShape)
{
  const char* src =
    "class Foo\n"
    "  fun ref _event_notify(event: AsioEventID, flags: (U32 | String)) =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TraitEventNotifyAnyShapeUntilAnActorInheritsIt)
{
  const char* src =
    "trait Wide\n"
    "  fun ref _event_notify(s: String) =>\n"
    "    None\n"
    "class Foo is Wide";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ActorEventNotifyFun)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "fun tag _event_notify(event: AsioEventID, flags: U32, arg: U32)"),
    "an actor _event_notify method must be a behaviour");
}

TEST_F(VerifyTest, ActorEventNotifyTypeParameter)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify[A](event: AsioEventID, flags: U32, arg: U32)"),
    "an actor _event_notify method must not take type parameters");
}

TEST_F(VerifyTest, ActorEventNotifyTwoParameters)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID, flags: U32)"),
    "an actor _event_notify method must take the parameters "
    "(AsioEventID, U32, U32)");
}

TEST_F(VerifyTest, ActorEventNotifyFourParameters)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID, flags: U32, arg: U32, x: U32 = 0)"),
    "an actor _event_notify method must take the parameters "
    "(AsioEventID, U32, U32)");
}

TEST_F(VerifyTest, ActorEventNotifyDefaultValue)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID, flags: U32, arg: U32 = 0)"),
    "a parameter of an actor _event_notify method cannot have a default "
    "value");
}

TEST_F(VerifyTest, ActorEventNotifyWrongFirstParameter)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: String, flags: U32, arg: U32)"),
    "the first parameter of an actor _event_notify method must be "
    "AsioEventID");
}

TEST_F(VerifyTest, ActorEventNotifyPointerToAnotherType)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: Pointer[U8] tag, flags: U32, arg: U32)"),
    "the first parameter of an actor _event_notify method must be "
    "AsioEventID");
}

TEST_F(VerifyTest, ActorEventNotifyPointerWithAnotherCapability)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: Pointer[AsioEvent] val, flags: U32, arg: U32)"),
    "the first parameter of an actor _event_notify method must be "
    "AsioEventID");
}

TEST_F(VerifyTest, ActorEventNotifyWidenedSecondParameter)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID, flags: (U32 | String), arg: U32)"),
    "the second parameter of an actor _event_notify method must be U32");
}

TEST_F(VerifyTest, ActorEventNotifyUnionOfTheSameType)
{
  // The flatten pass turns (U32 | U32) into U32 before the check runs.
  TEST_COMPILE(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID, flags: (U32 | U32), arg: U32)"));
}

TEST_F(VerifyTest, ActorEventNotifyPartialFun)
{
  // The syntax pass already rejects a partial behaviour, so only a function
  // reaches this rule.
  TEST_ERRORS_2(EVENT_NOTIFY_ACTOR(
    "fun tag _event_notify(event: AsioEventID, flags: U32, arg: U32) ?"),
    "an actor _event_notify method must be a behaviour",
    "an actor _event_notify method cannot be a partial function");
}

TEST_F(VerifyTest, ActorEventNotifyEphemeralParameter)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID, flags: U32^, arg: U32)"),
    "the second parameter of an actor _event_notify method must be U32");
}

TEST_F(VerifyTest, ActorEventNotifyU32WithAnotherCapability)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID, flags: U32, arg: U32 tag)"),
    "the third parameter of an actor _event_notify method must be U32");
}

TEST_F(VerifyTest, ActorEventNotifyWrongThirdParameter)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID, flags: U32, arg: U64)"),
    "the third parameter of an actor _event_notify method must be U32");
}

TEST_F(VerifyTest, ActorEventNotifyTypeParameterOfTheActor)
{
  const char* src =
    "actor Foo[A: Any tag]\n"
    "  be _event_notify(event: A, flags: U32, arg: U32) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "the first parameter of an actor _event_notify method must be "
    "AsioEventID");
}

TEST_F(VerifyTest, ActorEventNotifyIftypeGuard)
{
  const char* src =
    "actor Foo[A: Any val]\n"
    "  be _event_notify(event: AsioEventID, flags: U32, arg: U32)\n"
    "    iftype A <: U32 val\n"
    "  =>\n"
    "    None\n"
    "  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "an actor _event_notify method must not have an iftype guard");
}

TEST_F(VerifyTest, ActorEventNotifyPointerToAnotherCapabilityOfAsioEvent)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: Pointer[AsioEvent box] tag, flags: U32, "
    "arg: U32)"),
    "the first parameter of an actor _event_notify method must be "
    "AsioEventID");
}

TEST_F(VerifyTest, ActorEventNotifyDefaultValueOnFirstParameter)
{
  TEST_ERRORS_1(EVENT_NOTIFY_ACTOR(
    "be _event_notify(event: AsioEventID = Pointer[AsioEvent], flags: U32, "
    "arg: U32)"),
    "a parameter of an actor _event_notify method cannot have a default "
    "value");
}

TEST_F(VerifyTest, ActorInheritsWrongEventNotifyFromTrait)
{
  const char* src =
    "trait tag Wide\n"
    "  be _event_notify(event: AsioEventID, flags: (U32 | String), arg: U32)\n"
    "  =>\n"
    "    None\n"
    "actor Foo is Wide";

  TEST_ERRORS_1(src,
    "the second parameter of an actor _event_notify method must be U32");
}

TEST_F(VerifyTest, ObjectLiteralActorEventNotifyWrongShape)
{
  const char* src =
    "class Foo\n"
    "  fun apply() =>\n"
    "    object\n"
    "      be _event_notify(s: String) => None\n"
    "    end";

  TEST_ERRORS_1(src,
    "an actor _event_notify method must take the parameters "
    "(AsioEventID, U32, U32)");
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m() =>\n"
    "    s = (with r = Mk(consume s) do None end\n"
    "      recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeThisFieldInWithInitialiserReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m() =>\n"
    "    this.s = (with r = Mk(consume this.s) do None end\n"
    "      recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldInLaterWithInitialiserReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m() =>\n"
    "    s = (with q = Mk(recover iso String end), r = Mk(consume s) do\n"
    "      None\n"
    "    end\n"
    "    recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldPathInWithInitialiserReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "class Holder\n"
    "  var s: String iso = recover iso String end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.s = (with r = Mk(consume h.s) do None end\n"
    "      recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenReadInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m() =>\n"
    "    s = (with r = Mk(consume s) do s end\n"
    "      recover iso String end)";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 11, 36, "'s' is consumed here", 11, 22));
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenCallReadsFieldInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m() =>\n"
    "    s = (with r = Mk(consume s) do peek() end\n"
    "      recover iso String end)\n"
    "  fun box peek(): USize => digestof s";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type"
    " after consume or in any function called.");
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenErrorInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "primitive F\n"
    "  fun apply() ? => error\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m() ? =>\n"
    "    s = (with r = Mk(consume s) do F()? end\n"
    "      recover iso String end)";

  TEST_ERRORS_1(src,
    "an error that passes through the dispose() call of this with leaves the "
    "assignment to 's' while 's' is consumed");
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenReturnInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m(c: Bool) =>\n"
    "    s = (with r = Mk(consume s) do if c then return end end\n"
    "      recover iso String end)";

  TEST_ERRORS_1(src,
    "a return that passes through the dispose() call of this with leaves the "
    "assignment to 's' while 's' is consumed");
}

TEST_F(VerifyTest, ConsumeFieldIntoLocalInWithInitialiser)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m() =>\n"
    "    s = (with r = (let u: String iso = consume s; Mk(consume u)) do\n"
    "      None\n"
    "    end\n"
    "    recover iso String end)";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in"
    " the same expression");
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserOfOtherField)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  var t: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m() =>\n"
    "    t = (with r = Mk(consume s) do None end\n"
    "      recover iso String end)";

  TEST_ERRORS_1(src,
    "consuming a field is only allowed if it is reassigned in"
    " the same expression");
}

TEST_F(VerifyTest, ConsumeFieldInForIteratorCompiles)
{
  // The paired consume of s doesn't reach any exit of the loop's parts.
  const char* src =
    "class Iter\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): U8 ? => error\n"
    "\n"
    "primitive MkI\n"
    "  fun apply(x: String iso): Iter => Iter\n"
    "\n"
    "actor Main\n"
    "  var s: String iso = recover iso String end\n"
    "  new create(env: Env) => None\n"
    "  fun ref m() =>\n"
    "    s = (for x in MkI(consume s) do None end\n"
    "      recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLocalInForIteratorReassigned)
{
  // The loop doesn't consume x, so it doesn't have to reassign x.
  const char* src =
    "class Iter\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): U8 ? => error\n"
    "\n"
    "primitive MkI\n"
    "  fun apply(x: String iso): Iter => Iter\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: String iso = recover iso String end\n"
    "    x = (for i in MkI(consume x) do None end\n"
    "      recover iso String end)\n"
    "    MkI(consume x)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLocalInWithInitialiserThenLoopReassigned)
{
  // The `for` loop doesn't consume x, so it doesn't have to reassign x.
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: String iso = recover iso String end\n"
    "    x = (with r = Mk(consume x) do\n"
    "      for i in [as U8: 1].values() do None end\n"
    "    end\n"
    "    recover iso String end)\n"
    "    Mk(consume x)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenDisposeReadsField)
{
  const char* src =
    "class Res\n"
    "  let foo: Foo ref\n"
    "  new create(f: Foo ref, x: String iso) => foo = f\n"
    "  fun dispose() => digestof foo.s\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m() =>\n"
    "    s = (with r = Res(this, consume s) do None end\n"
    "      recover iso String end)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type"
    " after consume or in any function called.");
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenErrorInInitialiser)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso, y: U8): Res => Res\n"
    "\n"
    "primitive F\n"
    "  fun apply(): U8 ? => error\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m() ? =>\n"
    "    s = (with r = Mk(consume s, F()?) do None end\n"
    "      recover iso String end)";

  // The error raised in the initialiser leaves the enclosing assignment
  // with s consumed. The hidden initialiser assignment owns no field.
  const char* errs[] = {
    "this error leaves the assignment to 's' while 's' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 13, 36, "the assignment to 's' is here", 13, 7));
  DO(check_info_at("'s' is consumed here", 13, 22));
}

TEST_F(VerifyTest, ConsumeObjectLiteralFieldInWithInitialiserReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      var a: String iso = recover iso String end\n"
    "      var b: U8 =\n"
    "        (a = (with r = Mk(consume a) do None end\n"
    "          recover iso String end); 0)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeObjectLiteralFieldInWithInitialiserThenReadInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      var a: String iso = recover iso String end\n"
    "      var b: U8 =\n"
    "        (a = (with r = Mk(consume a) do a end\n"
    "          recover iso String end); 0)\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ConsumeLambdaCaptureInWithInitialiserReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {()(c: String iso = recover iso String end,\n"
    "      d: U8 = (c = (with r = Mk(consume c) do None end\n"
    "        recover iso String end); 0)) => None }";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldInNestedWithInitialiserReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "primitive Mk2\n"
    "  fun apply(r: Res): Res => Res\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m() =>\n"
    "    s = (with r = (with q = Mk(consume s) do Mk2(q) end) do None end\n"
    "      recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldPathInWithInitialiserThenReadInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "class Holder\n"
    "  var s: String iso = recover iso String end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.s = (with r = Mk(consume h.s) do h.s end\n"
    "      recover iso String end)";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 13, 41, "'h.s' is consumed here", 13, 24));
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenBreakInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m(c: Bool) =>\n"
    "    while true do\n"
    "      s = (with r = Mk(consume s) do if c then break end end\n"
    "        recover iso String end)\n"
    "    end";

  TEST_ERRORS_1(src,
    "identifier 's' is consumed when the loop exits");
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenForLoopInBody)
{
  // The `for` loop calls `has_next()` and `next()` on an interface while s is
  // consumed (the test builtin's `values()` returns an `Iterator`). The program
  // writes one `for`, so there is one error.
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m() =>\n"
    "    s = (with r = Mk(consume s) do\n"
    "      for x in [as U8: 1].values() do None end\n"
    "    end\n"
    "    recover iso String end)";

  TEST_ERRORS_1(src,
    "Cannot call functions on traits or interfaces after field consume or in "
    "any function called.");
  DO(check_error_info(0, 11, 7, "'s' is consumed here", 10, 22));
}

TEST_F(VerifyTest, ConsumeFieldInMultiIteratorForCompiles)
{
  // The paired consume of s doesn't reach any exit of the loop's parts.
  const char* src =
    "class Iter\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): U8 ? => error\n"
    "\n"
    "primitive MkI\n"
    "  fun apply(x: String iso): Iter => Iter\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m() =>\n"
    "    s = (for (a, b) in (MkI(consume s), MkI(recover iso String end)) do\n"
    "      None\n"
    "    end\n"
    "    recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, PartialWithInitialiserInTryAfterFieldConsumeCompiles)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso) => None\n"
    "\n"
    "primitive MkR\n"
    "  fun apply(): Res ? => error\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m() =>\n"
    "    s = (Mk(consume s); try with r = MkR()? do None end end\n"
    "      recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeLambdaCaptureInWithInitialiserThenReadInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {()(c: String iso = recover iso String end,\n"
    "      d: U8 = (c = (with r = Mk(consume c) do c end\n"
    "        recover iso String end); 0)) => None }";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ConsumeFieldPathInWithInitialiserThenCallReadsFieldInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "class Holder\n"
    "  var s: String iso = recover iso String end\n"
    "  fun peek(): USize => digestof s\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.s = (with r = Mk(consume h.s) do h.peek() end\n"
    "      recover iso String end)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type"
    " after consume or in any function called.");
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenContinueInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m(c: Bool) =>\n"
    "    while true do\n"
    "      s = (with r = Mk(consume s) do if c then continue end end\n"
    "        recover iso String end)\n"
    "    end";

  TEST_ERRORS_1(src,
    "identifier 's' is consumed when the loop exits");
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenCaughtErrorInBody)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "primitive F\n"
    "  fun apply(): U8 ? => error\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m() =>\n"
    "    s = (try with r = Mk(consume s) do F()? end end\n"
    "      recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserThenWhileLoopReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  var go: Bool = true\n"
    "  fun ref m() =>\n"
    "    s = (with r = Mk(consume s) do None end\n"
    "      while go do go = false end\n"
    "      recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserInObjectLiteralReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "primitive Keep\n"
    "  fun apply(a: Any tag) => None\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m() =>\n"
    "    s = (Keep(object tag\n"
    "        let x: None = (with r = Mk(consume s) do None end)\n"
    "      end)\n"
    "      recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserInObjectLiteralThenCallReadsField)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "primitive Keep\n"
    "  fun apply(a: Any tag) => None\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun box peek(): USize => digestof s\n"
    "  fun ref m() =>\n"
    "    s = (Keep(object tag\n"
    "        let x: None = (with r = Mk(consume s) do None end)\n"
    "      end)\n"
    "      peek()\n"
    "      recover iso String end)";

  TEST_ERRORS_1(src,
    "Cannot reference consumed field or a field of the same type"
    " after consume or in any function called.");
}

TEST_F(VerifyTest, ConsumeFieldInWithInitialiserOfFieldInitialiserReassigned)
{
  const char* src =
    "class Res\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive Mk\n"
    "  fun apply(x: String iso): Res => Res\n"
    "\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  var t: U8 =\n"
    "    (s = (with r = Mk(consume s) do None end\n"
    "      recover iso String end); 0)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LoopConsumeReassignedOnSomePathsRejected)
{
  // From issue #7261
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var y: Box iso = recover Box end\n"
    "    while c do\n"
    "      Sink.take(consume y)\n"
    "      if d then y = recover Box end end\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'y' is consumed when the loop exits");
}

TEST_F(VerifyTest, LoopConsumeReassignedOnAllPathsAllowed)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var y: Box iso = recover Box end\n"
    "    while c do\n"
    "      Sink.take(consume y)\n"
    "      if d then y = recover Box end else y = recover Box end end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, GuardConsumeSeenByElseRejected)
{
  // From issue #7030
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun h(x: Box iso): Box iso^ =>\n"
    "    match U8(1)\n"
    "    | let q: U8 if (Sink.take(consume x); false) => recover Box end\n"
    "    else\n"
    "      consume x\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, GuardWithoutConsumeElseConsumesAllowed)
{
  const char* src =
    "class Box\n"
    "primitive P\n"
    "  fun h(x: Box iso): Box iso^ =>\n"
    "    match U8(1)\n"
    "    | let q: U8 if false => recover Box end\n"
    "    else\n"
    "      consume x\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ValuePatternConsumeSeenByLaterCaseRejected)
{
  // From issue #7082
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso): U64 => 2\n"
    "primitive P\n"
    "  fun h(a: Box iso): Box iso^ =>\n"
    "    match U64(1)\n"
    "    | Sink.take(consume a) => recover Box end\n"
    "    | U64(1) => consume a\n"
    "    else\n"
    "      recover Box end\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ValuePatternWithoutConsumeLaterCaseConsumesAllowed)
{
  const char* src =
    "class Box\n"
    "primitive P\n"
    "  fun h(a: Box iso): Box iso^ =>\n"
    "    match U64(1)\n"
    "    | U64(2) => recover Box end\n"
    "    | U64(1) => consume a\n"
    "    else\n"
    "      recover Box end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ContinueOutOfConsumingAssignmentInLoopRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var x: Box iso = recover Box end\n"
    "    while c do\n"
    "      x = (Sink.take(consume x)\n"
    "        if d then x = recover Box end end\n"
    "        if true then continue end\n"
    "        recover Box end)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'x' is consumed when the loop exits");
}

TEST_F(VerifyTest, ConsumingAssignmentInLoopWithoutContinueAllowed)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var x: Box iso = recover Box end\n"
    "    while c do\n"
    "      x = (Sink.take(consume x)\n"
    "        if d then x = recover Box end end\n"
    "        recover Box end)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldAssignedInRepeatConditionDefinesIt)
{
  // Every path out of this loop runs the condition.
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(b: Bool) =>\n"
    "    repeat None until (f = 0; b) end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldAssignedInRepeatConditionWithContinueDefinesIt)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(b: Bool) =>\n"
    "    repeat\n"
    "      if b then continue end\n"
    "    until (f = 0; b) end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ProvidedMethodBodyCheckedOnce)
{
  // The trait's body is checked where it is written, not again in each type
  // that takes it.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "trait T\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var y: Box iso = recover Box end\n"
    "    while c do\n"
    "      Sink.take(consume y)\n"
    "      if d then y = recover Box end end\n"
    "    end\n"
    "class C1 is T\n"
    "class C2 is T";

  TEST_ERRORS_1(src, "identifier 'y' is consumed when the loop exits");
}

TEST_F(VerifyTest, ProvidedDefaultArgumentCheckedOnce)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive B\n"
    "  fun c(): Bool => true\n"
    "trait T\n"
    "  fun f(c: Bool, d: Bool, n: U8 = (\n"
    "    var y: Box iso = recover Box end\n"
    "    while B.c() do\n"
    "      Sink.take(consume y)\n"
    "      if B.c() then y = recover Box end end\n"
    "    end\n"
    "    0)) => None\n"
    "class C1 is T\n"
    "class C2 is T";

  TEST_ERRORS_1(src, "identifier 'y' is consumed when the loop exits");
}

TEST_F(VerifyTest, PartialApplicationDefaultArgumentCheckedOnce)
{
  // A partial application copies the default argument into its lambda.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive B\n"
    "  fun c(): Bool => true\n"
    "class C\n"
    "  fun f(c: Bool, d: Bool, n: U8 = (\n"
    "    var y: Box iso = recover Box end\n"
    "    while B.c() do\n"
    "      Sink.take(consume y)\n"
    "      if B.c() then y = recover Box end end\n"
    "    end\n"
    "    0)) => None\n"
    "primitive P\n"
    "  fun g(c: C) =>\n"
    "    let a = c~f(true, true)\n"
    "    let b = c~f(false, false)";

  TEST_ERRORS_1(src, "identifier 'y' is consumed when the loop exits");
}

TEST_F(VerifyTest, VariableStateErrorFailsAtCompleteness)
{
  // A run that stops after the completeness pass fails when the pass reports
  // an error.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var y: Box iso = recover Box end\n"
    "    while c do\n"
    "      Sink.take(consume y)\n"
    "      if d then y = recover Box end end\n"
    "    end";

  const char* errs[] = {"identifier 'y' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "completeness", errs));
}

TEST_F(VerifyTest, ConsumeReassignedOnSomePathsInBranchRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun f(a: Bool, b: Bool) =>\n"
    "    var x: Box iso = recover Box end\n"
    "    if a then\n"
    "      if a then Sink.take(consume x) end\n"
    "      if b then x = recover Box end end\n"
    "    end\n"
    "    Sink.take(consume x)";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ConsumeReassignedOnAllPathsInBranchAllowed)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun f(a: Bool, b: Bool) =>\n"
    "    var x: Box iso = recover Box end\n"
    "    if a then\n"
    "      if a then Sink.take(consume x) end\n"
    "      x = recover Box end\n"
    "    end\n"
    "    Sink.take(consume x)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TryInLoopReassignOnSomePathsThenContinueRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun g(b: Bool) ? => if b then error end\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var x: Box iso = recover Box end\n"
    "    while c do\n"
    "      x = (Sink.take(consume x)\n"
    "        try\n"
    "          if d then x = recover Box end end\n"
    "          P.g(false)?\n"
    "        end\n"
    "        if true then continue end\n"
    "        recover Box end)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'x' is consumed when the loop exits");
}

TEST_F(VerifyTest, TryInLoopReassignOnAllPathsThenContinueAllowed)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun g(b: Bool) ? => if b then error end\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var x: Box iso = recover Box end\n"
    "    while c do\n"
    "      x = (Sink.take(consume x)\n"
    "        try\n"
    "          x = recover Box end\n"
    "          P.g(false)?\n"
    "        end\n"
    "        if true then continue end\n"
    "        recover Box end)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LoopConsumeInBehaviourRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "actor A\n"
    "  be f(c: Bool, d: Bool) =>\n"
    "    var y: Box iso = recover Box end\n"
    "    while c do\n"
    "      Sink.take(consume y)\n"
    "      if d then y = recover Box end end\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'y' is consumed when the loop exits");
}

TEST_F(VerifyTest, ProvidedBehaviourBodyCheckedOnce)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "trait T\n"
    "  be f(c: Bool, d: Bool) =>\n"
    "    var y: Box iso = recover Box end\n"
    "    while c do\n"
    "      Sink.take(consume y)\n"
    "      if d then y = recover Box end end\n"
    "    end\n"
    "actor A1 is T\n"
    "actor A2 is T";

  TEST_ERRORS_1(src, "identifier 'y' is consumed when the loop exits");
}

TEST_F(VerifyTest, FieldAssignedInNestedExhaustiveMatchDefinesIt)
{
  const char* src =
    "class Box\n"
    "class D\n"
    "  var f: U8\n"
    "  new create(a: (U8 | Box), c: Bool) =>\n"
    "    if c then\n"
    "      match a\n"
    "      | let u: U8 => f = u\n"
    "      | let b: Box => f = 1\n"
    "      end\n"
    "    else\n"
    "      f = 0\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldAssignedInRepeatBodyBeforeContinueDefinesIt)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(b: Bool) =>\n"
    "    repeat\n"
    "      f = 1\n"
    "      if b then continue end\n"
    "    until true end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, EachUndefinedFieldGetsOneErrorWithConstructorNote)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  var g: U8\n"
    "  new create() =>\n"
    "    None";

  const char* errs[] = {"field left undefined in constructor",
    "field left undefined in constructor", NULL};
  const char* frame1[] = {"constructor with undefined fields is here", NULL};
  const char* frame2[] = {"constructor with undefined fields is here", NULL};
  const char** frames[] = {frame1, frame2, NULL};
  DO(test_expected_error_frames(src, "verify", errs, frames));
}

TEST_F(VerifyTest, GuardConsumeSeenByLaterCaseRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun h(x: Box iso): Box iso^ =>\n"
    "    match U64(1)\n"
    "    | let q: U64 if (Sink.take(consume x); false) => recover Box end\n"
    "    | U64(1) => consume x\n"
    "    else\n"
    "      recover Box end\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, FieldAssignedInExhaustiveMatchInWhileBodyDefinesIt)
{
  const char* src =
    "class Box\n"
    "class D\n"
    "  var f: U8\n"
    "  new create(a: (U8 | Box), c: Bool) =>\n"
    "    while c do\n"
    "      match a\n"
    "      | let u: U8 => f = u\n"
    "      | let b: Box => f = 1\n"
    "      end\n"
    "    else\n"
    "      f = 0\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldAssignedInExhaustiveMatchInIftypeBranchDefinesIt)
{
  const char* src =
    "class Box\n"
    "class E[X]\n"
    "  var f: U8\n"
    "  new create(a: (U8 | Box)) =>\n"
    "    iftype X <: U8 then\n"
    "      match a\n"
    "      | let u: U8 => f = u\n"
    "      | let b: Box => f = 1\n"
    "      end\n"
    "    else\n"
    "      f = 0\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, VariableStateErrorThenVerifyStillChecksPartialSignature)
{
  // Verify still runs on a body the completeness pass rejected.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) ? =>\n"
    "    var y: Box iso = recover Box end\n"
    "    while c do\n"
    "      Sink.take(consume y)\n"
    "      if d then y = recover Box end end\n"
    "    end";

  TEST_ERRORS_2(src,
    "identifier 'y' is consumed when the loop exits",
    "function signature is marked as partial but the function body cannot"
    " raise an error");
}

TEST_F(VerifyTest, VariableStateErrorHidesUndefinedFieldInSameConstructor)
{
  // The constructor field check runs only when the rest of the body passed,
  // so the undefined field f isn't reported until the loop is fixed.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "class C\n"
    "  var f: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    var y: Box iso = recover Box end\n"
    "    while c do\n"
    "      Sink.take(consume y)\n"
    "      if d then y = recover Box end end\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'y' is consumed when the loop exits");
}

TEST_F(VerifyTest, FieldAssignedInTryWithoutErrorThenDefinesIt)
{
  // The try body can't raise an error, so every path runs both the body and
  // the then clause.
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  var g: U8\n"
    "  new create() =>\n"
    "    try f = 1 then g = 2 end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedOnSomePathsThenAgainRejected)
{
  // From issue #7190
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then f = 1 end\n"
    "    f = 2";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, EmbedFieldAssignedOnSomePathsThenAgainRejected)
{
  const char* src =
    "class E\n"
    "  new create() => None\n"
    "class C\n"
    "  embed e: E\n"
    "  new create(c: Bool) =>\n"
    "    if c then e = E end\n"
    "    e = E";

  TEST_ERRORS_1(src,
    "can't assign to embed field 'e' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedOnSomePathsThenAgainThroughThisRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then this.f = 1 end\n"
    "    this.f = 2";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInTryBodyThenElseRejected)
{
  // f = 3 follows a branch that may assign f, and the else follows an error at
  // Q()? that may come after f = 1.
  const char* src =
    "primitive Q\n"
    "  fun apply(): U8 ? => error\n"
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then f = 1 end\n"
    "      Q()?\n"
    "      f = 3\n"
    "    else\n"
    "      f = 2\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't assign to let field 'f' more than once",
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedBeforeReturnThroughThenRejected)
{
  // The then clause also runs when the try body returns, and on that path f may
  // already be assigned.
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    try\n"
    "      if c then\n"
    "        if d then f = 1 end\n"
    "        return\n"
    "      end\n"
    "      None\n"
    "    then\n"
    "      f = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldReassignInThenReportedOnce)
{
  // y is assigned on the path to the error but not on the path to the return,
  // so the then clause is walked for each of them. The assignment in it is
  // reported once.
  const char* src =
    "primitive Q\n"
    "  fun apply(): U8 ? => error\n"
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    var y: U8\n"
    "    try\n"
    "      if c then f = 1 end\n"
    "      if d then return end\n"
    "      y = 5\n"
    "      Q()?\n"
    "    then\n"
    "      f = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInWithBodyThenAfterRejected)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    with d = D do\n"
    "      if c then f = 1 end\n"
    "      None\n"
    "    end\n"
    "    f = 2";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInWhileElseThenAfterRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(b: Bool) =>\n"
    "    while b do None else f = 1 end\n"
    "    f = 2";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInMatchGuardThenElseRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(x: U64) =>\n"
    "    match x\n"
    "    | 1 if (f = 1; false) => None\n"
    "    else\n"
    "      f = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInValuePatternsRejected)
{
  // From issue #7082
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(x: Bool) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | (f = 1; true) => None\n"
    "    | (f = 2; false) => None\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest,
  LetFieldAssignedInObjectLiteralInitialiserAfterBranchRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then f = 1 end\n"
    "    let o = object\n"
    "      let x: U8 = (f = 2; 3)\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInLambdaCaptureAfterBranchRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then f = 1 end\n"
    "    let l = {()(x: U8 = (f = 2; 3)) => x}";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest,
  LetFieldAssignedInFieldInitialiserBranchThenConstructorRejected)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): Bool => true\n"
    "class C\n"
    "  let a: U8\n"
    "  let b: U8 = (if P() then a = 1 end; 2)\n"
    "  new create() => a = 3";

  TEST_ERRORS_1(src,
    "can't assign to let field 'a' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInOwnRightSideRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    f = (if c then f = 1 end; 2)";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInNestedLoopElsesThenAfterRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    while c do None else\n"
    "      while d do None else f = 1 end\n"
    "    end\n"
    "    f = 2";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInRepeatElseAfterBreakThenAfterRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    repeat\n"
    "      if c then break end\n"
    "    until true else f = 1 end\n"
    "    f = 2";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInLoopElseInThenThenAfterRejected)
{
  const char* src =
    "primitive Q\n"
    "  fun apply(): U8 ? => error\n"
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      Q()?\n"
    "    then\n"
    "      while c do None else f = 1 end\n"
    "    end\n"
    "    f = 2";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedUnderCorrelatedConditionsRejected)
{
  // The compiler follows every path through the control flow and ignores the
  // values of conditions, so the path through both then clauses assigns f
  // twice, though no run takes that path.
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) ? =>\n"
    "    if c then f = 1 end\n"
    "    if not c then f = 2 else error end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedBeforeRepeatAndInItsElseRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    if c then f = 1 end\n"
    "    repeat if d then break end until d else f = 2 end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignmentsInLoopBodyEachRejected)
{
  // Every assignment in the loop is an error, whatever the path. The else
  // clause isn't a loop part, and nothing assigned f before it.
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    while c do\n"
    "      if d then f = 1 end\n"
    "      f = 2\n"
    "    else\n"
    "      f = 0\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't assign to let field 'f' in a loop",
    "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest, LetFieldAssignedInLoopThenAfterGetsBothErrors)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    while c do f = 1; break end\n"
    "    f = 2";

  TEST_ERRORS_2(src,
    "can't assign to let field 'f' in a loop",
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, VarFieldAssignmentInConstructorThenClauseErrorReportedOnce)
{
  // Assigning a var field doesn't make the end of the try body and the error
  // in the else reach the then clause in different states, so its error is
  // reported once.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive Q\n"
    "  fun apply(): U8 ? => error\n"
    "class C\n"
    "  var f: U8\n"
    "  new create(c: Bool, x: Box iso) ? =>\n"
    "    try\n"
    "      Q()?\n"
    "    else\n"
    "      if c then f = 1 end\n"
    "      error\n"
    "    then\n"
    "      match U8(1)\n"
    "      | let q: U8 if (Sink.take(consume x); false) => None\n"
    "      else\n"
    "        Sink.take(consume x)\n"
    "      end\n"
    "    end\n"
    "    f = 2";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, FieldAssignmentInMethodThenClauseErrorReportedOnce)
{
  // Assigning a field outside a constructor doesn't make the return and the
  // error reach the then clause in different states, so its error is reported
  // once.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive Q\n"
    "  fun apply(): U8 ? => error\n"
    "class C\n"
    "  var v: U8 = 0\n"
    "  new create() => None\n"
    "  fun ref m(d: Bool, x: Box iso) =>\n"
    "    try\n"
    "      if d then return end\n"
    "      v = 1\n"
    "      Q()?\n"
    "    then\n"
    "      match U8(1)\n"
    "      | let q: U8 if (Sink.take(consume x); false) => None\n"
    "      else\n"
    "        Sink.take(consume x)\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, LetFieldAssignedInDisjointBranchesAllowed)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then f = 1 else f = 2 end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedBeforeReturnThenAfterAllowed)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then f = 1; return end\n"
    "    f = 2";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedBeforeErrorThenAfterAllowed)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) ? =>\n"
    "    if c then f = 1; error end\n"
    "    f = 2";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedOnceInThenWalkedForEachExitAllowed)
{
  // y makes the states at the return and at the error differ, so the then
  // clause is walked for each; the assignment in one walk doesn't count in the
  // other.
  const char* src =
    "primitive Q\n"
    "  fun apply(): U8 ? => error\n"
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    var y: U8\n"
    "    try\n"
    "      if c then return end\n"
    "      y = 1\n"
    "      Q()?\n"
    "    then\n"
    "      f = 1\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedAfterErrorInTryBodyAllowed)
{
  const char* src =
    "primitive Q\n"
    "  fun apply(): U8 ? => error\n"
    "class C\n"
    "  let f: U8\n"
    "  new create() =>\n"
    "    try\n"
    "      Q()?\n"
    "      f = 1\n"
    "    else\n"
    "      f = 2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedFromPartialCallInTryBodyAllowed)
{
  const char* src =
    "primitive Q\n"
    "  fun apply(): U8 ? => error\n"
    "class C\n"
    "  let f: U8\n"
    "  new create() =>\n"
    "    try\n"
    "      f = Q()?\n"
    "    else\n"
    "      f = 2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedOnceInObjectLiteralInitialiserAllowed)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create() =>\n"
    "    let o = object\n"
    "      let x: U8 = (f = 2; 3)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedInTupleAfterBranchRejected)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  let g: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then f = 0 end\n"
    "    (f, g) = (1, 2)";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, VarFieldAssignedOnSomePathsThenAgainAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(c: Bool) =>\n"
    "    if c then f = 1 end\n"
    "    f = 2";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    f = 1";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedThroughThisInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    this.f = 1";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, EmbedFieldAssignedInMethodRejected)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  embed e: Item = Item\n"
    "  fun ref g() =>\n"
    "    e = Item";

  TEST_ERRORS_1(src,
    "can't assign to embed field 'e' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInBehaviourRejected)
{
  const char* src =
    "actor A\n"
    "  let f: U32 = 0\n"
    "  be b() =>\n"
    "    f = 1";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInObjectLiteralMethodRejected)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let o = object\n"
    "      let g: U32 = 1\n"
    "      fun ref m() => g = 2\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'g' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInBranchOfMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    if c then f = 1 end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, VarFieldAssignedInMethodAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    f = 1";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedOnceInConstructorAllowed)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create() =>\n"
    "    f = 1";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldWithInitialiserAssignedInConstructorRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  new create() =>\n"
    "    f = 1";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInLoopBodyInMethodRejected)
{
  // Outside a constructor the field is already assigned, so the error is the
  // same whether or not the assignment is in a loop.
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    while c do f = 1 end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, EmbedFieldAssignedInLoopBodyInMethodRejected)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  embed e: Item = Item\n"
    "  fun ref g(c: Bool) =>\n"
    "    while c do e = Item end";

  TEST_ERRORS_1(src,
    "can't assign to embed field 'e' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInLoopConditionInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    while (f = 1; c) do None end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInLoopBodyInBehaviourRejected)
{
  const char* src =
    "actor A\n"
    "  let f: U32 = 0\n"
    "  be b(c: Bool) =>\n"
    "    while c do f = 1 end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInLoopAndAfterItInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    while c do f = 1 end\n"
    "    f = 2";

  TEST_ERRORS_2(src,
    "can't assign to let field 'f' outside a constructor",
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedAfterLoopInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    while c do None end\n"
    "    f = 1";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInWhileElseInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    while c do None else f = 1 end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInRepeatElseInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    repeat if c then break end until c else f = 1 end";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInTupleInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    (f, let v: U32) = (1, 2)";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedThroughThisInTupleInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    (this.f, let v: U32) = (1, 2)";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, EmbedFieldAssignedThroughThisInMethodRejected)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  embed e: Item = Item\n"
    "  fun ref g() =>\n"
    "    this.e = Item";

  TEST_ERRORS_1(src,
    "can't assign to embed field 'e' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInActorMethodRejected)
{
  const char* src =
    "actor A\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    f = 1";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInStructMethodRejected)
{
  const char* src =
    "struct S\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    f = 1";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInGenericClassMethodRejected)
{
  const char* src =
    "class G[T]\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    f = 1";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, EmbedFieldWithInitialiserAssignedInConstructorRejected)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  embed e: Item = Item\n"
    "  new create() =>\n"
    "    e = Item";

  TEST_ERRORS_1(src,
    "can't assign to embed field 'e' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedTwiceInOneTupleInConstructorRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create() =>\n"
    "    (f, f) = (1, 2)";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest,
  LetFieldAssignedThroughParenthesizedThisInMethodRejectedOnce)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    (this).f = 1";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest,
  LetFieldAssignedTwiceThroughParenthesizedThisInConstructorRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create() =>\n"
    "    (this).f = 1\n"
    "    (this).f = 2";

  TEST_ERRORS_1(src,
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedAfterTryThatAlwaysReturnsInMethodUnreachable)
{
  // The try body returns on every path and has no error point, so the
  // assignment can't run.
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    try\n"
    "      return\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "    f = 1";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, LetFieldAssignedFromTryThatAlwaysReturnsInMethodRejected)
{
  // The right side returns on every path, so it has no value to assign.
  const char* src =
    "class C\n"
    "  let f: (U32 | None) = None\n"
    "  fun ref g() =>\n"
    "    f = try return then None end";

  TEST_ERRORS_1(src,
    "right side must be something that can be assigned");
}

TEST_F(VerifyTest, TryThenWithoutErrorPointHasNoElse)
{
  // The compiler adds an else None to a try with only a then clause. It isn't
  // in the type of a try whose body can't raise an error.
  const char* bodies[] = {
    "U8(1)",
    "if b then return 1 else U8(2) end",
    "(try e()? else U8(1) end)",
    "(repeat break U8(1) until g()? end)",
    "(try repeat break U8(1) until g()? end then None end)",
    "(for i in It do return i end; U8(1))"};

  for(const char* body : bodies)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class It\n"
      "  new create() => None\n"
      "  fun has_next(): Bool => false\n"
      "  fun next(): U8 ? => error\n"
      "class C\n"
      "  fun e(): U8 ? => error\n"
      "  fun g(): Bool ? => error\n"
      "  fun f(b: Bool): U8 =>\n"
      "    let x: U8 = try ") + body + " then None end\n"
      "    x";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(VerifyTest, TryThenWithDeadRepeatElseInBodyRejected)
{
  const char* bodies[] = {
    "(repeat U8(1) until b else e()? end)",
    "(try repeat U8(1) until b else error end else error end)"};

  for(const char* body : bodies)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class C\n"
      "  fun e(): U8 ? => error\n"
      "  fun f(b: Bool): U8 =>\n"
      "    let x: U8 = try ") + body + " then None end\n"
      "    x";
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), "unreachable code");
  }
}

TEST_F(VerifyTest, TryThenWithErrorPointHasElse)
{
  const char* bodies[] = {
    "g()?",
    "if g()? then error else true end",
    "(b as Bool)",
    "(try g()? else error end)",
    "(try g()? else true then g()? end)",
    "(while g()? do true else true end)",
    "(repeat true until g()? end)",
    "(repeat g()? until true end)",
    "(repeat if true then continue end; true until true else g()? end)"};

  for(const char* body : bodies)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class C\n"
      "  fun g(): Bool ? => error\n"
      "  fun f(b: (Bool | None)): Bool =>\n"
      "    let x: Bool = try ") + body + " then None end\n"
      "    x";
    SCOPED_TRACE(src);
    const char* errs[] = {"right side must be a subtype of left side", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(VerifyTest, RepeatImplicitElseIgnoresJumpsInAConditionThatCantRun)
{
  // From issue #8146. Only the expr pass finds out that the match always jumps
  // away, after the refer pass looked at the condition.
  for(const char* jump : {"continue", "break"})
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class C\n"
      "  fun f(b: Bool, c: Bool): U8 =>\n"
      "    let x: U8 = repeat\n"
      "      match b\n"
      "      | true => break U8(1)\n"
      "      | false => return 0\n"
      "      end\n"
      "    until if c then ") + jump + " else true end end\n"
      "    x";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(VerifyTest, RepeatImplicitElseReachedFromTheCondition)
{
  for(const char* jump : {"continue", "break"})
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class C\n"
      "  fun f(b: Bool, c: Bool): U8 =>\n"
      "    let x: U8 = repeat\n"
      "      if b then break U8(1) end\n"
      "      U8(2)\n"
      "    until if c then ") + jump + " else true end end\n"
      "    x";
    SCOPED_TRACE(src);
    const char* errs[] = {"right side must be a subtype of left side", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(VerifyTest, LetFieldAssignedTwiceInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g() =>\n"
    "    f = 1\n"
    "    f = 2";

  TEST_ERRORS_2(src,
    "can't assign to let field 'f' outside a constructor",
    "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInRepeatBodyInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    repeat f = 1 until c end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldAssignedInRepeatConditionInMethodRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    repeat None until (f = 1; c) end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' outside a constructor");
}

TEST_F(VerifyTest, LetFieldWithInitialiserAssignedInLoopInConstructorRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  new create(c: Bool) =>\n"
    "    while c do f = 1 end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest,
  LetFieldAssignedTwiceInConstructorPointsAtEarlierAssignment)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    if c then f = 1 end\n"
    "    f = 2";

  DO(test_expected_error_with_frame(src, "verify",
    "can't assign to let field 'f' more than once",
    "'f' may already be assigned here"));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)4, e->frame->line);
  EXPECT_EQ((size_t)15, e->frame->pos);
}

TEST_F(VerifyTest,
  LetFieldWithInitialiserAssignedInConstructorPointsAtFieldDeclaration)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  new create() =>\n"
    "    f = 1";

  DO(test_expected_error_with_frame(src, "verify",
    "can't assign to let field 'f' more than once",
    "'f' may already be assigned here"));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)2, e->frame->line);
  EXPECT_EQ((size_t)7, e->frame->pos);
}

TEST_F(VerifyTest, EmbedFieldAssignedTwiceInConstructorRejected)
{
  const char* src =
    "class Item\n"
    "  new create() => None\n"
    "class C\n"
    "  embed e: Item\n"
    "  new create() =>\n"
    "    e = Item\n"
    "    e = Item";

  TEST_ERRORS_1(src, "can't assign to embed field 'e' more than once");
}

TEST_F(VerifyTest,
  LetFieldAssignedBeforeLoopAndInLoopInConstructorReportedOnce)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    f = 1\n"
    "    while c do f = 2 end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest,
  OtherObjectLetFieldAssignedInConstructorGetsReassignError)
{
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  new create(other: C ref) =>\n"
    "    other.f = 1";

  TEST_ERRORS_1(src, "can't reassign to a let field");
}

TEST_F(VerifyTest,
  LetFieldAssignedInLoopAfterTryThatAlwaysReturnsInMethodUnreachable)
{
  // The try body returns on every path and has no error point, so the loop
  // can't run.
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  fun ref g(c: Bool) =>\n"
    "    try return then None end\n"
    "    while c do f = 1 end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, LetFieldAssignedInOuterLoopBodyAfterInnerLoopRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    while c do\n"
    "      while d do None end\n"
    "      f = 1\n"
    "    end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest, LetFieldAssignedInInnerLoopElseInOuterLoopBodyRejected)
{
  // The inner else clause is not part of the inner loop, but it is part of
  // the outer loop body. After the loop error, the compiler doesn't check that
  // f is assigned when the constructor ends.
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    while c do\n"
    "      while d do None else f = 1 end\n"
    "    end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest, LetFieldAssignedInRepeatBodyInConstructorRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    repeat f = 1 until c end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest, LetFieldAssignedInForBodyInConstructorRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(a: Array[U32] box) =>\n"
    "    for x in a.values() do f = x end\n"
    "    f = 0";

  TEST_ERRORS_2(src, "can't assign to let field 'f' in a loop",
    "can't assign to let field 'f' more than once");
}

TEST_F(VerifyTest, LetFieldAssignedInLoopInLoopConditionRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool, d: Bool) ? =>\n"
    "    while (while c do None else f = 1 end; d) do None end\n"
    "    error";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest, LetFieldAssignedInDeadRepeatConditionCompiles)
{
  // Nothing runs the condition, so it isn't a loop part.
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    f = 0\n"
    "    repeat return until (f = 1; c) end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedInRepeatConditionReachedByContinueRejected)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    repeat continue until (f = 1; c) end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest, LetFieldAssignedInThenClauseOfTryAroundLoopAllowed)
{
  // The then clause runs once, after the loop, even when an error leaves the
  // loop.
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    try while c do error end else None then f = 1 end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LetFieldAssignedInLoopAfterTryThatAlwaysContinuesUnreachable)
{
  // The try body continues on every path and has no error point, so the
  // assignment can't run.
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    f = 0\n"
    "    while c do\n"
    "      try continue then None end\n"
    "      f = 1\n"
    "    end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest,
  LetFieldAssignedInLoopAfterTryThatAlwaysReturnsInConstructorUnreachable)
{
  // The try body returns on every path and has no error point, so the loop
  // can't run.
  const char* src =
    "class C\n"
    "  let f: U32 = 0\n"
    "  new create(c: Bool) =>\n"
    "    try return then None end\n"
    "    while c do f = 1 end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(VerifyTest, LetFieldAssignedTwiceThroughThisPointsAtFieldName)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    if c then this.f = 1 end\n"
    "    this.f = 2";

  DO(test_expected_error_with_frame(src, "verify",
    "can't assign to let field 'f' more than once",
    "'f' may already be assigned here"));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)5, e->line);
  EXPECT_EQ((size_t)10, e->pos);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)4, e->frame->line);
  EXPECT_EQ((size_t)20, e->frame->pos);
}

TEST_F(VerifyTest, LetFieldAssignedThreeTimesPointsAtFirstAssignment)
{
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create() =>\n"
    "    f = 1\n"
    "    f = 2\n"
    "    f = 3";

  const char* errs[] = {
    "can't assign to let field 'f' more than once",
    "can't assign to let field 'f' more than once",
    NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->next);
  ASSERT_NE((void*)NULL, e->next->frame);
  EXPECT_EQ((size_t)4, e->next->frame->line);
}

TEST_F(VerifyTest, LetFieldAssignedAfterWithPointsAtAssignmentOnReachingPath)
{
  // Only the error reaches f = 3, and it passes f = 1, not f = 2. The walk of
  // the dispose clause made for the normal end of the with block is reused for
  // the error.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      with d = D do\n"
    "        if c then\n"
    "          f = 1\n"
    "          error\n"
    "        end\n"
    "        f = 2\n"
    "      end\n"
    "      return\n"
    "    end\n"
    "    f = 3";

  DO(test_expected_error_with_frame(src, "verify",
    "can't assign to let field 'f' more than once",
    "'f' may already be assigned here"));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)10, e->frame->line);
}

TEST_F(VerifyTest,
  LetFieldAssignedAfterNestedTryPointsAtAssignmentOnReachingPath)
{
  // Only the inner else clause's error reaches f = 3, and it passes f = 2. The
  // walk of the then clause made for the normal exit is reused for the error,
  // so the then clause must not be a no-op.
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      try\n"
    "        if c then error end\n"
    "        f = 1\n"
    "      else\n"
    "        f = 2\n"
    "        error\n"
    "      then\n"
    "        let z = c\n"
    "      end\n"
    "    else\n"
    "      f = 3\n"
    "    end";

  DO(test_expected_error_with_frame(src, "verify",
    "can't assign to let field 'f' more than once",
    "'f' may already be assigned here"));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)9, e->frame->line);
}

TEST_F(VerifyTest, LetFieldAssignedInThenClauseAndAfterPointsAtThenClause)
{
  // Both inner exits are errors that run the then clause, and the walk made for
  // the first is reused for the second. The then clause assigns f itself, so
  // the reused walk keeps its own assignment.
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      try\n"
    "        if c then error end\n"
    "      else\n"
    "        error\n"
    "      then\n"
    "        f = 1\n"
    "      end\n"
    "    else\n"
    "      f = 2\n"
    "    end";

  DO(test_expected_error_with_frame(src, "verify",
    "can't assign to let field 'f' more than once",
    "'f' may already be assigned here"));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_EQ((size_t)10, e->frame->line);
}

TEST_F(VerifyTest, LetFieldAssignedInThenClauseInLoopBodyRejected)
{
  // The then clause runs only once, through the break, but it is in the loop
  // body.
  const char* src =
    "class C\n"
    "  let f: U32\n"
    "  new create(c: Bool) =>\n"
    "    while c do\n"
    "      try break then f = 1 end\n"
    "    end";

  TEST_ERRORS_1(src, "can't assign to let field 'f' in a loop");
}

TEST_F(VerifyTest, LetFieldOfLocalNotCheckedForSingleAssignment)
{
  // Assigning a let field through a local is rejected by verify on its own; the
  // single-assignment check covers only fields of this.
  const char* src =
    "class D\n"
    "  let x: U8\n"
    "  new create() => x = 0\n"
    "class C\n"
    "  new create(c: Bool) =>\n"
    "    let o = D\n"
    "    if c then o.x = 1 end\n"
    "    o.x = 2";

  TEST_ERRORS_2(src,
    "can't reassign to a let field",
    "can't reassign to a let field");
}

TEST_F(VerifyTest, LetFieldOfEmbedFieldNotCheckedForSingleAssignment)
{
  // verify rejects assigning a let field of another object on its own.
  const char* src =
    "class D\n"
    "  let x: U8\n"
    "  new create() => x = 0\n"
    "class C\n"
    "  embed d: D\n"
    "  new create(c: Bool) =>\n"
    "    d = D\n"
    "    if c then d.x = 1 end\n"
    "    d.x = 2";

  TEST_ERRORS_2(src,
    "can't reassign to a let field",
    "can't reassign to a let field");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignNestedScopeExitsAllReported)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var a: U32\n"
    "    if c then\n"
    "      var b: U32\n"
    "      if d then b = 1 end\n"
    "    end";

  TEST_ERRORS_2(src,
    "Local variable b is not assigned a value in all code paths",
    "Local variable a is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchGuardConsumeInBodySingleError)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if var k: K iso; c and ((k = K); true) =>\n"
    "      Sink(consume k)\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignErrorInRepeatBodyDoesNotHideAssignment)
{
  // Every path through the loop assigns y, so only the read of k is an error.
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var y: U8\n"
    "    repeat\n"
    "      y = 1\n"
    "      var k: U8\n"
    "      if c and ((k = 1); true) then None end\n"
    "      k\n"
    "    until c end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignErrorInWhileBodyDoesNotHideAssignment)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var y: U8\n"
    "    while c do\n"
    "      y = 1\n"
    "      var k: U8\n"
    "      if c and ((k = 1); true) then None end\n"
    "      k\n"
    "    else\n"
    "      return\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignErrorInGuardDoesNotHideGuardLocal)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 if\n"
    "      var g: U8; var k: Bool; (c and ((k = true); true)) and k =>\n"
    "      None\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "Local variable g is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignErrorInLoopBeforeJumpDoesNotHideAssignment)
{
  // The repeat assigns y on every path, so `return 1` leaves y assigned.
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool): U8 =>\n"
    "    if d then\n"
    "      var y: U8\n"
    "      if c then\n"
    "        repeat\n"
    "          y = 1\n"
    "          var k: U8\n"
    "          if c and ((k = 1); true) then None end\n"
    "          k\n"
    "        until c end\n"
    "        return 1\n"
    "      end\n"
    "      y = 2\n"
    "      return y\n"
    "    end\n"
    "    0";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignErrorInThenClauseDoesNotHideAssignment)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var x: U8\n"
    "    try\n"
    "      x = 1\n"
    "      try error else error then\n"
    "        var k: U8\n"
    "        if c and ((k = 1); true) then None end\n"
    "        k\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReturnThroughErroringThenStillChecked)
{
  // The error path reaches `return 0` with y unassigned; the return runs the
  // then clause, which has a compile error.
  const char* src =
    "primitive Q\n"
    "  fun apply(b: Bool) ? => if b then error end\n"
    "primitive P\n"
    "  fun f(c: Bool): U8 =>\n"
    "    if c then\n"
    "      var y: U8\n"
    "      try\n"
    "        Q(c)?\n"
    "        y = 1\n"
    "        return y\n"
    "      else\n"
    "        return 0\n"
    "      then\n"
    "        var k: U8\n"
    "        if c and ((k = 1); true) then None end\n"
    "        k\n"
    "      end\n"
    "    end\n"
    "    0";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "Local variable y is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignConstructorReturnAfterErrorInLoop)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      if c then return end\n"
    "    then\n"
    "      repeat\n"
    "        f = 1\n"
    "        var k: U8\n"
    "        if c and ((k = 1); true) then None end\n"
    "        k\n"
    "      until c end\n"
    "    end\n"
    "    f = 2";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignPartialErrorInThenClauseDoesNotHideAssignment)
{
  const char* src =
    "primitive Q\n"
    "  fun apply(b: Bool) ? => if b then error end\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var x: U8\n"
    "    try\n"
    "      x = 1\n"
    "      try Q(c)? else Q(c)? then\n"
    "        var k: U8\n"
    "        if c and ((k = 1); true) then None end\n"
    "        k\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignErrorInLoopInBranchDoesNotHideAssignment)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var y: U8\n"
    "    if c then\n"
    "      repeat\n"
    "        y = 1\n"
    "        var k: U8\n"
    "        if c and ((k = 1); true) then None end\n"
    "        k\n"
    "      until c end\n"
    "    else\n"
    "      y = 2\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignErrorInLoopInCaseDoesNotHideAssignment)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 =>\n"
    "      var y: U8\n"
    "      repeat\n"
    "        y = 1\n"
    "        var k: U8\n"
    "        if c and ((k = 1); true) then None end\n"
    "        k\n"
    "      until c end\n"
    "    end";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignUnassignedInLoopLaterReadAllowed)
{
  // Only x is unassigned; y is assigned on every path through the loop.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U32 =>\n"
    "    var y: U32\n"
    "    repeat\n"
    "      var x: U32\n"
    "      if c then x = 1 end\n"
    "      y = 1\n"
    "    until true end\n"
    "    y";

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignUnassignedInLoopsAllReported)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var a: U32\n"
    "    while c do\n"
    "      var z: U32\n"
    "      None\n"
    "    end\n"
    "    while c do\n"
    "      var y: U32\n"
    "      None\n"
    "    end";

  TEST_ERRORS_3(src,
    "Local variable z is not assigned a value in all code paths",
    "Local variable y is not assigned a value in all code paths",
    "Local variable a is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignNestedScopeInConditionScopeReported)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    if var a: U8; c then\n"
    "      var b: U32\n"
    "      if d then b = 1 end\n"
    "    end";

  TEST_ERRORS_2(src,
    "Local variable b is not assigned a value in all code paths",
    "Local variable a is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignNestedScopeInCaseReported)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, d: Bool) =>\n"
    "    match x\n"
    "    | let v: U8 =>\n"
    "      var a: U8\n"
    "      if d then\n"
    "        var b: U32\n"
    "        if d then b = 1 end\n"
    "        a = 1\n"
    "      end\n"
    "    end";

  TEST_ERRORS_2(src,
    "Local variable b is not assigned a value in all code paths",
    "Local variable a is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignContinueThroughErroringThenChecked)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      var x: U8\n"
    "      if c then x = 1 end\n"
    "      try\n"
    "        continue\n"
    "      then\n"
    "        var k: U8\n"
    "        if c and ((k = 1); true) then None end\n"
    "        k\n"
    "      end\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignBreakThroughErroringThenChecked)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      var x: U8\n"
    "      if c then x = 1 end\n"
    "      try\n"
    "        break\n"
    "      then\n"
    "        var k: U8\n"
    "        if c and ((k = 1); true) then None end\n"
    "        k\n"
    "      end\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignMatchGuardAssignValueInBodySingleError)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, c: Bool): U8 =>\n"
    "    match x\n"
    "    | let v: U8 if var k: U8; c and ((k = 1); true) =>\n"
    "      k = 2\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignExhaustiveMatchWithoutElseAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(a: Bool) =>\n"
    "    var y: U32\n"
    "    match a\n"
    "    | true => y = 1\n"
    "    | false => y = 2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignRepeatWithContinueAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var y: U32\n"
    "    repeat\n"
    "      y = 1\n"
    "      if c then continue end\n"
    "    until c end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterExhaustiveMatchWithoutElseAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(a: Bool): U32 =>\n"
    "    var y: U32\n"
    "    match a\n"
    "    | true => y = 1\n"
    "    | false => y = 2\n"
    "    end\n"
    "    y";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterExhaustiveCaptureMatchWithoutElseAllowed)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "class C\n"
    "  fun f(v: (A | B)): U32 =>\n"
    "    var y: U32\n"
    "    match v\n"
    "    | let a: A => y = 1\n"
    "    | let b: B => y = 2\n"
    "    end\n"
    "    y";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterGuardedCaptureMatchWithoutElseRejected)
{
  // The guard can fail, so the match has an else path that leaves y
  // unassigned.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "class C\n"
    "  fun f(v: (A | B), c: Bool): U32 =>\n"
    "    var y: U32\n"
    "    match v\n"
    "    | let a: A if c => y = 1\n"
    "    | let b: B => y = 2\n"
    "    end\n"
    "    y";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignReadAfterRepeatWithContinueAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U32 =>\n"
    "    var y: U32\n"
    "    repeat\n"
    "      y = 1\n"
    "      if c then continue end\n"
    "    until c end\n"
    "    y";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterRepeatContinueBeforeAssignRejected)
{
  // The continue reaches the condition before y is assigned.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U32 =>\n"
    "    var y: U32\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      y = 1\n"
    "    until c end\n"
    "    y";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterTryWithContinueBeforeAssignAllowed)
{
  // The continue leaves the try before the read, so every path that reaches
  // the read assigns x.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    while c do\n"
    "      try\n"
    "        if c then continue end\n"
    "        x = 1\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      return x\n"
    "    end\n"
    "    x = 2\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterTryWithErrorBeforeAssignRejected)
{
  // The error reaches the read through the else clause with x unassigned.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    while c do\n"
    "      try\n"
    "        if c then error end\n"
    "        x = 1\n"
    "      else\n"
    "        None\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      return x\n"
    "    end\n"
    "    x = 2\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterWhileBreakInTryToAssigningElseAllowed)
{
  // A break without a value runs the else clause, which assigns x.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    while c do\n"
    "      try\n"
    "        if c then break end\n"
    "        x = 1\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "    else\n"
    "      x = 2\n"
    "    end\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterWhileBreakInTryToEmptyElseRejected)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    while c do\n"
    "      try\n"
    "        if c then break end\n"
    "        x = 1\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterRepeatThenAssignsOnContinueAllowed)
{
  // The then clause assigns x on the continue path too.
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    repeat\n"
    "      try\n"
    "        if c then continue end\n"
    "      then\n"
    "        x = 1\n"
    "      end\n"
    "    until c end\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignFieldReadAfterExhaustiveMatchWithoutElseAllowed)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(b: Bool) =>\n"
    "    match b\n"
    "    | true => f = 1\n"
    "    | false => f = 2\n"
    "    end\n"
    "    let z = f";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignFieldReadAfterPartialMatchWithoutElseRejected)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(b: Bool) =>\n"
    "    match b\n"
    "    | true => f = 1\n"
    "    end\n"
    "    let z = f\n"
    "    f = 2";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterTryWithBreakBeforeAssignAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    while c do\n"
    "      try\n"
    "        if c then break end\n"
    "        x = 1\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      return x\n"
    "    end\n"
    "    x = 2\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterTryWithReturnBeforeAssignAllowed)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      if c then return 9 end\n"
    "      x = 1\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignReadAfterTryWithBranchSkippingAssignRejected)
{
  // The path where c and d are both false reaches the read without the
  // assignment.
  const char* src =
    "class C\n"
    "  fun f(c: Bool, d: Bool): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      if c then return 9 end\n"
    "      if d then x = 1 end\n"
    "    then\n"
    "      None\n"
    "    end\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignReadInThenClauseReportedOnce)
{
  // The return and the error reach the then clause with different states of
  // y, and both leave x unassigned.
  const char* src =
    "primitive Q\n"
    "  fun apply() ? => error\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var x: U32\n"
    "    var y: U32\n"
    "    try\n"
    "      if c then Q()? end\n"
    "      y = 1\n"
    "      if c then return end\n"
    "    then\n"
    "      let z: U32 = x\n"
    "    end\n"
    "    x = 1\n"
    "    y = 1";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest, ShortCircuitConsumedReadInThenClauseReportedOnce)
{
  // The return and the error reach the then clause with different states of
  // g, and the guard consumes x on both.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive Q\n"
    "  fun apply(): U32 ? => error\n"
    "class C\n"
    "  var g: U32\n"
    "  new create(d: Bool, x: Box iso) =>\n"
    "    try\n"
    "      if d then return end\n"
    "      g = 1\n"
    "      Q()?\n"
    "    then\n"
    "      match U8(1)\n"
    "      | let q: U8 if (Sink.take(consume x); false) => None\n"
    "      else\n"
    "        Sink.take(consume x)\n"
    "      end\n"
    "      g = 2\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignTypeErrorHidesUndefinedRead)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    var x: U8\n"
    "    let y: String = U8(1)\n"
    "    let z = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignMatchOperandScopeReported)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, d: Bool) =>\n"
    "    match var a: U8; x\n"
    "    | let v: U8 =>\n"
    "      var b: U32\n"
    "      if d then b = 1 end\n"
    "    end";

  TEST_ERRORS_2(src,
    "Local variable a is not assigned a value in all code paths",
    "Local variable b is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignWhileConditionScopeReported)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while var w: U32; c do\n"
    "      var b: U32\n"
    "      if c then b = 1 end\n"
    "    end";

  TEST_ERRORS_2(src,
    "Local variable b is not assigned a value in all code paths",
    "Local variable w is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignRepeatConditionScopeReported)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      var b: U32\n"
    "      if c then b = 1 end\n"
    "    until var r: U32; c end";

  TEST_ERRORS_2(src,
    "Local variable b is not assigned a value in all code paths",
    "Local variable r is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatConditionCheckedAfterBodyError)
{
  // The condition is first walked after the body; the body's error doesn't hide
  // the condition's.
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      var k: Bool\n"
    "      if c and ((k = true); true) then None end\n"
    "      k\n"
    "    until\n"
    "      var j: Bool\n"
    "      if c and ((j = true); true) then None end\n"
    "      j\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignContinuePathCheckedAfterConditionError)
{
  // The condition has an error; the continue path still reaches the else clause
  // with y unassigned.
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var y: U8\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      y = 1\n"
    "    until\n"
    "      var k: Bool\n"
    "      if c and ((k = true); true) then None end\n"
    "      k\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "Local variable y is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignValueBreakThroughErroringThenChecked)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): (U8 | None) =>\n"
    "    while c do\n"
    "      var x: U8\n"
    "      if c then x = 1 end\n"
    "      try\n"
    "        break 0\n"
    "      then\n"
    "        var k: U8\n"
    "        if c and ((k = 1); true) then None end\n"
    "        k\n"
    "      end\n"
    "    else\n"
    "      1\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeclarationBeforeJumpInLeftSideAllowed)
{
  // The left side runs before the right side, so z is assigned before the
  // return.
  const char* src =
    "class C\n"
    "  var f: U8 = 0\n"
    "  fun ref g(b: Bool): U8 =>\n"
    "    (var z: U8; z = 1; this).f = (if b then return 0 else U8(1) end)\n"
    "    if b then return 1 else return 2 end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignDeclarationBeforeBreakInLeftSideAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U8 = 0\n"
    "  fun ref g(b: Bool): U8 =>\n"
    "    while\n"
    "      (var w: U8; w = 1; this).f = (if b then break 0 else U8(1) end)\n"
    "      b\n"
    "    do\n"
    "      1\n"
    "    else\n"
    "      2\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignRepeatedConditionWalkDoesNotHideLocal)
{
  // Only the walk of the condition after `continue` reads q unassigned, and its
  // reports are discarded after the body's error; q is still reported where its
  // scope ends.
  const char* src =
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    var q: Bool\n"
    "    repeat\n"
    "      var k: Bool\n"
    "      if c and ((k = true); true) then None end\n"
    "      k\n"
    "      if c then continue end\n"
    "      q = true\n"
    "    until q end";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "Local variable q is not assigned a value in all code paths");
}

TEST_F(VerifyTest, ShortCircuitDefiniteAssignDeadReturnInTryElseNotAnExit)
{
  // From issue #7913. The inner try's body can't raise an error, so its else
  // clause can't run.
  const char* src =
    "class C\n"
    "  fun f(): U8 =>\n"
    "    var x: U8\n"
    "    try\n"
    "      try\n"
    "        x = 1\n"
    "        return x\n"
    "      else\n"
    "        return 0\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_ERRORS_2(src,
    "try expression never results in an error",
    "try expression never results in an error");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignContinueCrossingThenReachesLaterRead)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b0 = c and (k = 1; true)\n"
    "    repeat\n"
    "      try\n"
    "        if c then continue end\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      return 1\n"
    "    until true end\n"
    "    k";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignBreakInThenOnReturnReachesLaterRead)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b0 = c and (k = 1; true)\n"
    "    repeat\n"
    "      try\n"
    "        return 1\n"
    "      then\n"
    "        if c then break end\n"
    "      end\n"
    "    until true end\n"
    "    k";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignValueBreakInThenOnReturnReachesLaterRead)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b0 = c and (k = 1; true)\n"
    "    repeat\n"
    "      try\n"
    "        return 1\n"
    "      then\n"
    "        if c then break U8(3) end\n"
    "      end\n"
    "    until true end\n"
    "    k";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(VerifyTest,
  ShortCircuitDefiniteAssignValueBreakInWhileConditionReachesLaterRead)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U8 =>\n"
    "    var k: U8\n"
    "    let b0 = c and (k = 1; true)\n"
    "    while (if c then break U8(0) end; c) do\n"
    "      return 1\n"
    "    else\n"
    "      return 2\n"
    "    end\n"
    "    k";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

// The language design's loop rule: a loop part (a condition or a body) that
// consumes a variable declared outside the part must reassign it before the
// part ends and before a break or continue leaves the part.

static const char* loop_part_header =
  "class iso K\n"
  "primitive Sink\n"
  "  fun apply(k: K iso) => None\n"
  "  fun ok(k: K iso): Bool => true\n"
  "primitive P\n"
  "  fun f() ? => error\n"
  "class C\n";

static const char* loop_exit_msg =
  "identifier 'k' is consumed when the loop exits";

TEST_F(VerifyTest, LoopPartBodyEndConsumeRejected)
{
  // The body consumes k again after reassigning it, so k is consumed when the
  // body ends.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while c do\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 11, 5, "'k' is consumed here", 13, 12);
}

TEST_F(VerifyTest, LoopPartBodyEndReassignCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while c do\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "      k = K\n"
    "    end\n"
    "    k = K";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartConsumeBeforeLoopUntouchedInsideCompiles)
{
  // A consume before the loop isn't in a loop part, so the loop doesn't have
  // to reassign k before the continue leaves the inner condition.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while c do\n"
    "      repeat None until (if d then continue end; true) end\n"
    "    end\n"
    "    k = K";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartBreakConsumeRejected)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      Sink(consume k)\n"
    "      if d then break end\n"
    "      k = K\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 12, 17, "'k' is consumed here", 11, 12);
}

TEST_F(VerifyTest, LoopPartBreakReassignCompiles)
{
  // #8024: the jump's own branch reassigns k.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      Sink(consume k)\n"
    "      if d then\n"
    "        k = K\n"
    "        break\n"
    "      end\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartContinueConsumeRejected)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      Sink(consume k)\n"
    "      if d then continue end\n"
    "      k = K\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 12, 17, "'k' is consumed here", 11, 12);
}

TEST_F(VerifyTest, LoopPartContinueReassignCompiles)
{
  // #8024: the jump's own branch reassigns k.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      Sink(consume k)\n"
    "      if d then\n"
    "        k = K\n"
    "        continue\n"
    "      end\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartConditionConsumeRejected)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    while Sink.ok(consume k) do\n"
    "      k = K\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 10, 5, "'k' is consumed here", 10, 19);
}

TEST_F(VerifyTest, LoopPartConditionReassignCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    while (let b = Sink.ok(consume k); k = K; b) do\n"
    "      None\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartConditionBreakConsumeRejected)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while (Sink(consume k); if d then break end; k = K; d) do\n"
    "      None\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 10, 39, "'k' is consumed here", 10, 17);
}

TEST_F(VerifyTest, LoopPartRepeatBodyEndConsumeRejected)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      Sink(consume k)\n"
    "    until c end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 10, 5, "'k' is consumed here", 11, 12);
}

TEST_F(VerifyTest, LoopPartRepeatConditionConsumeRejected)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      k = K\n"
    "    until Sink.ok(consume k) end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 10, 5, "'k' is consumed here", 12, 19);
}

TEST_F(VerifyTest, LoopPartRepeatReassignCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      Sink(consume k)\n"
    "      k = K\n"
    "    until (let b = Sink.ok(consume k); k = K; b) end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartConsumeOnOneBranchRejected)
{
  // A consume before the loop reaches the body's end too, but the branch's
  // consume is in the body, so the body must reassign k.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while c do\n"
    "      if d then\n"
    "        k = K\n"
    "        Sink(consume k)\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 11, 5, "'k' is consumed here", 14, 14);
}

TEST_F(VerifyTest, LoopPartBreakLeavesBodyAfterReassignRejected)
{
  // From #8009's corpus (LB04): the body reassigns k and consumes it again
  // before the break. The valueless break runs the else clause, which
  // reassigns k for the code after the loop.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while c do\n"
    "      k = K\n"
    "      if d then Sink(consume k); break end\n"
    "    else\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 13, 34, "'k' is consumed here", 13, 22);
}

TEST_F(VerifyTest, LoopPartInnerLoopConsumeRejected)
{
  // The inner body consumes k, and only the outer body reassigns it.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      while d do\n"
    "        Sink(consume k)\n"
    "      end\n"
    "      k = K\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 11, 7, "'k' is consumed here", 12, 14);
}

TEST_F(VerifyTest, LoopPartBodyConsumesConditionLocalRejected)
{
  // An unparenthesized condition's local is outside the body.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    while var k: K iso = K; c do\n"
    "      Sink(consume k)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 9, 5, "'k' is consumed here", 10, 12);
}

TEST_F(VerifyTest, LoopPartConditionConsumesConditionLocalCompiles)
{
  // An unparenthesized condition's local belongs to the loop, so the
  // condition doesn't have to reassign it, and the body, which doesn't
  // consume it, doesn't either.
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    while let k: K iso = K; Sink.ok(consume k) do\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartErrorExitCompiles)
{
  // Code doesn't have to reassign k before an error leaves the loop.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      while c do\n"
    "        Sink(consume k)\n"
    "        error\n"
    "      end\n"
    "    else\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartErrorExitThenLaterLoopCompiles)
{
  // The consume is in the first loop, which an error leaves, not in the second
  // loop's body.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      while c do\n"
    "        Sink(consume k)\n"
    "        error\n"
    "      end\n"
    "    end\n"
    "    while c do\n"
    "      None\n"
    "    end\n"
    "    k = K";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartThisConsumeRejected)
{
  const char* src =
    "primitive Sink\n"
    "  fun apply(c: C iso) => None\n"
    "class C\n"
    "  fun iso f(c: Bool) =>\n"
    "    while c do\n"
    "      Sink(consume this)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'this' is consumed when the loop exits");
  check_error_info(0, 5, 5, "'this' is consumed here", 6, 12);
}

TEST_F(VerifyTest, BreakThroughThenReportsTheBreakThatLeavesConsume)
{
  // Two breaks run the same then clause. Only the second leaves k consumed,
  // so the error is at the second break, not at the first or at the try.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      try\n"
    "        if d then break end\n"
    "        Sink(consume k)\n"
    "        if d then break end\n"
    "        k = K\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 14, 19, "'k' is consumed here", 13, 14);
}

TEST_F(VerifyTest, BreakThroughThenReportsTheBreakThatLeavesConsumeOfThis)
{
  // As BreakThroughThenReportsTheBreakThatLeavesConsume, for `this`, which
  // can't be assigned again, so the body's end also reports it.
  const char* src =
    "primitive Sink\n"
    "  fun apply(c: C iso) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "class C\n"
    "  fun iso g(c: Bool, d: Bool) =>\n"
    "    while c do\n"
    "      try\n"
    "        if d then break end\n"
    "        Sink(consume this)\n"
    "        if d then break end\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "    end";

  TEST_ERRORS_2(src, "identifier 'this' is consumed when the loop exits",
    "identifier 'this' is consumed when the loop exits");
  check_error_info(0, 11, 19, "'this' is consumed here", 10, 14);
  check_error_info(1, 7, 5, "'this' is consumed here", 10, 14);
}

TEST_F(VerifyTest, BreakThroughThenAfterInnerLoopAndOwnConsumeReportsOwn)
{
  // Both breaks leave k consumed in the outer body. The first break's consume
  // is the inner loop's, which the inner loop's end reported. The second
  // break's consume is its own, so the second break reports it, although it
  // runs the then clause from a state that differs from the first break's
  // only in whether the consume is reported.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool, e: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      try\n"
    "        if d then\n"
    "          while c do Sink(consume k) end\n"
    "          break\n"
    "        end\n"
    "        if e then\n"
    "          Sink(consume k)\n"
    "          break\n"
    "        end\n"
    "      then\n"
    "        Sink.ok(K)\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 13, 11, "'k' is consumed here", 13, 27);
  check_error_info(1, 18, 11, "'k' is consumed here", 17, 16);
}

TEST_F(VerifyTest, BreakThroughConsumingThenReportsAtBreak)
{
  // The then clause that the break runs consumes k.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      try\n"
    "        if d then break end\n"
    "        P.f()?\n"
    "      then\n"
    "        Sink(consume k)\n"
    "      end\n"
    "      k = K\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 12, 19, "'k' is consumed here", 15, 14);
}

TEST_F(VerifyTest, BreakThroughReassigningThenCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      try\n"
    "        Sink(consume k)\n"
    "        if d then break end\n"
    "      then\n"
    "        k = K\n"
    "      end\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopExitInThenClauseReportedOnce)
{
  // #8033: the walker walks the then clause once for each distinct exit state.
  // The loop in it is reported once.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "primitive Q\n"
    "  fun apply(): U32 ? => error\n"
    "class C\n"
    "  var g: U32\n"
    "  new create(d: Bool, x: Box iso) =>\n"
    "    var y: Box iso = consume x\n"
    "    try\n"
    "      if d then return end\n"
    "      g = 1\n"
    "      Q()?\n"
    "    then\n"
    "      while d do\n"
    "        Sink.take(consume y)\n"
    "      end\n"
    "      g = 2\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'y' is consumed when the loop exits");
}

TEST_F(VerifyTest, ConsumedThisInThenClauseReportedOnce)
{
  // #8033: the walker walks the then clause once for each distinct exit state.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: C iso) => None\n"
    "  fun take2(b: Box iso) => None\n"
    "primitive Q\n"
    "  fun apply(): U32 ? => error\n"
    "class C\n"
    "  fun iso f(d: Bool, z: Box iso) =>\n"
    "    var w: Box iso = consume z\n"
    "    try\n"
    "      if d then Sink.take2(consume w); return end\n"
    "      Q()?\n"
    "    then\n"
    "      Sink.take(consume this)\n"
    "      Sink.take(consume this)\n"
    "    end";

  TEST_ERRORS_1(src, "can't use a consumed 'this' in an expression");
  check_error_info(0, 15, 25, "'this' is consumed here", 14, 17);
}

TEST_F(VerifyTest, ThisLoopExitInThenClauseReportedOnce)
{
  // #8033: the walker walks the then clause once for each distinct exit state.
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: C iso) => None\n"
    "  fun take2(b: Box iso) => None\n"
    "primitive Q\n"
    "  fun apply(): U32 ? => error\n"
    "class C\n"
    "  fun iso f(d: Bool, z: Box iso) =>\n"
    "    var w: Box iso = consume z\n"
    "    try\n"
    "      if d then Sink.take2(consume w); return end\n"
    "      Q()?\n"
    "    then\n"
    "      while d do Sink.take(consume this) end\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'this' is consumed when the loop exits");
}

TEST_F(VerifyTest, ConsumedReadNamesConsume)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    if c then Sink(consume k) end\n"
    "    Sink(consume k)";

  TEST_ERRORS_1(src.c_str(),
    "can't use a consumed local or field in an expression");
  check_error_info(0, 11, 18, "'k' is consumed here", 10, 20);
}

TEST_F(VerifyTest, ConsumedReadNamesAutomaticConsume)
{
  // The body's k is in a return position, so the read consumes it.
  std::string src = std::string(loop_part_header) +
    "  fun f(): K iso^ =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      P.f()?\n"
    "      k\n"
    "    else\n"
    "      K\n"
    "    then\n"
    "      let t: K tag = k\n"
    "    end";

  TEST_ERRORS_1(src.c_str(),
    "can't use a consumed local or field in an expression");
  check_error_info(0, 16, 22,
    "'k' is consumed automatically here because it is returned", 12, 7);
}

TEST_F(VerifyTest, LoopReuseNamesBodyConsume)
{
  // The body leaves k as the state before the loop does, so the condition's
  // walk from the body's end reuses its first walk. The consume that the read
  // names is the body's, as a new walk would give.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while c do\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end\n"
    "    let t: K tag = k";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg,
    "can't use a consumed local or field in an expression");
  check_error_info(1, 15, 20, "'k' is consumed here", 13, 12);
}

// Programs from #7946, #7787 and #7295, each with, where one exists, a
// rejected partner that differs in one construct.

TEST_F(VerifyTest, Issue7946ConsumeInAssignmentAroundLoopCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    k = (Sink(consume k); while c do try P.f()? end end; K)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7946ConsumeInAssignmentAroundForCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    k = (Sink(consume k); for i in Iter do None end; K)\n"
    "class Iter\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): U8 ? => error";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7946FieldConsumeInAssignmentAroundLoopCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(h: H, c: Bool) =>\n"
    "    h.k = (Sink(consume h.k); while c do try P.f()? end end; K)\n"
    "class H\n"
    "  var k: K iso = K";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7946BreakInInnerRepeatConditionCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while c do repeat None until (if d then break end; true) end end\n"
    "    k = K";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7946BreakInInnerRepeatBodyCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    Sink(consume k)\n"
    "    while c do repeat if d then break end until d end end\n"
    "    k = K";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7946ReassignInTryInLoopCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      try k = (Sink(consume k); try P.f()? end; K); P.f()? end\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7946ContinueLeavesAssignmentConsumedRejected)
{
  // The unsound program from #7946: the continue leaves the body with k
  // consumed when d is false.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      k = (Sink(consume k)\n"
    "        try error else if d then k = K end end\n"
    "        if d then continue end\n"
    "        K)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 13, 19, "'k' is consumed here", 11, 17);
}

TEST_F(VerifyTest, Issue7787ConsumeInIfConditionCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    if Sink.ok(consume k) then\n"
    "      k = K\n"
    "    else\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7787ConsumeInIfConditionOneBranchRejected)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    if Sink.ok(consume k) then\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_ERRORS_1(src.c_str(),
    "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, Issue7787ConsumeInElseifConditionCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    if c then\n"
    "      None\n"
    "    elseif Sink.ok(consume k) then\n"
    "      k = K\n"
    "    else\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7787ConsumeInMatchOperandCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    match Sink.ok(consume k)\n"
    "    | true => k = K\n"
    "    else\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7787ConsumeInIfConditionInTryCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      if Sink.ok(consume k) then P.f()?; k = K else k = K end\n"
    "    else\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7787ConsumeInIfConditionInLoopCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      if Sink.ok(consume k) then k = K else k = K end\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7295ReassignInTryInLoopCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  var keep: (K | None) = None\n"
    "  fun ref f(d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while d do\n"
    "      try\n"
    "        keep = consume k\n"
    "        P.f()?\n"
    "        k = K\n"
    "      else\n"
    "        k = K\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7295LoopInTryCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  var keep: (K | None) = None\n"
    "  fun ref f(d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    try\n"
    "      while d do\n"
    "        keep = consume k\n"
    "        k = K\n"
    "      end\n"
    "      P.f()?\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, Issue7295ElseLeavesConsumedRejected)
{
  // The else clause doesn't reassign k, so a path can end the body with k
  // consumed, which the loop rule rejects.
  std::string src = std::string(loop_part_header) +
    "  var keep: (K | None) = None\n"
    "  fun ref f(d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while d do\n"
    "      try\n"
    "        keep = consume k\n"
    "        P.f()?\n"
    "        k = K\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
}

TEST_F(VerifyTest, ConsumeBeforeIfWithExhaustiveJumpingMatchCompiles)
{
  // Every case of the match returns, so no path leaves the if with s
  // consumed.
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "class iso K\n"
    "class C\n"
    "  fun f(v: (A | B), c: Bool): K iso^ =>\n"
    "    var s: K iso = K\n"
    "    if c then\n"
    "      let t = consume s\n"
    "      match v\n"
    "      | A => return consume t\n"
    "      | B => return K\n"
    "      end\n"
    "    end\n"
    "    consume s";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ConsumeBeforeIfWithNonExhaustiveMatchRejected)
{
  const char* src =
    "primitive A\n"
    "primitive B\n"
    "class iso K\n"
    "class C\n"
    "  fun f(v: (A | B), c: Bool): K iso^ =>\n"
    "    var s: K iso = K\n"
    "    if c then\n"
    "      let t = consume s\n"
    "      match v\n"
    "      | A => return consume t\n"
    "      end\n"
    "    end\n"
    "    consume s";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ConstructorShorthandOnConsumedUntypedLocalRejected)
{
  // An untyped local has no written type for the constructor shorthand, so
  // `s.create()` reads s.
  const char* src =
    "class Item\n"
    "  new iso create() => None\n"
    "primitive Sink\n"
    "  fun take(i: Item iso) => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    var s = Item\n"
    "    Sink.take(consume s)\n"
    "    s = s.create()";

  TEST_ERRORS_1(src, "can't use a consumed local or field in an expression");
}

TEST_F(VerifyTest, ConstructorShorthandOnConsumedTypedLocalCompiles)
{
  const char* src =
    "class Item\n"
    "  new iso create() => None\n"
    "primitive Sink\n"
    "  fun take(i: Item iso) => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    var s: Item iso = Item\n"
    "    Sink.take(consume s)\n"
    "    s = s.create()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LoopPartAutomaticConsumeRejected)
{
  // The body is in a return position, so the read of k consumes it.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool): K iso^ =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      k\n"
    "    else\n"
    "      K\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 10, 5,
    "'k' is consumed automatically here because it is returned", 11, 7);
}

TEST_F(VerifyTest, LoopPartNestedConsumeReportedOnce)
{
  // The inner body's end reports k. The outer body ends with the same
  // consume, which isn't reported again.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      while c do\n"
    "        Sink(consume k)\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 11, 7, "'k' is consumed here", 12, 14);
}

// `depth` nested while loops around `inner`, in a method that declares k
// outside them. Each loop is on its own line.
static std::string nested_while_src(int depth, const char* inner)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n";

  for(int i = 0; i < depth; i++)
    src += "    while c do\n";

  src += inner;

  for(int i = 0; i < depth; i++)
    src += "    end\n";

  return src;
}

TEST_F(VerifyTest, LoopPartDeeplyNestedConsumeReportedOnce)
{
  const int depth = 12;
  std::string src = nested_while_src(depth, "    Sink(consume k)\n");

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 9 + depth, 5, "'k' is consumed here", 10 + depth, 10);
}

TEST_F(VerifyTest, LoopPartInnermostConsumesEachOuterBodyLocalRejected)
{
  // Each loop's body declares a local, and the innermost body consumes every
  // local without a reassign. The innermost loop reports each local declared
  // outside it. The first walk of every enclosing loop fails, so the loop
  // walks its body again quietly, and a loop inside that quiet walk doesn't
  // walk its own body again. Without that, the time doubles with each level,
  // so this depth would not finish.
  const int depth = 32;
  std::string src =
    "primitive Sink\n"
    "  fun apply(s: String iso) => None\n"
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    var v0: String iso = recover String end\n";

  for(int i = 1; i <= depth; i++)
  {
    src += "    while c do\n";
    src += "    var v" + std::to_string(i) +
      ": String iso = recover String end\n";
  }

  for(int i = 0; i <= depth; i++)
    src += "    if c then Sink(consume v" + std::to_string(i) + ") end\n";

  for(int i = 0; i < depth; i++)
    src += "    end\n";

  DO(test_error(src.c_str(), "verify"));
  ASSERT_EQ((size_t)depth, errors_get_count(opt.check.errors));
  errormsg_t* e = errors_get_first(opt.check.errors);

  // The errors come in the order of the consumes that they name.
  for(int k = 0; k < depth; k++, e = e->next)
  {
    EXPECT_EQ((size_t)(4 + (2 * depth)), e->line);
    EXPECT_EQ((size_t)5, e->pos);
    std::string msg = "identifier 'v" + std::to_string(k) +
      "' is consumed when the loop exits";
    EXPECT_STREQ(msg.c_str(), e->msg);
    ASSERT_NE((void*)NULL, e->frame);
    EXPECT_STREQ(("'v" + std::to_string(k) + "' is consumed here").c_str(),
      e->frame->msg);
    EXPECT_EQ((size_t)(6 + (2 * depth) + k), e->frame->line);
    EXPECT_EQ((size_t)20, e->frame->pos);
  }
}

TEST_F(VerifyTest, LoopInWhileConditionCarriesConsumeToReadAfterLoop)
{
  // The inner loop's continue leaves k consumed, and its next iteration ends
  // the loop with k still consumed, so k is consumed after the outer loop
  // when its body ends and the condition is false. The outer loop's first
  // walk fails, so the walks of its condition from the back edge are quiet,
  // but they still walk the inner loop's body a second time.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while\n"
    "      k = K\n"
    "      while c do\n"
    "        if c then Sink(consume k); continue end\n"
    "        None\n"
    "      else\n"
    "        k = K\n"
    "      end\n"
    "      c\n"
    "    do\n"
    "      None\n"
    "    else\n"
    "      k = K\n"
    "    end\n"
    "    Sink(consume k)";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg,
    "can't use a consumed local or field in an expression");
  check_error_info(0, 13, 36, "'k' is consumed here", 13, 24);
  check_error_info(1, 24, 18, "'k' is consumed here", 13, 24);
}

TEST_F(VerifyTest, LoopPartConsumeAtDepth64Rejected)
{
  // sc_depth_bit clamps loop depths past 63 to bit 63, so the consume can be
  // reported more than once. Without the clamp, the shift at depth 64 is
  // undefined and the bit checks assert.
  const int depth = 64;
  std::string src = nested_while_src(depth, "    Sink(consume k)\n");

  DO(test_error(src.c_str(), "verify"));
  DO(check_every_error(loop_exit_msg));
  check_error_info(0, 9 + depth, 5, "'k' is consumed here", 10 + depth, 10);
}

TEST_F(VerifyTest, LoopPartConsumeAndReassignAtDepth70Compiles)
{
  // The compiler neither asserts nor reports a consume past depth 63 that the
  // body reassigns.
  const int depth = 70;
  std::string src = nested_while_src(depth,
    "    Sink(consume k)\n"
    "    k = K\n");

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartNestedBreakConsumeReportedOnce)
{
  // The inner break reports k. The outer body ends with the same consume,
  // which isn't reported again.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      while c do\n"
    "        Sink(consume k)\n"
    "        break\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 13, 9, "'k' is consumed here", 12, 14);
}

TEST_F(VerifyTest, LoopPartBreakAndBodyEndBothReported)
{
  // The break and the body's end leave the same part, so each exit reports
  // the consume.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      Sink(consume k)\n"
    "      if d then break end\n"
    "    end";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 12, 17, "'k' is consumed here", 11, 12);
  check_error_info(1, 10, 5, "'k' is consumed here", 11, 12);
}

TEST_F(VerifyTest, LoopPartOuterConsumeAfterInnerLoopReported)
{
  // The outer body consumes k again after the inner loop, so its end reports
  // its own consume.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      while c do\n"
    "        Sink(consume k)\n"
    "      end\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 11, 7, "'k' is consumed here", 12, 14);
  check_error_info(1, 10, 5, "'k' is consumed here", 15, 12);
}

TEST_F(VerifyTest, LoopPartBreakAfterInnerLoopConsumeReportedOnce)
{
  // The inner loop's end reports k. The outer loop's break and the outer
  // body's end carry only that consume, so they don't report it again.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      while c do Sink(consume k) end\n"
    "      if d then break end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 11, 7, "'k' is consumed here", 11, 23);
}

TEST_F(VerifyTest, LoopPartContinueAfterInnerLoopConsumeReportedOnce)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      while c do Sink(consume k) end\n"
    "      if d then continue end\n"
    "      k = K\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 11, 7, "'k' is consumed here", 11, 23);
}

TEST_F(VerifyTest, LoopPartBreakAfterTwoInnerLoopsConsumeReportedOnce)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      while c do\n"
    "        while c do Sink(consume k) end\n"
    "        if d then break end\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 12, 9, "'k' is consumed here", 12, 25);
}

TEST_F(VerifyTest, LoopPartInnerBreakAndOuterConsumeBothReported)
{
  // One branch consumes k in an inner loop whose break reports it. The other
  // branch consumes k in the outer body, so the outer body's end reports that
  // consume.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      if d then\n"
    "        while c do\n"
    "          Sink(consume k)\n"
    "          break\n"
    "        end\n"
    "      else\n"
    "        Sink(consume k)\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 14, 11, "'k' is consumed here", 13, 16);
  check_error_info(1, 10, 5, "'k' is consumed here", 17, 14);
}

TEST_F(VerifyTest, LoopPartInnerBreakReassignsAndOuterConsumeReported)
{
  // As LoopPartInnerBreakAndOuterConsumeBothReported, with the inner loop
  // fixed: the outer body's end still reports the other branch's consume.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      if d then\n"
    "        while c do\n"
    "          Sink(consume k)\n"
    "          k = K\n"
    "          break\n"
    "        end\n"
    "      else\n"
    "        Sink(consume k)\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 10, 5, "'k' is consumed here", 18, 14);
}

TEST_F(VerifyTest, LoopPartInnerLoopEndAndOuterConsumeOnOtherPathReported)
{
  // On one path the outer body consumes k before the inner loop, and the
  // inner body doesn't reassign it. On the other path the inner body
  // consumes k. The inner loop's end reports the inner consume; the outer
  // body's end reports the outer one. The outer report's Info line can name
  // either consume, so only its position is checked.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      Sink(consume k)\n"
    "      while c do\n"
    "        if d then\n"
    "          k = K\n"
    "          Sink(consume k)\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 12, 7, "'k' is consumed here", 15, 16);
  check_error_at(1, 10, 5);
}

TEST_F(VerifyTest, LoopPartInnerErrorExitConsumeReportedAtOuterEnd)
{
  // The inner loop's end reports its consume. An error also takes the
  // consume out of the inner loop, to the try in the outer body, which
  // doesn't check the loop rule. So the outer body's end reports it too.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      try\n"
    "        while c do\n"
    "          Sink(consume k)\n"
    "          if d then error end\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 12, 9, "'k' is consumed here", 13, 16);
  check_error_info(1, 10, 5, "'k' is consumed here", 13, 16);
}

TEST_F(VerifyTest, LoopPartConditionAndBodyEndsBothReported)
{
  // The condition and the body each consume k, and each end reports its own
  // consume at the while.
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    while Sink.ok(consume k) do\n"
    "      k = K\n"
    "      Sink(consume k)\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 10, 5, "'k' is consumed here", 10, 19);
  check_error_info(1, 10, 5, "'k' is consumed here", 12, 12);
}

TEST_F(VerifyTest, LoopPartConditionReassignsAndBodyEndReported)
{
  // The condition reassigns k after consuming it, so only the body's end
  // reports k.
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    while\n"
    "      Sink(consume k)\n"
    "      k = K\n"
    "      true\n"
    "    do\n"
    "      Sink(consume k)\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 10, 5, "'k' is consumed here", 15, 12);
}

TEST_F(VerifyTest, LoopPartRepeatConditionAndBodyEndsBothReported)
{
  // As LoopPartConditionAndBodyEndsBothReported, for a repeat.
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      Sink(consume k)\n"
    "    until\n"
    "      k = K\n"
    "      Sink.ok(consume k)\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 10, 5, "'k' is consumed here", 11, 12);
  check_error_info(1, 10, 5, "'k' is consumed here", 14, 15);
}

TEST_F(VerifyTest, TryInDeadRepeatConditionWithBreakCompiles)
{
  // The body always breaks, so the condition can't run. The condition still
  // holds a break that passes through a try's then clause.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      break\n"
    "    until\n"
    "      let s: K iso = K\n"
    "      try\n"
    "        Sink(consume s)\n"
    "        if c then break end\n"
    "        if c then error end\n"
    "        None\n"
    "      then\n"
    "        None\n"
    "      end\n"
    "      true\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartErrorInTryElseCarriesConsumeToOuterLoop)
{
  // The inner loop's body always raises an error, so it never ends. An error
  // exit doesn't check the loop rule, so the error carries the consume out of
  // the inner loop, through the else clause of the inner try, and the outer
  // body's end reports k.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      try\n"
    "        try\n"
    "          error\n"
    "        else\n"
    "          while c do\n"
    "            Sink(consume k)\n"
    "            error\n"
    "          end\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 10, 5, "'k' is consumed here", 16, 18);
}

TEST_F(VerifyTest, LoopPartErrorInWithCarriesConsumeToOuterLoop)
{
  // As LoopPartErrorInTryElseCarriesConsumeToOuterLoop, with the error
  // leaving the inner loop through a with.
  std::string src = std::string(loop_part_header) +
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class E\n"
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      try\n"
    "        with d = D do\n"
    "          while c do\n"
    "            Sink(consume k)\n"
    "            error\n"
    "          end\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 14, 5, "'k' is consumed here", 18, 18);
}

TEST_F(VerifyTest, LoopPartPartialCallInTryElseCarriesConsumeToOuterLoop)
{
  // The inner loop's end reports k. The partial call's error also takes the
  // consume out of the inner loop, through the else clause of the inner try,
  // so the outer body's end reports it too.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      try\n"
    "        try\n"
    "          error\n"
    "        else\n"
    "          while c do\n"
    "            Sink(consume k)\n"
    "            P.f()?\n"
    "          end\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 15, 11, "'k' is consumed here", 16, 18);
  check_error_info(1, 10, 5, "'k' is consumed here", 16, 18);
}

TEST_F(VerifyTest, LoopPartInnerContinueConsumeReportedOnce)
{
  // The inner continue reports k. The outer body ends with the same consume,
  // which isn't reported again.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      while c do\n"
    "        Sink(consume k)\n"
    "        continue\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 13, 9, "'k' is consumed here", 12, 14);
}

TEST_F(VerifyTest, LoopPartInnerValueBreakConsumeReportedOnce)
{
  // As LoopPartInnerContinueConsumeReportedOnce, with a break that has a
  // value.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      let r = while c do\n"
    "        Sink(consume k)\n"
    "        break U8(1)\n"
    "      else\n"
    "        U8(0)\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 13, 9, "'k' is consumed here", 12, 14);
}

TEST_F(VerifyTest, LoopPartInnerLoopOnOtherPathNamesOuterConsume)
{
  // One path keeps the outer body's consume. The other path reassigns k and
  // consumes it in an inner loop, whose end reports it. The outer body's end
  // reports k with the consume that no exit reported.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n"
    "    var k: K iso = K\n"
    "    while c do\n"
    "      Sink(consume k)\n"
    "      while c do\n"
    "        if d then\n"
    "          None\n"
    "        else\n"
    "          k = K\n"
    "          while c do Sink(consume k) end\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    k = K";

  TEST_ERRORS_2(src.c_str(), loop_exit_msg, loop_exit_msg);
  check_error_info(0, 17, 11, "'k' is consumed here", 17, 27);
  check_error_info(1, 10, 5, "'k' is consumed here", 11, 12);
}

TEST_F(VerifyTest, LoopInDeadRepeatConditionConsumeCompiles)
{
  // The body always breaks, so nothing runs the condition or the loop in it.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      break\n"
    "    until\n"
    "      while c do Sink(consume k) end\n"
    "      true\n"
    "    end\n"
    "    k = K";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopInDeadRepeatConditionBreakConsumeCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var k: K iso = K\n"
    "    repeat\n"
    "      break\n"
    "    until\n"
    "      while c do Sink(consume k); break end\n"
    "      true\n"
    "    end\n"
    "    k = K";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, BreaksThroughNestedThenClausesCompiles)
{
  // Each try holds six breaks that leave different states, and its then
  // clause holds the next loop. Breaks that leave no consume share one walk
  // of the then clause. Without that sharing, the time grows at least six
  // times with each level, so this depth would not finish.
  const int depth = 14;
  const int breaks = 6;
  std::string src = "primitive P\n  fun f(c: Bool) =>\n";

  for(int d = 0; d < depth; d++)
  {
    for(int i = 0; i < breaks; i++)
      src += "    var v" + std::to_string(d) + "_" + std::to_string(i) +
        ": U8\n";
  }

  std::string body = "None";

  for(int d = depth - 1; d >= 0; d--)
  {
    std::string level = "while c do try ";

    for(int i = 0; i < breaks; i++)
      level += "if c then v" + std::to_string(d) + "_" + std::to_string(i) +
        " = 1; break end; ";

    level += "if c then error end; None then " + body + " end end";
    body = level;
  }

  src += "    " + body + "\n";

  for(int d = 0; d < depth; d++)
  {
    for(int i = 0; i < breaks; i++)
      src += "    v" + std::to_string(d) + "_" + std::to_string(i) +
        " = 0\n";
  }

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, BreaksThroughNestedThenClausesConsumingBodyLocalsCompiles)
{
  // As BreaksThroughNestedThenClausesCompiles, with each try body consuming a
  // local of its loop's body first. The loop rule doesn't check a local of the
  // part, so the breaks still share one walk of the then clause. Without that
  // sharing, the time grows at least six times with each level, so this depth
  // would not finish.
  const int depth = 14;
  const int breaks = 6;
  std::string src =
    "primitive Sink\n  fun apply(s: String iso) => None\n"
    "primitive P\n  fun f(c: Bool) =>\n";

  for(int d = 0; d < depth; d++)
  {
    for(int i = 0; i < breaks; i++)
      src += "    var v" + std::to_string(d) + "_" + std::to_string(i) +
        ": U8\n";
  }

  std::string body = "None";

  for(int d = depth - 1; d >= 0; d--)
  {
    std::string s = "s" + std::to_string(d);
    std::string level = "while c do let " + s +
      ": String iso = recover String end; try Sink(consume " + s + "); ";

    for(int i = 0; i < breaks; i++)
      level += "if c then v" + std::to_string(d) + "_" + std::to_string(i) +
        " = 1; break end; ";

    level += "if c then error end; None then " + body + " end end";
    body = level;
  }

  src += "    " + body + "\n";

  for(int d = 0; d < depth; d++)
  {
    for(int i = 0; i < breaks; i++)
      src += "    v" + std::to_string(d) + "_" + std::to_string(i) +
        " = 0\n";
  }

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, ErrorExitsOfInnerLoopsThroughNestedThenClausesCompiles)
{
  // Each try's body is a repeat that consumes its own local, and an error
  // takes the consume out of the repeat. The else clause breaks, and the then
  // clause holds the next try. The break and the try's end reach the then
  // clause with the same statuses, and on neither path can the repeat's local
  // get a loop-exit error. So they share one walk of the then clause. Without
  // that sharing, the time doubles with each level, so this depth would not
  // finish.
  const int depth = 40;
  std::string src =
    "primitive Sink\n  fun apply(s: String iso) => None\n"
    "primitive P\n  fun f(c: Bool) =>\n";
  std::string body = "None";

  for(int d = depth - 1; d >= 0; d--)
  {
    std::string w = "w" + std::to_string(d);
    body = "try repeat var " + w + ": String iso = recover String end; "
      "Sink(consume " + w + "); if c then error end until c end "
      "else break then " + body + " end";
  }

  src += "    while c do " + body + " end\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest,
  ReturnAndErrorWithConsumedTryLocalThroughNestedThenClausesCompiles)
{
  // Each try's body declares a local, so the outer loop's body holds its
  // declaration. One path consumes it and returns. The other consumes it in a
  // repeat whose body always raises an error, and the else clause ends the
  // try. No exit can report the consume, so the return and the try's end
  // reach the then clause in states that compare equal (sc_state_equal) and
  // share one walk of it. Without that sharing, the time doubles with each
  // level, so this depth would not finish.
  const int depth = 40;
  std::string src =
    "primitive Sink\n  fun apply(s: String iso) => None\n"
    "primitive P\n  fun f(c: Bool) =>\n";
  std::string body = "None";

  for(int d = depth - 1; d >= 0; d--)
  {
    std::string x = "x" + std::to_string(d);
    body = "try let " + x + ": String iso = recover String end; "
      "if c then Sink(consume " + x + "); return end; "
      "repeat Sink(consume " + x + "); error until c end "
      "else None then " + body + " end";
  }

  src += "    while c do " + body + " end\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, ExitsOfWhileConditionLocalsThroughNestedThenClausesCompiles)
{
  // Each try's body is a while whose condition declares a local. The condition
  // consumes the local and raises an error, and the body consumes it and
  // returns. Neither exit checks the loop rule. Both go to the outer loop's
  // body, which holds the local's declaration, so no exit can report the
  // consume on either path. The two paths reach the then clause with the same
  // statuses and share one walk of it. Without that sharing, the time doubles
  // with each level, so this depth would not finish.
  const int depth = 40;
  std::string src =
    "primitive Sink\n  fun apply(s: String iso) => None\n"
    "primitive P\n  fun f(c: Bool) =>\n";
  std::string body = "None";

  for(int d = depth - 1; d >= 0; d--)
  {
    std::string x = "x" + std::to_string(d);
    body = "try while let " + x + ": String iso = recover String end; "
      "if c then Sink(consume " + x + "); error end; c do "
      "if c then Sink(consume " + x + "); return end end "
      "else None then " + body + " end";
  }

  src += "    while c do " + body + " end\n";

  TEST_COMPILE(src.c_str());
}

static const char* ephemeral_hint =
  "this would be possible if the subcap were more ephemeral. "
  "Perhaps you meant to consume this variable";

static const char* maybe_consumed_a =
  "'a' may already have been consumed; if it isn't, perhaps you meant to "
  "consume it";

TEST_F(VerifyTest, ConsumedLocalArgumentHintSaysMayBeConsumed)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    Sink(a)";

  TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 11, 10);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedParamBehaviourArgumentHintSaysMayBeConsumed)
{
  const char* src =
    "class iso K\n"
    "actor A\n"
    "  be take(k: K iso) => None\n"
    "actor B\n"
    "  be f(x: A, a: K iso) =>\n"
    "    x.take(consume a)\n"
    "    x.take(a)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 7, 12);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedVarAssignmentHintSaysMayBeConsumed)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var a: K iso = K\n"
    "    Sink(consume a)\n"
    "    let c: K iso = a";

  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  check_info_at(maybe_consumed_a, 11, 20);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedFfiArgumentHintSaysMayBeConsumed)
{
  const char* src =
    "use @take[None](k: K iso)\n"
    "class iso K\n"
    "primitive P\n"
    "  fun f(a: K iso) =>\n"
    "    let b: K iso = consume a\n"
    "    @take(a)";

  TEST_ERRORS_1(src, "argument not a assignable to parameter");
  check_info_at(maybe_consumed_a, 6, 11);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedParenthesizedArgumentHintSaysMayBeConsumed)
{
  // The note is at the reference inside the parentheses.
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    Sink(((a)))";

  TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 11, 12);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedTupleElementAssignmentHintSaysMayBeConsumed)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    let t: (U8, K iso) = (1, a)";

  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  check_info_at(maybe_consumed_a, 11, 30);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedTupleElementArgumentHintSaysMayBeConsumed)
{
  std::string src = std::string(loop_part_header) +
    "  fun g(t: (K iso, U8)) => None\n"
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    g((a, 1))";

  TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 12, 8);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedArrayElementHintSaysMayBeConsumed)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    let arr: Array[K iso] = [a]";

  TEST_ERRORS_1(src.c_str(),
    "array element not a subtype of specified array type");
  check_info_at(maybe_consumed_a, 11, 30);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedReceiverHintSaysMayBeConsumed)
{
  const char* src =
    "class iso K\n"
    "  fun iso take() => None\n"
    "primitive P\n"
    "  fun f(a: K iso) =>\n"
    "    let b: K iso = consume a\n"
    "    a.take()";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
  check_info_at(maybe_consumed_a, 6, 5);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedMatchOperandHintSaysMayBeConsumed)
{
  const char* src =
    "class iso K\n"
    "primitive P\n"
    "  fun f(a: (K iso | None)) =>\n"
    "    let b = consume a\n"
    "    match a\n"
    "    | let k: K iso => None\n"
    "    end";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
  check_info_at(maybe_consumed_a, 5, 11);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedRecoverOperandHintSaysMayBeConsumed)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    let c: K iso = recover iso a end";

  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  check_info_at(maybe_consumed_a, 11, 32);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedThisArgumentHintSaysMayBeConsumed)
{
  const char* src =
    "primitive Sink\n"
    "  fun apply(c: C iso) => None\n"
    "class C\n"
    "  fun iso f() =>\n"
    "    let c: C iso = consume this\n"
    "    Sink(this)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  check_info_at("'this' may already have been consumed; if it isn't, perhaps "
    "you meant to consume it", 6, 10);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedThisImplicitReceiverHintSaysMayBeConsumed)
{
  const char* src =
    "class C\n"
    "  fun iso g() => None\n"
    "  fun iso f() =>\n"
    "    let c: C iso = consume this\n"
    "    g()";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
  check_info_at("'this' may already have been consumed; if it isn't, perhaps "
    "you meant to consume it", 5, 5);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedReferenceWithoutEphemeralHintHasNoNote)
{
  // The type error isn't about the capability, so it has no hint to replace.
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    let s: U8 = a";

  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  EXPECT_FALSE(has_info(maybe_consumed_a));
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, Issue7787ShapeHintSaysMayBeConsumed)
{
  // The refer pass finds k consumed after the if, but each branch assigns it,
  // so the note also gives the consume that the call needs.
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    if Sink.ok(consume k) then\n"
    "      k = K\n"
    "    else\n"
    "      k = K\n"
    "    end\n"
    "    Sink(k)";

  TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
  check_info_at("'k' may already have been consumed; if it isn't, perhaps "
    "you meant to consume it", 15, 10);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, UnconsumedArgumentHintSuggestsConsume)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(a)";

  TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
  EXPECT_TRUE(has_info(ephemeral_hint));
  EXPECT_FALSE(has_info(maybe_consumed_a));
}

TEST_F(VerifyTest, ConsumedTupleElementsHintSaysEachMayBeConsumed)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    let b: K iso = K\n"
    "    Sink(consume a)\n"
    "    Sink(consume b)\n"
    "    let t: (K iso, K iso) = (a, b)";

  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  check_info_at(maybe_consumed_a, 13, 30);
  check_info_at("'b' may already have been consumed; if it isn't, perhaps "
    "you meant to consume it", 13, 33);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedSequenceValueHintSaysMayBeConsumed)
{
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    Sink((None; a))";

  TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 11, 17);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedNamedArgumentHintSaysMayBeConsumed)
{
  std::string src = std::string(loop_part_header) +
    "  fun g(x: U8 = 0, k: K iso) => None\n"
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    g(where k = a)";

  TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 12, 17);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedAndUnconsumedTupleElementsKeepHint)
{
  // b may need a consume too, and the refer pass didn't flag it, so the hint
  // stays. a still gets the note.
  std::string src = std::string(loop_part_header) +
    "  fun f(b: K iso) =>\n"
    "    let a: K iso = K\n"
    "    Sink(consume a)\n"
    "    let t: (K iso, K iso) = (a, b)";

  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  check_info_at(maybe_consumed_a, 11, 30);
  EXPECT_TRUE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedValTupleElementHasNoNote)
{
  // a's capability is val, which a consume doesn't change, so a gets no note,
  // and the hint for b stays.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(t: (K val, K iso)) => None\n"
    "class C\n"
    "  fun f(a: K val, b: K iso) =>\n"
    "    let a2: K val = consume a\n"
    "    Sink((a, b))";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  EXPECT_FALSE(has_info(maybe_consumed_a));
  EXPECT_TRUE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, FalselyFlaggedValTupleElementHasNoNote)
{
  // Each branch assigns a again, but the refer pass flags it. a's capability
  // is val, which a consume doesn't change, so a gets no note, and the hint
  // for b stays.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun ok(k: K val): Bool => true\n"
    "  fun take(t: (K val, K iso)) => None\n"
    "class C\n"
    "  fun f(b: K iso) =>\n"
    "    var a: K val = K\n"
    "    if Sink.ok(consume a) then a = K else a = K end\n"
    "    Sink.take((a, b))";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  EXPECT_FALSE(has_info(maybe_consumed_a));
  EXPECT_TRUE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedValMatchOperandElementHasNoNote)
{
  // a's capability is val, which a consume doesn't change, so a gets no note,
  // and the hint for b stays.
  const char* src =
    "class iso K\n"
    "class C\n"
    "  fun f(a: K val, b: (K iso | None)) =>\n"
    "    let a2: K val = consume a\n"
    "    match (a, b)\n"
    "    | (let x: K val, let y: K iso) => None\n"
    "    end";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
  EXPECT_FALSE(has_info(maybe_consumed_a));
  EXPECT_TRUE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedTrnArgumentHintSaysMayBeConsumed)
{
  const char* src =
    "class K\n"
    "primitive Sink\n"
    "  fun apply(k: K trn) => None\n"
    "class C\n"
    "  fun f() =>\n"
    "    let a: K trn = K\n"
    "    Sink(consume a)\n"
    "    Sink(a)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 8, 10);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedIsoTypeParamArgumentHintSaysMayBeConsumed)
{
  const char* src =
    "primitive Sink\n"
    "  fun apply[A: Any iso](k: A) => None\n"
    "class C[A: Any iso]\n"
    "  fun f(a: A) =>\n"
    "    let b: A = consume a\n"
    "    Sink[A](a)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 6, 13);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedSendTypeParamArgumentHintSaysMayBeConsumed)
{
  const char* src =
    "primitive Sink\n"
    "  fun apply[A: Any #send](k: A) => None\n"
    "class C[A: Any #send]\n"
    "  fun f(a: A) =>\n"
    "    let b: A = consume a\n"
    "    Sink[A](a)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 6, 13);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedTupleTypedArgumentHintSaysMayBeConsumed)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(t: (K iso, U8)) => None\n"
    "class C\n"
    "  fun f() =>\n"
    "    let a: (K iso, U8) = (K, 1)\n"
    "    let b = consume a\n"
    "    Sink(a)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 8, 10);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedUnionTypedArgumentHintSaysMayBeConsumed)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(t: (K iso | None)) => None\n"
    "class C\n"
    "  fun f() =>\n"
    "    let a: (K iso | None) = K\n"
    "    let b = consume a\n"
    "    Sink(a)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 8, 10);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedAnyTypeParamArgumentHintSaysMayBeConsumed)
{
  const char* src =
    "primitive Sink\n"
    "  fun apply[A: Any #any](k: A) => None\n"
    "class C[A: Any #any]\n"
    "  fun f(a: A) =>\n"
    "    let b: A = consume a\n"
    "    Sink[A](a)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
  check_info_at(maybe_consumed_a, 6, 13);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, ConsumedElementBesideEphemeralHintSaysMayBeConsumed)
{
  // The other element is already ephemeral, so it can't need a consume, and
  // the note replaces the hint.
  const char* src =
    "class iso K\n"
    "class C\n"
    "  fun f() =>\n"
    "    let a: K iso = K\n"
    "    let b: K iso = consume a\n"
    "    let t: (K iso, K iso) = (a, K)";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
  check_info_at(maybe_consumed_a, 6, 30);
  EXPECT_FALSE(has_info(ephemeral_hint));
}

TEST_F(VerifyTest, LoopPartThisErrorExitThenLaterLoopCompiles)
{
  // The consume of `this` is in the first loop, which an error leaves, not in
  // the second loop's body.
  const char* src =
    "primitive Sink\n"
    "  fun apply(c: C iso) => None\n"
    "class C\n"
    "  fun iso g(c: Bool) =>\n"
    "    try\n"
    "      while c do\n"
    "        Sink(consume this)\n"
    "        error\n"
    "      end\n"
    "    end\n"
    "    while c do None end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LoopPartThisBreakRejected)
{
  const char* src =
    "primitive Sink\n"
    "  fun apply(c: C iso) => None\n"
    "class C\n"
    "  fun iso g(c: Bool, d: Bool) =>\n"
    "    while c do\n"
    "      if d then\n"
    "        Sink(consume this)\n"
    "        break\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'this' is consumed when the loop exits");
  check_error_info(0, 8, 9, "'this' is consumed here", 7, 14);
}

TEST_F(VerifyTest, LoopReuseNamesBodyConsumeOfThis)
{
  // The body leaves `this` as the state before the loop does, so the
  // condition's walk from the body's end reuses its first walk. The consume
  // that the read names is the body's, as a new walk would give.
  const char* src =
    "primitive Sink\n"
    "  fun apply(c: C iso) => None\n"
    "class C\n"
    "  fun iso g(c: Bool) =>\n"
    "    Sink(consume this)\n"
    "    while c do\n"
    "      Sink(consume this)\n"
    "    end\n"
    "    let r = this";

  TEST_ERRORS_3(src, "can't use a consumed 'this' in an expression",
    "identifier 'this' is consumed when the loop exits",
    "can't use a consumed 'this' in an expression");
  check_error_info(2, 9, 13, "'this' is consumed here", 7, 12);
}

TEST_F(VerifyTest, LoopPartBreakConsumesBodyLocalThenLaterLoopCompiles)
{
  // k is the body's own local. The break takes the consume out of the first
  // loop, so it isn't in the second loop's body.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      let k: K iso = K\n"
    "      Sink(consume k)\n"
    "      break\n"
    "    end\n"
    "    while c do None end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartValueBreakConsumesBodyLocalThenLaterLoopCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool): U8 =>\n"
    "    let r = while c do\n"
    "      let k: K iso = K\n"
    "      Sink(consume k)\n"
    "      break U8(1)\n"
    "    else\n"
    "      U8(0)\n"
    "    end\n"
    "    while c do None end\n"
    "    r";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartRepeatContinueConsumesBodyLocalCompiles)
{
  // k is the body's own local. The continue takes the consume out of the
  // body, so it isn't in the condition.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    repeat\n"
    "      let k: K iso = K\n"
    "      Sink(consume k)\n"
    "      if c then continue end\n"
    "    until c end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartErrorInTryElseThenLoopInThenCompiles)
{
  // An error leaves the loop in the else clause with its body's local k
  // consumed. The consume isn't in the body of the loop in the then clause.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) ? =>\n"
    "    try\n"
    "      P.f()?\n"
    "    else\n"
    "      while c do\n"
    "        let k: K iso = K\n"
    "        Sink(consume k)\n"
    "        error\n"
    "      end\n"
    "    then\n"
    "      while c do None end\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, LoopPartPartialCallInTryElseThenLoopInThenCompiles)
{
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) ? =>\n"
    "    try\n"
    "      P.f()?\n"
    "    else\n"
    "      while c do\n"
    "        let k: K iso = K\n"
    "        Sink(consume k)\n"
    "        P.f()?\n"
    "      end\n"
    "    then\n"
    "      while c do None end\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, BreaksThroughThenReportEachConsumingBreak)
{
  // Each of the first 40 breaks leaves a different local consumed, so the
  // then clause is walked once for each. The last break leaves the state of
  // the first one, so it reuses that walk.
  const int count = 40;
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool, d: Bool) =>\n";

  for(int i = 0; i < count; i++)
    src += "    var k" + std::to_string(i) + ": K iso = K\n";

  src += "    while c do\n      try\n";

  for(int i = 0; i <= count; i++)
  {
    std::string k = "k" + std::to_string(i % count);
    src += "        Sink(consume " + k + ")\n";
    src += "        if d then break end\n";
    src += "        " + k + " = K\n";
  }

  src += "      then\n        Sink.ok(K)\n      end\n    end";

  std::vector<std::string> msgs;

  for(int i = 0; i <= count; i++)
    msgs.push_back("identifier 'k" + std::to_string(i % count) +
      "' is consumed when the loop exits");

  std::vector<const char*> errs;

  for(int i = 0; i <= count; i++)
    errs.push_back(msgs[i].c_str());

  errs.push_back(NULL);
  DO(test_expected_errors(src.c_str(), "verify", errs.data()));

  for(int i = 0; i <= count; i++)
  {
    std::string info = "'k" + std::to_string(i % count) +
      "' is consumed here";
    size_t consume_line = 8 + count + 3 + (3 * i);
    check_error_info(i, consume_line + 1, 19, info.c_str(), consume_line,
      14);
  }
}

TEST_F(VerifyTest, SharedBreakEntryReportsThenConsumeAtFirstBreak)
{
  // On the path to each break, the body consumes only one of its own locals,
  // so the two breaks share one entry, whose site is the first break. The then
  // clause consumes y, which is declared outside the loop, so the error for y
  // is at that break.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    var y: K iso = K\n"
    "    while c do\n"
    "      let a: K iso = K\n"
    "      let b: K iso = K\n"
    "      try\n"
    "        if c then let t: K iso = consume a; break end\n"
    "        if c then let u: K iso = consume b; break end\n"
    "        error\n"
    "      then\n"
    "        let z: K iso = consume y\n"
    "      end\n"
    "      y = K\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "identifier 'y' is consumed when the loop exits");
  check_error_info(0, 14, 45, "'y' is consumed here", 18, 24);
}

TEST_F(VerifyTest, SharedBreakEntryCarriesLaterBodyLocalConsumeIntoThen)
{
  // Two breaks share one entry, as neither leaves a consume that the loop rule
  // checks. Only the path to the second break consumes s, and the entry still
  // carries that consume into the then clause, whose `consume s` gets the
  // error.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      var s: K iso = K\n"
    "      try\n"
    "        if c then break end\n"
    "        if c then Sink(consume s); break end\n"
    "        if c then error end\n"
    "        s = K\n"
    "      then\n"
    "        Sink(consume s)\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(),
    "can't use a consumed local or field in an expression");
  check_error_info(0, 17, 22, "'s' is consumed here", 13, 24);
}

TEST_F(VerifyTest, SharedBreakEntryCarriesEarlierBodyLocalConsumeIntoThen)
{
  // As SharedBreakEntryCarriesLaterBodyLocalConsumeIntoThen, with the
  // consuming break first.
  std::string src = std::string(loop_part_header) +
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      var s: K iso = K\n"
    "      try\n"
    "        if c then Sink(consume s); break end\n"
    "        if c then break end\n"
    "        if c then error end\n"
    "        s = K\n"
    "      then\n"
    "        Sink(consume s)\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(),
    "can't use a consumed local or field in an expression");
  check_error_info(0, 17, 22, "'s' is consumed here", 12, 24);
}

TEST_F(VerifyTest, LoopPartForBodyConsumeRejected)
{
  // The error is at the `for` keyword.
  std::string src = std::string(loop_part_header) +
    "  fun f() =>\n"
    "    var k: K iso = K\n"
    "    for x in Iter do\n"
    "      Sink(consume k)\n"
    "    end\n"
    "    k = K\n"
    "class Iter\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): U8 ? => error";

  TEST_ERRORS_1(src.c_str(), loop_exit_msg);
  check_error_info(0, 10, 5, "'k' is consumed here", 11, 12);
}

static const char* owner_header =
  "class iso K\n"
  "primitive Sink\n"
  "  fun apply(k: K iso) => None\n"
  "  fun g() ? => error\n"
  "class C\n"
  "  var a: K iso = K\n";

static const char* owner_error_msg =
  "this error leaves the assignment to 'a' while 'a' is consumed";

static const char* owner_return_msg =
  "this return leaves the assignment to 'a' while 'a' is consumed";

static const char* owner_then_error_msg =
  "an error that passes through the then clause of this try leaves the"
  " assignment to 'a' while 'a' is consumed";

static const char* owner_then_return_msg =
  "a return that passes through the then clause of this try leaves the"
  " assignment to 'a' while 'a' is consumed";

static const char* owner_then_return_info =
  "this return reaches the then clause with 'a' consumed";

TEST_F(VerifyTest, FieldConsumeErrorBeforeConsumeOrOnOtherBranchCompiles)
{
  // Issue #7959: neither error leaves the assignment with `c` consumed.
  const char* src =
    "class iso C\n"
    "actor Main\n"
    "  var c: C\n"
    "  new create(env: Env) =>\n"
    "    c = C\n"
    "    var x: (C | None) = None\n"
    "    try\n"
    "      c = if true then error else consume c end\n"
    "      c = (x as C; consume c)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldConsumeErrorAfterConsumeRejected)
{
  // The error is at the error point, with the assignment and the consume as
  // Info lines.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) ? =>\n"
    "    a = (Sink(consume a); if c then error end; K)";

  TEST_ERRORS_1(src.c_str(), owner_error_msg);
  DO(check_error_info(0, 8, 37, "the assignment to 'a' is here", 8, 7));
  DO(check_info_at("'a' is consumed here", 8, 15));
}

TEST_F(VerifyTest, FieldConsumePartialCallAfterConsumeRejected)
{
  // The error point is the `?` of the call that the inner `try` doesn't
  // catch.
  std::string src = std::string(owner_header) +
    "  fun ref f() =>\n"
    "    try\n"
    "      a = (Sink(consume a); try Sink.g()? end; Sink.g()?; K)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), owner_error_msg);
  DO(check_error_info(0, 9, 56, "the assignment to 'a' is here", 9, 9));
  DO(check_info_at("'a' is consumed here", 9, 17));
}

TEST_F(VerifyTest, FieldConsumeAsAfterConsumeRejected)
{
  // The error is the one that the `as` raises when the type doesn't match.
  std::string src = std::string(owner_header) +
    "  fun ref f(x: (U8 | None)) ? =>\n"
    "    a = (Sink(consume a); x as U8; K)";

  TEST_ERRORS_1(src.c_str(), owner_error_msg);
  DO(check_error_info(0, 8, 29, "the assignment to 'a' is here", 8, 7));
  DO(check_info_at("'a' is consumed here", 8, 15));
}

TEST_F(VerifyTest, FieldConsumeErrorLeavingTwoConsumedFieldsNamesEach)
{
  std::string src = std::string(owner_header) +
    "  var b: K iso = K\n"
    "  fun ref f() ? =>\n"
    "    (b, a) = (Sink(consume b); Sink(consume a); Sink.g()?; (K, K))";

  const char* errs[] = {
    "this error leaves the assignment to 'b' while 'b' is consumed",
    owner_error_msg,
    NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
  DO(check_error_info(0, 9, 57, "the assignment to 'b' is here", 9, 12));
  DO(check_error_info(1, 9, 57, "the assignment to 'a' is here", 9, 12));
}

TEST_F(VerifyTest, FieldConsumeErrorCaughtOutsideAssignmentRejected)
{
  // The else clause runs outside the assignment, while `a` is consumed.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) =>\n"
    "    try\n"
    "      a = (Sink(consume a); if c then error end; K)\n"
    "    else\n"
    "      a = K\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), owner_error_msg);
  DO(check_error_info(0, 9, 39, "the assignment to 'a' is here", 9, 9));
}

TEST_F(VerifyTest, FieldConsumeErrorCaughtInsideAssignmentCompiles)
{
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) =>\n"
    "    a = (Sink(consume a); try Sink.g()? end; K)\n"
    "  fun ref h() =>\n"
    "    a = try\n"
    "      Sink(consume a)\n"
    "      Sink.g()?\n"
    "      K\n"
    "    else\n"
    "      K\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, FieldConsumeErrorInNestedAssignmentCaughtInsideCompiles)
{
  // Issue #6965: the error leaves only the inner assignment, which owns no
  // field, and the inner `try` catches it.
  std::string src = std::string(owner_header) +
    "  fun ref f() =>\n"
    "    a = (try var x: U32 = (Sink.g()?; 1) end; Sink(consume a); K)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, FieldConsumeErrorInEarlierTupleTargetRejected)
{
  // The earlier target raises the error before `c` is written.
  const char* src =
    "primitive P\n"
    "  fun apply(s: String iso): String iso^ => consume s\n"
    "  fun h(): H ref ? => error\n"
    "class H\n"
    "  var d: String iso = recover iso String end\n"
    "class C\n"
    "  var c: String iso = recover iso String end\n"
    "  fun ref m() ? =>\n"
    "    (P.h()?.d, c) = (recover iso String end, P(consume c))";

  TEST_ERRORS_1(src,
    "this error leaves the assignment to 'c' while 'c' is consumed");
  DO(check_error_info(0, 9, 11, "the assignment to 'c' is here", 9, 19));
}

TEST_F(VerifyTest, FieldConsumeErrorInLaterTupleTargetCompiles)
{
  // The later target raises the error after `c` is written.
  const char* src =
    "primitive P\n"
    "  fun apply(s: String iso): String iso^ => consume s\n"
    "  fun h(): H ref ? => error\n"
    "class H\n"
    "  var d: String iso = recover iso String end\n"
    "class C\n"
    "  var c: String iso = recover iso String end\n"
    "  fun ref m() ? =>\n"
    "    (c, P.h()?.d) = (P(consume c), recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldConsumeErrorThroughConsumingThenClauseRejected)
{
  // The then clause inside the assignment consumes `a`, so the error leaves
  // the assignment with `a` consumed. The error is at the `try`.
  std::string src = std::string(owner_header) +
    "  fun ref f() ? =>\n"
    "    a = (try Sink.g()? else error then Sink(consume a) end; K)";

  TEST_ERRORS_1(src.c_str(), owner_then_error_msg);
  DO(check_error_info(0, 8, 10, "the assignment to 'a' is here", 8, 7));
  DO(check_info_at("'a' is consumed here", 8, 45));
}

TEST_F(VerifyTest, FieldConsumeErrorThroughReassigningThenClauseCompiles)
{
  // The then clause consumes `a` in its own assignment, which writes `a`.
  std::string src = std::string(owner_header) +
    "  fun ref f() ? =>\n"
    "    try Sink.g()? else error then a = (Sink(consume a); K) end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, FieldConsumeErrorInClauseThatCantRunCompiles)
{
  // The condition of `repeat break until ...` can't run. The first error makes
  // the method partial.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) ? =>\n"
    "    if c then error end\n"
    "    a = (Sink(consume a)\n"
    "      repeat break until (if c then error end; true) end; K)";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, FieldConsumeReturnBeforeConsumeCompiles)
{
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) =>\n"
    "    a = (if c then return end; Sink(consume a); K)\n"
    "  fun ref h(c: Bool) =>\n"
    "    a = if c then return else Sink(consume a); K end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, FieldConsumeReturnInClauseThatCantRunCompiles)
{
  // Issue #7913: the condition of `repeat break until ...` can't run.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, c: Bool) =>\n"
    "    i.c = (consume i.c\n"
    "      repeat break until (if c then return end; true) end; 1)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldConsumeReturnInClauseThatCanRunRejected)
{
  // The partner of FieldConsumeReturnInClauseThatCantRunCompiles: the `else`
  // clause of `repeat ... until c` can run.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(i: Inner, c: Bool) =>\n"
    "    i.c = (consume i.c\n"
    "      repeat if c then continue end until c else return end; 1)";

  TEST_ERRORS_1(src,
    "this return leaves the assignment to 'i.c' while 'i.c' is consumed");
  DO(check_error_info(0, 6, 50, "the assignment to 'i.c' is here", 5, 9));
}

TEST_F(VerifyTest, FieldConsumeBreakBeforeConsumeCompiles)
{
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) =>\n"
    "    while c do\n"
    "      a = (if c then break end; Sink(consume a); K)\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, FieldConsumeContinueAfterConsumeRejected)
{
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) =>\n"
    "    while c do\n"
    "      a = (Sink(consume a); if c then continue end; K)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(),
    "identifier 'a' is consumed when the loop exits");
  DO(check_error_info(0, 9, 39, "'a' is consumed here", 9, 17));
}

TEST_F(VerifyTest, FieldConsumeOuterBreakAfterInnerLoopReportsOnce)
{
  // The inner loop's body ends with `a` consumed. The break then leaves the
  // outer loop with the same consume, which isn't reported again.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) =>\n"
    "    while c do\n"
    "      a = (\n"
    "        while c do Sink(consume a) end\n"
    "        if c then break end\n"
    "        K)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(),
    "identifier 'a' is consumed when the loop exits");
  DO(check_error_info(0, 10, 9, "'a' is consumed here", 10, 25));
}

TEST_F(VerifyTest, FieldConsumeBreakStaysInOuterConsumingAssignment)
{
  // The consume that reaches the break is the first one. Its assignment holds
  // the loop, so the break doesn't leave it. The first write to the consumed
  // field is an error.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool, d: Bool) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      while c do\n"
    "        a = (if d then a = K; Sink(consume a) else break end; K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_1(src.c_str(), CONSUMED_FIELD_REFERENCED);
  DO(check_error_info(0, 11, 24, "'a' is consumed here", 9, 12));
}

TEST_F(VerifyTest, FieldConsumeBreakInOuterLoopStaysInOuterConsumingAssignment)
{
  // The consume that reaches the break is in the outer loop and in an
  // assignment that the break doesn't leave. The first write to the consumed
  // field is an error.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool, d: Bool) =>\n"
    "    while c do\n"
    "      a = (\n"
    "        Sink(consume a)\n"
    "        while c do\n"
    "          a = (if d then a = K; Sink(consume a) else break end; K)\n"
    "        end\n"
    "        K)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), CONSUMED_FIELD_REFERENCED);
  DO(check_error_info(0, 12, 26, "'a' is consumed here", 10, 14));
}

TEST_F(VerifyTest, FieldConsumeReturnOrErrorAfterInnerLoopReportsBoth)
{
  // The end of the inner loop's body reports the consume, and the return and
  // the error that leave the assignment report it again.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) =>\n"
    "    a = (\n"
    "      while c do Sink(consume a) end\n"
    "      if c then return end\n"
    "      K)\n"
    "  fun ref g(c: Bool) ? =>\n"
    "    a = (\n"
    "      while c do Sink(consume a) end\n"
    "      if c then error end\n"
    "      K)\n"
    "  fun ref h(c: Bool) =>\n"
    "    while c do\n"
    "      a = (\n"
    "        while c do Sink(consume a) end\n"
    "        if c then return end\n"
    "        K)\n"
    "    end";

  const char* loop_msg = "identifier 'a' is consumed when the loop exits";
  const char* errs[] = {
    loop_msg,
    owner_return_msg,
    loop_msg,
    owner_error_msg,
    loop_msg,
    owner_return_msg,
    NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
  DO(check_error_info(0, 9, 7, "'a' is consumed here", 9, 23));
  DO(check_error_info(1, 10, 17, "the assignment to 'a' is here", 8, 7));
  DO(check_error_info(2, 14, 7, "'a' is consumed here", 14, 23));
  DO(check_error_info(3, 15, 17, "the assignment to 'a' is here", 13, 7));
  DO(check_error_info(4, 20, 9, "'a' is consumed here", 20, 25));
  DO(check_error_info(5, 21, 19, "the assignment to 'a' is here", 19, 9));
}

TEST_F(VerifyTest, ConstructorReturnLeavingFieldConsumedThroughThenReportsOnce)
{
  // The then clause outside the assignment writes `a`, so every field is
  // defined when the constructor returns, but the return leaves the
  // assignment with `a` consumed.
  std::string src = std::string(owner_header) +
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      a = (Sink(consume a); if c then return end; K)\n"
    "    then\n"
    "      a = K\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), owner_return_msg);
  DO(check_error_info(0, 9, 39, "the assignment to 'a' is here", 9, 9));
}

TEST_F(VerifyTest, ConstructorReturnLeavingFieldPathConsumedGetsFieldErrorToo)
{
  // The return leaves `i.a` consumed and `u` unassigned.
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var i: C = C\n"
    "  var u: U8\n"
    "  new create(c: Bool) =>\n"
    "    i.a = (Sink(consume i.a); if c then return end; K)\n"
    "    u = 1";

  TEST_ERRORS_2(src.c_str(),
    "this return leaves the assignment to 'i.a' while 'i.a' is consumed",
    "all fields must be defined before constructor returns");
  DO(check_error_at(0, 11, 41));
  DO(check_error_at(1, 11, 41));
}

TEST_F(VerifyTest, ConstructorReturnLeavingParamFieldConsumedGetsFieldErrorToo)
{
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var u: U8\n"
    "  new create(i: C, c: Bool) =>\n"
    "    i.a = (Sink(consume i.a); if c then return end; K)\n"
    "    u = 1";

  TEST_ERRORS_2(src.c_str(),
    "this return leaves the assignment to 'i.a' while 'i.a' is consumed",
    "all fields must be defined before constructor returns");
  DO(check_error_at(0, 10, 41));
  DO(check_error_at(1, 10, 41));
}

TEST_F(VerifyTest, ConstructorReturnConsumedByInnerThenClauseReportsOnce)
{
  // The inner then clause consumes `a`, and the second return goes on through
  // the outer then clause. The first return doesn't pass the inner clause.
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var a: K iso\n"
    "  var b: K iso\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    a = K; b = K\n"
    "    a = (\n"
    "      try\n"
    "        if d then return end\n"
    "        try\n"
    "          if c then return end\n"
    "        then\n"
    "          Sink(consume a)\n"
    "        end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_1(src.c_str(), owner_then_return_msg);
  DO(check_error_info(0, 13, 7, "the assignment to 'a' is here", 12, 7));
  DO(check_nth_info(0, 1, "'a' is consumed here", 18, 16));
  DO(check_nth_info(0, 2, owner_then_return_info, 16, 21));
  DO(check_info_count(0, 3));
}

TEST_F(VerifyTest, ConstructorReturnConsumedByThenClauseInsideWithReportsOnce)
{
  std::string src = std::string(owner_header) +
    "class R\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class D\n"
    "  var a: K iso\n"
    "  new create(c: Bool) =>\n"
    "    a = K\n"
    "    a = (\n"
    "      with r = R do\n"
    "        try\n"
    "          if c then return end\n"
    "        then\n"
    "          Sink(consume a)\n"
    "        end\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_1(src.c_str(),
    "a return that passes through the dispose() call of this with leaves the "
    "assignment to 'a' while 'a' is consumed");
  DO(check_error_info(0, 15, 7, "the assignment to 'a' is here", 14, 7));
  DO(check_nth_info(0, 2,
    "this return reaches the dispose() call with 'a' consumed", 17, 21));
  DO(check_info_count(0, 3));
}

TEST_F(VerifyTest, FieldConsumeReturnConsumedByInnerThenClauseInfoAtReturn)
{
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool, d: Bool) =>\n"
    "    a = (\n"
    "      try\n"
    "        if d then return end\n"
    "        try\n"
    "          if c then return end\n"
    "        then\n"
    "          Sink(consume a)\n"
    "        end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_1(src.c_str(), owner_then_return_msg);
  DO(check_error_info(0, 9, 7, "the assignment to 'a' is here", 8, 7));
  DO(check_nth_info(0, 2, owner_then_return_info, 12, 21));
  DO(check_info_count(0, 3));
}

TEST_F(VerifyTest, ConstructorReturnBeforeConsumedReturnReportsOnce)
{
  // The first return leaves with every field defined.
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var a: K iso\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    a = K\n"
    "    a = try\n"
    "      Sink.g()?\n"
    "      if c then return end\n"
    "      try\n"
    "        Sink.g()?\n"
    "        if c then return end\n"
    "      else\n"
    "        None\n"
    "      then\n"
    "        Sink(consume a)\n"
    "      end\n"
    "      K\n"
    "    else\n"
    "      K\n"
    "    then\n"
    "      Sink(K)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), owner_then_return_msg);
  DO(check_error_info(0, 11, 9, "the assignment to 'a' is here", 11, 7));
  DO(check_nth_info(0, 1, "'a' is consumed here", 20, 14));
  DO(check_nth_info(0, 2, owner_then_return_info, 16, 19));
  DO(check_info_count(0, 3));
}

TEST_F(VerifyTest, ConstructorReturnInLoopAfterLoopReportReportsOnce)
{
  // The second iteration can reach the return with `a` consumed. The end of the
  // loop's body reports the consume.
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var a: K iso\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    a = K\n"
    "    try\n"
    "      Sink.g()?\n"
    "      a = (\n"
    "        while c do\n"
    "          if d then return end\n"
    "          Sink(consume a)\n"
    "        end\n"
    "        K)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(),
    "identifier 'a' is consumed when the loop exits");
  DO(check_error_info(0, 14, 9, "'a' is consumed here", 16, 16));
}

TEST_F(VerifyTest, ConstructorReturnThroughTwoThenClausesReportsOnce)
{
  // Only the second return leaves `a` consumed.
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var a: K iso\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    a = K\n"
    "    a = (\n"
    "      try\n"
    "        try\n"
    "          if d then return end\n"
    "          Sink(consume a)\n"
    "          if c then return end\n"
    "        then\n"
    "          Sink(K)\n"
    "        end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_1(src.c_str(), owner_then_return_msg);
  DO(check_error_info(0, 12, 7, "the assignment to 'a' is here", 11, 7));
  DO(check_nth_info(0, 2, owner_then_return_info, 16, 21));
  DO(check_info_count(0, 3));
}

TEST_F(VerifyTest, ConstructorReturnsConsumedByInnerThenClauseReportsOnce)
{
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var a: K iso\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    a = K\n"
    "    a = (\n"
    "      try\n"
    "        try\n"
    "          if c then return end\n"
    "          if d then return end\n"
    "        then\n"
    "          Sink(consume a)\n"
    "        end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_1(src.c_str(), owner_then_return_msg);
  DO(check_error_info(0, 12, 7, "the assignment to 'a' is here", 11, 7));
  DO(check_nth_info(0, 2, owner_then_return_info, 14, 21));
  DO(check_nth_info(0, 3, owner_then_return_info, 15, 21));
  DO(check_info_count(0, 4));
}

TEST_F(VerifyTest, ConstructorReturnsThroughConsumingThenClauseReportsOnce)
{
  // No return reaches the then clause with `a` consumed, so neither gets an
  // Info line.
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var a: K iso\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    a = K\n"
    "    a = (\n"
    "      try\n"
    "        if c then return end\n"
    "        if d then return end\n"
    "      then\n"
    "        Sink(consume a)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_1(src.c_str(), owner_then_return_msg);
  DO(check_error_info(0, 12, 7, "the assignment to 'a' is here", 11, 7));
  DO(check_info_count(0, 2));
}

TEST_F(VerifyTest, ConstructorReturnThroughThenThatAssignsAndConsumesOneError)
{
  // The then clause assigns `b`, and the error then leaves it consumed. The
  // return leaves no field unassigned.
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var a: K iso\n"
    "  var b: K iso\n"
    "  new create(c: Bool) =>\n"
    "    a = K\n"
    "    try\n"
    "      if c then return end\n"
    "      Sink.g()?\n"
    "    then\n"
    "      b = K\n"
    "      try\n"
    "        b = (Sink(consume b); Sink.g()?; K)\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src.c_str(),
    "this error leaves the assignment to 'b' while 'b' is consumed");
  DO(check_error_info(0, 18, 39, "the assignment to 'b' is here", 18, 11));
}

TEST_F(VerifyTest, ConstructorReturnLeavingUnassignedFieldConsumedGetsBoth)
{
  // `a` is unassigned on the path where `c` is false.
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var a: K iso\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    let x = c and (a = K; true)\n"
    "    a = (Sink(consume a); if d then return end; K)";

  TEST_ERRORS_3(src.c_str(),
    "can't use an undefined variable in an expression",
    owner_return_msg,
    "all fields must be defined before constructor returns");
  DO(check_error_at(0, 11, 23));
  DO(check_error_at(1, 11, 37));
  DO(check_error_at(2, 11, 37));
}

TEST_F(VerifyTest, FieldConsumeReturnRestoredByInnerThenClauseGetsNoInfo)
{
  // The inner then clause assigns `a` again, so only the second return reaches
  // the outer then clause with `a` consumed. The write itself is an error.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool, d: Bool) =>\n"
    "    a = (\n"
    "      try\n"
    "        try\n"
    "          Sink(consume a)\n"
    "          if c then return end\n"
    "        then\n"
    "          a = K\n"
    "        end\n"
    "        Sink(consume a)\n"
    "        if d then return end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_2(src.c_str(),
    CONSUMED_FIELD_REFERENCED,
    owner_then_return_msg);
  DO(check_error_info(1, 9, 7, "the assignment to 'a' is here", 8, 7));
  DO(check_nth_info(1, 2, owner_then_return_info, 17, 19));
  DO(check_info_count(1, 3));
}

TEST_F(VerifyTest, FieldConsumeErrorRestoredByInnerThenClauseGetsNoInfo)
{
  std::string src = std::string(owner_header) +
    "class R\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class D\n"
    "  var b: K iso = K\n"
    "  fun ref f(c: Bool, d: Bool) ? =>\n"
    "    b = (\n"
    "      with r = R do\n"
    "        try\n"
    "          Sink.g()?\n"
    "        else\n"
    "          Sink(consume b)\n"
    "          if c then error end\n"
    "        then\n"
    "          b = K\n"
    "        end\n"
    "        Sink(consume b)\n"
    "        if d then error end\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_2(src.c_str(),
    CONSUMED_FIELD_REFERENCED,
    "an error that passes through the dispose() call of this with leaves the "
    "assignment to 'b' while 'b' is consumed");
  DO(check_error_info(1, 14, 7, "the assignment to 'b' is here", 13, 7));
  DO(check_nth_info(1, 2,
    "this error reaches the dispose() call with 'b' consumed", 24, 19));
  DO(check_info_count(1, 3));
}

TEST_F(VerifyTest, FieldConsumeReturnThroughWithAndThenClauseInfoAtReturn)
{
  // The first return passes the dispose() call before the consume.
  std::string src = std::string(owner_header) +
    "class R\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class D\n"
    "  var b: K iso = K\n"
    "  fun ref f(c: Bool, d: Bool) =>\n"
    "    b = (\n"
    "      try\n"
    "        with r = R do\n"
    "          if d then return end\n"
    "          Sink(consume b)\n"
    "          if c then return end\n"
    "        end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_1(src.c_str(),
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'b' while 'b' is consumed");
  DO(check_nth_info(0, 0, "the assignment to 'b' is here", 13, 7));
  DO(check_nth_info(0, 1, "'b' is consumed here", 17, 16));
  DO(check_nth_info(0, 2,
    "this return reaches the then clause with 'b' consumed", 18, 21));
  DO(check_info_count(0, 3));
}

TEST_F(VerifyTest, FieldConsumesInBodyAndInnerThenClauseInfoForEachKey)
{
  // The return reaches the inner then clause with `a` consumed, and that clause
  // consumes `b`.
  std::string src = std::string(owner_header) +
    "  var b: K iso = K\n"
    "  fun ref f(c: Bool) =>\n"
    "    (a, b) = (\n"
    "      try\n"
    "        try\n"
    "          Sink(consume a)\n"
    "          if c then return end\n"
    "        then\n"
    "          Sink(consume b)\n"
    "        end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      (K, K))";

  TEST_ERRORS_2(src.c_str(),
    owner_then_return_msg,
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'b' while 'b' is consumed");
  DO(check_nth_info(0, 2, owner_then_return_info, 13, 21));
  DO(check_info_count(0, 3));
  DO(check_nth_info(1, 2,
    "this return reaches the then clause with 'b' consumed", 13, 21));
  DO(check_info_count(1, 3));
}

TEST_F(VerifyTest, FieldConsumeReturnAndErrorThroughThenClauseAndWithInfoAtEach)
{
  std::string src = std::string(owner_header) +
    "class R\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class D\n"
    "  var b: K iso = K\n"
    "  fun ref f(c: Bool) ? =>\n"
    "    b = (\n"
    "      with r = R do\n"
    "        try\n"
    "          Sink.g()?\n"
    "        else\n"
    "          Sink(consume b)\n"
    "          if c then return end\n"
    "          error\n"
    "        then\n"
    "          Sink(K)\n"
    "        end\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_2(src.c_str(),
    "an error that passes through the dispose() call of this with leaves the "
    "assignment to 'b' while 'b' is consumed",
    "a return that passes through the dispose() call of this with leaves the "
    "assignment to 'b' while 'b' is consumed");
  DO(check_nth_info(0, 2,
    "this error reaches the dispose() call with 'b' consumed", 20, 11));
  DO(check_info_count(0, 3));
  DO(check_nth_info(1, 2,
    "this return reaches the dispose() call with 'b' consumed", 19, 21));
  DO(check_info_count(1, 3));
}

TEST_F(VerifyTest, FieldConsumeReturnAndErrorFromInnerTryKeepTheirKinds)
{
  // The inner `try` forwards the return. Its error stops at the outer `else`
  // clause, whose own error reaches the outer then clause.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool) ? =>\n"
    "    a = (\n"
    "      try\n"
    "        try\n"
    "          Sink.g()?\n"
    "        else\n"
    "          Sink(consume a)\n"
    "          if c then return end\n"
    "          error\n"
    "        then\n"
    "          Sink(K)\n"
    "        end\n"
    "      else\n"
    "        error\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_2(src.c_str(), owner_then_error_msg, owner_then_return_msg);
  DO(check_error_info(0, 9, 7, "the assignment to 'a' is here", 8, 7));
  DO(check_nth_info(0, 1, "'a' is consumed here", 13, 16));
  DO(check_nth_info(0, 2,
    "this error reaches the then clause with 'a' consumed", 20, 9));
  DO(check_info_count(0, 3));
  DO(check_error_info(1, 9, 7, "the assignment to 'a' is here", 8, 7));
  DO(check_nth_info(1, 1, "'a' is consumed here", 13, 16));
  DO(check_nth_info(1, 2, owner_then_return_info, 14, 21));
  DO(check_info_count(1, 3));
}

TEST_F(VerifyTest, ConstructorReturnUnassignedConsumedThroughTwoThenClausesInfo)
{
  // `a` is unassigned on the path where `c` is false, so after the consume it
  // is both unassigned and consumed.
  std::string src = std::string(owner_header) +
    "class D\n"
    "  var a: K iso\n"
    "  new create(c: Bool, d: Bool) =>\n"
    "    let x = c and (a = K; true)\n"
    "    a = (\n"
    "      try\n"
    "        try\n"
    "          Sink(consume a)\n"
    "          if d then return end\n"
    "        then\n"
    "          Sink(K)\n"
    "        end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_3(src.c_str(),
    "can't use an undefined variable in an expression",
    owner_then_return_msg,
    "all fields must be defined before constructor returns");
  DO(check_error_at(0, 14, 24));
  DO(check_error_info(1, 12, 7, "the assignment to 'a' is here", 11, 7));
  DO(check_nth_info(1, 1, "'a' is consumed here", 14, 16));
  DO(check_nth_info(1, 2, owner_then_return_info, 15, 21));
  DO(check_info_count(1, 3));
  DO(check_error_at(2, 15, 21));
}

TEST_F(VerifyTest, FieldConsumeReturnFromInnerAssignmentNotInOuterInfo)
{
  // The first return is an error for the inner assignment, so the error for the
  // outer one names only the second return. The inner write comes before the
  // outer assignment's own consume, so it isn't an error.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool, d: Bool) =>\n"
    "    a = (\n"
    "      try\n"
    "        a = (Sink(consume a); if c then return end; K)\n"
    "        Sink(consume a)\n"
    "        if d then return end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_2(src.c_str(),
    owner_return_msg,
    owner_then_return_msg);
  DO(check_error_info(0, 10, 41, "the assignment to 'a' is here", 10, 11));
  DO(check_error_info(1, 9, 7, "the assignment to 'a' is here", 8, 7));
  DO(check_nth_info(1, 1, "'a' is consumed here", 10, 19));
  DO(check_nth_info(1, 2, owner_then_return_info, 12, 19));
  DO(check_info_count(1, 3));
}

TEST_F(VerifyTest, FieldConsumeReturnsWithSameFieldNameInfoAtEachObjectsReturns)
{
  // `x.a` and `y.a` have the same path from different parameters.
  std::string src = std::string(owner_header) +
    "class iso L\n"
    "class E\n"
    "  var a: L iso = L\n"
    "primitive P\n"
    "  fun apply(l: L iso) => None\n"
    "  fun f(x: C, y: E, c: Bool, d: Bool) =>\n"
    "    (x.a, y.a) = (\n"
    "      try\n"
    "        Sink(consume x.a)\n"
    "        if c then return end\n"
    "        P(consume y.a)\n"
    "        if d then return end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      (K, L))";

  TEST_ERRORS_2(src.c_str(),
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'x.a' while 'x.a' is consumed",
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'y.a' while 'y.a' is consumed");
  DO(check_nth_info(0, 2,
    "this return reaches the then clause with 'x.a' consumed", 16, 19));
  DO(check_nth_info(0, 3,
    "this return reaches the then clause with 'x.a' consumed", 18, 19));
  DO(check_info_count(0, 4));
  DO(check_nth_info(1, 2,
    "this return reaches the then clause with 'y.a' consumed", 18, 19));
  DO(check_info_count(1, 3));
}

TEST_F(VerifyTest, FieldConsumeReturnInThenClauseReportedOnce)
{
  // The return in the then clause is reached from the body's end and from the
  // return in the body.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool, d: Bool, z: K iso) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      try\n"
    "        if c then Sink(consume z); return end\n"
    "      then\n"
    "        if d then return end\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_2(src.c_str(), owner_return_msg, owner_then_return_msg);
  DO(check_error_at(0, 13, 19));
  DO(check_error_at(1, 10, 7));
}

TEST_F(VerifyTest, FieldConsumeBreakInThenClauseReportedOnce)
{
  // The break in the then clause is reached from the body's end and from the
  // break in the body.
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool, d: Bool) =>\n"
    "    while c do\n"
    "      let z: K iso = K\n"
    "      a = (\n"
    "        Sink(consume a)\n"
    "        try\n"
    "          if c then Sink(consume z); break end\n"
    "        then\n"
    "          if d then break end\n"
    "        end\n"
    "        K)\n"
    "    end";

  TEST_ERRORS_2(src.c_str(),
    "identifier 'a' is consumed when the loop exits",
    "identifier 'a' is consumed when the loop exits");
  DO(check_error_at(0, 15, 21));
  DO(check_error_at(1, 13, 38));
}

TEST_F(VerifyTest, FieldConsumeReturnsWithTwoKeysInfoAtEachKeysReturns)
{
  // Both returns leave `a` consumed, and only the second leaves `b` consumed.
  std::string src = std::string(owner_header) +
    "  var b: K iso = K\n"
    "  fun ref f(c: Bool, d: Bool) =>\n"
    "    (a, b) = (\n"
    "      try\n"
    "        Sink(consume a)\n"
    "        if c then return end\n"
    "        Sink(consume b)\n"
    "        if d then return end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      (K, K))";

  TEST_ERRORS_2(src.c_str(),
    owner_then_return_msg,
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'b' while 'b' is consumed");
  DO(check_nth_info(0, 2, owner_then_return_info, 12, 19));
  DO(check_nth_info(0, 3, owner_then_return_info, 14, 19));
  DO(check_info_count(0, 4));
  DO(check_nth_info(1, 2,
    "this return reaches the then clause with 'b' consumed", 14, 19));
  DO(check_info_count(1, 3));
}

TEST_F(VerifyTest, FieldConsumeFourReturnsInfoAtFirstThreeInSourceOrder)
{
  std::string src = std::string(owner_header) +
    "  fun ref f(c: Bool, d: Bool) =>\n"
    "    a = (\n"
    "      try\n"
    "        try\n"
    "          Sink(consume a)\n"
    "          if c then return end\n"
    "        then\n"
    "          if d then return end\n"
    "          if d then return end\n"
    "          if d then return end\n"
    "        end\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  TEST_ERRORS_1(src.c_str(), owner_then_return_msg);
  DO(check_nth_info(0, 2, owner_then_return_info, 12, 21));
  DO(check_nth_info(0, 3, owner_then_return_info, 14, 21));
  DO(check_nth_info(0, 4,
    "this return and 1 other reach the then clause with 'a' consumed", 15, 21));
  DO(check_info_count(0, 5));
}

TEST_F(VerifyTest, FieldConsumeThreeErrorsInfoAtEach)
{
  std::string src = std::string(owner_header) +
    "  fun ref f() ? =>\n"
    "    a = (\n"
    "      try\n"
    "        Sink.g()?\n"
    "      else\n"
    "        Sink(consume a)\n"
    "        Sink.g()?\n"
    "        Sink.g()?\n"
    "        Sink.g()?\n"
    "      then\n"
    "        Sink(K)\n"
    "      end\n"
    "      K)";

  const char* info = "this error reaches the then clause with 'a' consumed";
  TEST_ERRORS_1(src.c_str(), owner_then_error_msg);
  DO(check_nth_info(0, 2, info, 13, 17));
  DO(check_nth_info(0, 3, info, 14, 17));
  DO(check_nth_info(0, 4, info, 15, 17));
  DO(check_info_count(0, 5));
}

TEST_F(VerifyTest, FieldConsumeFiveErrorsInfoAtFirstThree)
{
  std::string src = std::string(owner_header) +
    "class R\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(x: C) ? =>\n"
    "    x.a = (\n"
    "      with r = R do\n"
    "        Sink(consume x.a)\n"
    "        Sink.g()?\n"
    "        Sink.g()?\n"
    "        Sink.g()?\n"
    "        Sink.g()?\n"
    "        Sink.g()?\n"
    "      end\n"
    "      K)";

  const char* info =
    "this error reaches the dispose() call with 'x.a' consumed";
  TEST_ERRORS_1(src.c_str(),
    "an error that passes through the dispose() call of this with leaves the "
    "assignment to 'x.a' while 'x.a' is consumed");
  DO(check_nth_info(0, 2, info, 15, 17));
  DO(check_nth_info(0, 3, info, 16, 17));
  DO(check_nth_info(0, 4,
    "this error and 2 others reach the dispose() call with 'x.a' consumed",
    17, 17));
  DO(check_info_count(0, 5));
}

TEST_F(VerifyTest, LiteralFieldConsumeReturnCompiles)
{
  // The return leaves before the literal exists.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    let o = object\n"
    "      var a: K iso = K\n"
    "      var b: U8 = (a = (Sink(consume a); if c then return end; K); 0)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LiteralFieldConsumeOuterLoopBreakCompiles)
{
  // The break leaves before the literal exists.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    while c do\n"
    "      let o = object\n"
    "        var a: K iso = K\n"
    "        var b: U8 = (a = (Sink(consume a); if c then break end; K); 0)\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, LiteralFieldConsumeErrorRejected)
{
  // A `try` in a later field initialiser could catch the error and build the
  // literal with `a` consumed.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) ? =>\n"
    "    let o = object\n"
    "      var a: K iso = K\n"
    "      var b: U8 = (a = (Sink(consume a); if c then error end; K); 0)\n"
    "    end";

  TEST_ERRORS_1(src, owner_error_msg);
  DO(check_error_info(0, 8, 52, "the assignment to 'a' is here", 8, 22));
}

TEST_F(VerifyTest, LiteralFieldConsumeErrorThroughThenClauseInfoAtError)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "  fun g() ? => error\n"
    "class C\n"
    "  fun f() ? =>\n"
    "    let o = object\n"
    "      var a: K iso = K\n"
    "      var b: U8 = (a = (\n"
    "        Sink(consume a)\n"
    "        try\n"
    "          Sink.g()?\n"
    "        else\n"
    "          error\n"
    "        then\n"
    "          Sink(K)\n"
    "        end\n"
    "        K); 0)\n"
    "    end";

  TEST_ERRORS_1(src, owner_then_error_msg);
  DO(check_error_info(0, 11, 9, "the assignment to 'a' is here", 9, 22));
  DO(check_nth_info(0, 2,
    "this error reaches the then clause with 'a' consumed", 14, 11));
  DO(check_info_count(0, 3));
}

TEST_F(VerifyTest, LiteralFieldConsumeErrorThroughWithInfoAtError)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class R\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "class C\n"
    "  fun f(c: Bool) ? =>\n"
    "    let o = object\n"
    "      var a: K iso = K\n"
    "      var b: U8 = (a = (\n"
    "        with r = R do\n"
    "          Sink(consume a)\n"
    "          if c then error end\n"
    "        end\n"
    "        K); 0)\n"
    "    end";

  TEST_ERRORS_1(src,
    "an error that passes through the dispose() call of this with leaves the "
    "assignment to 'a' while 'a' is consumed");
  DO(check_error_info(0, 12, 9, "the assignment to 'a' is here", 11, 22));
  DO(check_nth_info(0, 2,
    "this error reaches the dispose() call with 'a' consumed", 14, 21));
  DO(check_info_count(0, 3));
}

TEST_F(VerifyTest, LiteralFieldConsumeInnerLoopRejected)
{
  // The loop inside the initialiser ends its body with `a` consumed.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  fun f(c: Bool) =>\n"
    "    let o = object\n"
    "      var a: K iso = K\n"
    "      var b: U8 = (a = (while c do\n"
    "        Sink(consume a); if c then break end; a = K end; K); 0)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 'a' is consumed when the loop exits");
  DO(check_error_info(0, 9, 36, "'a' is consumed here", 9, 14));
}

TEST_F(VerifyTest, ForIteratorFieldConsumeBreakCompiles)
{
  // Issue #7960: the `for` loop's iterator consumes `s` once, before the
  // loop, and its `break` and `continue` stay inside the assignment.
  const char* src =
    "class Iter\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): U8 ? => error\n"
    "class Res\n"
    "  fun dispose() => None\n"
    "primitive MkI\n"
    "  fun apply(x: String iso): Iter => Iter\n"
    "primitive MkR\n"
    "  fun apply(x: String iso): Res => Res\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m(c: Bool) =>\n"
    "    s = (for x in MkI(consume s) do\n"
    "      if c then break end; continue end; recover iso String end)\n"
    "  fun ref w() =>\n"
    "    s = (with r = MkR(consume s) do None end; recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ForIteratorFieldConsumeOuterBreakRejected)
{
  // The break leaves the assignment, and the loop, with `s` consumed.
  const char* src =
    "class Iter\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): U8 ? => error\n"
    "primitive MkI\n"
    "  fun apply(x: String iso): Iter => Iter\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m(c: Bool) =>\n"
    "    while c do\n"
    "      s = (for x in MkI(consume s) do None end\n"
    "        if c then break end; recover iso String end)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 's' is consumed when the loop exits");
  DO(check_error_info(0, 11, 19, "'s' is consumed here", 10, 25));
}

TEST_F(VerifyTest, ForIteratorFieldConsumeBodyReadRejected)
{
  const char* src =
    "class Iter\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): U8 ? => error\n"
    "primitive MkI\n"
    "  fun apply(x: String iso): Iter => Iter\n"
    "class Foo\n"
    "  var s: String iso = recover iso String end\n"
    "  fun ref m() =>\n"
    "    s = (for x in MkI(consume s) do\n"
    "      let t: String tag = s end; recover iso String end)";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 10, 27, "'s' is consumed here", 9, 23));
}

TEST_F(VerifyTest, FieldLoopExitsAtOneBreakReportedInConsumeOrder)
{
  // The errors at one exit come in the order of the consumes that they name,
  // whatever the order of the walker's state.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var e: K iso = K\n"
    "  var d: K iso = K\n"
    "  var b: K iso = K\n"
    "  var a: K iso = K\n"
    "  fun ref f(c: Bool) =>\n"
    "    while c do\n"
    "      a = (Sink(consume a); b = (Sink(consume b)\n"
    "        d = (Sink(consume d); e = (Sink(consume e)\n"
    "          if c then break end; K); K); K); K)\n"
    "    end";

  const char* errs[] = {
    "identifier 'a' is consumed when the loop exits",
    "identifier 'b' is consumed when the loop exits",
    "identifier 'd' is consumed when the loop exits",
    "identifier 'e' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 13, 21, "'a' is consumed here", 11, 17));
  DO(check_error_info(1, 13, 21, "'b' is consumed here", 11, 39));
  DO(check_error_info(2, 13, 21, "'d' is consumed here", 12, 19));
  DO(check_error_info(3, 13, 21, "'e' is consumed here", 12, 41));
}

TEST_F(VerifyTest, UnassignedLocalsReportedInDeclarationOrder)
{
  // A symbol table's order depends on hashing, so the scope's end reports
  // its locals in the order of their declarations.
  const char* src =
    "primitive P\n"
    "  fun run() =>\n"
    "    var h: U8\n"
    "    var a: U8\n"
    "    var g: U8\n"
    "    var b: U8\n"
    "    var f: U8\n"
    "    var c: U8\n"
    "    var e: U8\n"
    "    var d: U8\n"
    "    None";

  DO(test_error(src, "verify"));
  DO(check_unassigned_order("hagbfced", 3));
}

TEST_F(VerifyTest, UnassignedLocalsAtJumpReportedInDeclarationOrder)
{
  // Every path leaves the scope at the break or the continue.
  const char* src =
    "primitive P\n"
    "  fun run(c: Bool) =>\n"
    "    while c do\n"
    "      var h: U8\n"
    "      var a: U8\n"
    "      var g: U8\n"
    "      var b: U8\n"
    "      var f: U8\n"
    "      var i: U8\n"
    "      var e: U8\n"
    "      var d: U8\n"
    "      if c then break else continue end\n"
    "    end";

  DO(test_error(src, "verify"));
  DO(check_unassigned_order("hagbfied", 4));
}

TEST_F(VerifyTest, UnassignedWhileConditionLocalsReportedInDeclarationOrder)
{
  const char* src =
    "primitive P\n"
    "  fun run(c: Bool) =>\n"
    "    while\n"
    "      var h: U8\n"
    "      var a: U8\n"
    "      var g: U8\n"
    "      var b: U8\n"
    "      var f: U8\n"
    "      var i: U8\n"
    "      var e: U8\n"
    "      var d: U8\n"
    "      c\n"
    "    do\n"
    "      None\n"
    "    end";

  DO(test_error(src, "verify"));
  DO(check_unassigned_order("hagbfied", 4));
}

TEST_F(VerifyTest, TupleElementFieldConsumeThenReadThroughOtherElementCompiles)
{
  // `pair._1.c` and `pair._2.c` are different fields.
  const char* src =
    "class A\n"
    "  var c: U32 = 0\n"
    "class B\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(pair: (A, B)) => pair._1.c = (consume pair._1.c; pair._2.c)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TupleElementFieldPathReadAfterConsumeRejected)
{
  // A field path through a tuple element is a key of its own.
  const char* src =
    "class Inner\n"
    "  var c: U32 = 0\n"
    "primitive P\n"
    "  fun f(pair: (Inner, U32)) =>\n"
    "    pair._1.c = (consume pair._1.c; pair._1.c)";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 5, 44, "'pair._1.c' is consumed here", 5, 18));
}

static const char* cleanup_header =
  "class C\n"
  "  var c: String iso = recover iso String end\n"
  "actor Sink\n"
  "  be take(s: String iso) => None\n"
  "primitive P\n"
  "  fun f() ? => error\n"
  "\n";

static const char* try_return_msg =
  "this return leaves the assignment to 'x.c' while 'x.c' is consumed";

static const char* try_error_msg =
  "this error leaves the assignment to 'x.c' while 'x.c' is consumed";

static const char* then_error_msg =
  "an error that passes through the then clause of this try leaves the"
  " assignment to 'x.c' while 'x.c' is consumed";

static const char* with_error_msg =
  "an error that passes through the dispose() call of this with leaves the"
  " assignment to 'x.c' while 'x.c' is consumed";

static const char* then_return_msg =
  "a return that passes through the then clause of this try leaves the"
  " assignment to 'x.c' while 'x.c' is consumed";

static const char* then_return_info =
  "this return reaches the then clause with 'x.c' consumed";

TEST_F(VerifyTest, FieldConsumeReturnInTryBodyWithoutThenRejectedAtReturn)
{
  // A `try` without a `then` clause runs nothing when the return leaves it,
  // so the error is at the return.
  std::string src = std::string(cleanup_header) +
    "primitive T\n"
    "  fun apply(k: Sink, x: C ref, b: Bool) =>\n"
    "    x.c = (\n"
    "      k.take(consume x.c)\n"
    "      try\n"
    "        if b then return end\n"
    "        P.f()?\n"
    "      end\n"
    "      recover String end)";

  TEST_ERRORS_1(src.c_str(), try_return_msg);
  DO(check_error_info(0, 13, 19, "the assignment to 'x.c' is here", 10, 9));
  DO(check_info_at("'x.c' is consumed here", 11, 14));
}

TEST_F(VerifyTest, FieldConsumeReturnInTryElseWithoutThenRejectedAtReturn)
{
  std::string src = std::string(cleanup_header) +
    "primitive T\n"
    "  fun apply(k: Sink, x: C ref, b: Bool) =>\n"
    "    x.c = (\n"
    "      k.take(consume x.c)\n"
    "      try\n"
    "        P.f()?\n"
    "      else\n"
    "        if b then return end\n"
    "      end\n"
    "      recover String end)";

  TEST_ERRORS_1(src.c_str(), try_return_msg);
  DO(check_error_info(0, 15, 19, "the assignment to 'x.c' is here", 10, 9));
  DO(check_info_at("'x.c' is consumed here", 11, 14));
}

TEST_F(VerifyTest, ConstructorFieldConsumeReturnInTryWithoutThenRejectedAtReturn)
{
  // One error for the return, the specific one.
  std::string src = std::string(cleanup_header) +
    "class C2\n"
    "  var c: String iso\n"
    "  new create(k: Sink, b: Bool) =>\n"
    "    c = recover String end\n"
    "    c = (\n"
    "      k.take(consume c)\n"
    "      try\n"
    "        if b then return end\n"
    "        P.f()?\n"
    "      end\n"
    "      recover String end)";

  TEST_ERRORS_1(src.c_str(),
    "this return leaves the assignment to 'c' while 'c' is consumed");
  DO(check_error_info(0, 15, 19, "the assignment to 'c' is here", 12, 7));
  DO(check_info_at("'c' is consumed here", 13, 14));
}

TEST_F(VerifyTest, FieldConsumeErrorInTryElseWithoutThenRejectedAtError)
{
  std::string src = std::string(cleanup_header) +
    "class W\n"
    "  var w: C = C\n"
    "primitive T\n"
    "  fun apply(k: Sink, x: W) ? =>\n"
    "    x.w.c = (k.take(consume x.w.c); try P.f()? else error end\n"
    "      recover String end)";

  TEST_ERRORS_1(src.c_str(),
    "this error leaves the assignment to 'x.w.c' while 'x.w.c' is consumed");
  DO(check_error_info(0, 12, 53, "the assignment to 'x.w.c' is here", 12, 11));
  DO(check_info_at("'x.w.c' is consumed here", 12, 21));
}

TEST_F(VerifyTest, FieldConsumeReturnAndErrorInTryWithoutThenRejectedAtEach)
{
  std::string src = std::string(cleanup_header) +
    "primitive T\n"
    "  fun apply(k: Sink, x: C ref, b: Bool) ? =>\n"
    "    x.c = (\n"
    "      k.take(consume x.c)\n"
    "      try\n"
    "        if b then return end\n"
    "        P.f()?\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "      recover String end)";

  const char* errs[] = {try_return_msg, try_error_msg, NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
  DO(check_error_info(0, 13, 19, "the assignment to 'x.c' is here", 10, 9));
  DO(check_error_info(1, 16, 9, "the assignment to 'x.c' is here", 10, 9));
}

TEST_F(VerifyTest, FieldConsumeReturnAndErrorThroughOneThenClauseBothRejected)
{
  // The return and the error both pass the then clause, and each gets an
  // error at the `try`.
  std::string src = std::string(cleanup_header) +
    "primitive T\n"
    "  fun apply(k: Sink, x: C ref, b: Bool) ? =>\n"
    "    x.c = (\n"
    "      k.take(consume x.c)\n"
    "      try\n"
    "        if b then return end\n"
    "        P.f()?\n"
    "      else\n"
    "        error\n"
    "      then\n"
    "        k.take(recover String end)\n"
    "      end\n"
    "      recover String end)";

  const char* errs[] = {then_error_msg, then_return_msg, NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
  DO(check_error_info(0, 12, 7, "the assignment to 'x.c' is here", 10, 9));
  DO(check_error_info(1, 12, 7, "the assignment to 'x.c' is here", 10, 9));
  DO(check_info_at(1, "'x.c' is consumed here", 11, 14));
  DO(check_info_at(1, then_return_info, 13, 19));
  DO(check_info_at(0, "this error reaches the then clause with 'x.c' consumed",
    16, 9));
}

TEST_F(VerifyTest, FieldConsumeReturnsThroughThenClauseInfoAtConsumedReturn)
{
  // Only the second return has `x.c` consumed when it reaches the then
  // clause.
  std::string src = std::string(cleanup_header) +
    "primitive T\n"
    "  fun apply(k: Sink, x: C ref, b: Bool) =>\n"
    "    x.c = (\n"
    "      try\n"
    "        if b then return end\n"
    "        k.take(consume x.c)\n"
    "        if b then return end\n"
    "      then\n"
    "        k.take(recover String end)\n"
    "      end\n"
    "      recover String end)";

  TEST_ERRORS_1(src.c_str(), then_return_msg);
  DO(check_error_info(0, 11, 7, "the assignment to 'x.c' is here", 10, 9));
  DO(check_info_at("'x.c' is consumed here", 13, 16));
  DO(check_info_at(then_return_info, 14, 19));
}

TEST_F(VerifyTest, FieldConsumeReturnThroughTwoThenClausesInfoAtReturn)
{
  // The inner `try` is inside the outer one, which is inside the assignment.
  // The error is at the outer `try`, and the Info line is at the return.
  std::string src = std::string(cleanup_header) +
    "primitive T\n"
    "  fun apply(k: Sink, x: C ref, b: Bool) =>\n"
    "    x.c = (\n"
    "      k.take(consume x.c)\n"
    "      try\n"
    "        try\n"
    "          if b then return end\n"
    "        then\n"
    "          k.take(recover String end)\n"
    "        end\n"
    "      then\n"
    "        k.take(recover String end)\n"
    "      end\n"
    "      recover String end)";

  TEST_ERRORS_1(src.c_str(), then_return_msg);
  DO(check_error_info(0, 12, 7, "the assignment to 'x.c' is here", 10, 9));
  DO(check_info_at(then_return_info, 14, 21));
}

TEST_F(VerifyTest, FieldConsumeErrorsThroughThenClauseInfoAtConsumedError)
{
  // Both errors in the `else` clause pass the then clause. Only the second
  // has `x.c` consumed when it reaches the clause.
  std::string src = std::string(cleanup_header) +
    "primitive T\n"
    "  fun apply(k: Sink, x: C ref, b: Bool) ? =>\n"
    "    x.c = (\n"
    "      try\n"
    "        P.f()?\n"
    "      else\n"
    "        if b then\n"
    "          k.take(consume x.c)\n"
    "        else\n"
    "          error\n"
    "        end\n"
    "        error\n"
    "      then\n"
    "        k.take(recover String end)\n"
    "      end\n"
    "      recover String end)";

  TEST_ERRORS_1(src.c_str(), then_error_msg);
  DO(check_error_info(0, 11, 7, "the assignment to 'x.c' is here", 10, 9));
  DO(check_info_at("'x.c' is consumed here", 15, 18));
  DO(check_info_at("this error reaches the then clause with 'x.c' consumed",
    19, 9));
}

TEST_F(VerifyTest, FieldConsumeErrorsThroughWithInfoAtConsumedError)
{
  // Both partial calls in the body of the `with` pass its dispose() call.
  // Only the second has `x.c` consumed when it reaches the call.
  std::string src = std::string(cleanup_header) +
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive T\n"
    "  fun apply(k: Sink, x: C ref) ? =>\n"
    "    x.c = (\n"
    "      with d = D do\n"
    "        P.f()?\n"
    "        k.take(consume x.c)\n"
    "        P.f()?\n"
    "      end\n"
    "      recover String end)";

  TEST_ERRORS_1(src.c_str(), with_error_msg);
  DO(check_error_info(0, 14, 7, "the assignment to 'x.c' is here", 13, 9));
  DO(check_info_at("'x.c' is consumed here", 16, 16));
  DO(check_info_at(
    "this error reaches the dispose() call with 'x.c' consumed", 17, 14));
}

TEST_F(VerifyTest, FieldConsumeJumpsThroughThenClauseThatWritesFieldRejected)
{
  // The then clause writes `c` before each jump leaves the assignment, so
  // neither jump is an error. The write is.
  std::string src = std::string(cleanup_header) +
    "class W\n"
    "  var c: String iso = recover iso String end\n"
    "  fun ref m(k: Sink, b: Bool) =>\n"
    "    while b do\n"
    "      c = (\n"
    "        k.take(consume c)\n"
    "        try\n"
    "          if b then break end\n"
    "          if b then continue end\n"
    "        then\n"
    "          c = recover String end\n"
    "        end\n"
    "        recover String end)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(),
    "Cannot reference consumed field or a field of the same type after "
    "consume or in any function called.");
  DO(check_error_at(0, 18, 11));
}

TEST_F(VerifyTest, FieldConsumeJumpThroughNoopThenClauseReportsInConsumeOrder)
{
  // The break leaves the assignment to `d` inside the `try` and the one to
  // `c` outside it. The `try` runs nothing when the break leaves it, so both
  // reports are at the break, in the order of the consumes.
  std::string src = std::string(cleanup_header) +
    "class W\n"
    "  var c: String iso = recover iso String end\n"
    "  var d: String iso = recover iso String end\n"
    "  fun ref m(k: Sink, b: Bool) =>\n"
    "    while b do\n"
    "      c = (\n"
    "        k.take(consume c)\n"
    "        try\n"
    "          d = (k.take(consume d); if b then break end\n"
    "            recover String end)\n"
    "        then\n"
    "          None\n"
    "        end\n"
    "        recover String end)\n"
    "    end";

  const char* errs[] = {
    "identifier 'c' is consumed when the loop exits",
    "identifier 'd' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
  DO(check_error_info(0, 16, 45, "'c' is consumed here", 14, 16));
  DO(check_error_info(1, 16, 45, "'d' is consumed here", 16, 23));
}

TEST_F(VerifyTest, FieldConsumeErrorThroughThenClauseAndWithInfoAtError)
{
  // The error passes the then clause of the inner `try` and then the
  // dispose() call of the `with`. The error is at the `with`, and the Info
  // line is at the error.
  std::string src = std::string(cleanup_header) +
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive T\n"
    "  fun apply(k: Sink, x: C ref) ? =>\n"
    "    x.c = (\n"
    "      k.take(consume x.c)\n"
    "      with d = D do\n"
    "        try\n"
    "          P.f()?\n"
    "        else\n"
    "          error\n"
    "        then\n"
    "          k.take(recover String end)\n"
    "        end\n"
    "      end\n"
    "      recover String end)";

  TEST_ERRORS_1(src.c_str(), with_error_msg);
  DO(check_error_info(0, 15, 7, "the assignment to 'x.c' is here", 13, 9));
  DO(check_info_at(
    "this error reaches the dispose() call with 'x.c' consumed", 19, 11));
}

TEST_F(VerifyTest, ConstructorReturnLeavingConsumedAndUnassignedGetsBoth)
{
  // Each return leaves `b` unassigned. The second also leaves `a` consumed.
  std::string src = std::string(cleanup_header) +
    "class Foo\n"
    "  var a: String iso\n"
    "  var b: String iso\n"
    "  new create(k: Sink, c: Bool, d: Bool) =>\n"
    "    a = recover String end\n"
    "    a = (\n"
    "      try\n"
    "        if d then return end\n"
    "        k.take(consume a)\n"
    "        if c then return end\n"
    "        P.f()?\n"
    "      then\n"
    "        k.take(recover String end)\n"
    "      end\n"
    "      recover String end)\n"
    "    b = recover String end";

  const char* errs[] = {
    "a return that passes through the then clause of this try leaves the "
    "assignment to 'a' while 'a' is consumed",
    "all fields must be defined before constructor returns",
    "all fields must be defined before constructor returns",
    NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
  DO(check_error_info(0, 14, 7, "the assignment to 'a' is here", 13, 7));
  DO(check_nth_info(0, 2,
    "this return reaches the then clause with 'a' consumed", 17, 19));
  DO(check_info_count(0, 3));
  DO(check_error_at(1, 15, 19));
  DO(check_error_at(2, 17, 19));
}

// Issue #7030: a consume in a `match` guard or pattern value runs on the path
// to every later case.
static const char* match_header =
  "class Holder\n"
  "  var s: String iso = recover iso String end\n"
  "\n"
  "actor Stealer\n"
  "  be take(s: String iso) => None\n"
  "\n";

TEST_F(VerifyTest, MatchGuardConsumeThenReturnInLaterCaseRejected)
{
  std::string src = std::string(match_header) +
    "primitive Leak\n"
    "  fun apply(h: Holder, st: Stealer, c: Bool, x: U8) =>\n"
    "    h.s = (match x\n"
    "      | let y: U8 if (st.take(consume h.s); false) => None\n"
    "      | let z: U8 => if c then return end\n"
    "      end; recover iso String end)";

  TEST_ERRORS_1(src.c_str(),
    "this return leaves the assignment to 'h.s' while 'h.s' is consumed");
  DO(check_error_info(0, 11, 32, "the assignment to 'h.s' is here", 9, 9));
  DO(check_info_at("'h.s' is consumed here", 10, 31));
}

TEST_F(VerifyTest, MatchPatternValueConsumeThenReturnInLaterCaseRejected)
{
  std::string src = std::string(match_header) +
    "primitive V\n"
    "  fun apply(st: Stealer, s: String iso): U8 => st.take(consume s); 2\n"
    "\n"
    "primitive Leak\n"
    "  fun apply(h: Holder, st: Stealer, c: Bool, x: U8) =>\n"
    "    h.s = (match x\n"
    "      | V(st, consume h.s) => None\n"
    "      | let z: U8 => if c then return end\n"
    "      end; recover iso String end)";

  TEST_ERRORS_1(src.c_str(),
    "this return leaves the assignment to 'h.s' while 'h.s' is consumed");
  DO(check_error_info(0, 14, 32, "the assignment to 'h.s' is here", 12, 9));
  DO(check_info_at("'h.s' is consumed here", 13, 15));
}

TEST_F(VerifyTest, MatchGuardConsumeThenReturnInElseRejected)
{
  std::string src = std::string(match_header) +
    "primitive Leak\n"
    "  fun apply(h: Holder, st: Stealer, c: Bool, x: U8) =>\n"
    "    h.s = (match x\n"
    "      | let y: U8 if (st.take(consume h.s); false) => None\n"
    "      else\n"
    "        if c then return end\n"
    "      end; recover iso String end)";

  TEST_ERRORS_1(src.c_str(),
    "this return leaves the assignment to 'h.s' while 'h.s' is consumed");
  DO(check_error_info(0, 12, 19, "the assignment to 'h.s' is here", 9, 9));
  DO(check_info_at("'h.s' is consumed here", 10, 31));
}

TEST_F(VerifyTest, MatchGuardConsumeOfThisFieldThenReturnInLaterCaseRejected)
{
  const char* src =
    "actor Stealer\n"
    "  be take(s: String iso) => None\n"
    "\n"
    "class Holder\n"
    "  var s: String iso = recover iso String end\n"
    "\n"
    "  fun ref apply(st: Stealer, c: Bool, x: U8) =>\n"
    "    s = (match x\n"
    "      | let y: U8 if (st.take(consume s); false) => None\n"
    "      | let z: U8 => if c then return end\n"
    "      end; recover iso String end)";

  TEST_ERRORS_1(src,
    "this return leaves the assignment to 's' while 's' is consumed");
  DO(check_error_info(0, 10, 32, "the assignment to 's' is here", 8, 7));
  DO(check_info_at("'s' is consumed here", 9, 31));
}

TEST_F(VerifyTest, MatchGuardConsumeThenBreakInLaterCaseRejected)
{
  std::string src = std::string(match_header) +
    "primitive Leak\n"
    "  fun apply(h: Holder, st: Stealer, c: Bool, x: U8) =>\n"
    "    while true do\n"
    "      h.s = (match x\n"
    "        | let y: U8 if (st.take(consume h.s); false) => None\n"
    "        | let z: U8 => if c then break end\n"
    "        end; recover iso String end)\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "identifier 'h.s' is consumed when the loop exits");
  DO(check_error_info(0, 12, 34, "'h.s' is consumed here", 11, 33));
}

TEST_F(VerifyTest, MatchGuardConsumeThenContinueInElseRejected)
{
  const char* src =
    "actor Stealer\n"
    "  be take(s: String iso) => None\n"
    "\n"
    "class Holder\n"
    "  var s: String iso = recover iso String end\n"
    "\n"
    "  fun ref apply(st: Stealer, c: Bool, x: U8) =>\n"
    "    while true do\n"
    "      this.s = (match x\n"
    "        | let y: U8 if (st.take(consume this.s); false) => None\n"
    "        else\n"
    "          if c then continue end\n"
    "        end; recover iso String end)\n"
    "    end";

  TEST_ERRORS_1(src, "identifier 's' is consumed when the loop exits");
  DO(check_error_info(0, 12, 21, "'s' is consumed here", 10, 33));
}

TEST_F(VerifyTest, MatchGuardConsumeThenErrorInLaterCaseRejectedAtError)
{
  std::string src = std::string(match_header) +
    "primitive P\n"
    "  fun f() ? => error\n"
    "\n"
    "primitive Leak\n"
    "  fun apply(h: Holder, st: Stealer, c: Bool, x: U8) ? =>\n"
    "    h.s = (match x\n"
    "      | let y: U8 if (st.take(consume h.s); false) => None\n"
    "      | let z: U8 => P.f()?\n"
    "      end; recover iso String end)";

  TEST_ERRORS_1(src.c_str(),
    "this error leaves the assignment to 'h.s' while 'h.s' is consumed");
  DO(check_error_info(0, 14, 27, "the assignment to 'h.s' is here", 12, 9));
  DO(check_info_at("'h.s' is consumed here", 13, 31));
}

TEST_F(VerifyTest, MatchGuardConsumeOfFieldThenReadInLaterCaseRejected)
{
  std::string src = std::string(match_header) +
    "primitive Use\n"
    "  fun apply(s: String tag) => None\n"
    "primitive Leak\n"
    "  fun apply(h: Holder, st: Stealer, x: U8) =>\n"
    "    let r = recover iso String end\n"
    "    h.s = (match x\n"
    "      | let y: U8 if (st.take(consume h.s); false) => None\n"
    "      | let z: U8 => Use(h.s)\n"
    "      end; consume r)";

  TEST_ERRORS_1(src.c_str(),
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 14, 27, "'h.s' is consumed here", 13, 31));
}

TEST_F(VerifyTest, MatchGuardOrPatternConsumeWithExitBeforeItCompiles)
{
  // The partners of the #7030 tests: each exit is in a case that comes before
  // the consume, or the error is caught inside the assignment.
  const char* src =
    "actor Stealer\n"
    "  be take(s: String iso) => None\n"
    "\n"
    "class Holder\n"
    "  var s: String iso = recover iso String end\n"
    "\n"
    "  fun ref own(st: Stealer, c: Bool, x: U8) =>\n"
    "    s = (match x\n"
    "      | let z: U8 if c => return\n"
    "      | let y: U8 if (st.take(consume s); false) => None\n"
    "      end; recover iso String end)\n"
    "\n"
    "primitive V\n"
    "  fun apply(st: Stealer, s: String iso): U8 => st.take(consume s); 2\n"
    "\n"
    "primitive P\n"
    "  fun f() ? => error\n"
    "\n"
    "primitive Leak\n"
    "  fun guard(h: Holder, st: Stealer, c: Bool, x: U8) =>\n"
    "    h.s = (match x\n"
    "      | let z: U8 if c => return\n"
    "      | let y: U8 if (st.take(consume h.s); false) => None\n"
    "      else\n"
    "        None\n"
    "      end; recover iso String end)\n"
    "\n"
    "  fun pattern(h: Holder, st: Stealer, c: Bool, x: U8) =>\n"
    "    h.s = (match x\n"
    "      | let z: U8 if c => return\n"
    "      | V(st, consume h.s) => None\n"
    "      end; recover iso String end)\n"
    "\n"
    "  fun jumps(h: Holder, st: Stealer, c: Bool, x: U8) =>\n"
    "    while c do\n"
    "      h.s = (match x\n"
    "        | let z: U8 if c => break\n"
    "        | let w: U8 if c => continue\n"
    "        | let y: U8 if (st.take(consume h.s); false) => None\n"
    "        end; recover iso String end)\n"
    "    end\n"
    "\n"
    "  fun err(h: Holder, st: Stealer, x: U8) =>\n"
    "    h.s = (match x\n"
    "      | let y: U8 if (st.take(consume h.s); false) => None\n"
    "      | let z: U8 => try P.f()? end\n"
    "      end; recover iso String end)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_WithQuestionMark)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "class C\n"
    "  new ref make() ? => error\n"
    "primitive P\n"
    "  fun iface[B: Maker ref](): B ? => B.make()?\n"
    "  fun cls[B: C ref](): B ? => B.make()?\n"
    "  fun isect[B: (C ref & Maker ref)](): B ? => B.make()?\n"
    "  fun value[B: Maker ref](b: B): B ? => b.make()?\n"
    "  fun in_try[B: Maker ref](): (B | None) => try B.make()? else None end\n"
    "  fun lam[B: Maker ref](): {(): B ?} => {(): B ? => B.make()?}\n"
    "  fun recovered[B: Maker ref](): B ? => recover B.make()? end\n"
    "  fun obj[B: Maker ref]() ? =>\n"
    "    object\n"
    "      let x: B = B.make()?\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_SugaredForms)
{
  const char* src =
    "interface val Num\n"
    "  new val create(x: U8) ?\n"
    "  new val add_partial(x: U8) ?\n"
    "primitive P\n"
    "  fun call[B: Num](): B ? => B(1)?\n"
    "  fun op[B: Num](): B ? => B +? 1";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_SugaredCallNoQuestionMark)
{
  const char* src =
    "interface val Num\n"
    "  new val create(x: U8) ?\n"
    "  new val add_partial(x: U8) ?\n"
    "primitive P\n"
    "  fun f[B: Num](): B ? => B(1)";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_ExplicitCreate)
{
  const char* src =
    "interface val Maker\n"
    "  new val create() ?\n"
    "  fun size(): USize\n"
    "primitive P\n"
    "  fun f[B: Maker](): B ? => B.create()?\n"
    "  fun g[B: Maker](): USize ? => B.create()?.size()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_ImplicitCreateValue)
{
  const char* src =
    "interface val Maker\n"
    "  new val create() ?\n"
    "  fun size(): USize\n"
    "primitive P\n"
    "  fun f[B: Maker](): B ? => B";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_ImplicitCreateReceiver)
{
  const char* src =
    "interface val Maker\n"
    "  new val create() ?\n"
    "  fun size(): USize\n"
    "primitive P\n"
    "  fun f[B: Maker](): USize ? => B.size()";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_Generic)
{
  const char* src =
    "interface Maker\n"
    "  new ref make[X: Any val](x: X) ?\n"
    "primitive P\n"
    "  fun written[B: Maker ref](): B ? => B.make[U8](1)?\n"
    "  fun inferred[B: Maker ref](): B ? => B.make(U8(1))?\n"
    "  fun applied[B: Maker ref](): {(U8): B ?} => B~make[U8]()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_GenericNotPartial)
{
  const char* src =
    "interface MakerN\n"
    "  new ref make[X: Any val](x: X)\n"
    "interface Default\n"
    "  new ref make[X: Any val = U8]()\n"
    "class C\n"
    "  new make[X: Any val](x: X) => None\n"
    "primitive P\n"
    "  fun written[B: MakerN ref](): B => B.make[U8](1)\n"
    "  fun inferred[B: MakerN ref](): B => B.make(U8(1))\n"
    "  fun applied[B: MakerN ref](): {(U8): B} => B~make[U8]()\n"
    "  fun default[B: Default ref](): B => B.make()\n"
    "  fun default_applied[B: Default ref](): {(): B} => B~make()\n"
    "  fun cls(): {(U8): C} => C~make[U8]()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_Specialized)
{
  // The constraint's type argument selects the specialization, and the call is
  // partial if that one is.
  const char* src =
    "class C[T: Any val]\n"
    "  new ref make() ? => error\n"
    "  new ref make() iftype T <: U8 => None\n"
    "primitive P\n"
    "  fun selected[B: C[U8] ref](): B => B.make()\n"
    "  fun not_selected[B: C[U16] ref](): B ? => B.make()?\n"
    "  fun undecided[T: Any val, B: C[T] ref](): B ? => B.make()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_PartialApplication)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "primitive P\n"
    "  fun static_receiver[B: Maker ref](): {(): B ?} => B~make()\n"
    "  fun value[B: Maker ref](b: B): {(): B ?} => b~make()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_PartialApplicationIsPartial)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "primitive P\n"
    "  fun f[B: Maker ref](): {(): B} => B~make()";

  TEST_ERRORS_1(src,
    "function body isn't the result type");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_NoQuestionMarkInterface)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "primitive P\n"
    "  fun f[B: Maker ref](): B ? => B.make()";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_NoQuestionMarkClass)
{
  const char* src =
    "class C\n"
    "  new ref make() ? => error\n"
    "primitive P\n"
    "  fun f[B: C ref](): B ? => B.make()";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_NoQuestionMarkIntersection)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "class C\n"
    "  new ref make() ? => error\n"
    "primitive P\n"
    "  fun f[B: (C ref & Maker ref)](): B ? => B.make()";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_NoQuestionMarkInDefault)
{
  const char* src =
    "interface Maker\n"
    "  new ref create() ?\n"
    "primitive P\n"
    "  fun f[B: Maker ref](x: B = B.create()) => None";

  TEST_ERRORS_2(src,
    "call is not partial but the method is - a question mark is required "
    "after this call",
    "a default argument can't raise an error");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_NotPartial)
{
  const char* src =
    "interface MakerN\n"
    "  new ref make()\n"
    "primitive P\n"
    "  fun f[B: MakerN ref](): B ? => B.make()?";

  TEST_ERRORS_2(src,
    "call is partial but the method is not - this question mark should be "
    "removed",
    "function signature is marked as partial but the function body cannot "
    "raise an error");
}

TEST_F(VerifyTest, PartialCallToActorConstructor)
{
  const char* src =
    "actor A\n"
    "  new make() => None\n"
    "primitive P\n"
    "  fun f(): A ? => A.make()?";

  TEST_ERRORS_2(src,
    "call is partial but the method is not - this question mark should be "
    "removed",
    "function signature is marked as partial but the function body cannot "
    "raise an error");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_OneMemberNotPartial)
{
  // A type argument has to fit both members, so its constructor can't raise an
  // error. Neither member is a subtype of the other.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[B: (Maker ref & MakerN ref)](): B => B.make()\n"
    "  fun g[B: (MakerN ref & Maker ref)](): B => B.make()\n"
    "  fun f_applied[B: (Maker ref & MakerN ref)](): {(): B} => B~make()\n"
    "  fun g_applied[B: (MakerN ref & Maker ref)](): {(): B} => B~make()\n"
    "  fun narrowed[B: Maker ref](): (B | None) =>\n"
    "    iftype B <: MakerN ref then B.make() end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_OtherMemberHasFunction)
{
  // A function with the constructor's name isn't one, so it doesn't count.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "interface F\n"
    "  fun make()\n"
    "primitive P\n"
    "  fun f[B: (Maker ref & F ref)](): B ? => B.make()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_IndirectConstraint)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "type Both is (Maker ref & MakerN ref)\n"
    "primitive P\n"
    "  fun alias[B: Both](): B => B.make()\n"
    "  fun chain[A: Both, B: A](): B => B.make()\n"
    "  fun unconstrained[X, B: (X & Maker ref)](): B ? => B.make()?\n"
    "class W[B: Both]\n"
    "  let b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "  fun f(): Any => b.make()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_IndirectNarrowing)
{
  // B has to fit A, so it is narrowed where A is.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[A: Maker ref, B: A](): (B | None) =>\n"
    "    iftype A <: MakerN ref then B.make() end\n"
    "  fun nested[A: Maker ref, B: A, D: B](): (D | None) =>\n"
    "    iftype A <: MakerN ref then D.make() end\n"
    "  fun loop[A: Maker ref, B: A](): (B | None) ? =>\n"
    "    iftype A <: B then B.make()? end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_IndirectNarrowingEndsAtLambda)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[A: Maker ref, B: A](): ({(): B ?} | None) =>\n"
    "    iftype A <: MakerN ref then B~make() end\n"
    "  fun nested[A: Maker ref, B: A, D: Maker ref](): ({(): B ?} | None) =>\n"
    "    iftype A <: MakerN ref then\n"
    "      iftype D <: MakerN ref then B~make() end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_UnionMemberWithoutConstructor)
{
  // The type argument can be a Y whose constructor raises an error.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "interface X\n"
    "  new ref make()\n"
    "  fun x()\n"
    "interface Y\n"
    "  fun y()\n"
    "primitive P\n"
    "  fun f[B: Maker ref](): (B | None) ? =>\n"
    "    iftype B <: (X ref | Y ref) then B.make() else error end";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_GuardUnionWithoutConstructor)
{
  // The type argument can be a Y whose constructor raises an error.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "interface X\n"
    "  new ref make()\n"
    "  fun x()\n"
    "interface Y\n"
    "  fun y()\n"
    "primitive P\n"
    "  fun f[B: Maker ref](): (B | None) ? => error\n"
    "  fun f[B: Maker ref](): (B | None) iftype B <: X ref or B <: Y ref ? =>\n"
    "    B.make()";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_UnionMemberPartial)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "interface X\n"
    "  new ref make()\n"
    "  fun x()\n"
    "interface Y\n"
    "  new ref make() ?\n"
    "  fun y()\n"
    "primitive P\n"
    "  fun f[B: Maker ref](): (B | None) ? =>\n"
    "    iftype B <: (X ref | Y ref) then B.make() else error end";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_UnionMembersNotPartial)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "interface X\n"
    "  new ref make()\n"
    "  fun x()\n"
    "interface Y\n"
    "  new ref make()\n"
    "  fun y()\n"
    "primitive P\n"
    "  fun f[B: Maker ref](): (B | None) =>\n"
    "    iftype B <: (X ref | Y ref) then B.make() end\n"
    "  fun g[B: Maker ref](): (B | None) => None\n"
    "  fun g[B: Maker ref](): (B | None) iftype B <: X ref or B <: Y ref =>\n"
    "    B.make()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_UnionMemberRejectsTypeArgument)
{
  // Y's constructor doesn't accept U16, so a Y's call can use the partial one.
  const char* src =
    "interface Maker\n"
    "  new ref make[T: Any #any](z: T) ?\n"
    "interface X\n"
    "  new ref make[T: Any #any](z: T)\n"
    "  fun x()\n"
    "interface Y\n"
    "  new ref make[T: U8](z: T)\n"
    "  fun y()\n"
    "primitive P\n"
    "  fun f[B: Maker ref](): (B | None) ? =>\n"
    "    iftype B <: (X ref | Y ref) then B.make[U16](1) else error end";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_MemberRejectsTypeArgument)
{
  // Only the partial constructor accepts U16.
  const char* src =
    "interface Maker\n"
    "  new ref make[T: Any val](z: T) ?\n"
    "interface Other\n"
    "  new ref make[T: U8](z: T)\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[B: (Maker ref & Other ref)](): B ? => B.make[U16](1)?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_PartialApplicationInIftype)
{
  // The lambda can leave the branch. Outside it, B is only a Maker.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[B: Maker ref](): (None | {(): B ?}) =>\n"
    "    iftype B <: MakerN ref then B~make() end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_TypeArgumentInIftype)
{
  // Outside the branch, A can be a type that only the partial constructor
  // accepts.
  const char* src =
    "interface Maker\n"
    "  new ref make[T: Any val](z: T) ?\n"
    "interface val Named\n"
    "  fun name(): String\n"
    "interface Other\n"
    "  new ref make[T: Named](z: T)\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[A: Any val, B: (Maker ref & Other ref)]():\n"
    "    ({(A): B ?} | None)\n"
    "  =>\n"
    "    iftype A <: Named then B~make[A]() end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_LambdaInIftype)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[B: Maker ref]() =>\n"
    "    iftype B <: MakerN ref then {() ? => B.make()?} end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_LambdaInIftypeNoQuestionMark)
{
  // The iftype's narrowing doesn't apply in the lambda's body.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[B: Maker ref]() =>\n"
    "    iftype B <: MakerN ref then {() ? => B.make()} end";

  TEST_ERRORS_1(src,
    "call is not partial but the method is - a question mark is required "
    "after this call");
}

TEST_F(VerifyTest, TypeParamPartialConstructor_ObjectInIftype)
{
  // The field is initialised in the branch. The method is outside it.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[B: Maker ref]() =>\n"
    "    iftype B <: MakerN ref then\n"
    "      object\n"
    "        let x: Any = B.make()\n"
    "        fun m(): Any ? => B.make()?\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_IsIndependentOfRecursion)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "primitive P\n"
    "  fun f[B: Maker ref](b: B): B ? => f[B](b)?.make()?";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_NoteAtFirstMember)
{
  // The note is at the constructor that can't raise an error.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[B: (MakerN ref & Maker ref)](): B ? => B.make()?";

  TEST_ERRORS_2(src,
    "call is partial but the method is not - this question mark should be "
    "removed",
    "function signature is marked as partial but the function body cannot "
    "raise an error");

  errormsg_t* note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_EQ((size_t)5, note->line);
}

TEST_F(VerifyTest, TypeParamPartialConstructor_NoteAtSecondMember)
{
  // The note is at the constructor that can't raise an error.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "  fun a()\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[B: (Maker ref & MakerN ref)](): B ? => B.make()?";

  TEST_ERRORS_2(src,
    "call is partial but the method is not - this question mark should be "
    "removed",
    "function signature is marked as partial but the function body cannot "
    "raise an error");

  errormsg_t* note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_EQ((size_t)5, note->line);
}

TEST_F(VerifyTest, DefaultArgWithIftype_ConstructorInGenericCaller)
{
  // The default can't raise an error where it is written, so its copy in the
  // caller can't either.
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "interface MakerN\n"
    "  new ref make()\n"
    "trait T[A: Maker ref]\n"
    "  fun inherited(\n"
    "    x: Bool = iftype A <: MakerN ref then A.make(); true else false end)\n"
    "  => None\n"
    "class I[Z: Maker ref] is T[Z]\n"
    "  fun f() => inherited()\n"
    "primitive P\n"
    "  fun f[A: Maker ref](\n"
    "    x: Bool = iftype A <: MakerN ref then A.make(); true else false end)\n"
    "  => None\n"
    "  fun direct[Z: Maker ref]() => P.f[Z]()\n"
    "  fun applied[Z: Maker ref]() => (P~f[Z]())()\n"
    "  fun lam[Z: Maker ref]() => {() => P.f[Z]()}()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, DefaultArgWithIftype_MethodInGenericCaller)
{
  // The default can't raise an error where it is written, so its copy in the
  // caller can't either.
  const char* src =
    "interface Runner\n"
    "  new ref make()\n"
    "  fun run() ?\n"
    "interface RunnerN\n"
    "  new ref make()\n"
    "  fun run()\n"
    "primitive P\n"
    "  fun f[A: Runner ref](\n"
    "    x: Bool =\n"
    "      iftype A <: RunnerN ref then A.make().run(); true else false end)\n"
    "  => None\n"
    "  fun caller[Z: Runner ref]() => P.f[Z]()";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, DefaultArgWithIftype_PartialCaller)
{
  const char* src =
    "interface Runner\n"
    "  new ref make()\n"
    "  fun run() ?\n"
    "interface RunnerN\n"
    "  new ref make()\n"
    "  fun run()\n"
    "primitive P\n"
    "  fun f[A: Runner ref](\n"
    "    x: Bool =\n"
    "      iftype A <: RunnerN ref then A.make().run(); true else false end)\n"
    "  => None\n"
    "  fun caller[Z: Runner ref]() ? => P.f[Z]()";

  TEST_ERRORS_1(src,
    "function signature is marked as partial but the function body cannot "
    "raise an error");
}

static const char* consumed_field_parent_write =
  "Cannot reassign parent object of a consumed field before the field is"
  " reassigned.";

static const char* consumed_read =
  "can't use a consumed local or field in an expression";

static const char* consumed_field_trait_call =
  "Cannot call functions on traits or interfaces after field consume or in any"
  " function called.";

static const char* consumed_field_unresolved_call =
  "internal error: the method 'f' referred to here does not resolve on its"
  " receiver";

static const char* consumed_field_parent_consume =
  "Cannot consume parent object of a consumed field before the field is"
  " reassigned.";

TEST_F(VerifyTest, FieldReadBeforeConsumeCompiles)
{
  // #7875: each read runs before the consume, so the field is assigned.
  const char* src =
    "class iso K\n"
    "  new iso create() => None\n"
    "  fun box m(): USize => 0\n"
    "primitive Take\n"
    "  fun apply(n: USize, k: K iso): K iso^ => consume k\n"
    "  fun two(n: K iso, k: K iso): K iso^ => consume k\n"
    "class H\n"
    "  var k: K iso = K\n"
    "class C\n"
    "  var f: K iso = K\n"
    "  var h: H = H\n"
    "  fun box peek(): USize => digestof f\n"
    "  fun ref read() =>\n"
    "    f = Take(digestof f, consume f)\n"
    "  fun ref read_in_call() =>\n"
    "    f = Take(peek(), consume f)\n"
    "  fun ref call_on_field() =>\n"
    "    f = Take(f.m(), consume f)\n"
    "  fun ref other_object(c: C) =>\n"
    "    f = Take(digestof c.f, consume f)\n"
    "  fun ref constructor(l: H) =>\n"
    "    l.k = Take.two(l.k.create(), consume l.k)\n"
    "  fun ref constructor_on_path() =>\n"
    "    h.k = Take.two(h.k.create(), consume h.k)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldReadAfterConsumeRejected)
{
  // The methods of FieldReadBeforeConsumeCompiles with the read after the
  // consume. A read of the consumed field itself gets one error.
  const char* src =
    "class iso K\n"
    "  new iso create() => None\n"
    "  fun box m(): USize => 0\n"
    "primitive Take\n"
    "  fun apply(k: K iso, n: USize): K iso^ => consume k\n"
    "  fun two(k: K iso, n: K iso): K iso^ => consume k\n"
    "class H\n"
    "  var k: K iso = K\n"
    "class C\n"
    "  var f: K iso = K\n"
    "  var h: H = H\n"
    "  fun box peek(): USize => digestof f\n"
    "  fun ref read() =>\n"
    "    f = Take(consume f, digestof f)\n"
    "  fun ref read_in_call() =>\n"
    "    f = Take(consume f, peek())\n"
    "  fun ref call_on_field() =>\n"
    "    f = Take(consume f, f.m())\n"
    "  fun ref other_object(c: C) =>\n"
    "    f = Take(consume f, digestof c.f)\n"
    "  fun ref constructor(l: H) =>\n"
    "    l.k = Take.two(consume l.k, l.k.create())\n"
    "  fun ref constructor_on_path() =>\n"
    "    h.k = Take.two(consume h.k, h.k.create())";

  const char* errs[] = {
    consumed_read,
    CONSUMED_FIELD_REFERENCED,
    consumed_read,
    CONSUMED_FIELD_REFERENCED,
    consumed_read,
    consumed_read,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 14, 34, "'f' is consumed here", 14, 14));
  DO(check_error_info(1, 12, 37, "'f' is consumed here", 16, 14));
  DO(check_error_info(2, 18, 25, "'f' is consumed here", 18, 14));
  DO(check_error_info(3, 20, 35, "'f' is consumed here", 20, 14));
  DO(check_error_info(4, 22, 34, "'l.k' is consumed here", 22, 20));
  DO(check_error_info(5, 24, 34, "'h.k' is consumed here", 24, 20));
}

TEST_F(VerifyTest, FieldUseOnPathWithoutConsumeCompiles)
{
  // #7875: no path runs the consume before the use, except in
  // `after_inner_assignment`. There the inner assignment has written the field
  // again before the use.
  const char* src =
    "class iso K\n"
    "interface I\n"
    "  fun i()\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "  fun g() ? => error\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref w() => a = K\n"
    "  fun ref branch(c: Bool, i: I) =>\n"
    "    a = (if c then Sink(consume a) else a = K; w(); i.i() end; K)\n"
    "  fun ref returns(c: Bool, i: I) =>\n"
    "    a = (if c then w(); i.i(); return end; Sink(consume a); K)\n"
    "  fun ref error_before(i: I) =>\n"
    "    a = (try Sink.g()?; Sink(consume a) else w(); i.i() end; K)\n"
    "  fun ref loop(c: Bool, i: I) =>\n"
    "    a = (while c do w(); i.i(); a = K end; Sink(consume a); K)\n"
    "  fun ref after_inner_assignment(i: I) =>\n"
    "    a = (a = (Sink(consume a); K); w(); i.i(); consume a)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldUseOnPathWithConsumeRejected)
{
  // The methods of FieldUseOnPathWithoutConsumeCompiles, changed so that a
  // path runs the consume before the use.
  const char* src =
    "class iso K\n"
    "interface I\n"
    "  fun i()\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "  fun g() ? => error\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref w() => a = K\n"
    "  fun ref branch(c: Bool, i: I) =>\n"
    "    a = (if c then Sink(consume a) end; i.i(); K)\n"
    "  fun ref returns(c: Bool, i: I) =>\n"
    "    a = (if c then i.i() end; Sink(consume a); if c then i.i() end; K)\n"
    "  fun ref error_after(i: I) =>\n"
    "    a = (try Sink(consume a); Sink.g()? else i.i() end; K)\n"
    "  fun ref loop(c: Bool, i: I) =>\n"
    "    a = (Sink(consume a); while c do i.i() end; K)\n"
    "  fun ref in_inner_assignment(i: I) =>\n"
    "    a = (a = (Sink(consume a); i.i(); K); consume a)";

  const char* errs[] = {
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 11, 42, "'a' is consumed here", 11, 25));
  DO(check_error_info(1, 13, 59, "'a' is consumed here", 13, 36));
  DO(check_error_info(2, 15, 47, "'a' is consumed here", 15, 19));
  DO(check_error_info(3, 17, 39, "'a' is consumed here", 17, 15));
  DO(check_error_info(4, 19, 33, "'a' is consumed here", 19, 20));
}

TEST_F(VerifyTest, FieldWriteBeforeConsumeCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref same_field() =>\n"
    "    a = (a = K; Sink(consume a); K)\n"
    "  fun ref other_object(c: C) =>\n"
    "    a = (c.a = K; Sink(consume a); K)\n"
    "  fun ref through_call(c: C) =>\n"
    "    a = (id(c).a = K; Sink(consume a); K)\n"
    "  fun ref id(c: C): C => c";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldWriteAfterConsumeRejected)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  var b: K iso = K\n"
    "  fun ref same_field() =>\n"
    "    a = (Sink(consume a); a = K; K)\n"
    "  fun ref other_object(c: C) =>\n"
    "    a = (Sink(consume a); c.a = K; K)\n"
    "  fun ref through_call(c: C) =>\n"
    "    a = (Sink(consume a); id(c).a = K; K)\n"
    "  fun ref earlier_target(c: C) =>\n"
    "    (c.a, a) = (Sink(consume a); (K, K))\n"
    "  fun ref inner_target() =>\n"
    "    a = (Sink(consume a); (a, b) = (Sink(consume b); (K, K)); K)\n"
    "  fun ref id(c: C): C => c";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 8, 27, "'a' is consumed here", 8, 15));
  DO(check_error_info(1, 10, 28, "'a' is consumed here", 10, 15));
  DO(check_error_info(2, 12, 32, "'a' is consumed here", 12, 15));
  DO(check_error_info(3, 14, 7, "'a' is consumed here", 14, 22));
  DO(check_error_info(4, 16, 28, "'a' is consumed here", 16, 15));
}

TEST_F(VerifyTest, ParentConsumeAfterFieldConsumeRejected)
{
  // The rejected partners of the ConsumeParent...InOtherBranchCompiles tests.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class Inner\n"
    "  var c: K iso = K\n"
    "class Outer\n"
    "  var b: Inner = Inner\n"
    "  fun iso this_root() =>\n"
    "    b.c = (Sink(consume b.c); P.o(consume this); K)\n"
    "primitive P\n"
    "  fun i(x: Inner) => None\n"
    "  fun o(x: Outer iso) => None\n"
    "  fun t(x: (Inner, U8)) => None\n"
    "  fun let_root(y: Inner) =>\n"
    "    let x = y\n"
    "    x.c = (Sink(consume x.c); i(consume x); K)\n"
    "  fun var_root(y: Inner) =>\n"
    "    var x = y\n"
    "    x.c = (Sink(consume x.c); i(consume x); K)\n"
    "  fun param_root(x: Inner) =>\n"
    "    x.c = (Sink(consume x.c); i(consume x); K)\n"
    "  fun path_root(x: Outer iso) =>\n"
    "    x.b.c = (Sink(consume x.b.c); o(consume x); K)\n"
    "  fun tuple_root(x: (Inner, U8)) =>\n"
    "    x._1.c = (Sink(consume x._1.c); t(consume x); K)";

  const char* errs[] = {
    consumed_field_parent_consume,
    "can't use a consumed 'this' in an expression",
    consumed_field_parent_consume,
    consumed_read,
    consumed_field_parent_consume,
    consumed_read,
    consumed_field_parent_consume,
    consumed_read,
    consumed_field_parent_consume,
    consumed_read,
    consumed_field_parent_consume,
    consumed_read,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 9, 35, "'b.c' is consumed here", 9, 17));
  DO(check_error_info(1, 9, 5, "'this' is consumed here", 9, 35));
  DO(check_error_info(2, 16, 33, "'x.c' is consumed here", 16, 17));
  DO(check_error_info(3, 16, 5, "'x' is consumed here", 16, 33));
  DO(check_error_info(4, 19, 33, "'x.c' is consumed here", 19, 17));
  DO(check_error_info(5, 19, 5, "'x' is consumed here", 19, 33));
  DO(check_error_info(6, 21, 33, "'x.c' is consumed here", 21, 17));
  DO(check_error_info(7, 21, 5, "'x' is consumed here", 21, 33));
  DO(check_error_info(8, 23, 37, "'x.b.c' is consumed here", 23, 19));
  DO(check_error_info(9, 23, 5, "'x' is consumed here", 23, 37));
  DO(check_error_info(10, 25, 39, "'x._1.c' is consumed here", 25, 20));
  DO(check_error_info(11, 25, 5, "'x' is consumed here", 25, 39));
}

TEST_F(VerifyTest, TraitCallAfterConsumeRejected)
{
  // A trait or interface `be` can be a class's `fun tag`, so after the consume
  // only the calls on the concrete actor are valid. A lambda type or a bare
  // lambda type can be any lambda.
  const char* src =
    "class iso K\n"
    "interface tag Out\n"
    "  be print(k: K iso)\n"
    "actor A\n"
    "  be print(k: K iso) => None\n"
    "  new make(k: K iso) => None\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "trait T\n"
    "  fun t(k: K iso): K iso^\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref interface_be(o: Out) =>\n"
    "    a = (o.print(consume a); K)\n"
    "  fun ref trait_fun(t: T) =>\n"
    "    a = t.t(consume a)\n"
    "  fun ref after(o: Out, t: T) =>\n"
    "    a = (Sink(consume a); o.print(K); t.t(K))\n"
    "  fun ref actors(o: A) =>\n"
    "    a = (o.print(consume a); o.print(K); A.make(K); K)\n"
    "  fun ref before(o: Out, t: T) =>\n"
    "    a = (o.print(K); t.t(K); consume a)\n"
    "  fun ref lambda_after(f: {()}) =>\n"
    "    a = (Sink(consume a); f(); K)\n"
    "  fun ref bare_lambda_after(f: @{()}) =>\n"
    "    a = (Sink(consume a); f(); K)\n"
    "  fun ref bare_lambda_called(f: @{()}) =>\n"
    "    a = (Sink(consume a); call(f); K)\n"
    "  fun call(f: @{()}) => f()\n"
    "  fun ref lambdas_before(f: {()}, g: @{()}) =>\n"
    "    a = (f(); g(); call(g); Sink(consume a); K)";

  const char* errs[] = {
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 14, 11, "'a' is consumed here", 14, 18));
  DO(check_error_info(1, 16, 10, "'a' is consumed here", 16, 13));
  DO(check_error_info(2, 18, 28, "'a' is consumed here", 18, 15));
  DO(check_error_info(3, 18, 40, "'a' is consumed here", 18, 15));
  DO(check_error_info(4, 24, 28, "'a' is consumed here", 24, 15));
  DO(check_error_info(5, 26, 28, "'a' is consumed here", 26, 15));
  DO(check_error_info(6, 29, 26, "'a' is consumed here", 28, 15));
}

TEST_F(VerifyTest, FieldUseBreakingRulesForTwoFieldsReportsOnce)
{
  // One call breaks the rule for both consumed fields: one error, with an
  // Info line at each consume. The second method consumes them in two
  // assignments.
  const char* src =
    "class iso K\n"
    "interface I\n"
    "  fun i()\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  var b: K iso = K\n"
    "  fun ref one(i: I) =>\n"
    "    (a, b) = (Sink(consume b); Sink(consume a); i.i(); (K, K))\n"
    "  fun ref two(i: I) =>\n"
    "    a = (Sink(consume a); b = (Sink(consume b); i.i(); K); K)";

  const char* errs[] = {
    consumed_field_trait_call,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 10, 50, "'b' is consumed here", 10, 20));
  DO(check_nth_info(0, 1, "'a' is consumed here", 10, 37));
  DO(check_info_count(0, 2));
  DO(check_error_info(1, 12, 50, "'a' is consumed here", 12, 15));
  DO(check_nth_info(1, 1, "'b' is consumed here", 12, 37));
  DO(check_info_count(1, 2));
}

TEST_F(VerifyTest, CalledMethodUsingTwoFieldsReportsEach)
{
  // The errors are at two places in the called method, so there are two.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  var b: K iso = K\n"
    "  fun ref w() => a = K; b = K\n"
    "  fun ref m() =>\n"
    "    (a, b) = (Sink(consume a); Sink(consume b); w(); (K, K))";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 7, 18, "'a' is consumed here", 9, 20));
  DO(check_error_info(1, 7, 25, "'b' is consumed here", 9, 37));
}

TEST_F(VerifyTest, CalledMethodErrorReportedOncePerAssignment)
{
  // Two calls in one assignment run the same code after the same consume. The
  // second assignment has a consume of its own. In `first_of_two`, the first
  // assignment also finds the error of `E2`, and the second one still gets the
  // error of `E1`, at its own place.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref w() => a = K\n"
    "  fun ref m() =>\n"
    "    a = (Sink(consume a); w(); w(); K)\n"
    "    a = (Sink(consume a); w(); K)\n"
    "  fun ref first_of_two() =>\n"
    "    a = (Sink(consume a); E1.f(); E2.f(); K)\n"
    "    a = (Sink(consume a); E1.f(); K)\n"
    "primitive E1\n"
    "  fun f() => C.a = K\n"
    "primitive E2\n"
    "  fun f() => C.a = K";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 6, 18, "'a' is consumed here", 8, 15));
  DO(check_error_info(1, 6, 18, "'a' is consumed here", 9, 15));
  DO(check_error_info(2, 14, 15, "'a' is consumed here", 11, 15));
  DO(check_error_info(3, 16, 15, "'a' is consumed here", 11, 15));
  DO(check_error_info(4, 14, 15, "'a' is consumed here", 12, 15));
}

TEST_F(VerifyTest, ForLoopsOnInterfaceIteratorsReportedOnceEach)
{
  // Each `for` calls two methods of its iterator, which is one error.
  const char* src =
    "class iso K\n"
    "interface I\n"
    "  fun ref has_next(): Bool\n"
    "  fun ref next(): U8 ?\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref in_sequence(i: I) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      for x in i do None end\n"
    "      for y in i do None end\n"
    "      K)\n"
    "  fun ref nested(i: I) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      for x in i do\n"
    "        for y in i do None end\n"
    "      end\n"
    "      K)";

  const char* errs[] = {
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 12, 7, "'a' is consumed here", 11, 12));
  DO(check_error_info(1, 13, 7, "'a' is consumed here", 11, 12));
  DO(check_error_info(2, 18, 7, "'a' is consumed here", 17, 12));
  DO(check_error_info(3, 19, 9, "'a' is consumed here", 17, 12));
}

TEST_F(VerifyTest, FieldUsesAtSamePositionInTwoFilesReportedEach)
{
  const char* defs =
    "class iso K\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K";

  const char* one =
    "use \"defs\"\n"
    "primitive One\n"
    "  fun f(c: C) => c.a = K";

  const char* two =
    "use \"defs\"\n"
    "primitive Two\n"
    "  fun f(c: C) => c.a = K";

  const char* src =
    "use \"defs\"\n"
    "use \"one\"\n"
    "use \"two\"\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "  fun m(c: C, d: C) =>\n"
    "    c.a = (Sink(consume c.a); One.f(d); Two.f(d); K)";

  add_module("defs", defs);
  add_module("one", one);
  add_module("two", two);

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 19, "'c.a' is consumed here", 7, 17));
  DO(check_error_info(1, 3, 19, "'c.a' is consumed here", 7, 17));
}

TEST_F(VerifyTest, FieldWriteBreakingTwoRulesReportsBoth)
{
  // `o.h` can be `p.h`, which is consumed, and it can be the parent of
  // `q.h.a`, which is consumed too. Those are two different errors at one
  // place. The target `q.h.a` also reads a field that can be `p.h`.
  const char* src =
    "class iso K\n"
    "class H\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "class G\n"
    "  var h: H = H\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "  fun h(x: H) => None\n"
    "  fun f(q: G, p: G, o: G, z: H) =>\n"
    "    (q.h.a, p.h) = (Sink(consume q.h.a); h(consume p.h); o.h = z; (K, z))";

  const char* errs[] = {
    consumed_field_parent_consume,
    "Cannot reassign parent object of a consumed field before the field is"
    " reassigned.",
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 11, 44, "'q.h.a' is consumed here", 11, 26));
  DO(check_error_info(1, 11, 59, "'q.h.a' is consumed here", 11, 26));
  DO(check_error_info(2, 11, 59, "'p.h' is consumed here", 11, 44));
  DO(check_error_info(3, 11, 7, "'p.h' is consumed here", 11, 44));
}

TEST_F(VerifyTest, SecondConsumeOfRootReportsOnlyConsumedRead)
{
  // The first consume of the root breaks the rule for the consumed field. The
  // second one reads a local, a parameter or a `this` that is consumed.
  const char* src =
    "class iso K\n"
    "class iso C\n"
    "  var a: K iso = K\n"
    "  fun iso this_root() =>\n"
    "    a = (S(consume a); S.c(consume this); S.c(consume this); K)\n"
    "class H\n"
    "  var a: K iso = K\n"
    "primitive S\n"
    "  fun apply(k: K iso) => None\n"
    "  fun c(x: C iso) => None\n"
    "  fun h(x: H) => None\n"
    "  fun local_root(y: H) =>\n"
    "    var x = y\n"
    "    x.a = (S(consume x.a); h(consume x); h(consume x); K)";

  const char* errs[] = {
    consumed_field_parent_consume,
    "can't use a consumed 'this' in an expression",
    "can't use a consumed 'this' in an expression",
    consumed_field_parent_consume,
    consumed_read,
    consumed_read,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 5, 28, "'a' is consumed here", 5, 12));
  DO(check_error_info(1, 5, 55, "'this' is consumed here", 5, 28));
  DO(check_error_info(2, 5, 5, "'this' is consumed here", 5, 47));
  DO(check_error_info(3, 14, 30, "'x.a' is consumed here", 14, 14));
  DO(check_error_info(4, 14, 52, "'x' is consumed here", 14, 30));
  DO(check_error_info(5, 14, 5, "'x' is consumed here", 14, 44));
}

TEST_F(VerifyTest, WriteWhoseOldValueIsConsumedReportsOnlyConsumedRead)
{
  // The value of `a = K` is the old value of the field. The other write breaks
  // the rule for the consumed field, and its old value can be read.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref same() =>\n"
    "    a = (Sink(consume a); let o: K iso = (a = K); K)\n"
    "  fun ref other(c: C) =>\n"
    "    a = (Sink(consume a); let o: K iso = (c.a = K); K)";

  const char* errs[] = {
    consumed_read,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 7, 43, "'a' is consumed here", 7, 15));
  DO(check_error_info(1, 9, 44, "'a' is consumed here", 9, 15));
}

TEST_F(VerifyTest, CtorInThenClauseAfterConsumeRejected)
{
  // The clause is only a constructor call without arguments, which can run any
  // code. In `jump`, only the `break` reaches the clause.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "  fun e() ? => error\n"
    "class Evil\n"
    "  new create() => C.a = K\n"
    "primitive PrimEvil\n"
    "  new create() => C.a = K\n"
    "class D\n"
    "  fun tag dispose() => None\n"
    "interface Maker\n"
    "  new val create()\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref type_name() =>\n"
    "    a = (try Sink(consume a); Sink.e()? then Evil end; K)\n"
    "  fun ref create_call() =>\n"
    "    a = (try Sink(consume a); Sink.e()? then Evil.create() end; K)\n"
    "  fun ref parens() =>\n"
    "    a = (try Sink(consume a); Sink.e()? then ((Evil)) end; K)\n"
    "  fun ref primitive_ctor() =>\n"
    "    a = (try Sink(consume a); Sink.e()? then PrimEvil end; K)\n"
    "  fun ref no_error() =>\n"
    "    a = (Sink(consume a); try D then Evil end; K)\n"
    "  fun ref jump(b: Bool) =>\n"
    "    a = (Sink(consume a); while b do try break then Evil end end; K)\n"
    "  fun ref through_with() =>\n"
    "    a = (\n"
    "      try\n"
    "        with d = D do Sink(consume a); Sink.e()? end\n"
    "      then Evil end\n"
    "      K)\n"
    "  fun ref interface_ctor[M: Maker val]() =>\n"
    "    a = (try Sink(consume a); Sink.e()? then M end; K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 6, 20, "'a' is consumed here", 17, 19));
  DO(check_error_info(1, 6, 20, "'a' is consumed here", 19, 19));
  DO(check_error_info(2, 6, 20, "'a' is consumed here", 21, 19));
  DO(check_error_info(3, 8, 20, "'a' is consumed here", 23, 19));
  DO(check_error_info(4, 6, 20, "'a' is consumed here", 25, 15));
  DO(check_error_info(5, 6, 20, "'a' is consumed here", 27, 15));
  DO(check_error_info(6, 6, 20, "'a' is consumed here", 31, 28));
  DO(check_error_info(7, 35, 46, "'a' is consumed here", 35, 19));
}

TEST_F(VerifyTest, CtorInThenClauseCompiles)
{
  // The partner of CtorInThenClauseAfterConsumeRejected. The constructor uses
  // no field that is consumed, or runs before the consume. An actor's
  // constructor runs asynchronously, and can't reach the consumed field.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "  fun e() ? => error\n"
    "class Evil\n"
    "  new create() => C.a = K\n"
    "class Good\n"
    "  new create() => None\n"
    "actor A\n"
    "  new create() => C.a = K\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref none() =>\n"
    "    a = (try Sink(consume a); Sink.e()? then None end; K)\n"
    "  fun ref good() =>\n"
    "    a = (try Sink(consume a); Sink.e()? then Good end; K)\n"
    "  fun ref good_create() =>\n"
    "    a = (try Sink(consume a); Sink.e()? then Good.create() end; K)\n"
    "  fun ref actor_ctor() =>\n"
    "    a = (try Sink(consume a); Sink.e()? then A end; K)\n"
    "  fun ref before() =>\n"
    "    a = (try Sink.e()? then Evil end; Sink(consume a); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldUseAfterConsumeFoundInEachConstruct)
{
  // Each entry runs code that uses a field that can be the consumed one. After
  // the consume it is an error, and before the consume it is valid.
  const char* uses[] = {
    "try P.e()? then Evil end",
    "try P.e()? then Evil.create() end",
    "try P.e()? then PrimEvil end",
    "while b do try break then Evil end end",
    "while b do try if b then continue end then Evil end end",
    "try P.e()? else Evil end",
    "try (x as U8); None else Evil end",
    "while b do None else Evil end",
    "while false do Evil end",
    "while h.qb() do None end",
    "repeat if b then break end until b else Evil end",
    "repeat if b then continue end until b else Evil end",
    "repeat None until h.qb() end",
    "(repeat if b then break end until false end; Evil)",
    "if true then None else Evil end",
    "if false then Evil end",
    "ifdef windows then Evil else None end",
    "ifdef windows then None else Evil end",
    "iftype T <: U8 then Evil end",
    "iftype T <: U8 then None else Evil end",
    "match x | None => Evil end",
    "match x | None if h.qb() => None end",
    "match h.n | h.q() => None end",
    "match h.n | 0 => None else Evil end",
    "b and h.qb()",
    "h.qb() or b",
    "with d = DispEvil do None end",
    "with d = DispDefault do None end",
    "for y in HasNextEvil do None end",
    "for y in NextEvil do None end",
    "for y in NextDefault do None end",
    "object let z: U8 = h.q() end",
    "object let z: InitEvil = InitEvil end",
    "{()(z = h.q()) => None }",
    "{() => Evil }()",
    "{(y: U8 = P.q()) => None }()",
    "@{() => Evil }()",
    "recover val Evil end",
    "[as U8: 0; h.q()]",
    "P.u(where z = h.q(), x = 1)",
    "P.u(h.q() where z = 1)",
    "(P~u(h.q()); None)",
    "InitEvil",
    "CtorDefault",
    "ActorDefault",
    "o.f()",
    "o.>f()",
    "o + 1",
    "o(0)",
    "o(0) = 1"
  };

  std::string header =
    "class iso K\n"
    "class C\n"
    "  var a: K iso\n"
    "  var n: U8 = 0\n"
    "  new create() => a = K\n"
    "  fun ref q(): U8 => a = K; 0\n"
    "  fun ref qb(): Bool => a = K; true\n"
    "primitive P\n"
    "  fun eat(k: K iso) => None\n"
    "  fun e() ? => error\n"
    "  fun q(): U8 => C.a = K; 0\n"
    "  fun u(x: U8 = 0, y: U8 = 0, z: U8 = 0) => None\n"
    "class Evil\n"
    "  new create() => C.a = K\n"
    "primitive PrimEvil\n"
    "  new create() => C.a = K\n"
    "class InitEvil\n"
    "  let z: U8 = P.q()\n"
    "class CtorDefault\n"
    "  new create(x: U8 = P.q()) => None\n"
    "actor ActorDefault\n"
    "  new create(x: U8 = P.q()) => None\n"
    "class DispEvil\n"
    "  new create() => None\n"
    "  fun dispose() => C.a = K\n"
    "class DispDefault\n"
    "  new create() => None\n"
    "  fun dispose(x: U8 = P.q()) => None\n"
    "class HasNextEvil\n"
    "  new create() => None\n"
    "  fun ref has_next(): Bool => C.a = K; false\n"
    "  fun ref next(): U8 => 0\n"
    "class NextEvil\n"
    "  new create() => None\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): U8 => C.a = K; 0\n"
    "class NextDefault\n"
    "  new create() => None\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(x: U8 = P.q()): U8 => 0\n"
    "class Op\n"
    "  new create() => None\n"
    "  fun f(x: U8 = P.q()) => None\n"
    "  fun add(o: U8, x: U8 = P.q()): U8 => 0\n"
    "  fun apply(i: U8, x: U8 = P.q()): U8 => 0\n"
    "  fun ref update(i: U8, x: U8 = P.q(), value: U8): U8 => 0\n"
    "primitive M\n"
    "  fun m[T](h: C, b: Bool, x: (U8 | None), o: Op) =>\n"
    "    h.a = (";

  // A fatal failure returns from the lambda, so the loop goes on and one run
  // lists every construct that fails.
  auto compiles = [&](const std::string& src)
  {
    TEST_COMPILE(src.c_str());
  };

  auto has_error = [&](const std::string& src)
  {
    DO(test_error(src.c_str(), "verify"));
    DO(check_every_error(CONSUMED_FIELD_REFERENCED));
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(std::string("before the consume: ") + use);
    compiles(header + use + "; P.eat(consume h.a); K)");
  }

  for(const char* use : uses)
  {
    SCOPED_TRACE(std::string("after the consume: ") + use);
    has_error(header + "P.eat(consume h.a); " + use + "; K)");
  }
}

TEST_F(VerifyTest, FieldUseInCodeWalkedAgainReportedOnce)
{
  // More than one path reaches each write to `d.a`. Each write gets one error.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "  fun g() ? => error\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref m(c: Bool, d: C) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      while (d.a = K; c) do\n"
    "        while c do\n"
    "          d.a = K\n"
    "          if c then continue end\n"
    "        end\n"
    "      end\n"
    "      K)\n"
    "  fun ref n(c: Bool, d: C) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      var y: Bool\n"
    "      while c do\n"
    "        try\n"
    "          if c then continue end\n"
    "          y = c\n"
    "          Sink.g()?\n"
    "        else\n"
    "          y = c\n"
    "        then\n"
    "          d.a = K\n"
    "        end\n"
    "      end\n"
    "      y = c\n"
    "      K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 10, 15, "'a' is consumed here", 9, 12));
  DO(check_error_info(1, 12, 12, "'a' is consumed here", 9, 12));
  DO(check_error_info(2, 29, 12, "'a' is consumed here", 19, 12));
}

TEST_F(VerifyTest, InitialiserCopiedIntoTwoConstructorsReportedOnce)
{
  // The initialiser of `y` is in both constructors, so the two calls have the
  // same error at the same place.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive W\n"
    "  fun c(): C => c()\n"
    "class D\n"
    "  var y: U8 = (W.c().a = K; 1)\n"
    "  new one() => None\n"
    "  new two() => None\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref m() =>\n"
    "    a = (Sink(consume a); D.one(); D.two(); K)";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);
  DO(check_error_info(0, 7, 21, "'a' is consumed here", 14, 15));
}

TEST_F(VerifyTest, DefaultArgAfterConsumeRejected)
{
  // The default runs after the arguments and the receiver of the call, and
  // not when the call has an argument for it. A call on an actor runs it too.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "class D\n"
    "  fun f(k: (K iso | None), x: U8 = W.w(C)): K iso^ => K\n"
    "  fun g(x: U8 = W.w(C), k: (K iso | None) = None): K iso^ => K\n"
    "actor A\n"
    "  be b(x: U8 = W.w(C)) => None\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref last(d: D) =>\n"
    "    a = d.f(consume a)\n"
    "  fun ref first(d: D) =>\n"
    "    a = d.g(where k = consume a)\n"
    "  fun ref actor_call(b: A) =>\n"
    "    a = (Sink(consume a); b.b(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 15, 13));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 17, 23));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 19, 15));
}

TEST_F(VerifyTest, DefaultArgAndCallErrorsBothReported)
{
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "interface I\n"
    "  fun f(x: U8 = W.w(C))\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref m(i: I) =>\n"
    "    a = (Sink(consume a); i.f(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 12, 15));
  DO(check_error_info(1, 12, 28, "'a' is consumed here", 12, 15));
}

TEST_F(VerifyTest, DefaultArgBeforeConsumeOrNotUsedCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "class D\n"
    "  fun f(k: (K iso | None), x: U8 = W.w(C)): K iso^ => K\n"
    "  fun g() => f(None, 1)\n"
    "actor A\n"
    "  be b(x: U8 = W.w(C)) => None\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref before(d: D, b: A) =>\n"
    "    a = (d.f(None); b.b(); Sink(consume a); K)\n"
    "  fun ref given(d: D, b: A) =>\n"
    "    a = (Sink(consume a); d.f(None, 1); d.g(); b.b(2); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, DefaultArgOfEveryMethodThatCallCanRunRejected)
{
  // The default that should run is the one of the receiver's own method. The one
  // that does run is the copy in the call, which can be another method's (issue
  // #7243). So every default of a union has to be valid. An intersection needs,
  // for each omitted argument, a valid copy and one member whose default for it
  // is valid. That can be another member for each argument. In
  // `intersection_copy`, `copied_default` and `trait_copy`, only the copy breaks
  // the rule. A trait's default says nothing about the receiver's.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "class Safe\n"
    "  fun f(x: U8 = 0, y: U8 = 0) => None\n"
    "class Bad\n"
    "  fun f(x: U8 = 0, y: U8 = W.w(C)) => None\n"
    "class Other\n"
    "  fun f(x: U8 = 1, y: U8 = 1) => None\n"
    "class Group\n"
    "  fun f[T: Any val](x: U8 = 0) => None\n"
    "  fun f[T: Any val](x: U8 = W.w(C)) iftype T <: U8 => None\n"
    "class CopiedDefault\n"
    "  fun f[T: Any val](x: U8 = W.w(C)) => None\n"
    "  fun f[T: Any val](x: U8 = 0) iftype T <: U8 => None\n"
    "type Alias is (Safe | Bad)\n"
    "trait SafeTrait\n"
    "  fun f(x: U8 = 0, y: U8 = 0)\n"
    "trait BadTrait\n"
    "  fun f(x: U8 = 0, y: U8 = W.w(C))\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Call\n"
    "  fun omitted(d: (Safe | Bad)) => d.f()\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref union(d: (Safe | Bad)) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref union_in_other_order(d: (Bad | Safe)) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref one_omitted(d: (Safe | Bad)) =>\n"
    "    a = (Sink(consume a); d.f(1); K)\n"
    "  fun ref type_param[T: (Safe | Bad)](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref alias(d: Alias) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref intersection[T: ((Safe | Bad) & (Other | Bad))](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref intersection_copy"
    "[T: ((Bad | Other) & (Safe | Other))](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref partial_application(d: (Safe | Bad)) =>\n"
    "    a = (Sink(consume a); let g = d~f(1); g(); K)\n"
    "  fun ref nested_partial_application(d: (Safe | Bad)) =>\n"
    "    a = (Sink(consume a); let g = d~f(); let h = g~apply(1); h(); K)\n"
    "  fun ref called(d: (Safe | Bad)) =>\n"
    "    a = (Sink(consume a); Call.omitted(d); K)\n"
    "  fun ref specialization(d: Group) =>\n"
    "    a = (Sink(consume a); d.f[U8](); K)\n"
    "  fun ref copied_default(d: CopiedDefault) =>\n"
    "    a = (Sink(consume a); d.f[U8](); K)\n"
    "  fun ref trait_copy[T: (BadTrait & Safe)](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref trait_default[T: (SafeTrait & (Safe | Bad))](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 29, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 31, 15));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 33, 15));
  DO(check_error_info(3, 3, 23, "'a' is consumed here", 35, 15));
  DO(check_error_info(4, 3, 23, "'a' is consumed here", 37, 15));
  DO(check_error_info(5, 3, 23, "'a' is consumed here", 39, 15));
  DO(check_error_info(6, 3, 23, "'a' is consumed here", 41, 15));
  DO(check_error_info(7, 3, 23, "'a' is consumed here", 43, 15));
  DO(check_error_info(8, 3, 23, "'a' is consumed here", 45, 15));
  DO(check_error_info(9, 3, 23, "'a' is consumed here", 47, 15));
  DO(check_error_info(10, 3, 23, "'a' is consumed here", 49, 15));
  DO(check_error_info(11, 3, 23, "'a' is consumed here", 51, 15));
  DO(check_error_info(12, 3, 23, "'a' is consumed here", 53, 15));
  DO(check_error_info(13, 55, 28, "'a' is consumed here", 55, 15));
}

TEST_F(VerifyTest, DefaultArgThatNoCallRunsCompiles)
{
  // The partner of DefaultArgOfEveryMethodThatCallCanRunRejected. Each call has
  // an argument for the parameter, or can only run methods whose default is
  // valid there.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "class Safe\n"
    "  fun f(x: U8 = 0, y: U8 = 0) => None\n"
    "class Bad\n"
    "  fun f(x: U8 = 0, y: U8 = W.w(C)) => None\n"
    "class BadFirst\n"
    "  fun f(x: U8 = W.w(C), y: U8 = 0) => None\n"
    "class NoParam\n"
    "  fun f() => None\n"
    "class NoDefault\n"
    "  fun f(x: U8, y: U8) => None\n"
    "class Other\n"
    "  fun f(x: U8 = 1, y: U8 = 1) => None\n"
    "class Group\n"
    "  fun f[T: Any val](x: U8 = 0) => None\n"
    "  fun f[T: Any val](x: U8 = W.w(C)) iftype T <: U8 => None\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Call\n"
    "  fun given(d: (Safe | Bad)) => d.f(1, 1)\n"
    "  fun omitted[T: ((Safe | Other) & (Bad | Other))](d: T) => d.f()\n"
    "trait SafeTrait\n"
    "  fun f(x: U8 = 0, y: U8 = 0)\n"
    "trait BadTrait\n"
    "  fun f(x: U8 = 0, y: U8 = W.w(C))\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref union(d: (Safe | Bad)) =>\n"
    "    a = (Sink(consume a); d.f(1, 1); d.f(where y = 1); K)\n"
    "  fun ref type_param[T: (Safe | Bad)](d: T) =>\n"
    "    a = (Sink(consume a); d.f(1, 1); K)\n"
    "  fun ref intersection[T: ((Safe | Other) & (Bad | Other))](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); let g = d~f(); g(); K)\n"
    "  fun ref intersection_called[T: ((Safe | Other) & (Bad | Other))](d: T) =>\n"
    "    a = (Sink(consume a); Call.omitted[T](d); K)\n"
    "  fun ref intersection_given[T: ((Bad | Other) & (Safe | Other))](d: T) =>\n"
    "    a = (Sink(consume a); d.f(1, 1); K)\n"
    "  fun ref member_for_each_argument"
    "[T: ((Safe | Bad) & (Safe | BadFirst))](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref safe_then_trait[T: (Safe & BadTrait)](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref trait_then_safe[T: (SafeTrait & Safe)](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref partial_application(d: (Safe | Bad)) =>\n"
    "    a = (Sink(consume a); let g = d~f(1); g(1); K)\n"
    "  fun ref bound_argument(d: (Safe | Bad)) =>\n"
    "    a = (Sink(consume a); let g = d~f(where y = 1); g(); K)\n"
    "  fun ref called(d: (Safe | Bad)) =>\n"
    "    a = (Sink(consume a); Call.given(d); K)\n"
    "  fun ref safe_defaults(d: (Safe | Other)) =>\n"
    "    a = (Sink(consume a); d.f(); let g = d~f(); g(); K)\n"
    "  fun ref no_param[T: ((Safe | Bad) & NoParam)](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref no_default[T: ((Safe | Bad) & NoDefault)](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref other_specialization(d: Group) =>\n"
    "    a = (Sink(consume a); d.f[String](); K)";

  TEST_COMPILE(src);
}

// A program that runs an iftype after a consume, in each kind of code that has
// type arguments in place of its type parameters: a provided body, and a
// default argument copied into a call. The iftype checks whether `A` is a
// subtype of `super`. Its `then` branch calls `g` on an `A`, and its `else`
// branch is `else_code`. In the first methods of `C`, `A` is `type_arg`. In the
// others, which `exact` leaves out, a type parameter still decides the iftype.
static std::string iftype_program(const std::string& super,
  const std::string& else_code, const std::string& type_arg, bool exact)
{
  std::string src = "type Super is " + super + "\n"
    "type Arg is " + type_arg + "\n"
    "primitive Else\n"
    "  fun apply(): U8 => " + else_code + "\n"
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "  fun g(): U8 => 0\n"
    "class val Evil\n"
    "  new val create() => None\n"
    "  fun g(): U8 => W.w(C)\n"
    "class val Other\n"
    "  new val create() => None\n"
    "trait Body[A: New val]\n"
    "  fun f(z: A): U8 => iftype A <: Super val then z.g() else Else() end\n"
    "class ConcreteBody is Body[Arg]\n"
    "class GenericBody[B: New val] is Body[B]\n"
    "trait Default[A: New val]\n"
    "  fun f\n"
    "    (y: U8 = iftype A <: Super val then A.create().g() else Else() end)\n"
    "    : U8 => y\n"
    "class ConcreteDefault is Default[Arg]\n"
    "class GenericDefault[B: New val] is Default[B]\n"
    "primitive D\n"
    "  fun f[A: New val]\n"
    "    (y: U8 = iftype A <: Super val then A.create().g() else Else() end)\n"
    "    : U8 => y\n"
    "  fun chained[A: New val](y: U8 = D.f[A]()): U8 => y\n"
    "primitive Call\n"
    "  fun omitted[B: New val](): U8 => D.f[B]()\n"
    "  fun concrete(): U8 => D.f[Arg]()\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref provided_body(d: ConcreteBody) =>\n"
    "    a = (Sink(consume a); d.f(Arg); K)\n"
    "  fun ref provided_default(d: ConcreteDefault) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref concrete_default() =>\n"
    "    a = (Sink(consume a); D.f[Arg](); K)\n"
    "  fun ref type_param[T: ConcreteDefault](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref chained_default() =>\n"
    "    a = (Sink(consume a); D.chained[Arg](); K)\n"
    "  fun ref default_in_called_method() =>\n"
    "    a = (Sink(consume a); Call.concrete(); K)\n"
    "  fun ref partial_application() =>\n"
    "    a = (Sink(consume a); let l = D~f[Arg](); l(); K)\n"
    "  fun ref nested_partial_application() =>\n"
    "    a = (Sink(consume a); let n = D~f[Arg]()~apply(); n(); K)\n";

  if(exact)
    return src;

  return src +
    "  fun ref generic_provided_body[B: New val](d: GenericBody[B], z: B) =>\n"
    "    a = (Sink(consume a); d.f(z); K)\n"
    "  fun ref generic_provided_default[B: New val](d: GenericDefault[B]) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref generic_default[B: New val]() =>\n"
    "    a = (Sink(consume a); D.f[B](); K)\n"
    "  fun ref generic_chained_default[B: New val]() =>\n"
    "    a = (Sink(consume a); D.chained[B](); K)\n"
    "  fun ref generic_default_in_called_method() =>\n"
    "    a = (Sink(consume a); Call.omitted[Arg](); K)\n"
    "  fun ref generic_partial_application[B: New val]() =>\n"
    "    a = (Sink(consume a); let l = D~f[B](); l(); K)\n"
    "  fun ref generic_nested_partial_application[B: New val]() =>\n"
    "    a = (Sink(consume a); let n = D~f[B]()~apply(); n(); K)\n";
}

TEST_F(VerifyTest, IftypeBranchThatTypeArgsExcludeCompiles)
{
  // `Other` has no `g`, so a check of the branch that calls it finds no method.
  TEST_COMPILE(iftype_program("Good", "0", "Other", false).c_str());

  // The branch that doesn't run writes the field.
  TEST_COMPILE(iftype_program("Evil", "0", "Other", true).c_str());
  TEST_COMPILE(iftype_program("Good", "W.w(C)", "Good", true).c_str());
}

TEST_F(VerifyTest, IftypeThenBranchThatTypeArgsAllowRejected)
{
  // The partner of IftypeBranchThatTypeArgsExcludeCompiles. The `then` branch
  // writes the field, and it runs or a type parameter decides whether it does.
  std::string src = iftype_program("Evil", "0", "Evil", false);

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
  DO(check_error_info(0, 7, 23, "'a' is consumed here", 42, 15));
  DO(check_error_info(1, 7, 23, "'a' is consumed here", 44, 15));
  DO(check_error_info(2, 7, 23, "'a' is consumed here", 46, 15));
  DO(check_error_info(3, 7, 23, "'a' is consumed here", 48, 15));
  DO(check_error_info(4, 7, 23, "'a' is consumed here", 50, 15));
  DO(check_error_info(5, 7, 23, "'a' is consumed here", 52, 15));
  DO(check_error_info(6, 7, 23, "'a' is consumed here", 54, 15));
  DO(check_error_info(7, 7, 23, "'a' is consumed here", 56, 15));
  DO(check_error_info(8, 7, 23, "'a' is consumed here", 58, 15));
  DO(check_error_info(9, 7, 23, "'a' is consumed here", 60, 15));
  DO(check_error_info(10, 7, 23, "'a' is consumed here", 62, 15));
  DO(check_error_info(11, 7, 23, "'a' is consumed here", 64, 15));
  DO(check_error_info(12, 7, 23, "'a' is consumed here", 66, 15));
  DO(check_error_info(13, 7, 23, "'a' is consumed here", 68, 15));
  DO(check_error_info(14, 7, 23, "'a' is consumed here", 70, 15));
}

TEST_F(VerifyTest, IftypeElseBranchThatTypeArgsAllowRejected)
{
  // As IftypeThenBranchThatTypeArgsAllowRejected, for the `else` branch.
  std::string src = iftype_program("Good", "W.w(C)", "Other", false);

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
  DO(check_error_info(0, 7, 23, "'a' is consumed here", 42, 15));
  DO(check_error_info(1, 7, 23, "'a' is consumed here", 44, 15));
  DO(check_error_info(2, 7, 23, "'a' is consumed here", 46, 15));
  DO(check_error_info(3, 7, 23, "'a' is consumed here", 48, 15));
  DO(check_error_info(4, 7, 23, "'a' is consumed here", 50, 15));
  DO(check_error_info(5, 7, 23, "'a' is consumed here", 52, 15));
  DO(check_error_info(6, 7, 23, "'a' is consumed here", 54, 15));
  DO(check_error_info(7, 7, 23, "'a' is consumed here", 56, 15));
  DO(check_error_info(8, 7, 23, "'a' is consumed here", 58, 15));
  DO(check_error_info(9, 7, 23, "'a' is consumed here", 60, 15));
  DO(check_error_info(10, 7, 23, "'a' is consumed here", 62, 15));
  DO(check_error_info(11, 7, 23, "'a' is consumed here", 64, 15));
  DO(check_error_info(12, 7, 23, "'a' is consumed here", 66, 15));
  DO(check_error_info(13, 7, 23, "'a' is consumed here", 68, 15));
  DO(check_error_info(14, 7, 23, "'a' is consumed here", 70, 15));
}

TEST_F(VerifyTest, IftypeInDefaultOfUnionCheckedForEachMember)
{
  // The copy in the call has the type argument of one member. The default that
  // should run is the one of the receiver's own type.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "  fun g(): U8 => 0\n"
    "class val Evil\n"
    "  new val create() => None\n"
    "  fun g(): U8 => W.w(C)\n"
    "class val Other\n"
    "  new val create() => None\n"
    "class D[A: New val]\n"
    "  fun f(y: U8 = iftype A <: Good val then W.w(C) else 0 end): U8 => y\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref union(d: (D[Other] | D[Good])) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref union_in_other_order(d: (D[Good] | D[Other])) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref type_param[T: (D[Other] | D[Good])](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref partial_application(d: (D[Other] | D[Good])) =>\n"
    "    a = (Sink(consume a); let l = d~f(); l(); K)\n"
    "  fun ref only_other(d: D[Other]) =>\n"
    "    a = (Sink(consume a); d.f(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 22, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 24, 15));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 26, 15));
  DO(check_error_info(3, 3, 23, "'a' is consumed here", 28, 15));
}

TEST_F(VerifyTest, IftypeInCopiedDefaultCheckedAsWritten)
{
  // The conditions of the iftypes still name the type parameter `B`, so the
  // compiler checks both branches. It checks the default as it is written, and
  // not the copy in the call. In `narrowed`, only the written default has the
  // narrowed type, a class with a constructor. `known` is valid, because `A` is
  // `Good` in the call. In the written default, `A` is an interface, and a call
  // on it is an error. In `not_known`, it's an interface in the call too. The
  // call in `later_member` has a copy of the default of `S1`. As it is written,
  // that default is safe, and so is the default of `S2`.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "  fun g(): U8 => 0\n"
    "primitive D\n"
    "  fun narrowed[A: New val]\n"
    "    (y: U8 = iftype A <: Good val then A.create(); 0 else 0 end)\n"
    "    : U8 => y\n"
    "  fun known[A: New val, X: Any val]\n"
    "    (y: U8 = iftype X <: String val then A.create(); 0 else 0 end)\n"
    "    : U8 => y\n"
    "class S1\n"
    "  fun f[A: New val]\n"
    "    (y: U8 = iftype A <: Good val then A.create().g() else 0 end)\n"
    "    : U8 => y\n"
    "class S2\n"
    "  fun f[A: New val](y: U8 = 0): U8 => y\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref narrowed[B: New val]() =>\n"
    "    a = (Sink(consume a); D.narrowed[B](); K)\n"
    "  fun ref known[B: Any val]() =>\n"
    "    a = (Sink(consume a); D.known[Good, B](); K)\n"
    "  fun ref later_member[B: New val, T: ((S1 | S2) & (S2 | S1))](d: T) =>\n"
    "    a = (Sink(consume a); d.f[B](); K)\n"
    "  fun ref not_known[A: New val, B: Any val]() =>\n"
    "    a = (Sink(consume a); D.known[A, B](); K)";

  const char* errs[] = {
    consumed_field_trait_call,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 14, 43, "'a' is consumed here", 28, 15));
  DO(check_error_info(1, 14, 43, "'a' is consumed here", 32, 15));
}

TEST_F(VerifyTest, IftypeThatDependsOnThisViewpointRejected)
{
  // The receiver's capability decides each iftype. With `H` as `val`, the then
  // branch runs.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class R\n"
    "class val P[A: Any #any]\n"
    "  new val create() => None\n"
    "primitive D\n"
    "  fun g[A: Any #any]\n"
    "    (y: U8 = iftype A <: P[R val] val then W.w(C) else 0 end)\n"
    "    : U8 => y\n"
    "trait T[A: Any #any]\n"
    "  fun box provided(): U8 =>\n"
    "    iftype A <: Array[this->R] #any then W.w(C) else 0 end\n"
    "class H is T[Array[R val]]\n"
    "  fun box copied(): U8 => D.g[P[this->R]]()\n"
    "  fun box in_consumer(c: C) =>\n"
    "    c.a = (Sink(consume c.a); D.g[P[this->R]](); K)\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref provided_method(h: H val) =>\n"
    "    a = (Sink(consume a); h.provided(); K)\n"
    "  fun ref copied_default(h: H val) =>\n"
    "    a = (Sink(consume a); h.copied(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'c.a' is consumed here", 19, 17));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 24, 15));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 26, 15));
}

TEST_F(VerifyTest, IftypeThatDependsOnThisViewpointWithSafeBranchesCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class R\n"
    "class val P[A: Any #any]\n"
    "  new val create() => None\n"
    "primitive D\n"
    "  fun g[A: Any #any]\n"
    "    (y: U8 = iftype A <: P[R val] val then 1 else 0 end)\n"
    "    : U8 => y\n"
    "trait T[A: Any #any]\n"
    "  fun box provided(): U8 =>\n"
    "    iftype A <: Array[this->R] #any then 1 else 0 end\n"
    "class H is T[Array[R val]]\n"
    "  fun box copied(): U8 => D.g[P[this->R]]()\n"
    "  fun box in_consumer(c: C) =>\n"
    "    c.a = (Sink(consume c.a); D.g[P[this->R]](); K)\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref provided_method(h: H val) =>\n"
    "    a = (Sink(consume a); h.provided(); K)\n"
    "  fun ref copied_default(h: H val) =>\n"
    "    a = (Sink(consume a); h.copied(); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IftypeInDefaultOfReplacedReceiverTypeRejected)
{
  // The type arguments replace the receiver's type by `K2`. The copied default
  // is still from the method that the call found before that, with `B` for `X`.
  // The iftype's condition still names the type parameter `B`, so the compiler
  // checks both branches. The then branch writes the field, and in the default
  // of `K2` it can't run.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "class val Evil\n"
    "  new val create() => None\n"
    "primitive Make\n"
    "  fun apply[A: Any val](): A => apply[A]()\n"
    "interface val T[X: New val]\n"
    "  fun f(y: U8 = iftype X <: Evil val then W.w(C) else 0 end)\n"
    "    : U8 => y\n"
    "class val K1[X: New val] is T[X]\n"
    "  new val create() => None\n"
    "class val K2 is T[Good]\n"
    "  new val create() => None\n"
    "primitive D\n"
    "  fun in_union[B: New val, A: (K1[B] val | K2 val)]\n"
    "    (z: U8 = Make[A]().f()): U8 => z\n"
    "  fun in_interface[B: New val, A: T[B] val]\n"
    "    (z: U8 = Make[A]().f()): U8 => z\n"
    "  fun in_intersection[B: New val, A: (T[B] val & (K1[B] val | K2 val))]\n"
    "    (z: U8 = Make[A]().f()): U8 => z\n"
    "  fun in_partial_application[B: New val, A: (K1[B] val | K2 val)]\n"
    "    (z: U8 = (let l = Make[A]()~f(); l())): U8 => z\n"
    "trait Provided[B: New val, A: T[B] val]\n"
    "  fun f(): U8 => Make[A]().f()\n"
    "class Taken[B: New val] is Provided[B, K2]\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref in_union[B: New val]() =>\n"
    "    a = (Sink(consume a); D.in_union[B, K2](); K)\n"
    "  fun ref in_interface[B: New val]() =>\n"
    "    a = (Sink(consume a); D.in_interface[B, K2](); K)\n"
    "  fun ref in_intersection[B: New val]() =>\n"
    "    a = (Sink(consume a); D.in_intersection[B, K2](); K)\n"
    "  fun ref in_partial_application[B: New val]() =>\n"
    "    a = (Sink(consume a); D.in_partial_application[B, K2](); K)\n"
    "  fun ref in_provided_method[B: New val](d: Taken[B]) =>\n"
    "    a = (Sink(consume a); d.f(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 37, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 39, 15));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 41, 15));
  DO(check_error_info(3, 3, 23, "'a' is consumed here", 43, 15));
  DO(check_error_info(4, 3, 23, "'a' is consumed here", 45, 15));
}

TEST_F(VerifyTest, IftypeInDefaultOfReplacedReceiverTypeCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "class val Evil\n"
    "  new val create() => None\n"
    "primitive Make\n"
    "  fun apply[A: Any val](): A => apply[A]()\n"
    "interface val T[X: New val]\n"
    "  fun f(y: U8 = iftype X <: Evil val then 0 else 0 end)\n"
    "    : U8 => y\n"
    "class val K1[X: New val] is T[X]\n"
    "  new val create() => None\n"
    "class val K2 is T[Good]\n"
    "  new val create() => None\n"
    "primitive D\n"
    "  fun in_union[B: New val, A: (K1[B] val | K2 val)]\n"
    "    (z: U8 = Make[A]().f()): U8 => z\n"
    "  fun in_interface[B: New val, A: T[B] val]\n"
    "    (z: U8 = Make[A]().f()): U8 => z\n"
    "  fun in_intersection[B: New val, A: (T[B] val & (K1[B] val | K2 val))]\n"
    "    (z: U8 = Make[A]().f()): U8 => z\n"
    "  fun in_partial_application[B: New val, A: (K1[B] val | K2 val)]\n"
    "    (z: U8 = (let l = Make[A]()~f(); l())): U8 => z\n"
    "trait Provided[B: New val, A: T[B] val]\n"
    "  fun f(): U8 => Make[A]().f()\n"
    "class Taken[B: New val] is Provided[B, K2]\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref in_union[B: New val]() =>\n"
    "    a = (Sink(consume a); D.in_union[B, K2](); K)\n"
    "  fun ref in_interface[B: New val]() =>\n"
    "    a = (Sink(consume a); D.in_interface[B, K2](); K)\n"
    "  fun ref in_intersection[B: New val]() =>\n"
    "    a = (Sink(consume a); D.in_intersection[B, K2](); K)\n"
    "  fun ref in_partial_application[B: New val]() =>\n"
    "    a = (Sink(consume a); D.in_partial_application[B, K2](); K)\n"
    "  fun ref in_provided_method[B: New val](d: Taken[B]) =>\n"
    "    a = (Sink(consume a); d.f(); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, DefaultArgOfReplacedReceiverTypeRejected)
{
  // The type arguments replace the receiver's type. The default in the call is
  // from the method that the call found before that. The one that should run is
  // the receiver's own (issue #7243).
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "class val Evil\n"
    "  new val create() => None\n"
    "primitive Make\n"
    "  fun apply[A: Any val](): A => apply[A]()\n"
    "interface val HasF\n"
    "  fun f(y: U8 = 0): U8\n"
    "class val Own\n"
    "  new val create() => None\n"
    "  fun f(y: U8 = W.w(C)): U8 => y\n"
    "class val Safe\n"
    "  new val create() => None\n"
    "  fun f(y: U8 = 0): U8 => y\n"
    "class val Generic[X: New val]\n"
    "  new val create() => None\n"
    "  fun f(y: U8 = iftype X <: Evil val then W.w(C) else 0 end)\n"
    "    : U8 => y\n"
    "primitive D\n"
    "  fun in_interface[A: HasF val](z: U8 = Make[A]().f()): U8 => z\n"
    "  fun in_union[A: (Safe val | Own val)]\n"
    "    (z: U8 = Make[A]().f()): U8 => z\n"
    "  fun other_type_args[A: (Generic[Good] val | Generic[Evil] val)]\n"
    "    (z: U8 = Make[A]().f()): U8 => z\n"
    "trait Provided[A: HasF val]\n"
    "  fun f(): U8 => Make[A]().f()\n"
    "class TakenOwn is Provided[Own]\n"
    "class TakenSafe is Provided[Safe]\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref in_interface() =>\n"
    "    a = (Sink(consume a); D.in_interface[Own](); K)\n"
    "  fun ref in_union() =>\n"
    "    a = (Sink(consume a); D.in_union[Own](); K)\n"
    "  fun ref other_type_args() =>\n"
    "    a = (Sink(consume a); D.other_type_args[Generic[Evil]](); K)\n"
    "  fun ref in_provided_method(d: TakenOwn) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref safe_in_interface() =>\n"
    "    a = (Sink(consume a); D.in_interface[Safe](); K)\n"
    "  fun ref safe_in_provided_method(d: TakenSafe) =>\n"
    "    a = (Sink(consume a); d.f(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 40, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 42, 15));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 44, 15));
  DO(check_error_info(3, 3, 23, "'a' is consumed here", 46, 15));
}

TEST_F(VerifyTest, DefaultArgOfRecursiveProvidedMethod)
{
  // The call in `f` has a copy of the default of `f`, the method that contains
  // it. Each class takes both from the trait.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "class val Evil\n"
    "  new val create() => None\n"
    "trait val T[X: New val]\n"
    "  fun f(b: Bool, y: U8 = iftype X <: Evil val then W.w(C) else 0 end)\n"
    "    : U8\n"
    "  =>\n"
    "    if b then f(false) else y end\n"
    "class val Safe is T[Good]\n"
    "class val Writes is T[Evil]\n"
    "class val Undecided[X: New val] is T[X]\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref safe(d: Safe) =>\n"
    "    a = (Sink(consume a); d.f(true, 1); K)\n"
    "  fun ref writes(d: Writes) =>\n"
    "    a = (Sink(consume a); d.f(true, 1); K)\n"
    "  fun ref undecided[X: New val](d: Undecided[X]) =>\n"
    "    a = (Sink(consume a); d.f(true, 1); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 26, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 28, 15));
}

TEST_F(VerifyTest, IftypeOnTupleInCopiedDefaultCheckedAsWritten)
{
  // This program is valid. `L` isn't a `HasF`, so the then branch can't run.
  // The iftype's condition still names the type parameter `B`, so the compiler
  // checks both branches of the default as it is written. There the call is on
  // an interface. In the copy, it is on `L`, whose `f` is safe and doesn't have
  // the parameter that the call omits the argument for.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Make\n"
    "  fun apply[A: Any val](): A => apply[A]()\n"
    "interface val HasF\n"
    "  fun f(y: U8 = 0): U8\n"
    "class val L\n"
    "  new val create() => None\n"
    "  fun f(): U8 => 0\n"
    "primitive D\n"
    "  fun k[A: Any val, X: Any val]\n"
    "    (z: U8 = iftype (A, X) <: (HasF val, String val)\n"
    "      then Make[A]().f() else 0 end)\n"
    "    : U8 => z\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref m[B: Any val]() =>\n"
    "    a = (Sink(consume a); D.k[L, B](); K)";

  TEST_ERRORS_1(src, consumed_field_trait_call);
  DO(check_error_info(0, 14, 21, "'a' is consumed here", 20, 15));
}

TEST_F(VerifyTest, FieldReadInIftypeOfCopiedDefaultRejected)
{
  // With `C` for `B`, each default reads the consumed field. In the default as
  // it is written, the object is a `C`. In the copy, its type is `B`, which has
  // an interface as its constraint, or no constraint.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Make\n"
    "  fun apply[A](): A => apply[A]()\n"
    "interface HasF\n"
    "  fun ref f(): U8\n"
    "primitive D\n"
    "  fun read[A](y: USize = iftype A <: C ref then digestof Make[A]().a else"
    " 0 end)\n"
    "    : USize => y\n"
    "  fun outer[A](z: USize = D.read[A]()): USize => z\n"
    "  fun caller[B: HasF ref](): USize => D.read[B]()\n"
    "trait T[A]\n"
    "  fun f(): USize => D.read[A]()\n"
    "class Taken[B: HasF ref] is T[B]\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref f(): U8 => 0\n"
    "  fun ref direct[B: HasF ref]() =>\n"
    "    a = (Sink(consume a); D.read[B](); K)\n"
    "  fun ref no_constraint[B]() =>\n"
    "    a = (Sink(consume a); D.read[B](); K)\n"
    "  fun ref second_default[B: HasF ref]() =>\n"
    "    a = (Sink(consume a); D.outer[B](); K)\n"
    "  fun ref partial_application[B: HasF ref]() =>\n"
    "    a = (Sink(consume a); let l = D~read[B](); l(); K)\n"
    "  fun ref called_method[B: HasF ref]() =>\n"
    "    a = (Sink(consume a); D.caller[B](); K)\n"
    "  fun ref provided_method[B: HasF ref](d: Taken[B]) =>\n"
    "    a = (Sink(consume a); d.f(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 9, 67, "'a' is consumed here", 21, 15));
  DO(check_error_info(1, 9, 67, "'a' is consumed here", 23, 15));
  DO(check_error_info(2, 9, 67, "'a' is consumed here", 25, 15));
  DO(check_error_info(3, 9, 67, "'a' is consumed here", 27, 15));
  DO(check_error_info(4, 9, 67, "'a' is consumed here", 29, 15));
  DO(check_error_info(5, 9, 67, "'a' is consumed here", 31, 15));
}

TEST_F(VerifyTest, FieldReadInIftypeOfCopiedDefaultCompiles)
{
  // As FieldReadInIftypeOfCopiedDefaultRejected, but the field is the one of
  // another class.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Make\n"
    "  fun apply[A](): A => apply[A]()\n"
    "interface HasF\n"
    "  fun ref f(): U8\n"
    "primitive D\n"
    "  fun read[A]\n"
    "    (y: USize = iftype A <: Other ref then digestof Make[A]().a else 0"
    " end)\n"
    "    : USize => y\n"
    "  fun outer[A](z: USize = D.read[A]()): USize => z\n"
    "  fun caller[B: HasF ref](): USize => D.read[B]()\n"
    "trait T[A]\n"
    "  fun f(): USize => D.read[A]()\n"
    "class Taken[B: HasF ref] is T[B]\n"
    "class Other\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref f(): U8 => 0\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref f(): U8 => 0\n"
    "  fun ref direct[B: HasF ref]() =>\n"
    "    a = (Sink(consume a); D.read[B](); K)\n"
    "  fun ref no_constraint[B]() =>\n"
    "    a = (Sink(consume a); D.read[B](); K)\n"
    "  fun ref second_default[B: HasF ref]() =>\n"
    "    a = (Sink(consume a); D.outer[B](); K)\n"
    "  fun ref partial_application[B: HasF ref]() =>\n"
    "    a = (Sink(consume a); let l = D~read[B](); l(); K)\n"
    "  fun ref called_method[B: HasF ref]() =>\n"
    "    a = (Sink(consume a); D.caller[B](); K)\n"
    "  fun ref provided_method[B: HasF ref](d: Taken[B]) =>\n"
    "    a = (Sink(consume a); d.f(); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldReadOnTypeParamInProvidedMethodRejected)
{
  // With `C` for `B`, each method reads the consumed field. In the classes that
  // take the methods, `B` stands for both type parameters of `T`. Then the type
  // of an object behind a viewpoint or an alias loses what the iftype narrowed
  // it to. It's `B`, which has an interface or a trait as its constraint.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Make\n"
    "  fun apply[A](): A => apply[A]()\n"
    "interface HasF\n"
    "  fun ref f(): U8\n"
    "trait TraitF\n"
    "  fun ref f(): U8\n"
    "type Same[A] is A\n"
    "trait T[A, A2]\n"
    "  fun box viewpoint(x: this->A): USize =>\n"
    "    iftype (A, A2) <: (C ref, C ref) then digestof x.a else 0 end\n"
    "  fun box alias(x: Same[A]): USize =>\n"
    "    iftype (A, A2) <: (C ref, C ref) then digestof x.a else 0 end\n"
    "  fun box default\n"
    "    (y: USize = iftype (A, A2) <: (C ref, C ref)\n"
    "      then digestof Make[box->A]().a else 0 end)\n"
    "    : USize => y\n"
    "class ByInterface[B: HasF ref] is T[B, B]\n"
    "class ByTrait[B: TraitF ref] is T[B, B]\n"
    "class C is TraitF\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref f(): U8 => 0\n"
    "  fun ref viewpoint[B: HasF ref](d: ByInterface[B], x: B) =>\n"
    "    a = (Sink(consume a); d.viewpoint(x); K)\n"
    "  fun ref alias[B: HasF ref](d: ByInterface[B], x: B) =>\n"
    "    a = (Sink(consume a); d.alias(x); K)\n"
    "  fun ref default[B: HasF ref](d: ByInterface[B]) =>\n"
    "    a = (Sink(consume a); d.default(); K)\n"
    "  fun ref trait_constraint[B: TraitF ref](d: ByTrait[B], x: B) =>\n"
    "    a = (Sink(consume a); d.viewpoint(x); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 13, 53, "'a' is consumed here", 27, 15));
  DO(check_error_info(1, 15, 53, "'a' is consumed here", 29, 15));
  DO(check_error_info(2, 18, 35, "'a' is consumed here", 31, 15));
  DO(check_error_info(3, 13, 53, "'a' is consumed here", 33, 15));
}

TEST_F(VerifyTest, FieldReadOnInterfaceInBranchThatCannotRunCompiles)
{
  // `HasF` isn't a `C`, so the then branch can't run. The iftype's condition
  // still names the type parameter `B`, so the compiler checks both branches.
  // The object has the type `HasF`, which has no field.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Make\n"
    "  fun apply[A](): A => apply[A]()\n"
    "interface HasF\n"
    "  fun ref f(): U8\n"
    "trait T[A, X]\n"
    "  fun box f(x: this->A): USize =>\n"
    "    iftype (A, X) <: (C ref, String val) then digestof x.a else 0 end\n"
    "class Taken[B] is T[HasF, B]\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref f(): U8 => 0\n"
    "  fun ref m[B](d: Taken[B], x: HasF) =>\n"
    "    a = (Sink(consume a); d.f(x); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, SecondIftypeInCopiedDefaultRejected)
{
  // The first iftype is safe. The second one starts on the same line, or at the
  // same column of another line.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "primitive D\n"
    "  fun one_line[A: New val]\n"
    "    (y: U8 = (iftype A <: Good val then U8(0) else U8(1) end; iftype A <:"
    " Good val then U8(0) else W.w(C) end))\n"
    "    : U8 => y\n"
    "  fun one_column[A: New val]\n"
    "    (y: U8 = (\n"
    "      iftype A <: Good val then U8(0) else U8(1) end\n"
    "      iftype A <: Good val then U8(0) else W.w(C) end))\n"
    "    : U8 => y\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref one_line[B: New val]() =>\n"
    "    a = (Sink(consume a); D.one_line[B](); K)\n"
    "  fun ref one_column[B: New val]() =>\n"
    "    a = (Sink(consume a); D.one_column[B](); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 23, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 25, 15));
}

TEST_F(VerifyTest, DefaultArgOfOverridingMethodRejected)
{
  // The default in the call is the trait's, and it is safe. The receiver's own
  // default writes the field.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "trait val HasF\n"
    "  new val create()\n"
    "  fun f(y: U8 = 0): U8\n"
    "class val Own is HasF\n"
    "  new val create() => None\n"
    "  fun f(y: U8 = W.w(C)): U8 => y\n"
    "primitive D\n"
    "  fun k[A: HasF val](z: U8 = A.create().f()): U8 => z\n"
    "trait Provided[A: HasF val]\n"
    "  fun g(): U8 => A.create().f()\n"
    "class Taken is Provided[Own]\n"
    "trait CallsThis\n"
    "  fun f(y: U8 = 0): U8\n"
    "  fun g(): U8 => f()\n"
    "class FromTrait is CallsThis\n"
    "  fun f(y: U8 = W.w(C)): U8 => y\n"
    "interface CallsThisToo\n"
    "  fun f(y: U8 = 0): U8\n"
    "  fun g(): U8 => f()\n"
    "class FromInterface is CallsThisToo\n"
    "  fun f(y: U8 = W.w(C)): U8 => y\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref in_default() =>\n"
    "    a = (Sink(consume a); D.k[Own](); K)\n"
    "  fun ref in_provided_method(d: Taken) =>\n"
    "    a = (Sink(consume a); d.g(); K)\n"
    "  fun ref on_this_in_trait(d: FromTrait) =>\n"
    "    a = (Sink(consume a); d.g(); K)\n"
    "  fun ref on_this_in_interface(d: FromInterface) =>\n"
    "    a = (Sink(consume a); d.g(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 31, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 33, 15));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 35, 15));
  DO(check_error_info(3, 3, 23, "'a' is consumed here", 37, 15));
}

TEST_F(VerifyTest, PartialApplicationInUnionReceiverRejected)
{
  // `g` can be the lambda of the partial application. That lambda passes its
  // argument on to the `f` of `Safe` or of `Bad`.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class val Safe\n"
    "  fun f(y: U8 = 0): U8 => y\n"
    "class val Bad\n"
    "  fun f(y: U8 = W.w(C)): U8 => y\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref lambda_first(d: (Safe | Bad), b: Bool) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      let g = if b then {(y: U8 = 0): U8 => y} else d~f() end\n"
    "      g()\n"
    "      K)\n"
    "  fun ref lambda_last(d: (Safe | Bad), b: Bool) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      let g = if b then d~f() else {(y: U8 = 0): U8 => y} end\n"
    "      g()\n"
    "      K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 15, 12));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 21, 12));
}

TEST_F(VerifyTest, DefaultArgOfReceiverWithOneMethodCompiles)
{
  // Each call can only run the `f` of `D[Evil]`, whose iftype takes the `else`
  // branch.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "class val Evil\n"
    "  new val create() => None\n"
    "class D[A: New val]\n"
    "  fun f(y: U8 = iftype A <: Good val then W.w(C) else 0 end): U8 => y\n"
    "type Alias is D[Evil]\n"
    "class H\n"
    "  let d: D[Evil] = D[Evil]\n"
    "  fun box viewpoint(c: C) =>\n"
    "    c.a = (Sink(consume c.a); d.f(); K)\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref class_type(d: D[Evil]) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref alias(d: Alias) =>\n"
    "    a = (Sink(consume a); d.f(); K)\n"
    "  fun ref type_param[T: D[Evil] #read](d: T) =>\n"
    "    a = (Sink(consume a); d.f(); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IntersectionWithUnionWithoutCommonSignatureCompiles)
{
  // The union has no signature that both its members fit, and `NeedsNew`
  // doesn't accept the type argument `B`. So each call has a copy of the
  // default of `TakesAny`. Only the default as it is written has the narrowed
  // type, a class with the method `g`. The members of the union are safe.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "  fun g(): U8 => 0\n"
    "primitive Make\n"
    "  fun apply[A: Any val](): A => apply[A]()\n"
    "interface NeedsNew\n"
    "  fun f[A: New val](x: U8, z: U8, y: U8 = 0): (U8 | None)\n"
    "interface TakesAny\n"
    "  fun f[A: Any val]\n"
    "    (x: U8, z: U8,\n"
    "      y: U8 = iftype A <: Good val then Make[A]().g() else 0 end)\n"
    "    : (U8 | String)\n"
    "class S1\n"
    "  fun f[A: Any val](x: U8, z: (U8 | None), y: U8 = 0): U8 => x\n"
    "class S2\n"
    "  fun f[A: Any val](x: (U8 | None), z: U8, y: U8 = 0): U8 => 0\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref call[B: Any val, X: (NeedsNew & TakesAny & (S1 | S2))](x: X)"
    " =>\n"
    "    a = (Sink(consume a); x.f[B](1, 2); K)\n"
    "  fun ref partial_application\n"
    "    [B: Any val, X: (NeedsNew & TakesAny & (S1 | S2))](x: X)\n"
    "  =>\n"
    "    a = (Sink(consume a); let g = x~f[B](1, 2); g(); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IntersectionWithUnionWithoutCommonSignatureRejected)
{
  // As IntersectionWithUnionWithoutCommonSignatureCompiles. The copied default,
  // or the default or the body of a member of the union, writes the field.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "interface NeedsNew\n"
    "  fun f[A: New val](x: U8, z: U8, y: U8 = 0): (U8 | None)\n"
    "interface CopyWrites\n"
    "  fun f[A: Any val]\n"
    "    (x: U8, z: U8, y: U8 = iftype A <: Good val then W.w(C) else 0 end)\n"
    "    : (U8 | String)\n"
    "interface CopySafe\n"
    "  fun f[A: Any val](x: U8, z: U8, y: U8 = 0): (U8 | String)\n"
    "class S1\n"
    "  fun f[A: Any val](x: U8, z: (U8 | None), y: U8 = 0): U8 => x\n"
    "class S2\n"
    "  fun f[A: Any val](x: (U8 | None), z: U8, y: U8 = 0): U8 => 0\n"
    "class DefaultWrites\n"
    "  fun f[A: Any val](x: (U8 | None), z: U8, y: U8 = W.w(C)): U8 => 0\n"
    "class BodyWrites\n"
    "  fun f[A: Any val](x: (U8 | None), z: U8, y: U8 = 0): U8 => W.w(C)\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref copied_default\n"
    "    [B: Any val, X: (NeedsNew & CopyWrites & (S1 | S2))](x: X)\n"
    "  =>\n"
    "    a = (Sink(consume a); x.f[B](1, 2); K)\n"
    "  fun ref partial_application\n"
    "    [B: Any val, X: (NeedsNew & CopyWrites & (S1 | S2))](x: X)\n"
    "  =>\n"
    "    a = (Sink(consume a); let g = x~f[B](1, 2); g(); K)\n"
    "  fun ref own_default\n"
    "    [B: Any val, X: ((S1 | DefaultWrites) & NeedsNew & CopySafe)](x: X)\n"
    "  =>\n"
    "    a = (Sink(consume a); x.f[B](1, 2); K)\n"
    "  fun ref body\n"
    "    [B: Any val, X: ((S1 | BodyWrites) & NeedsNew & CopySafe)](x: X)\n"
    "  =>\n"
    "    a = (Sink(consume a); x.f[B](1, 2); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 32, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 36, 15));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 40, 15));
  DO(check_error_info(3, 3, 23, "'a' is consumed here", 44, 15));
}

TEST_F(VerifyTest, IftypeInDefaultOfBareMethodCompiles)
{
  // Only the default as it is written has the narrowed type, a class with a
  // constructor.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "class val B[X: New val]\n"
    "  new val create() => None\n"
    "  fun @f(y: U8 = iftype X <: Good val then X.create(); 0 else 0 end)\n"
    "    : U8 => y\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref call[X: New val](b: B[X]) =>\n"
    "    a = (Sink(consume a); b.f(); K)\n"
    "  fun ref partial_application[X: New val](b: B[X]) =>\n"
    "    a = (Sink(consume a); let l = b~f(); l(); K)\n"
    "  fun ref call_on_type[X: New val]() =>\n"
    "    a = (Sink(consume a); B[X].f(); K)\n"
    "  fun ref partial_application_on_type[X: New val]() =>\n"
    "    a = (Sink(consume a); let l = B[X]~f(); l(); K)\n"
    "  fun ref partial_application_in_iftype[X: New val]() =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      iftype X <: Good val then let l = B[X]~f(); l() end\n"
    "      K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, IftypeInDefaultOfBareMethodRejected)
{
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "class val B[X: New val]\n"
    "  new val create() => None\n"
    "  fun @f(y: U8 = iftype X <: Good val then W.w(C) else 0 end)\n"
    "    : U8 => y\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref call[X: New val](b: B[X]) =>\n"
    "    a = (Sink(consume a); b.f(); K)\n"
    "  fun ref partial_application[X: New val](b: B[X]) =>\n"
    "    a = (Sink(consume a); let l = b~f(); l(); K)\n"
    "  fun ref call_on_type[X: New val]() =>\n"
    "    a = (Sink(consume a); B[X].f(); K)\n"
    "  fun ref partial_application_on_type[X: New val]() =>\n"
    "    a = (Sink(consume a); let l = B[X]~f(); l(); K)\n"
    "  fun ref partial_application_in_iftype[X: New val]() =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      iftype X <: Good val then let l = B[X]~f(); l() end\n"
    "      K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 18, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 20, 15));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 22, 15));
  DO(check_error_info(3, 3, 23, "'a' is consumed here", 24, 15));
  DO(check_error_info(4, 3, 23, "'a' is consumed here", 27, 12));
}

TEST_F(VerifyTest, IftypeInDefaultOfLaterParameterOrConstructorCompiles)
{
  // Only the default as it is written has the narrowed type, a class with a
  // constructor. In `constructor_body`, the iftype isn't in a default.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "primitive D\n"
    "  fun second[A: New val]\n"
    "    (x: U8 = 0, y: U8 = iftype A <: Good val then A.create(); 0 else 0"
    " end)\n"
    "    : U8 => y\n"
    "class val E[A: New val]\n"
    "  new val create\n"
    "    (y: U8 = iftype A <: Good val then A.create(); 0 else 0 end)\n"
    "  =>\n"
    "    None\n"
    "  new val body() =>\n"
    "    iftype A <: Good val then A.create() end\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref later_parameter[B: New val]() =>\n"
    "    a = (Sink(consume a); D.second[B](); D.second[B](1); K)\n"
    "  fun ref constructor[B: New val]() =>\n"
    "    a = (Sink(consume a); E[B]; E[B].create(); K)\n"
    "  fun ref constructor_body[B: New val]() =>\n"
    "    a = (Sink(consume a); E[B].body(); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ArrayLiteralInCopiedDefaultCompiles)
{
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "primitive D\n"
    "  fun elements(y: Array[U8] val = [1; 2]): USize => digestof y\n"
    "  fun with_iftype[A: New val]\n"
    "    (y: Array[U8] val = [iftype A <: Good val then A.create(); 0 else 0"
    " end])\n"
    "    : USize => digestof y\n"
    "  fun empty(y: Array[U8] val = []): USize => digestof y\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref call() =>\n"
    "    a = (Sink(consume a); D.elements(); D.empty(); K)\n"
    "  fun ref default_with_iftype[B: New val]() =>\n"
    "    a = (Sink(consume a); D.with_iftype[B](); K)\n"
    "  fun ref partial_application() =>\n"
    "    a = (Sink(consume a); let g = D~elements(); g(); let h = D~empty();"
    " h(); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ArrayLiteralInCopiedDefaultRejected)
{
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val New\n"
    "  new val create()\n"
    "class val Good\n"
    "  new val create() => None\n"
    "primitive D\n"
    "  fun f(y: Array[U8] val = [0; W.w(C)]): USize => digestof y\n"
    "  fun with_iftype[A: New val]\n"
    "    (y: Array[U8] val = [iftype A <: Good val then W.w(C) else 0 end])\n"
    "    : USize => digestof y\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref call() =>\n"
    "    a = (Sink(consume a); D.f(); K)\n"
    "  fun ref default_with_iftype[B: New val]() =>\n"
    "    a = (Sink(consume a); D.with_iftype[B](); K)\n"
    "  fun ref partial_application() =>\n"
    "    a = (Sink(consume a); let g = D~f(); g(); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 19, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 21, 15));
  DO(check_error_info(2, 3, 23, "'a' is consumed here", 23, 15));
}

TEST_F(VerifyTest, FieldWithMethodNameInProvidedMethodRejected)
{
  // These programs are valid. Each class has a field with the name of the
  // method, so it isn't a `HasF`, and the then branch can't run. The iftype's
  // condition still names the type parameter `B`, so the compiler checks both
  // branches.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Make\n"
    "  fun apply[A: Any val](): A => apply[A]()\n"
    "interface val HasF\n"
    "  fun f(y: U8 = 0): U8\n"
    "class E\n"
    "class val WithLet\n"
    "  let f: U8 = 0\n"
    "  new val create() => None\n"
    "class val WithVar\n"
    "  var f: U8 = 0\n"
    "  new val create() => None\n"
    "class val WithEmbed\n"
    "  embed f: E = E\n"
    "  new val create() => None\n"
    "trait val T[A: Any val, X: Any val]\n"
    "  fun g(): U8 =>\n"
    "    iftype (A, X) <: (HasF val, String val) then Make[A]().f() else 0"
    " end\n"
    "class val TakenLet[B: Any val] is T[WithLet, B]\n"
    "class val TakenVar[B: Any val] is T[WithVar, B]\n"
    "class val TakenEmbed[B: Any val] is T[WithEmbed, B]\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref let_field[B: Any val](d: TakenLet[B]) =>\n"
    "    a = (Sink(consume a); d.g(); K)\n"
    "  fun ref var_field[B: Any val](d: TakenVar[B]) =>\n"
    "    a = (Sink(consume a); d.g(); K)\n"
    "  fun ref embed_field[B: Any val](d: TakenEmbed[B]) =>\n"
    "    a = (Sink(consume a); d.g(); K)";

  const char* errs[] = {
    consumed_field_trait_call,
    consumed_field_trait_call,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 20, 59, "'a' is consumed here", 28, 15));
  DO(check_error_info(1, 20, 59, "'a' is consumed here", 30, 15));
  DO(check_error_info(2, 20, 59, "'a' is consumed here", 32, 15));
}

TEST_F(VerifyTest, FieldWithMethodNameBehindViewpointOrAliasRejected)
{
  // As FieldWithMethodNameInProvidedMethodRejected, but the object is behind a
  // viewpoint or an alias. There the type loses what the iftype narrowed it to.
  // It is the class, which has a field with the name of the method.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "interface val HasF\n"
    "  fun f(y: U8 = 0): U8\n"
    "class E\n"
    "class val WithLet\n"
    "  let f: U8 = 0\n"
    "  new val create() => None\n"
    "class val WithVar\n"
    "  var f: U8 = 0\n"
    "  new val create() => None\n"
    "class val WithEmbed\n"
    "  embed f: E = E\n"
    "  new val create() => None\n"
    "type Same[Z: Any val] is Z\n"
    "trait val T[A: Any val, X: Any val]\n"
    "  fun viewpoint(x: this->A): U8 =>\n"
    "    iftype (A, X) <: (HasF val, String val) then x.f() else 0 end\n"
    "  fun alias(x: Same[A]): U8 =>\n"
    "    iftype (A, X) <: (HasF val, String val) then x.f() else 0 end\n"
    "class val TakenLet[B: Any val] is T[WithLet, B]\n"
    "class val TakenVar[B: Any val] is T[WithVar, B]\n"
    "class val TakenEmbed[B: Any val] is T[WithEmbed, B]\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref let_field[B: Any val](d: TakenLet[B], x: WithLet) =>\n"
    "    a = (Sink(consume a); d.viewpoint(x); K)\n"
    "  fun ref var_field[B: Any val](d: TakenVar[B], x: WithVar) =>\n"
    "    a = (Sink(consume a); d.alias(x); K)\n"
    "  fun ref embed_field[B: Any val](d: TakenEmbed[B], x: WithEmbed) =>\n"
    "    a = (Sink(consume a); d.viewpoint(x); K)";

  const char* errs[] = {
    consumed_field_unresolved_call,
    consumed_field_unresolved_call,
    consumed_field_unresolved_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 19, 51, "'a' is consumed here", 29, 15));
  DO(check_error_info(1, 21, 51, "'a' is consumed here", 31, 15));
  DO(check_error_info(2, 19, 51, "'a' is consumed here", 33, 15));
}

TEST_F(VerifyTest, MethodNotFoundInProvidedMethodRejected)
{
  // With `Evil` for `B`, each `g` writes the field. The classes give `B` for
  // both type parameters of `T`. Then the type behind `this->` loses what the
  // iftype narrowed it to. It is `B`, which has no constraint, or one without
  // `f`. The check finds no method, so it can't accept the call.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive Make\n"
    "  fun apply[A](): A => apply[A]()\n"
    "interface I1\n"
    "  fun one(): U8\n"
    "interface I2\n"
    "  fun two(): U8\n"
    "class val Evil is (I1 & I2)\n"
    "  new val create() => None\n"
    "  fun one(): U8 => 0\n"
    "  fun two(): U8 => 0\n"
    "  fun f(): U8 => W.w(C)\n"
    "trait T[A, A2]\n"
    "  fun box g(): U8 =>\n"
    "    iftype (A, A2) <: (Evil val, Evil val) then Make[this->A]().f() else"
    " 0 end\n"
    "class NoConstraint[B] is T[B, B]\n"
    "class ByInterface[B: I1 val] is T[B, B]\n"
    "class ByIntersection[B: (I1 val & I2 val)] is T[B, B]\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref no_constraint[B](d: NoConstraint[B]) =>\n"
    "    a = (Sink(consume a); d.g(); K)\n"
    "  fun ref interface_constraint[B: I1 val](d: ByInterface[B]) =>\n"
    "    a = (Sink(consume a); d.g(); K)\n"
    "  fun ref intersection_constraint[B: (I1 val & I2 val)](d:"
    " ByIntersection[B]) =>\n"
    "    a = (Sink(consume a); d.g(); K)";

  const char* errs[] = {
    consumed_field_unresolved_call,
    consumed_field_unresolved_call,
    consumed_field_unresolved_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 19, 64, "'a' is consumed here", 27, 15));
  DO(check_error_info(1, 19, 64, "'a' is consumed here", 29, 15));
  DO(check_error_info(2, 19, 64, "'a' is consumed here", 31, 15));
}

TEST_F(VerifyTest, FieldUseInClauseThatCannotRunCompiles)
{
  // The loop's body always leaves the loop. In `then_clause`, every way to the
  // `then` clause goes through a `compile_error`.
  const char* src =
    "class iso K\n"
    "interface I\n"
    "  fun i()\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun e() ? => error\n"
    "  fun ref until_condition(c: C, i: I) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      repeat break None until c.a = K; i.i(); true end\n"
    "      K)\n"
    "  fun ref then_clause(c: C, i: I) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      ifdef \"unused\" then\n"
    "        try\n"
    "          e()?\n"
    "          ifdef \"a\" then compile_error \"x\" else compile_error \"x\""
    " end\n"
    "        else\n"
    "          ifdef \"a\" then compile_error \"x\" else compile_error \"x\""
    " end\n"
    "        then\n"
    "          c.a = K\n"
    "          i.i()\n"
    "        end\n"
    "      end\n"
    "      K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, InnerAssignmentWithConsumeThatCannotRunRejected)
{
  // The loops' `until` conditions and the `then` clause can't run, so their
  // consumes don't happen, and each inner assignment writes the field that the
  // outer one consumed. The error in `caught_error` leaves only the inner
  // assignment, which hasn't consumed the field, so it has no error of its own.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class H\n"
    "  var a: K iso = K\n"
    "  var b: K iso = K\n"
    "class G\n"
    "  var h: H = H\n"
    "primitive P\n"
    "  fun e() ? => error\n"
    "  fun value(h: H) =>\n"
    "    h.a = (\n"
    "      Sink(consume h.a)\n"
    "      h.a = (repeat break K until h.a = K; Sink(consume h.a); true end)\n"
    "      K)\n"
    "  fun error_exit(h: H) ? =>\n"
    "    h.a = (\n"
    "      Sink(consume h.a)\n"
    "      h.a = (repeat break K until h.a = K; Sink(consume h.a); true end)\n"
    "      e()?\n"
    "      K)\n"
    "  fun tuple(h: H) =>\n"
    "    h.a = (\n"
    "      Sink(consume h.a)\n"
    "      (h.b, h.a) =\n"
    "        (K, repeat break K until h.a = K; Sink(consume h.a); true end)\n"
    "      K)\n"
    "  fun parent(g: G, h: H) =>\n"
    "    g.h.a = (\n"
    "      Sink(consume g.h.a)\n"
    "      g.h.a = (repeat break K until g.h = h; Sink(consume g.h.a); true"
    " end)\n"
    "      K)\n"
    "  fun no_inner_consume(h: H) =>\n"
    "    h.a = (\n"
    "      Sink(consume h.a)\n"
    "      h.a = (repeat break K until true end)\n"
    "      K)\n"
    "  fun caught_error(h: H) =>\n"
    "    h.a = (\n"
    "      Sink(consume h.a)\n"
    "      try\n"
    "        h.a = (\n"
    "          repeat break None until h.a = K; Sink(consume h.a); true end\n"
    "          e()?\n"
    "          K)\n"
    "      end\n"
    "      K)\n"
    "  fun then_clause(h: H, b: Bool) =>\n"
    "    h.a = (\n"
    "      Sink(consume h.a)\n"
    "      ifdef \"unused\" then\n"
    "        h.a =\n"
    "          if b then\n"
    "            K\n"
    "          else\n"
    "            try\n"
    "              e()?\n"
    "              ifdef \"a\" then compile_error \"x\" else compile_error"
    " \"x\" end\n"
    "            else\n"
    "              ifdef \"a\" then compile_error \"x\" else compile_error"
    " \"x\" end\n"
    "            then\n"
    "              h.a = K\n"
    "              Sink(consume h.a)\n"
    "            end\n"
    "          end\n"
    "      end\n"
    "      K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 14, 8, "'h.a' is consumed here", 13, 12));
  DO(check_error_info(1, 19, 8, "'h.a' is consumed here", 18, 12));
  DO(check_error_info(2, 25, 14, "'h.a' is consumed here", 24, 12));
  DO(check_error_info(3, 31, 10, "'g.h.a' is consumed here", 30, 12));
  DO(check_error_info(4, 36, 8, "'h.a' is consumed here", 35, 12));
  DO(check_error_info(5, 42, 10, "'h.a' is consumed here", 40, 12));
  DO(check_error_info(6, 52, 10, "'h.a' is consumed here", 50, 12));
}

TEST_F(VerifyTest, InnerAssignmentWithConsumeOnOnePathRejected)
{
  // The inner assignment consumes the field on one path. That consume is an
  // error, and on the other path the assignment writes the field that the outer
  // one consumed.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun id(k: K iso): K iso^ => consume k\n"
    "  fun ref one_path(b: Bool) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      a = if b then K else id(consume a) end\n"
    "      K)\n"
    "  fun ref every_path() =>\n"
    "    a = (Sink(consume a); a = id(consume a); K)";

  const char* errs[] = {
    consumed_read,
    CONSUMED_FIELD_REFERENCED,
    consumed_read,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 10, 39, "'a' is consumed here", 9, 12));
  DO(check_error_info(1, 10, 7, "'a' is consumed here", 9, 12));
  DO(check_error_info(2, 13, 42, "'a' is consumed here", 13, 15));
}

TEST_F(VerifyTest, InnerAssignmentWithinClauseThatCannotRunCompiles)
{
  // The clauses can't run for the reasons that
  // FieldUseInClauseThatCannotRunCompiles gives.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun e() ? => error\n"
    "  fun ref until_condition() =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      repeat break None until\n"
    "        a = K\n"
    "        a = (Sink(consume a); a = K; K)\n"
    "        true\n"
    "      end\n"
    "      K)\n"
    "  fun ref then_clause() =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      ifdef \"unused\" then\n"
    "        try\n"
    "          e()?\n"
    "          ifdef \"a\" then compile_error \"x\" else compile_error \"x\""
    " end\n"
    "        else\n"
    "          ifdef \"a\" then compile_error \"x\" else compile_error \"x\""
    " end\n"
    "        then\n"
    "          a = K\n"
    "          a = (Sink(consume a); a = K; K)\n"
    "        end\n"
    "      end\n"
    "      K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldUseInElseClauseThatRunsRejected)
{
  const char* src =
    "class iso K\n"
    "interface I\n"
    "  fun i()\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref m(b: Bool, c: C, i: I) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      repeat if b then continue end until true else c.a = K; i.i() end\n"
    "      K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 11, 54, "'a' is consumed here", 10, 12));
  DO(check_error_info(1, 11, 63, "'a' is consumed here", 10, 12));
}

TEST_F(VerifyTest, ConstructorShorthandOnlyOnConsumedFieldOfThis)
{
  // Before the consume every receiver is a field that is assigned. After it,
  // only the consumed field of `this` names a constructor.
  const char* src =
    "class iso K\n"
    "  new iso create() => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref before(c: C) =>\n"
    "    a = (a.create(); c.a.create(); consume a; K)\n"
    "  fun ref shorthand() =>\n"
    "    a = (consume a; a.create())\n"
    "  fun ref this_shorthand() =>\n"
    "    a = (consume a; this.a.create())\n"
    "  fun ref other_object(c: C) =>\n"
    "    a = (consume a; c.a.create())\n"
    "  fun ref this_of_other_consume(c: C) =>\n"
    "    c.a = (consume c.a; a.create())";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 12, 22, "'a' is consumed here", 12, 10));
  DO(check_error_info(1, 14, 25, "'c.a' is consumed here", 14, 12));
}

TEST_F(VerifyTest, ConstructorOnLetOrEmbedFieldAfterConsumeCompiles)
{
  // A consumed field is a `var` field, so a `let` or `embed` field is never the
  // same one, even with the same name.
  const char* src =
    "class iso K\n"
    "  new iso create() => None\n"
    "class E\n"
    "  new create() => None\n"
    "class Q\n"
    "  let a: K val = K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso\n"
    "  let l: K val = K\n"
    "  embed e: E = E\n"
    "  let q: Q = Q\n"
    "  new create() => a = K\n"
    "  fun ref let_field() =>\n"
    "    a = (Sink(consume a); l.create())\n"
    "  fun ref embed_field() =>\n"
    "    a = (Sink(consume a); e.create(); K)\n"
    "  fun ref let_field_with_same_name() =>\n"
    "    a = (Sink(consume a); q.a.create())";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, FieldPathWithRepeatedNameReassigned)
{
  // `n.next.next` goes through a field with its own name and type. The target
  // that writes the consumed field can read the path to it. The other methods
  // use a `next` that isn't on that path, or write the one that is.
  const char* src =
    "class N\n"
    "  var next: N\n"
    "  new create(n: N) => next = n\n"
    "primitive P\n"
    "  fun id(n: N): N => n\n"
    "  fun ok(n: N) =>\n"
    "    n.next.next = P.id(consume n.next.next)\n"
    "  fun read(n: N, m: N) =>\n"
    "    n.next.next = (P.id(consume n.next.next); m.next)\n"
    "  fun write(n: N, m: N) =>\n"
    "    n.next.next = (P.id(consume n.next.next); n.next = m; m)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 9, 48, "'n.next.next' is consumed here", 9, 25));
  DO(check_error_info(1, 11, 48, "'n.next.next' is consumed here", 11, 25));
}

TEST_F(VerifyTest, LiteralInAssignmentUsesConsumedFieldRules)
{
  // The code of a literal's fields runs where the literal is written, and the
  // code of its methods where they are called.
  const char* src =
    "class iso K\n"
    "  new iso create() => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref not_called(c: C) =>\n"
    "    a = (\n"
    "      object\n"
    "        let j: K iso = (c.a = K)\n"
    "        let k: K iso = consume a\n"
    "        fun ref go() => c.a = K\n"
    "      end\n"
    "      K)\n"
    "  fun ref field_after(c: C) =>\n"
    "    a = (\n"
    "      object\n"
    "        let k: K iso = consume a\n"
    "        let j: K iso = (c.a = K)\n"
    "      end\n"
    "      K)\n"
    "  fun ref called(c: C) =>\n"
    "    a = (\n"
    "      object\n"
    "        let k: K iso = consume a\n"
    "        fun ref go() => c.a = K\n"
    "      end.go()\n"
    "      K)\n"
    "  fun ref lambda(c: C) =>\n"
    "    a = {ref(k: K iso)(c): K iso^ => c.a = K; consume k}(consume a)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 17, 26, "'a' is consumed here", 16, 24));
  DO(check_error_info(1, 24, 26, "'a' is consumed here", 23, 24));
  DO(check_error_info(2, 28, 39, "'a' is consumed here", 28, 58));
}

TEST_F(VerifyTest, ChainOrInterfaceBehaviourInCalledMethodRejected)
{
  const char* src =
    "interface tag Out\n"
    "  be print(k: K iso)\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "primitive P\n"
    "  fun behaviour(o: Out) => o.print(K)\n"
    "  fun chained_behaviour(o: Out) => o.>print(K)\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref write() => a = K\n"
    "  fun ref chained_write() => this.>write()\n"
    "  fun ref chain() =>\n"
    "    a = (Sink(consume a); chained_write(); K)\n"
    "  fun ref behaviour(o: Out) =>\n"
    "    a = (Sink(consume a); P.behaviour(o); K)\n"
    "  fun ref chained_behaviour(o: Out) =>\n"
    "    a = (Sink(consume a); P.chained_behaviour(o); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    consumed_field_trait_call,
    consumed_field_trait_call,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 12, 22, "'a' is consumed here", 15, 15));
  DO(check_error_info(1, 7, 29, "'a' is consumed here", 17, 15));
  DO(check_error_info(2, 8, 37, "'a' is consumed here", 19, 15));
}

TEST_F(VerifyTest, LaterMethodOfGroupRejected)
{
  // Each call can run every method of the group, and only one of them writes
  // the field, in its body or in its default.
  const char* src =
    "class iso K\n"
    "primitive W\n"
    "  fun w(c: C): U8 => c.a = K; 1\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class Body\n"
    "  fun f[T: Any val]() => W.w(C)\n"
    "  fun f[T: Any val]() iftype T <: U8 => None\n"
    "class Default\n"
    "  fun f[T: Any val](y: U8 = 0) => None\n"
    "  fun f[T: Any val](y: U8 = 0) iftype T <: U8 => None\n"
    "  fun f[T: Any val](y: U8 = W.w(C)) iftype T <: String => None\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref body[B: Any val](d: Body) =>\n"
    "    a = (Sink(consume a); d.f[B](); K)\n"
    "  fun ref default[B: Any val](d: Default) =>\n"
    "    a = (Sink(consume a); d.f[B](); K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 3, 23, "'a' is consumed here", 17, 15));
  DO(check_error_info(1, 3, 23, "'a' is consumed here", 19, 15));
}

TEST_F(VerifyTest, RecursiveCallsAfterConsumeFindError)
{
  // `ok` and `ok2` call each other, and so do `bad` and `bad2`. Only the
  // second pair writes `a`.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref m() =>\n"
    "    a = (Sink(consume a); R.ok(this, true); K)\n"
    "  fun ref n() =>\n"
    "    a = (Sink(consume a); R.ok2(this, true); R.bad(this, true); K)\n"
    "  fun ref o() =>\n"
    "    a = (Sink(consume a); R.bad2(this, true); K)\n"
    "primitive R\n"
    "  fun ok(c: C, n: Bool) => if n then ok2(c, n) end\n"
    "  fun ok2(c: C, n: Bool) => ok(c, n); ok2(c, n)\n"
    "  fun bad(c: C, n: Bool) => if n then bad2(c, n) end\n"
    "  fun bad2(c: C, n: Bool) => bad(c, n); c.a = K";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 16, 42, "'a' is consumed here", 9, 15));
  DO(check_error_info(1, 16, 42, "'a' is consumed here", 11, 15));
}

TEST_F(VerifyTest, IntersectionMemberReachesErrorOfFailedMember)
{
  // `M1.m` writes the field. `M2.m` reaches that write through `G.g`, which
  // `M1.m` also calls. So neither member is safe.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class M1\n"
    "  fun m() => G.g(); C.a = K\n"
    "class M2\n"
    "  fun m() => G.g()\n"
    "class M3\n"
    "  fun m() => None\n"
    "primitive G\n"
    "  fun g() => M1.m()\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref n[U: ((M1 | M3) & (M2 | M3))](u: U) =>\n"
    "    a = (Sink(consume a); u.m(); K)\n"
    "  fun ref safe[U: ((M1 | M3) & (M4 | M3))](u: U) =>\n"
    "    a = (Sink(consume a); u.m(); K)\n"
    "class M4\n"
    "  fun m() => None";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);
  DO(check_error_info(0, 5, 22, "'a' is consumed here", 16, 15));
}

TEST_F(VerifyTest, IntersectionMemberReachesErrorOfFailedMemberDefaultArg)
{
  // As IntersectionMemberReachesErrorOfFailedMember, for default arguments. The
  // default in `M1.f` writes the field. The default in `M2.f` reaches that
  // write through `G.g`, which the default in `M1.f` also calls.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class M1\n"
    "  fun f(x: U8 = (G.g(M1); C.a = K; 0)) => None\n"
    "class M2\n"
    "  fun f(x: U8 = (G.g(M1); 0)) => None\n"
    "class M3\n"
    "  fun f(x: U8 = 0) => None\n"
    "primitive G\n"
    "  fun g(u: (M3 | M1)) => u.f()\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref n[U: ((M3 | M1) & (M3 | M2))](u: U) =>\n"
    "    a = (Sink(consume a); u.f(); K)";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);
  DO(check_error_info(0, 5, 28, "'a' is consumed here", 16, 15));
}

TEST_F(VerifyTest, TypeParamAsIntersectionMemberCompiles)
{
  // The receiver is a `Safe`, whose `f` is safe. The trait's `f` says nothing
  // about it.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class Safe\n"
    "  fun f(y: U8 = 0): U8 => y\n"
    "trait T\n"
    "  fun f(y: U8 = 0): U8\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref m[S: Safe, X: (T & S)](d: X) =>\n"
    "    a = (Sink(consume a); d.f(); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, AddressOfMethodFollowsCallRules)
{
  const char* src =
    "use @f[None](x: Pointer[None])\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref w() => a = K\n"
    "  fun ref after(c: C) =>\n"
    "    a = (Sink(consume a); @f(addressof c.w); K)\n"
    "  fun ref before(c: C) =>\n"
    "    a = (@f(addressof c.w); Sink(consume a); K)";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);
  DO(check_error_info(0, 7, 18, "'a' is consumed here", 9, 15));
}

TEST_F(VerifyTest, AddressOfFieldFollowsReadRules)
{
  const char* src =
    "use @f[None](x: Pointer[K iso] tag)\n"
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  var b: K iso = K\n"
    "  fun ref after(c: C) =>\n"
    "    a = (Sink(consume a); @f(addressof c.a); K)\n"
    "  fun ref before(c: C) =>\n"
    "    a = (@f(addressof c.a); Sink(consume a); @f(addressof c.b); K)";

  TEST_ERRORS_1(src, CONSUMED_FIELD_REFERENCED);
  DO(check_error_info(0, 9, 41, "'a' is consumed here", 9, 15));
}

TEST_F(VerifyTest, InterfaceBeCallAfterConsumeInArgumentRejected)
{
  // The argument consumes the field, so the call runs after the consume.
  const char* src =
    "class iso K\n"
    "interface tag Printer\n"
    "  be print(k: K iso)\n"
    "primitive P\n"
    "  fun f() ? => error\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref m(out: Printer, c: Bool) =>\n"
    "    a = (out.print(consume a); while c do try P.f()? end end; K)";

  TEST_ERRORS_1(src, consumed_field_trait_call);
  DO(check_error_info(0, 9, 13, "'a' is consumed here", 9, 20));
}

TEST_F(VerifyTest, WriteToTargetConsumedOnOtherPathRejected)
{
  // One path consumes the object, and the other consumes its field. The write
  // to the object is an error for the second path.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "  fun h(x: H) => None\n"
    "class H\n"
    "  var a: K iso = K\n"
    "class G\n"
    "  var h: H = H\n"
    "primitive P\n"
    "  fun root(x: H, i: H, b: Bool) =>\n"
    "    var h = x\n"
    "    h.a = (\n"
    "      if b then Sink.h(consume h) else Sink(consume h.a) end\n"
    "      h = i\n"
    "      K)\n"
    "  fun earlier_target(x: G, y: G, i: H, b: Bool) =>\n"
    "    (x.h, y.h.a) = (\n"
    "      if b then Sink.h(consume x.h) else Sink(consume y.h.a) end\n"
    "      (i, K))";

  const char* errs[] = {
    consumed_field_parent_write,
    consumed_field_parent_write,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 14, 7, "'h.a' is consumed here", 13, 45));
  DO(check_error_info(1, 17, 7, "'y.h.a' is consumed here", 18, 47));
}

TEST_F(VerifyTest, WriteAfterRejectedConsumeOfTargetReportsOnce)
{
  // Each method consumes something that it can't consume and writes it again.
  // That is one mistake, at the consume.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class H\n"
    "  var a: K iso = K\n"
    "class G\n"
    "  var h: H = H\n"
    "primitive P\n"
    "  fun id(h: H): H => h\n"
    "  fun root(x: H) =>\n"
    "    var h = x\n"
    "    h.a = (Sink(consume h.a); h = id(consume h); K)\n"
    "  fun parent(g: G) =>\n"
    "    g.h.a = (Sink(consume g.h.a); g.h = id(consume g.h); K)\n"
    "  fun two_objects(x: H, y: H) =>\n"
    "    (x.a, y.a) = (Sink(consume x.a); Sink(consume y.a); (K, K))";

  const char* errs[] = {
    consumed_field_parent_consume,
    consumed_field_parent_consume,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 12, 38, "'h.a' is consumed here", 12, 17));
  DO(check_error_info(1, 14, 44, "'g.h.a' is consumed here", 14, 19));
  DO(check_error_info(2, 16, 52, "'x.a' is consumed here", 16, 24));
}

TEST_F(VerifyTest, InnerAssignmentToFieldOnOtherBranchCompiles)
{
  // The outer assignment consumes the field on one branch, and an inner one
  // consumes and writes it on the other.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref m(b: Bool) =>\n"
    "    a = (if b then Sink(consume a) else a = (Sink(consume a); K) end; K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ActorCallsThatUseFieldAfterConsumeCompiles)
{
  // A behaviour and an actor's constructor run asynchronously, possibly during
  // the assignment. Another actor can't reach the consumed field, because the
  // code here can write to the field's object.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "actor A\n"
    "  new make() => C.w()\n"
    "  be b() => C.w()\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref w() => a = K\n"
    "  fun ref m(x: A) =>\n"
    "    a = (Sink(consume a); x.b(); x.>b(); A.make(); K)";

  TEST_COMPILE(src);
}

TEST_F(VerifyTest, ErrorOfOuterConsumeNotRepeatedInInnerAssignment)
{
  // Both calls of `w` run after the outer consume, so they have the same error,
  // the write in `w`. It is reported once, although the inner assignment
  // consumes the field again between the calls. That second consume is an
  // error, and so is the write by the inner assignment when `c` is true.
  const char* src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref w() => a = K\n"
    "  fun ref m(c: Bool) =>\n"
    "    a = (\n"
    "      Sink(consume a)\n"
    "      a = (w(); if c then None else Sink(consume a) end; w(); K)\n"
    "      K)";

  const char* errs[] = {
    CONSUMED_FIELD_REFERENCED,
    consumed_read,
    CONSUMED_FIELD_REFERENCED,
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 6, 18, "'a' is consumed here", 9, 12));
  DO(check_error_info(1, 10, 50, "'a' is consumed here", 9, 12));
  DO(check_error_info(2, 10, 7, "'a' is consumed here", 9, 12));
}

TEST_F(VerifyTest, IntersectionMembersCheckedOnceInNestedCalls)
{
  // Each `gN` calls `gN+1` from both of its members, and the first member has
  // an error. The check of the second member uses what the check of the first
  // one learned about `gN+1`. Without that, the time doubles with each `gN`.
  const size_t depth = 60;
  std::string src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class C\n"
    "  var a: K iso\n"
    "  new create() => a = K\n"
    "  fun ref m() =>\n"
    "    a = (Sink(consume a); F.g0[Z](Z); K)\n"
    "class Z\n"
    "  fun m() => None\n";

  std::string functions = "primitive F\n";

  for(size_t i = 0; i < depth; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    functions += "  fun g" + n + "[U: ((A" + n + " | Z) & (B" + n +
      " | Z))](u: U) => u.m()\n";
    src += "class A" + n + "\n"
      "  fun m() => F.g" + next + "[Z](Z); C.a = K\n"
      "class B" + n + "\n"
      "  fun m() => F.g" + next + "[Z](Z)\n";
  }

  src += functions + "  fun g" + std::to_string(depth) + "[U: Z](u: U) => None";

  TEST_COMPILE(src.c_str());
}

TEST_F(VerifyTest, DefaultArgOfNestedPartialApplicationsCheckedOnce)
{
  // Each `lN` calls one of two lambdas that both call `lN-1`, and none of the
  // calls has an argument. The time doubles with each `lN` if the check of the
  // omitted argument runs again for each lambda that calls `lN-1`.
  const size_t depth = 60;
  std::string src =
    "class iso K\n"
    "primitive Sink\n"
    "  fun apply(k: K iso) => None\n"
    "class A\n"
    "  fun f(x: U8 = 0) => None\n"
    "class B\n"
    "  fun f(x: U8 = 0) => None\n"
    "class C\n"
    "  var a: K iso = K\n"
    "  fun ref m(b: Bool, x: A, y: B) =>\n"
    "    let l0 = if b then x~f() else y~f() end\n";

  for(size_t i = 1; i <= depth; i++)
  {
    std::string prev = "l" + std::to_string(i - 1);
    src += "    let l" + std::to_string(i) + " = if b then " + prev +
      "~apply() else " + prev + "~apply() end\n";
  }

  src += "    a = (Sink(consume a); l" + std::to_string(depth) + "(); K)";

  TEST_COMPILE(src.c_str());
}
