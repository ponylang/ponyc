#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }


class ChainTest : public PassTest
{};


TEST_F(ChainTest, Chain_AliasRefcap)
{
  const char* src =
    "class C\n"
    "  fun tag x() => None\n"

    "  fun apply() =>\n"
    "    let r: C ref = C\n"
    "    let r2: C ref = r.>x()\n"
    "    let v: C val = C\n"
    "    let v2: C val = v.>x()\n"
    "    let b: C box = C\n"
    "    let b2: C box = b.>x()\n"
    "    let t: C tag = C\n"
    "    let t2: C tag = t.>x()";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_UniqueRefcap)
{
  const char* src =
    "class C\n"
    "  fun ref x() => None\n"

    "  fun apply() =>\n"
    "    let i: C iso = C\n"
    "    let i2: C iso = i.>x()\n"
    "    let t: C trn = C\n"
    "    let t2: C trn = t.>x()";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_UniqueEphRecoverCall)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref x() => None\n"

    "  fun apply() =>\n"
    "    let i: C iso = C.>x()\n"
    "    let t: C trn = C.trn_create().>x()";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_UniqueEphSubtypeMethodCap)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun tag x(c: C ref) => None\n"
    "  fun box y(c: C ref) => None\n"

    "  fun apply() =>\n"
    "    let r: C ref = C\n"
    "    let i: C iso = C.>x(r)\n"
    "    let t: C trn = C.trn_create().>y(r)";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_UniqueEphSameMethodCap)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun iso x() => None\n"
    "  fun trn y() => None\n"

    "  fun apply() =>\n"
    "    let i: C iso = C.>x()\n"
    "    let t: C trn = C.trn_create().>y()";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_UniqueEphNoRecoverCall)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref x(c: C ref) => None\n"

    "  fun apply() =>\n"
    "    let r: C ref = C\n"
    "    let i: C iso = C.>x(r)\n"
    "    let t: C trn = C.trn_create().>x(r)";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_OnLiteralUnused)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    1.>add(1)";

  TEST_ERRORS_2(src,
    "can't do method chaining on a literal number",
    "Cannot infer type of unused literal");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)3, e->line);
  EXPECT_EQ((size_t)6, e->pos);
}

TEST_F(ChainTest, Chain_OnLiteralWithExpectedType)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = 1.>add(1)";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnFloatLiteral)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: F64 = 1.5.>add(1)";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnLiteralUnaryOperator)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: I64 = 1.>neg()";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnLiteralComparisonOperator)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = 1.>eq(1)";

  TEST_ERRORS_2(src,
    "can't do method chaining on a literal number",
    "Cannot infer operand type");
}

TEST_F(ChainTest, Chain_OnLiteralTypedArgument)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    1.>add(U8(1))";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnLiteralInArgument)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    U8(1).>add(1.>add(1))";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");

  // The error must be on the inner chain, not the outer `U8(1).>` chain.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ((size_t)3, e->line);
  EXPECT_EQ((size_t)17, e->pos);
}

TEST_F(ChainTest, Chain_OnLiteralControlBlock)
{
  const char* src =
    "primitive P\n"
    "  fun apply(b: Bool) =>\n"
    "    let x: U8 = (if b then 1 else 2 end).>add(1)";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_OnLiteralTuple)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    (1, 2).>add(1)";

  TEST_ERRORS_2(src,
    "can't do method chaining on a literal number",
    "Cannot infer type of unused literal");
}

TEST_F(ChainTest, Chain_OnLiteralChained)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = 1.>add(1).>add(2)";

  TEST_ERRORS_2(src,
    "can't do method chaining on a literal number",
    "can't do method chaining on a literal number");

  // One error for each chain, not two for the same chain.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, e->next);
  EXPECT_EQ((size_t)18, e->pos);
  EXPECT_EQ((size_t)26, e->next->pos);
}

TEST_F(ChainTest, Chain_OnTypedNumber)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = U8(1).>add(1)";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_DotOnLiteral)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let y: U8 = U8(1).>add(1.add(1))\n"
    "    let z: U8 = 1.add(1)";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_OnLiteralNonOperator)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    1.>string()";

  TEST_ERRORS_1(src, "Cannot look up member string on a literal");
}

TEST_F(ChainTest, Chain_OnLiteralExpression)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: U8 = (1 + 2).>add(1)";

  TEST_ERRORS_1(src, "can't do method chaining on a literal number");
}

TEST_F(ChainTest, Chain_GenericBehaviourHasReceiverType)
{
  const char* src =
    "actor A\n"
    "  be b[T]() => None\n"

    "  fun tag apply() =>\n"
    "    let x: A = this.>b[U8]()\n"
    "    let y: A = this.>b[U8]().>b[U16]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    A()";

  DO(test_compile(src, "ir"));
}

// ponylang/ponyc#7013: an aliased receiver, such as `y` in `let y = x`,
// aliases as itself, so chaining keeps its type.
TEST_F(ChainTest, Chain_AliasedReceiver)
{
  const char* src =
    "class A\n"
    "  fun box f() => None\n"
    "  fun tag t() => None\n"
    "  fun iso h(): A iso^ => consume this\n"
    "type AT is A trn\n"
    "interface I\n"
    "  fun tag t()\n"
    "primitive P\n"
    "  fun a(x: A trn) =>\n"
    "    let y = x\n"
    "    let z: A box = y.>f()\n"
    "  fun b(x: A iso) =>\n"
    "    let y = x\n"
    "    let z: A tag = y.>t()\n"
    "  fun c[T: I #send](x: T) =>\n"
    "    let y = x\n"
    "    y.>t()\n"
    "  fun d(x: A iso) => (consume x).>h().>t()\n"
    "  fun e(x: AT) =>\n"
    "    let y = x\n"
    "    y.>f()\n";

  TEST_COMPILE(src);
}

// A box method on a trn receiver can be called without recovering it, and
// the chain gives the receiver, which is still a trn.
TEST_F(ChainTest, Chain_TrnBoxMethodNotRecovered)
{
  const char* src =
    "class A\n"
    "  fun box g(o: A ref) => None\n"
    "primitive P\n"
    "  fun a(x: A trn, r: A ref) =>\n"
    "    let z: A box = x.>g(r)\n";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_TrnBoxMethodNotRecoveredIsNotASecondTrn)
{
  const char* src =
    "class A\n"
    "  fun box g(o: A ref) => None\n"
    "primitive P\n"
    "  fun a(x: A trn, r: A ref) =>\n"
    "    let z: A trn = x.>g(r)\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_AliasedReceiverIsNotUnique)
{
  const char* src =
    "class A\n"
    "  fun tag t() => None\n"
    "  fun iso h(): A iso^ => consume this\n"
    "primitive P\n"
    "  fun d(x: A iso) =>\n"
    "    let z: A iso = (consume x).>h().>t()\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

// A member of an intersection can be iso or trn while another member allows
// the call without recovering it. The chain keeps the whole type.
TEST_F(ChainTest, Chain_IntersectionReceiverNotRecovered)
{
  const char* src =
    "class A\n"
    "  fun box g(o: A ref) => None\n"
    "  fun ref f(o: A ref) => None\n"
    "primitive P\n"
    "  fun a(x: (A iso & A box), r: A ref) =>\n"
    "    x.>g(r)\n"
    "  fun b(x: (A iso! & A ref), r: A ref) =>\n"
    "    let z: (A iso! & A ref) = x.>f(r)\n";

  TEST_COMPILE(src);
}

