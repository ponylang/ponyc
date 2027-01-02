#include <gtest/gtest.h>
#include "util.h"


// FFI type checking tests

#define TEST_ERROR(src) DO(test_error(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERROR_FRAME(src, err, frame) \
  { TearDown(); \
    SetUp(); \
    DO(test_expected_error_with_frame(src, "expr", err, frame)); }

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))


class FFITest : public PassTest
{};

TEST_F(FFITest, NoDeclaration)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    @foo()";

  TEST_ERROR(src);
}



TEST_F(FFITest, Declaration)
{
  const char* src =
    "use @foo[U32]()\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    @foo()";

  TEST_COMPILE(src);
}

TEST_F(FFITest, DeclarationMultipleReturn)
{
  const char* src =
    "use @foo[Bool, U32]()\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    @foo()";

  TEST_ERRORS_1(src, "FFI functions must specify a single return type");
}

TEST_F(FFITest, DeclarationMultipleReturnAtCallSite)
{
  const char* src =
    "use @foo[Bool]()\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    @foo[Bool, U32]()";

  TEST_ERRORS_1(src, "FFI functions must specify a single return type");
}

TEST_F(FFITest, DeclarationArgs)
{
  const char* src =
    "use @foo[U32](a: Bool, b: U32)\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    @foo(true, x)";

  TEST_COMPILE(src);
}


TEST_F(FFITest, DeclarationBadArg)
{
  const char* src =
    "use @foo[U32](a: Bool, b: U32)\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    @foo(true, false)";

  TEST_ERROR(src);
}


TEST_F(FFITest, DeclarationTooFewArgs)
{
  const char* src =
    "use @foo[U32](a: Bool, b: U32)\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    @foo(true)";

  TEST_ERROR(src);
}


TEST_F(FFITest, DeclarationTooManyArgs)
{
  const char* src =
    "use @foo[U32](a: Bool, b: U32)\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    @foo(true, x, false)";

  TEST_ERROR(src);
}



TEST_F(FFITest, DeclarationVoidStarPointer)
{
  const char* src =
    "use @foo[U32](a: Pointer[None])\n"

    "class Foo\n"
    "  fun f(x: Pointer[U32]) =>\n"
    "    @foo(x)";

  TEST_COMPILE(src);
}


TEST_F(FFITest, DeclarationVoidStarUSize)
{
  const char* src =
    "use @foo[U32](a: Pointer[None])\n"

    "class Foo\n"
    "  fun f(x: USize) =>\n"
    "    @foo(x)";

  TEST_COMPILE(src);
}


TEST_F(FFITest, DeclarationVoidStarNotPointer)
{
  const char* src =
    "use @foo[U32](a: Pointer[None])\n"

    "class Foo\n"
    "  fun f(x: U8) =>\n"
    "    @foo(x)";

  TEST_ERROR(src);
}


TEST_F(FFITest, DeclarationVoidStarAlias)
{
  const char* src =
    "use @foo[None](x: VoidStar)\n"
    "\n"
    "type VoidStar is Pointer[None] tag\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: USize = 0\n"
    "    @foo(x)\n"
    "\n"
    "  fun f(y: Pointer[U8]) =>\n"
    "    @foo(y)\n";

  TEST_COMPILE(src);
}


TEST_F(FFITest, DeclarationVoidStarAliasNotPointer)
{
  const char* src =
    "use @foo[None](x: VoidStar)\n"

    "type VoidStar is Pointer[None] tag\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = 0\n"
    "    @foo(x)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}


TEST_F(FFITest, DeclarationPointerAliasOtherElement)
{
  const char* src =
    "use @foo[None](x: Bytes)\n"

    "type Bytes is Pointer[U8] tag\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None\n"

    "  fun f(y: Pointer[U32]) =>\n"
    "    @foo(y)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}


TEST_F(FFITest, TypeParamThatIsNotAnAddress)
{
  for(const char* method : {
    "fun f(a: (USize ref | U64 val)) => @take(a)",
    "fun f[A: U64](a: A) => @take(a)",
    "fun f[A: (USize | U64)](a: A) => @take(a)",
    "fun f[A: Any val](a: A) => @take(a)",
    "fun f[A](a: A) => @take(a)",
    "fun f[A: (Any val & U64)](a: A) => @take(a)",
    "fun f[A: Any val](a: A) => iftype A <: U64 then @take(a) end",
    "fun f[A: Any val](a: A) iftype A <: USize or A <: U64 => @take(a)\n"
    "  fun f[A: Any val](a: A) => None",
    "fun f[A: Any val](a: A) =>\n"
    "    iftype A <: USize then None else @take(a) end"})
  {
    std::string src = std::string(
      "use @take[None](p: Pointer[None] tag)\n"
      "primitive P\n"
      "  ") + method + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
  }
}


TEST_F(FFITest, AddressThatNoTypeArgumentFits)
{
  const char* src =
    "use @take[None](p: Pointer[None] tag)\n"
    "class C\n"
    "primitive P\n"
    "  fun f[A: C val](a: A) => iftype A <: U8 then @take(a) end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(FFITest, UndecidedAddressIsAnErrorThatSaysSo)
{
  for(const char* arg : {"a", "iftype A <: U8 then U8(0) else a end"})
  {
    std::string src = std::string(
      "use @take[None](p: Pointer[None] tag)\n"
      "class W[A]\n"
      "interface Grow1[A]\n"
      "  fun f(): Grow1[W[A]]\n"
      "interface Grow2[A]\n"
      "  fun f(): Grow2[W[A]]\n"
      "class Impl\n"
      "  fun f(): Grow1[W[U8]] => f()\n"
      "primitive P\n"
      "  fun g[A: Impl val](a: A) =>\n"
      "    iftype A <: Grow2[U8] val then @take(") + arg + ") end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
    DO(check_frame_contains(0, "ponyc can't tell whether every value of"));
  }
}


TEST_F(FFITest, TupleAliasArgument)
{
  const char* src =
    "use @foo[None](x: Pair)\n"
    "\n"
    "type Pair is (U32, U32)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Pair = (1, 2)\n"
    "    @foo(x)\n";

  TEST_ERRORS_1(src, "cannot pass tuples as FFI arguments");
}


TEST_F(FFITest, TupleAfterEllipsis)
{
  for(const char* arg : {"(U32(1), U32(2))", "x", "y", "y._2"})
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();

    std::string src = std::string("use @foo[None](x: U32, ...)\n"
      "\n"
      "type Pair is (U32, U32)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: Pair = (1, 2)\n"
      "    let y: (U32, Pair) = (1, x)\n"
      "    @foo(1, U32(2), ") + arg + ")\n";

    TEST_ERRORS_1(src.c_str(), "cannot pass tuples as FFI arguments");
  }
}


TEST_F(FFITest, TupleElementAfterEllipsis)
{
  const char* src =
    "use @foo[None](x: U32, ...)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (U32, U32) = (1, 2)\n"
    "    @foo(1, x._1, x._2)\n";

  TEST_COMPILE(src);
}


// One tuple in each union includes the other, so it's stored like a tuple.
#define UNIONS_STORED_AS_TUPLES \
  "class C\n" \
  "type InPlace is ((C ref, U32) | (C val, U32))\n" \
  "type Second[A: Any #read] is ((C box, U32) | (A, U32))\n"

TEST_F(FFITest, UnionStoredAsTupleArgument)
{
  static const char* const calls[] =
  {
    // The declaration has the type of the union, or a wider one.
    "@foo(u)",
    "@any(u)",
    "@foo(w)",
    // Only the parameter has the type of the union.
    "@foo(U8(1))",
    "@rest(1, u)",
    "@rest(1, s)",
    NULL
  };

  for(size_t i = 0; calls[i] != NULL; i++)
  {
    std::string src = std::string(
      "use @foo[None](x: InPlace)\n"
      "use @any[None](x: Any box)\n"
      "use @rest[None](x: U32, ...)\n") +
      UNIONS_STORED_AS_TUPLES
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let u: InPlace = (C, 1)\n"
      "    let s: Second[C ref] = (C, 1)\n"
      "    let w: ((C ref, U32) | (C val, U32)) = u\n"
      "    " + calls[i] + "\n";

    SCOPED_TRACE(calls[i]);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "cannot pass tuples as FFI arguments");
  }
}


TEST_F(FFITest, UnionStoredAsTupleResult)
{
  for(const char* call : {"@foo()", "@bar[InPlace]()", "@bar[Second[C ref]]()"})
  {
    std::string src = std::string(
      "use @foo[InPlace]()\n"
      "use @bar[U32]()\n") +
      UNIONS_STORED_AS_TUPLES
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    " + call + "\n";

    SCOPED_TRACE(call);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "an FFI function cannot return a tuple");
  }
}


// No tuple includes the others, so C gets a pointer to a boxed tuple.
TEST_F(FFITest, UnionOfTuplesStoredAsPointer)
{
  const char* src =
    "use @foo[OrNone](x: Pointers, y: OrNone)\n"
    "use @rest[Pointers](x: U32, ...)\n"
    "class C\n"
    "type Pointers is ((C, U32) | (U32, C))\n"
    "type OrNone is ((C ref, U32) | (C val, U32) | None)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pointers = (C, 1)\n"
    "    let n: OrNone = None\n"
    "    @foo(p, n)\n"
    "    @rest(1, p, n)\n";

  TEST_COMPILE(src);
}


// The check whether the second tuple is a subtype of the first one stops
// without an answer. The first one isn't a subtype of the second one, because
// Grow1 has no method `more`. So the tuples aren't equivalent, which would be
// an error where the union is written.
#define UNDECIDED_UNION \
  "interface val Grow1[T]\n" \
  "  fun f(): Grow1[Array[T]]\n" \
  "interface val Grow2[T]\n" \
  "  fun f(): Grow2[Array[T]]\n" \
  "  fun more()\n" \
  "type Undecided is ((U8, Grow1[U8]) | (U8, Grow2[U8]))\n"

static std::string undecided_union_call(const char* call)
{
  // Nothing calls the function that has the FFI call.
  return std::string(
    "use @param[None](x: Undecided)\n"
    "use @any[None](x: Any val)\n"
    "use @either[None](x: (Array[U8] box | Any val))\n"
    "use @rest[None](x: U32, ...)\n"
    "use @result[Undecided]()\n"
    "use @number[U32]()\n"
    "use @\"llvm.donothing\"[None](x: Any val)\n") +
    UNDECIDED_UNION
    "primitive P\n"
    "  fun f[A: Any #read](a: Array[A] ref, u: Undecided) =>\n"
    "    " + call + "\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
}

TEST_F(FFITest, UndecidedUnionOfTuples)
{
  for(const char* call : {
    "@param(u)",
    "@param(U8(1))",
    "@any(u)",
    "@rest(1, u)",
    "@result()",
    "@number[Undecided]()",
    "@\"llvm.donothing\"(u)"})
  {
    SCOPED_TRACE(call);
    TearDown();
    SetUp();
    TEST_ERRORS_1(undecided_union_call(call).c_str(), "can't decide whether "
      "one of the tuples in the union includes all the others");
  }
}


// A C function that takes any pointer.
TEST_F(FFITest, PointerToAUnionInWhichEachMemberIsNone)
{
  TEST_COMPILE(
    "use @foo[None](a: Pointer[(None | None)] tag)\n"
    "class C\n"
    "  fun f(x: Pointer[U8] tag) => @foo(x)\n");
}

// The two branches have the same type, so this comes to the check of the
// layout.
TEST_F(FFITest, UndecidedUnionOfTuplesInEachIftypeBranch)
{
  TEST_ERRORS_1(
    undecided_union_call("@either(iftype A <: U8 then u else u end)").c_str(),
    "can't decide whether one of the tuples in the union includes all the "
    "others");
}

TEST_F(FFITest, UndecidedUnionOfTuplesInIftypeBranch)
{
  TEST_ERRORS_1(
    undecided_union_call("@either(iftype A <: U8 then a else u end)").c_str(),
    "can't find the type of this expression: ponyc can't tell whether "
    "(Array[A #read] ref | (U8 val, Grow1[U8 val] val) | (U8 val, "
    "Grow2[U8 val] val)) has a member that is a subtype of another one");
}


TEST_F(FFITest, ClosedUnionInAnAlias)
{
  // The type parameter isn't in the union once the aliases are unfolded.
  for(const char* type : {"(P[A] | (C val, U32))",
    "((R[A], U32) | (C val, U32))"})
  {
    std::string src = std::string(
      "use @number[U32]()\n"
      "class C\n"
      "type P[X] is (C ref, U32)\n"
      "type R[X] is C ref\n"
      "primitive Q\n"
      "  fun f[A]() => @number[") + type + "]()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "an FFI function cannot return a tuple");
  }
}


TEST_F(FFITest, UndecidedUnionBehindPointer)
{
  // The union has a member that isn't a tuple, so it's stored as a pointer
  // whatever the answer is. The result of an intrinsic can be a tuple, so its
  // type isn't checked.
  const char* src =
    "use @rest[None](x: U32, ...)\n"
    "use @\"llvm.foo\"[Undecided]()\n"
    UNDECIDED_UNION
    "primitive P\n"
    "  fun f(u: (Undecided | None)) => @rest(1, u)\n"
    "  fun g() => @\"llvm.foo\"()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(FFITest, OpenUnionOfTuples)
{
  // Code generation checks these unions, after reification.
  const char* src =
    "use @any[None](x: Any box)\n"
    "use @rest[None](x: U32, ...)\n"
    "use @number[U32]()\n"
    UNDECIDED_UNION
    "type U[A: Any val, B: Any val] is ((A, U32) | (B, U32))\n"
    "class C\n"
    "  fun box f(u: ((this->String ref, U32) | (String val, U32))) =>\n"
    "    @any(u)\n"
    "    @rest(1, u)\n"
    "primitive P\n"
    "  fun f[A: Any val, B: Any val](u: ((A, U32) | (B, U32)), a: U[A, B]) =>\n"
    "    @any(u)\n"
    "    @rest(1, u, a)\n"
    "    @number[U[A, B]]()\n"
    "  fun g[A: Any val](u: ((A, Grow1[U8]) | (A, Grow2[U8]))) =>\n"
    "    @rest(1, u)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(FFITest, TupleAliasDeclarationResult)
{
  const char* src =
    "use @foo[Pair]()\n"
    "\n"
    "type Pair is (U32, U32)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo()\n";

  TEST_ERRORS_1(src, "an FFI function cannot return a tuple");
}


TEST_F(FFITest, TupleAliasCallResult)
{
  const char* src =
    "use @foo[U64]()\n"
    "\n"
    "type Pair is (U32, U32)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo[Pair]()\n";

  TEST_ERRORS_1(src, "an FFI function cannot return a tuple");
}


TEST_F(FFITest, EphemeralArgument)
{
  const char* src =
    "use @foo[None](x: C ref)\n"
    "use @bar[None](x: C val, y: C box)\n"
    "\n"
    "class C\n"
    "  new iso create() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(C.create())\n"
    "    let c: C iso = C.create()\n"
    "    @foo(consume c)\n"
    "    @bar(C.create(), C.create())\n";

  TEST_COMPILE(src);
}


TEST_F(FFITest, IsoArgumentWithoutConsume)
{
  const char* src =
    "use @foo[None](x: C ref)\n"
    "\n"
    "class C\n"
    "  new iso create() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = C.create()\n"
    "    @foo(c)\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}


TEST_F(FFITest, ConsumedArgumentForUnionWithEphemeral)
{
  const char* src =
    "use @foo[None](x: (C iso^ | D iso))\n"

    "class C\n"
    "class D\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let d: D iso = D\n"
    "    @foo(consume d)";

  TEST_COMPILE(src);
}


TEST_F(FFITest, IsoArgumentWithoutConsumeForUnionWithEphemeral)
{
  const char* src =
    "use @foo[None](x: (C iso^ | D iso))\n"

    "class C\n"
    "class D\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let d: D iso = D\n"
    "    @foo(d)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}


TEST_F(FFITest, DeclarationEllipsisNoArgs)
{
  const char* src =
    "use @foo[U32](...)\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    @foo()";

  TEST_COMPILE(src);
}


TEST_F(FFITest, DeclarationEllipsisOneArg)
{
  const char* src =
    "use @foo[U32](...)\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    @foo(true)";

  TEST_COMPILE(src);
}


TEST_F(FFITest, DeclarationEllipsisMultipleArgs)
{
  const char* src =
    "use @foo[U32](...)\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    @foo(true, x)";

  TEST_COMPILE(src);
}


TEST_F(FFITest, DeclarationEllipsisNotFirst)
{
  const char* src =
    "use @foo[U32](a: Bool, ...)\n"

    "class Foo\n"
    "  fun f(x: U32) =>\n"
    "    @foo(true, x)";

  TEST_COMPILE(src);
}


TEST_F(FFITest, DeclarationEllipsisNotLast)
{
  const char* src =
    "use @foo[U32](..., a: Bool)";

  TEST_ERROR(src);
}


TEST_F(FFITest, DeclarationAlias)
{
  const char* src =
    "use @foo[None](x: Foo iso)\n"

    "class Foo\n"
    "  fun f() =>\n"
    "    let x: Foo iso = Foo\n"
    "    @foo(x)";

  TEST_ERROR(src);
}

TEST_F(FFITest, DeclarationWithNullablePointer)
{
  // From issue #3757
  const char* src =
    "use @foo[NullablePointer[(U64, U64)]]()\n"
    "use @bar[NullablePointer[P1]]()\n"
    "primitive P1\n"

    "actor Main\n"
    " new create(env: Env) =>\n"
    "   None";

    TEST_ERRORS_2(src,
      "NullablePointer[(U64 val, U64 val)] ref is not allowed: "
        "the type argument to NullablePointer must be a struct",

      "NullablePointer[P1 val] ref is not allowed: "
        "the type argument to NullablePointer must be a struct");

}

TEST_F(FFITest, DeclarationCannotBePartial)
{
  const char* src =
    "use @foo[U64]() ?\n"

    "primitive Foo\n"
    "  fun apply(): U64 =>\n"
    "    @foo()";

  TEST_ERRORS_1(src, "an FFI declaration can no longer be partial");
}

TEST_F(FFITest, CallCannotBePartial)
{
  const char* src =
    "use @foo[U64]()\n"

    "primitive Foo\n"
    "  fun apply(): U64 =>\n"
    "    @foo() ?";

  TEST_ERRORS_1(src, "an FFI call can no longer be partial");
}

TEST_F(FFITest, DeclarationAndCallCannotBePartial)
{
  const char* src =
    "use @foo[U64]() ?\n"

    "primitive Foo\n"
    "  fun apply(): U64 =>\n"
    "    @foo()?";

  TEST_ERRORS_2(src,
    "an FFI declaration can no longer be partial",
    "an FFI call can no longer be partial");
}

// A `?` on a method call on an FFI's result (here S.get) binds to that call,
// not the FFI call, so it remains legal.
TEST_F(FFITest, CallOnFFIResultMayBePartial)
{
  const char* src =
    "use @foo[S]()\n"

    "struct S\n"
    "  fun get(): U8 ? => error\n"

    "primitive Foo\n"
    "  fun apply(): U8 ? =>\n"
    "    @foo().get()?";

  TEST_COMPILE(src);
}

TEST_F(FFITest, MixedCaseBeforeLowercase)
{
  const char* src =
    "use @Foo[U32](x: U32)\n"
    "use @foo[Bool](b: Bool)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: U32 = @Foo(U32(1))\n"
    "    let b: Bool = @foo(true)\n"
    "    let a2: U32 = @Foo(U32(2))\n"
    "    let b2: Bool = @foo(false)";

  TEST_COMPILE(src);
}

TEST_F(FFITest, LowercaseBeforeMixedCaseAndUppercase)
{
  const char* src =
    "use @foo[Bool](b: Bool)\n"
    "use @Foo[U32](x: U32)\n"
    "use @FOO[U64](y: U64)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Bool = @foo(true)\n"
    "    let b: U32 = @Foo(U32(1))\n"
    "    let c: U64 = @FOO(U64(2))";

  TEST_COMPILE(src);
}

TEST_F(FFITest, StringLiteralCaseDistinction)
{
  const char* src =
    "use @\"Foo\"[U32](x: U32)\n"
    "use @\"foo\"[Bool](b: Bool)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: U32 = @\"Foo\"(U32(1))\n"
    "    let b: Bool = @\"foo\"(true)";

  TEST_COMPILE(src);
}

TEST_F(FFITest, UndeclaredMixedCaseDoesNotBreakLowercase)
{
  const char* src =
    "use @foo[None]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @Foo()\n"
    "    @foo()";

  TEST_ERRORS_1(src, "An FFI call needs a declaration");
}

TEST_F(FFITest, ErroredMixedCaseDoesNotBreakLowercase)
{
  const char* src =
    "use @Foo[None]()\n"
    "use @Foo[U32]()\n"
    "use @foo[None]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @Foo()\n"
    "    @Foo()\n"
    "    @foo()";

  TEST_ERRORS_1(src, "Multiple possible declarations for FFI call");
}

TEST_F(FFITest, DeclaredLowercaseDoesNotBreakErroredMixedCaseDedup)
{
  const char* src =
    "use @foo[None]()\n"
    "use @Foo[None]()\n"
    "use @Foo[U32]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo()\n"
    "    @Foo()\n"
    "    @Foo()";

  TEST_ERRORS_1(src, "Multiple possible declarations for FFI call");
}


TEST_F(FFITest, FixedParamIftypePointerNone)
{
  const char* src =
    "use @take_ptr[None](p: Pointer[None] tag)\n"
    "use @take_iso[None](p: Pointer[None] iso)\n"
    "use @take_alias[None](p: VoidPtr)\n"
    "type VoidPtr is Pointer[None] tag\n"
    "type MyUSize is USize\n"
    "type ViewPtr[X: Any #read] is X->Pointer[U8] ref\n"
    "type ViewUSize is box->USize\n"
    "struct S\n"
    "  var x: U8 = 0\n"
    "class Holder[A: Con #read]\n"
    "  var ptr: Pointer[U8] = Pointer[U8]\n"
    "  fun box call_all(p: Pointer[U8] box, vp: ViewPtr[A], u: USize,\n"
    "    mu: MyUSize, vu: ViewUSize) ?\n"
    "  =>\n"
    "    @take_ptr(iftype A <: U8 then Pointer[U8] else Pointer[I32] end)\n"
    "    @take_iso(iftype A <: U8 then p else Pointer[I32] end)\n"
    "    @take_ptr(iftype A <: U8 then ptr else Pointer[I32] end)\n"
    "    @take_ptr(iftype A <: U8 then Pointer[I32] else vp end)\n"
    "    @take_ptr(iftype A <: U8 then NullablePointer[S].none()\n"
    "      else Pointer[I32] end)\n"
    "    @take_ptr(iftype A <: U8 then u else Pointer[I32] end)\n"
    "    @take_alias(iftype A <: U8 then mu else Pointer[I32] end)\n"
    "    @take_alias(iftype A <: U8 then vu else Pointer[I32] end)\n"
    "    @take_ptr((iftype A <: U8 then Pointer[U8] else Pointer[I32] end))\n"
    "    @take_ptr((let t = U8(0); iftype A <: U8 then Pointer[U8]\n"
    "      else Pointer[I32] end))\n"
    "    @take_ptr(iftype A <: U8 then\n"
    "      iftype A <: U16 then Pointer[U8] else Pointer[U16] end\n"
    "      else Pointer[I32] end)\n"
    "    @take_ptr(iftype A <: U8 then Pointer[U8]\n"
    "      elseif A <: U16 then Pointer[I32] else error end)\n"
    "    @take_ptr(iftype A <: U8 then Pointer[U8] else error end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Holder[U8].call_all(Pointer[U8], Pointer[U8], 0, 0, 0)? end\n";

  TEST_COMPILE(src);
}


TEST_F(FFITest, FixedParamIftypeNonPointerNone)
{
  const char* src =
    "use @take_arr[None](a: Array[U8] box)\n"
    "primitive Helper\n"
    "  fun call_arr[A: Any #read](a: Array[A] ref) =>\n"
    "    @take_arr(iftype A <: U8 then a else Array[U8] end)\n"
    "    @take_arr(iftype A <: U8 then\n"
    "      iftype A <: U8 then a else Array[U8] end\n"
    "      else Array[U8] end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Helper.call_arr[U8](Array[U8])\n";

  TEST_COMPILE(src);
}


TEST_F(FFITest, FixedParamIftypeChecksEachBranch)
{
  const char* struct_in_union =
    "and a struct can't be a member of a union type";

  TEST_ERROR_FRAME(
    "use @take_ptr[None](p: Pointer[None] tag)\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @take_ptr(iftype A <: U8 then Pointer[U8] else U8(0) end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    struct_in_union,
    "this branch's value has type U8 val^, which isn't a subtype of "
    "Pointer[None val] tag");

  TEST_ERROR_FRAME(
    "use @take_ptr[None](p: Pointer[None] tag)\n"
    "class C\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @take_ptr(iftype A <: U8 then C else Pointer[U8] end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    struct_in_union,
    "this branch's value has type C iso^, which isn't a subtype of "
    "Pointer[None val] tag");

  TEST_ERROR_FRAME(
    "use @take_arr[None](a: Array[U8] box)\n"
    "primitive Helper\n"
    "  fun f[A: Any #read](a: Array[A] ref) =>\n"
    "    @take_arr(iftype A <: U8 then a else a end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter",
    "this branch's value has type Array[A #read] ref, which isn't a subtype "
    "of Array[U8 val] box^");
}


TEST_F(FFITest, FixedParamIftypeNoConstructorRecovery)
{
  // ponyc does not recover constructor calls in direct FFI arguments or FFI
  // iftype branches.
  TEST_ERROR_FRAME(
    "use @take_iso[None](b: Box iso)\n"
    "class Box\n"
    "  new create() => None\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @take_iso(iftype A <: U8 then Box else Box end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter",
    "this branch's value has type Box ref^, which isn't a subtype of "
    "Box iso^");

  TEST_ERROR_FRAME(
    "use @take_iso[None](b: Box iso)\n"
    "class Box\n"
    "  new create() => None\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @take_iso(iftype A <: U8 then\n"
    "      iftype A <: U8 then Box else Box end\n"
    "      else Box end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter",
    "this branch's value has type Box ref^, which isn't a subtype of "
    "Box iso^");

  TEST_ERROR_FRAME(
    "use @take_s[None](s: S val)\n"
    "struct S\n"
    "  new create() => None\n"
    "primitive Helper\n"
    "  fun f[A](s_val: S val) =>\n"
    "    @take_s(iftype A <: U8 then S else s_val end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "and a struct can't be a member of a union type",
    "this branch's value has type S ref^, which isn't a subtype of S val");
}


TEST_F(FFITest, FixedParamIftypeTupleProhibition)
{
  TEST_ERRORS_1(
    "use @take_any[None](x: Any val)\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @take_any(iftype A <: U8 then (U8(1), U8(2))\n"
    "      else (U8(3), U8(4)) end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "cannot pass tuples as FFI arguments");

  // Union stored as a tuple.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "use @take_any[None](x: Any box)\n"
    "class C\n"
    "primitive Helper\n"
    "  fun f[A](c1: C ref, c2: C val) =>\n"
    "    @take_any(iftype A <: U8 then (c1, U32(1)) else (c2, U32(2)) end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "cannot pass tuples as FFI arguments");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "use @take_pair[None](x: (U8, U8))\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @take_pair(iftype A <: U8 then (U8(1), U8(2))\n"
    "      else (U8(3), U8(4)) end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "cannot pass tuples as FFI arguments");

  // Per-branch FFI checking rejects tuple branches.
  TEST_ERROR_FRAME(
    "use @take_u[None](x: (Array[U8] box | (U8, U8)))\n"
    "primitive Helper\n"
    "  fun f[A: Any #read](a: Array[A] ref) =>\n"
    "    @take_u(iftype A <: U8 then a else (U8(1), U8(2)) end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter",
    "cannot pass tuples as FFI arguments");

  TEST_ERROR_FRAME(
    "use @take_u[None](x: (Array[U8] box | Pair))\n"
    "type Pair is (U8, U8)\n"
    "primitive Helper\n"
    "  fun f[A: Any #read](a: Array[A] ref, p: Pair) =>\n"
    "    @take_u(iftype A <: U8 then a else p end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter",
    "cannot pass tuples as FFI arguments");

  TEST_ERROR_FRAME(
    "use @take_u[None](x: (Array[U8] box | (U8, U8)))\n"
    "primitive Helper\n"
    "  fun f[A: Any #read, B: Any #read](b: Array[B] ref) =>\n"
    "    @take_u(iftype A <: U8 then\n"
    "      iftype B <: U8 then b else (U8(1), U8(2)) end\n"
    "      else Array[U8] end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter",
    "cannot pass tuples as FFI arguments");

  // Mixed non-tuple + tuple union already fits Any val without retyping.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "use @take_any[None](x: Any val)\n"
    "primitive Helper\n"
    "  fun f[A: Any #any]() =>\n"
    "    @take_any(iftype A <: String val then \"hi\"\n"
    "      else (U8(1), U8(2)) end)\n"
    "actor Main\n"
    "  new create(env: Env) => Helper.f[U8]()\n");
}


// The iftype has no type of its own that is valid outside of it, because Box[A]
// needs an A that is a Small, or it has one that doesn't fit the parameter.
// Then no branch can be a tuple.
TEST_F(FFITest, FixedParamIftypeWithoutOwnTypeTakesNoTuple)
{
  struct { const char* param; const char* arg; } const rows[] =
  {
    {"Any val",
      "iftype A <: Small then (Box[A], U8(1)) else U8(0) end"},
    {"Any val",
      "iftype A <: Small then Box[A] else (U8(1), U8(1)) end"},
    {"Any val",
      "iftype A <: Small then (let x = U8(1); (Box[A], x)) else U8(0) end"},
    {"Any val",
      "iftype A <: Small then\n"
      "      iftype B <: U8 then (Box[A], U8(1)) else U8(0) end\n"
      "      else U8(0) end"},
    {"Any val",
      "iftype A <: Small then Box[A] else\n"
      "      if true then (U8(1), U8(1)) else (U8(2), U8(2)) end end"},

    // The inner iftype has no type of its own, the outer one has the tuple.
    {"Any val",
      "iftype B <: U8 then (U8(1), U8(1)) elseif A <: Small then Box[A]\n"
      "      else None end"},

    // Each inner iftype has a type of its own that fits the parameter and isn't
    // a tuple: Any val in the row with w, and a union in the others.
    {"Any val",
      "iftype A <: Small then Box[A] elseif B <: U8 then \"\"\n"
      "      else (U8(1), U8(1)) end"},
    {"Any val",
      "iftype A <: Small then Box[A] else\n"
      "      iftype B <: U8 then \"\" else (U8(1), U8(1)) end end"},
    {"Any val",
      "iftype A <: Small then Box[A] else\n"
      "      iftype B <: U8 then w else (U8(1), U8(1)) end end"},
    {"(Array[U8] box | Any val)",
      "iftype A <: U8 then a elseif B <: U8 then \"\"\n"
      "      else (U8(1), U8(1)) end"}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("use @take[None](x: ") + row.param + ")\n"
      "interface val Small\n"
      "  fun tiny(): U8\n"
      "class val Box[A: Small]\n"
      "  new val create() => None\n"
      "primitive P\n"
      "  fun f[A: Any val, B: Any val](a: Array[A] ref, w: Any val) =>\n"
      "    @take(" + row.arg + ")\n";
    SCOPED_TRACE(src);
    TEST_ERROR_FRAME(src.c_str(), "argument not assignable to parameter",
      "cannot pass tuples as FFI arguments");
  }
}


// A part of the iftype's type is the parameter's, so the error has only the
// type of the branch.
TEST_F(FFITest, FixedParamIftypeWithoutOwnTypeErrorHasTheBranchType)
{
  const char* src =
    "use @take[None](x: Any val)\n"
    "interface val Small\n"
    "  fun tiny(): U8\n"
    "class val Box[A: Small]\n"
    "  new val create() => None\n"
    "primitive P\n"
    "  fun f[A: Any val](a: Array[A] ref) =>\n"
    "    @take(iftype A <: Small then Box[A] else a end)\n";

  TEST_ERROR_FRAME(src, "argument not assignable to parameter",
    "this branch's value has type Array[A val] ref");

  for(errormsg_t* frame = errors_get_first(opt.check.errors)->frame;
    frame != nullptr; frame = frame->frame)
  {
    EXPECT_EQ(strstr(frame->msg, "argument type is"), nullptr);
  }

  // This union is stored as one tuple, which the source doesn't show.
  TEST_ERROR_FRAME(
    "use @take[None](x: Any val)\n"
    "type U is ((U8, U8) | (U8, (U8 | None)))\n"
    "interface val Small\n"
    "  fun tiny(): U8\n"
    "class val Box[A: Small]\n"
    "  new val create() => None\n"
    "primitive P\n"
    "  fun f[A: Any val](u: U) =>\n"
    "    @take(iftype A <: Small then Box[A] else u end)\n",
    "argument not assignable to parameter",
    "this branch's value has type U");
}


TEST_F(FFITest, VariadicAndUndeclaredIftypeNotRetyped)
{
  const char* struct_in_union =
    "and a struct can't be a member of a union type";

  TEST_COMPILE(
    "use @mixed[None](p: Pointer[None] tag, ...)\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @mixed(iftype A <: U8 then Pointer[U8] else Pointer[I32] end,\n"
    "      U32(1))\n"
    "actor Main\n"
    "  new create(env: Env) => Helper.f[U8]()\n");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "use @mixed[None](p: Pointer[None] tag, ...)\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @mixed(Pointer[U8],\n"
    "      iftype A <: U8 then Pointer[U8] else Pointer[I32] end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    struct_in_union);

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "use @varfn[None](...)\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @varfn(iftype A <: U8 then Pointer[U8] else Pointer[I32] end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    struct_in_union);

  TearDown();
  SetUp();
  TEST_ERRORS_2(
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @undeclared[None](iftype A <: U8 then Pointer[U8]\n"
    "      else Pointer[I32] end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    struct_in_union,
    "An FFI call needs a declaration");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "use @take_ptr[None](p: Pointer[None] tag)\n"
    "primitive Helper\n"
    "  fun f[A](c: Bool) =>\n"
    "    @take_ptr(if c then iftype A <: U8 then Pointer[U8]\n"
    "      else Pointer[I32] end else Pointer[U8] end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    struct_in_union);
}


TEST_F(FFITest, UnconsumableParamIftypeNotRetyped)
{
  // Both branches would fit `Pointer[None] iso^` if retyped, so this fails
  // only because the parameter type can't be consumed.
  TEST_ERRORS_1(
    "use @take_u[None](p: Pointer[None] iso^)\n"
    "primitive Helper\n"
    "  fun f[A]() =>\n"
    "    @take_u(iftype A <: U8 then Pointer[U8] else Pointer[I32] end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "and a struct can't be a member of a union type");
  ASSERT_EQ(errors_get_first(opt.check.errors)->frame, nullptr);

  // Narrowed `consume a` and `None` would fit `(String iso^ | None)` if
  // retyped, so this fails only because the parameter type can't be consumed.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "use @take_u[None](x: (String iso^ | None))\n"
    "primitive Helper\n"
    "  fun f[A: Any iso](a: A) =>\n"
    "    @take_u(iftype A <: String iso then consume a else None end)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter");
  for(errormsg_t* frame = errors_get_first(opt.check.errors)->frame;
    frame != nullptr; frame = frame->frame)
  {
    EXPECT_EQ(strstr(frame->msg, "this branch's value has type"), nullptr);
  }
}
