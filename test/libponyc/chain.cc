#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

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

TEST_F(ChainTest, Chain_IsoTrnMethodIsNotMutable)
{
  // `keep` stores the receiver as a val, so nothing can change it afterwards.
  const char* src =
    "class C\n"
    "  var n: U64 = 0\n"
    "  new iso create() => None\n"
    "  fun trn keep(d: D ref) => d.c = consume this\n"
    "  fun ref set(n': U64) => n = n'\n"
    "class D\n"
    "  var c: (C val | None) = None\n"

    "  fun ref apply() =>\n"
    "    C.>keep(this).>set(1)";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

// `chained` copies the rules in design/PONY_LANGUAGE_DESIGN.md, "Chaining
// receivers (`.>`)".
TEST_F(ChainTest, Chain_UniqueReceiversFollowDesignRules)
{
  enum { ISO, TRN, REF, BOX, VAL, TAG, ISO_EPH, TRN_EPH, NOT_CALLABLE };
  const char* caps[] = {"iso", "trn", "ref", "box", "val", "tag"};

  // chained[no argument][trn^ receiver][method]. The first half is for an
  // argument that isn't safe to write into the receiver.
  const int chained[2][2][6] = {
    {
      {TAG, BOX, REF, BOX, VAL, ISO_EPH},
      {NOT_CALLABLE, BOX, REF, TRN_EPH, VAL, TRN_EPH}
    },
    {
      {TAG, BOX, ISO_EPH, ISO_EPH, VAL, ISO_EPH},
      {NOT_CALLABLE, BOX, TRN_EPH, TRN_EPH, VAL, TRN_EPH}
    }
  };

  struct { const char* params; const char* type; const char* expr; bool trn; }
    receivers[] =
  {
    {"", "K iso", "consume x", false},
    {"", "K trn", "consume x", true},
    {"", "Alias", "consume x", false},
    {"", "(K iso & I iso)", "consume x", false},
    {"", "(K iso | L iso)", "consume x", false},
    {"[A: K iso]", "A", "consume x", false},
    {"[A: K trn]", "A", "consume x", true},
    {"[A: K trn]", "iso->A", "consume x", false},
    {"[A: K iso]", "trn->A", "consume x", false},
    {"[A: K trn]", "trn->A", "consume x", true},
    {"[A: Any trn]", "A->K iso", "consume x", false},
    {"[A: Any trn]", "A->K trn", "consume x", true},
    {"[A: K trn]", "Cell[A] iso", "(consume x).item", false},
    {"[A: K trn]", "Cell[A] trn", "(consume x).item", true}
  };

  std::string methods;
  for(auto cap : caps)
  {
    methods += std::string("  fun ") + cap + " " + cap + "_m() => None\n";
    methods += std::string("  fun ") + cap + " " + cap +
      "_arg(z: Z ref) => None\n";
  }

  std::string prelude = "class Z\nclass K\n" + methods + "class L\n" + methods +
    "interface I\n" + methods + "type Alias is K iso\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n";

  std::string valid = prelude;
  std::string invalid = prelude;
  std::vector<std::string> rejected;
  int id = 0;

  auto add = [&](const char* params, const std::string& body, bool ok)
  {
    std::string test = std::string(params) + " " + body;
    (ok ? valid : invalid) += "class T" + std::to_string(id++) + test + "\n";

    if(!ok)
      rejected.push_back(test);
  };

  for(auto& r : receivers)
  {
    for(int m = 0; m < 12; m++)
    {
      bool no_arg = m >= 6;
      int cap = chained[no_arg ? 1 : 0][r.trn ? 1 : 0][m % 6];
      std::string fun = std::string("fun f(x: ") + r.type + ", z: Z ref) => ";
      std::string chain = std::string("(") + r.expr + ").>" + caps[m % 6] +
        (no_arg ? "_m()" : "_arg(z)");

      if(cap == NOT_CALLABLE)
      {
        add(r.params, fun + chain, false);
        continue;
      }

      bool is_eph = (cap == ISO_EPH) || (cap == TRN_EPH);

      for(int to = ISO; to <= TAG; to++)
      {
        bool converts = is_eph ? ((cap == ISO_EPH) || (to != ISO)) :
          ((to == TAG) || (to == cap) || ((to == BOX) && (cap != TAG)));

        std::string t = std::string(" ") + caps[to];
        add(r.params, fun + "let y: (K" + t + " | L" + t + " | I" + t + ") = " +
          chain, converts);
        add(r.params, fun + chain + "." + caps[to] + "_m()", converts);
      }
    }
  }

  TEST_COMPILE(valid.c_str());
  DO(test_error(invalid.c_str(), "expr"));

  // Each case is on its own line, after the prelude.
  errormsg_t* e = errors_get_first(opt.check.errors);
  size_t line = 1;

  for(char c : prelude)
    line += (c == '\n') ? 1 : 0;

  for(auto& test : rejected)
  {
    ASSERT_NE((void*)NULL, e) << test;
    ASSERT_EQ(line++, e->line) << test;
    e = e->next;
  }

  ASSERT_EQ((void*)NULL, e);
}

TEST_F(ChainTest, Chain_UnionMembersChainSeparately)
{
  // A box method weakens the iso^ member and keeps the trn^ member.
  const char* prelude =
    "class C\n"
    "  fun box b(c: C ref) => None\n"
    "class D\n"
    "  fun box b(c: C ref) => None\n"
    "class T\n";

  std::string good = std::string(prelude) +
    "  fun f(x: (C iso | D trn), c: C ref): (C box | D trn) =>\n"
    "    (consume x).>b(c)";
  TEST_COMPILE(good.c_str());

  std::string bad = std::string(prelude) +
    "  fun f(x: (C iso | D trn), c: C ref): (C ref | D trn) =>\n"
    "    (consume x).>b(c)";
  TEST_ERRORS_1(bad.c_str(), "function body isn't the result type");
}

TEST_F(ChainTest, Chain_WeakenedCapLeavesIftype)
{
  const char* src =
    "class C\n"
    "  fun iso i() => None\n"
    "  fun trn t() => None\n"
    "class T\n"
    "  fun iso_method[A: C iso, B: C #any](x: A): (C tag | None) =>\n"
    "    let y = iftype A <: B then (consume x).>i() else None end\n"
    "    y\n"
    "  fun trn_method[A: C trn, B: C #any](x: A): (C box | None) =>\n"
    "    let y = iftype A <: B then (consume x).>t() else None end\n"
    "    y\n";

  TEST_COMPILE(src);
}

TEST_F(ChainTest, Chain_WeakenedCapLeavesIftypeIsNotTypeParamAlias)
{
  // Outside the iftype, B can be any capability, so B! can be a ref. The chain
  // made the value a tag or a box.
  const char* src =
    "class C\n"
    "  fun iso i() => None\n"
    "  fun trn t() => None\n"
    "class T\n"
    "  fun iso_method[A: C iso, B: C #any](x: A): (B! | None) =>\n"
    "    let y = iftype A <: B then (consume x).>i() else None end\n"
    "    y\n"
    "  fun trn_method[A: C trn, B: C #any](x: A): (B! | None) =>\n"
    "    let y = iftype A <: B then (consume x).>t() else None end\n"
    "    y\n";

  TEST_ERRORS_2(src,
    "function body isn't the result type",
    "function body isn't the result type");
}

TEST_F(ChainTest, Chain_WeakenedTypeParamCaptured)
{
  const char* src =
    "class C\n"
    "  fun iso i() => None\n"
    "  fun trn t() => None\n"
    "  fun box b() => None\n"
    "  fun tag g() => None\n"
    "class T\n"
    "  fun f[A: C iso](x: A) => {()(y = (consume x).>i()) => y.g() }\n"
    "  fun g[A: C trn](x: A) => {()(y = (consume x).>t()) => y.b() }\n";

  TEST_COMPILE(src);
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

// A .> chain discards the chained method's result, so the result doesn't
// have to be safe to extract from a unique receiver, even when the chain's own
// value is used. See #7944.
TEST_F(ChainTest, Chain_UniqueRefcapNonSendableResultUsed)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  fun ref f(): String ref => s\n"
    "  fun box g(): this->String ref => s\n"
    "  fun ref fa(a: String val): String ref => s\n"
    "  fun ref q[A](): String ref => s\n"
    "  fun ref qa[A](a: A): String ref => s\n"
    "  fun tag t() => None\n"
    "primitive P\n"
    "  fun take(c: C tag) => None\n"
    "  fun take_box(c: C box) => None\n"
    "  fun apply() =>\n"
    "    let i: C iso = C\n"
    "    i.>f().>f()\n"
    "    let i2: C tag = i.>f()\n"
    "    let i3: C tag = i.>g()\n"
    "    let i4: C tag = i.>f().>f()\n"
    "    let i5: C tag = i.>f().>t()\n"
    "    let i6: C tag = i.>fa(\"x\")\n"
    "    let i7: C tag = i.>q[U8]()\n"
    "    let i8: C tag = i.>qa(U8(1))\n"
    "    take(i.>f())\n"
    "    let t: C trn = C\n"
    "    let t2: C box = t.>f()\n"
    "    let t3: C box = t.>f().>f()\n"
    "    let t4: C box = t.>fa(\"x\")\n"
    "    take_box(t.>f())";

  TEST_COMPILE(src);
}

// The chain has the receiver's type, so its value can't be a ref alias of a
// unique receiver.
TEST_F(ChainTest, Chain_UniqueRefcapNonSendableResultUsedIsNotRef)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  fun ref f(): String ref => s\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: C iso = C\n"
    "    let i2: C ref = i.>f()\n"
    "    let t: C trn = C\n"
    "    let t2: C ref = t.>f()";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

// The arguments of a chained call still have to be safe to write into a
// unique receiver.
TEST_F(ChainTest, Chain_UniqueRefcapNonSendableResultUnsafeArg)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  fun ref fa(a: String ref): String ref => s\n"
    "primitive P\n"
    "  fun apply(r: String ref) =>\n"
    "    let i: C iso = C\n"
    "    let i2: C tag = i.>fa(r)\n"
    "    let t: C trn = C\n"
    "    let t2: C box = t.>fa(r)";

  TEST_ERRORS_2(src,
    "receiver type is not a subtype of target type",
    "receiver type is not a subtype of target type");
}

// An ephemeral receiver stays unique through a chain whose method returns a
// non-sendable type. See #7944.
TEST_F(ChainTest, Chain_UniqueEphNonSendableResultUsed)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref f(): String ref => s\n"
    "  fun box g(): this->String ref => s\n"
    "  fun ref fa(a: String val): String ref => s\n"
    "class D\n"
    "  var s: String ref = String\n"
    "  fun ref f(): String ref => s\n"
    "primitive P\n"
    "  fun take(c: C iso) => None\n"
    "  fun apply() =>\n"
    "    let i: C iso = C.>f()\n"
    "    let i2: C iso = C.>g()\n"
    "    let i3: C iso = C.>f().>f()\n"
    "    take(C.>f())\n"
    "    let t: C trn = C.trn_create().>f()\n"
    "    let t2: C trn = C.trn_create().>f().>f()\n"
    "    let i4: C iso = C.>fa(\"x\")\n"
    "    let t3: C trn = C.trn_create().>fa(\"x\")\n"
    "  fun tp[T: C iso](x: T) =>\n"
    "    let y: T = (consume x).>f()\n"
    "  fun tpa[T: C iso](x: T) =>\n"
    "    let y: T = (consume x).>fa(\"x\")\n"
    "  fun tpt[T: C trn](x: T) =>\n"
    "    let y: T = (consume x).>f()\n"
    "  fun u(x: (C iso | D iso)) =>\n"
    "    let y: (C iso | D iso) = (consume x).>f()\n"
    "  fun ut(x: (C trn | D trn)) =>\n"
    "    let y: (C trn | D trn) = (consume x).>f()";

  TEST_COMPILE(src);
}

// Pony infers the unique type for a binding of a chain on an ephemeral receiver
// whose method returns a non-sendable type, so code can't use the value as ref.
TEST_F(ChainTest, Chain_UniqueEphNonSendableResultInferredIsNotRef)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref f(): String ref => s\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let i = C.>f()\n"
    "    let r: C ref = i\n"
    "    let t = C.trn_create().>f()\n"
    "    let r2: C ref = t";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

TEST_F(ChainTest, Chain_UniqueEphNonSendableResultInferredIsUnique)
{
  const char* src =
    "class C\n"
    "  var s: String ref = String\n"
    "  new iso create() => None\n"
    "  new trn trn_create() => None\n"
    "  fun ref f(): String ref => s\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let i = C.>f()\n"
    "    let i2: C iso = consume i\n"
    "    let t = C.trn_create().>f()\n"
    "    let t2: C trn = consume t";

  TEST_COMPILE(src);
}

// The call compiles when an argument is safe to write into one member of an
// intersection receiver, but the chain stays unique only when the argument is
// safe to write into every member. See #7981.
TEST_F(ChainTest, Chain_IntersectionEphArgSafeForOneMemberIsNotUnique)
{
  const char* src =
    "class H\n"
    "class A\n"
    "  var s: String ref = String\n"
    "  var h: (H trn | H ref | None) = None\n"
    "  fun ref keep(o: H trn) => h = consume o\n"
    "  fun ref keep2(v: String val, o: H trn) => h = consume o\n"
    "  fun ref keep_r(o: H trn): String ref => h = consume o; s\n"
    "  fun ref keep_ref(o: H ref) => h = o\n"
    "class B\n"
    "  var h: (H trn | None) = None\n"
    "  fun ref keep(o: H trn) => h = consume o\n"
    "type AI is (A iso^ & A trn^)\n"
    "primitive P\n"
    "  fun mk(): (A iso^ & A trn^) => recover iso A end\n"
    "  fun mk_rev(): (A trn^ & A iso^) => recover iso A end\n"
    "  fun mk_ref(): (A iso^ & A ref^) => recover iso A end\n"
    "  fun mk_alias(): AI => recover iso A end\n"
    "  fun mk_union(): ((A iso^ & A trn^) | B trn^) => recover iso A end\n"
    "  fun mk_trn_ref(): (A trn^ & A ref^) => recover trn A end\n"
    "  fun apply(t: H trn, t2: H trn, t3: H trn, t4: H trn, t5: H trn,\n"
    "    t6: H trn, r: H ref)\n"
    "  =>\n"
    "    let a: A iso = mk().>keep(consume t)\n"
    // The method's String ref result is discarded, so the call is recovered,
    // and the chain still can't keep iso^.
    "    let b: A iso = mk().>keep_r(consume t2)\n"
    "    let c: A iso = mk_ref().>keep_ref(r)\n"
    "    let d: A iso = mk_rev().>keep(consume t3)\n"
    "    let e: A iso = mk().>keep2(\"x\", consume t4)\n"
    "    let f: A iso = mk_alias().>keep(consume t5)\n"
    "    let g: (A iso | B trn) = mk_union().>keep(consume t6)\n"
    "    let h: A trn = mk_trn_ref().>keep_ref(r)";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    "right side must be a subtype of left side",
    NULL};
  DO(test_expected_errors(src, "expr", errs));

  // One error for each binding, a through h, on lines 23 to 30.
  errormsg_t* e = errors_get_first(opt.check.errors);

  for(size_t line = 23; line <= 30; line++)
  {
    ASSERT_NE((void*)NULL, e);
    EXPECT_EQ(line, e->line);
    e = e->next;
  }
}

TEST_F(ChainTest, Chain_IntersectionEphArgSafeForEveryMemberIsUnique)
{
  const char* src =
    "class A\n"
    "  var s: String ref = String\n"
    "  fun ref put(v: String val): String ref => s\n"
    "  fun ref put2(v: String val, w: String val): String ref => s\n"
    "class B\n"
    "  var s: String ref = String\n"
    "  fun ref put(v: String val): String ref => s\n"
    "type AI is (A iso^ & A trn^)\n"
    "primitive P\n"
    "  fun mk(): (A iso^ & A trn^) => recover iso A end\n"
    "  fun mk_alias(): AI => recover iso A end\n"
    "  fun mk_union(): ((A iso^ & A trn^) | B trn^) => recover iso A end\n"
    "  fun mk_rev(): (A trn^ & A iso^) => recover iso A end\n"
    "  fun mk_trn_ref(): (A trn^ & A ref^) => recover trn A end\n"
    "  fun apply() =>\n"
    "    let a: A iso = mk().>put(\"x\")\n"
    "    let b: A iso = mk_alias().>put(\"x\")\n"
    "    let c: (A iso | B trn) = mk_union().>put(\"x\")\n"
    "    let d: A iso = mk_rev().>put(\"x\")\n"
    "    let e: A iso = mk().>put2(\"x\", \"y\")\n"
    "    let f: A trn = mk_trn_ref().>put(\"x\")";

  TEST_COMPILE(src);
}

// An intersection whose members share one capability, as the language design
// requires, keeps its uniqueness through a chain with safe arguments.
TEST_F(ChainTest, Chain_IntersectionSameCapEphStaysUnique)
{
  const char* src =
    "trait T1\n"
    "  fun ref put(v: String val): String ref\n"
    "trait T2\n"
    "  fun ref put(v: String val): String ref\n"
    "class A is (T1 & T2)\n"
    "  var s: String ref = String\n"
    "  fun ref put(v: String val): String ref => s\n"
    "primitive P\n"
    "  fun mk(): (T1 iso^ & T2 iso^) => recover iso A end\n"
    "  fun mk_trn(): (T1 trn^ & T2 trn^) => recover trn A end\n"
    "  fun apply() =>\n"
    "    let a: T1 iso = mk().>put(\"x\")\n"
    "    let b: T1 trn = mk_trn().>put(\"x\")\n"
    "    let c = mk().>put(\"x\")\n"
    "    let d: (T1 iso & T2 iso) = consume c";

  TEST_COMPILE(src);
}
