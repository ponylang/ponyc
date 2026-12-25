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

  TEST_ERRORS_1(src, "argument not a assignable to parameter");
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

  TEST_ERRORS_1(src, "argument not a assignable to parameter");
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
    // The argument is a pointer, and the parameter isn't.
    "@foo(w)",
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

  TEST_ERRORS_1(src, "argument not a assignable to parameter");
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

  TEST_ERRORS_1(src, "argument not a assignable to parameter");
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
