#include <gtest/gtest.h>
#include <platform.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <type/typealias.h>

#include "util.h"

// The types in the signature of a method of a union or an intersection come
// from all of its members. W and H are equivalent, but the parameters of their
// methods have swapped names. So a call that passes `w` by name is an error if
// the type of its receiver has both W and H, in either order.

static const char* const disagree = "can't pass 'w' by name, the 'area' "
  "methods of";
static const char* const no_type = "return types that can't be combined into "
  "one type";
static const char* const too_many_types =
  "return types that have too many combinations to check";
static const char* const undecided = "return types, but ponyc can't tell "
  "whether those types can be combined into one type";
// An argument that takes its type from the parameter can't get one.
static const char* const no_context = "can't get a type for this argument";

static const char* const no_call = "with this argument: the 'f' methods take "
  "types for parameter 1 that can't be combined into one type";

static const char* const prelude =
  "use @g[None](...)\n"
  "interface val W\n"
  "  fun area(w: U8, h: U8): U8\n"
  "interface val H\n"
  "  fun area(h: U8, w: U8): U8\n"
  "primitive P is (W & H)\n"
  "  fun area(x: U8, y: U8): U8 => x\n";

class JoinedSignatureTest : public PassTest
{
protected:
  static std::string with(std::string text, const char* name,
    const std::string& value)
  {
    for(size_t i = 0; (i = text.find(name, i)) != std::string::npos;
      i += value.length())
      text.replace(i, strlen(name), value);

    return text;
  }

  // Compile `src` and check that its first error has `error` in it, or that
  // there is none if `error` is NULL.
  void check(const std::string& src, const char* error)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
      return;
    }

    DO(test_error(src.c_str(), "expr"));
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    ASSERT_NE((void*)NULL, strstr(e->msg, error)) << e->msg;
  }

  // Check `body` with a parameter `x` of each of `types`.
  void check_types(const std::string& decls,
    std::initializer_list<const char*> types, const char* body,
    const char* error)
  {
    for(const char* type : types)
      check(std::string(prelude) + decls + "primitive Q\n"
        "  fun q(x: " + type + ") =>\n    " + body + "\n", error);
  }

  // A and B are interfaces with the method `method`, where $T is W in one and H
  // in the other. `body` is the body of a method that has a parameter `x`, of
  // the union or the intersection of A and B, in both orders.
  void check_members(const std::string& decls, const std::string& method,
    const char* body, const char* error, const char* op)
  {
    for(int order = 0; order < 2; order++)
    {
      check(std::string(prelude) + decls +
        "interface val A\n  " + with(method, "$T", "W") + "\n"
        "interface val B\n  " + with(method, "$T", "H") + "\n"
        "primitive Q\n"
        "  fun q(x: " + (order ? "(B " : "(A ") + op + (order ? " A)" : " B)") +
        ") =>\n    " + body + "\n", error);
    }
  }
};

// Passes `w` by name.
#define BY_NAME ".area(where w = 1, h = 2)"

struct joined_case_t
{
  const char* method;
  const char* body;
};


TEST_F(JoinedSignatureTest, ResultHasTheTypesOfAllMembers)
{
  static const joined_case_t cases[] =
  {
    {"fun f(): $T", "x.f().area(where w = 1, h = 2)"},
    // In a tuple, by position and in a destructuring assignment.
    {"fun f(): (U8, $T)", "x.f()._2.area(where w = 1, h = 2)"},
    {"fun f(): (U8, $T)",
      "(let n, let y) = x.f()\n    y.area(where w = 1, h = 2)"},
    {"fun f(): (U8, (U8, $T))", "x.f()._2._2.area(where w = 1, h = 2)"},
    {"fun f(): TU[$T]", "x.f()._2.area(where w = 1, h = 2)"},
    {"fun f(): TV[$T]",
      "(let n, let y) = x.f()\n    y.area(where w = 1, h = 2)"},
    // Sugar for calls, and a partial application.
    {"fun apply(): $T", "x().area(where w = 1, h = 2)"},
    {"fun f(): $T", "(x~f())().area(where w = 1, h = 2)"},
    // Generic methods, whose type parameters have the same name in both.
    {"fun f[Z: Any val](z: Z): $T", "x.f[U8](1).area(where w = 1, h = 2)"},
    // A method that can raise an error.
    {"fun f(): $T ?", "try x.f()?.area(where w = 1, h = 2) end"}
  };

  const char* decls =
    "type TU[X: Any val] is (U8, X)\n"
    "type TV[X: Any val] is ((U8, X) | (U16, X))\n";

  for(const auto& c : cases)
  {
    DO(check_members(decls, c.method, c.body, disagree, "|"));
    DO(check_members(decls, c.method, c.body, disagree, "&"));
  }
}

// One method also takes a U16, so the other one's signature includes it.
TEST_F(JoinedSignatureTest, OneSignatureIsASubtypeOfTheOther)
{
  DO(check_types(
    "interface val A\n"
    "  fun f(n: (U8 | U16)): W\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(n: U8): H\n"
    "  fun b()\n",
    {"(A | B)", "(B | A)", "(A & B)", "(B & A)"}, "x.f(U8(1))" BY_NAME,
    disagree));
}

// In the interfaces that A and B return, w is the first parameter. In E's, it's
// the second.
TEST_F(JoinedSignatureTest, ThreeMembers)
{
  DO(check_types(
    "interface val V\n"
    "  fun area(w: U8, z: U8): U8\n"
    "interface val A\n"
    "  fun f(): W\n"
    "interface val B\n"
    "  fun f(): V\n"
    "interface val E\n"
    "  fun f(): H\n",
    {"((A & B) | E)", "(E | (A & B))", "((B & A) | E)", "(A | B | E)",
    "(A | E | B)", "(B | A | E)", "(B | E | A)", "(E | A | B)", "(E | B | A)",
    "(A & B & E)", "(A & E & B)", "(B & A & E)", "(B & E & A)", "(E & A & B)",
    "(E & B & A)"}, "x.f()" BY_NAME, disagree));
}

// The first tuple is a subtype of the second one, so only the second one counts
// in a union, and only the first one in an intersection.
TEST_F(JoinedSignatureTest, TuplesThatAreNotEquivalentAreNotJoined)
{
  const char* decls =
    "interface val A\n"
    "  fun f(): (U8, W)\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(): ((U8 | None), H)\n"
    "  fun b()\n";

  DO(check_types(decls, {"(A | B)", "(B | A)", "(A & B)", "(B & A)"},
    "x.f()._2" BY_NAME, NULL));
}

TEST_F(JoinedSignatureTest, CallsThatPassByPositionStillCompile)
{
  static const joined_case_t cases[] =
  {
    {"fun f(): $T", "x.f().area(1, 2)"},
    {"fun f(): $T", "let y: W = x.f()\n    y.area(where w = 1, h = 2)"},
    {"fun f(): $T", "let y: H = x.f()\n    y.area(where w = 1, h = 2)"},
    {"fun f(): (U8, $T)", "x.f()._1 + x.f()._2.area(1, 2)"},
    {"fun f(): (U8, $T)", "let y: (U8, W) = x.f()"},
    {"fun f(): ($T | None)",
      "match x.f() | None => 0 | let y: W => y.area(where w = 1, h = 2) end"},
    {"fun f(): ((U8, $T) | None)",
      "match x.f() | None => 0 | (let n: U8, let y: H) => n end"},
    {"fun f(t: ({($T): U8} val | None)): U8",
      "x.f(None) + x.f({(t) => t.area(1, 2) })"},
    {"fun f(t: $T): $T", "x.f(P).area(1, 2)"},
    {"fun f(t: {($T): U8} val): U8", "x.f({(t) => t.area(1, 2) })"},
    {"fun f(t: $T = P): U8", "x.f() + x.f(P)"},
    {"fun f[Z: Any val](z: Z): (Z, $T)", "x.f[U8](1)._1 + x.f(U8(1))._1"}
  };

  for(const auto& c : cases)
  {
    DO(check_members("", c.method, c.body, NULL, "|"));
    DO(check_members("", c.method, c.body, NULL, "&"));
  }
}

TEST_F(JoinedSignatureTest, LambdaArgumentGetsTheTypesOfAllMembers)
{
  static const joined_case_t cases[] =
  {
    {"fun f(t: {($T): U8} val): U8",
      "x.f({(t) => t.area(where w = 1, h = 2) })"},
    {"fun f(t: {((U8, $T)): U8} val): U8",
      "x.f({(t) => t._2.area(where w = 1, h = 2) })"},
    {"fun f(t: ({($T): U8} val | None)): U8",
      "x.f({(t) => t.area(where w = 1, h = 2) })"},
    {"fun f(n: U8, t: ({($T): U8} val | None) = None): U8",
      "x.f(1 where t = {(t) => t.area(where w = 1, h = 2) })"}
  };

  for(const auto& c : cases)
  {
    DO(check_members("", c.method, c.body, disagree, "|"));
    DO(check_members("", c.method, c.body, disagree, "&"));
  }
}

// No type joins the parameter types of the two methods here. So the lambda
// can't get its types from both.
TEST_F(JoinedSignatureTest, LambdaArgumentCantGetTypesThatCantBeCombined)
{
  static const joined_case_t cases[] =
  {
    {"fun f(t: Array[{($T): U8} val]): U8", "x.f([{(t) => t.area(1, 2) }])"},
    {"fun f(t: Array[{($T): U8} val]): U8",
      "x.f(where t = [{(t) => t.area(1, 2) }])"},
    {"fun f(t: Array[{($T): U8} val]): U8", "x~f([{(t) => t.area(1, 2) }])"},
    {"fun f(t: @{($T): U8}): U8", "x.f(@{(t) => t.area(1, 2) })"}
  };

  for(const auto& c : cases)
    DO(check_members("", c.method, c.body, no_context, "|"));

  DO(check_members("", "fun f(n: U8, t: Array[{($T): U8} val]): U8",
    "x.f(where n = 1, t = [{(t) => t.area(1, 2) }])",
    "types for parameter 2 that can't be combined into one type", "|"));
  DO(check_members("", cases[3].method, cases[3].body, no_call, "&"));

  // The array and the lambda have all their types. Then only the lambda does.
  DO(check_members("", cases[0].method,
    "x.f([as {(W): U8} val: {box(t: W): U8 => 1 } val])", NULL, "|"));
  DO(check_members("", cases[0].method, "x.f([{(t: W): U8 => 1 }])",
    no_context, "|"));
  DO(check_members("", cases[3].method, "x.f(@{(t: W): U8 => 1 })", NULL,
    "|"));

  // The lambda is for two methods.
  DO(check_members("struct S[X: Any val]\n  new create() => None\n",
    "fun apply(t: (U8, S[$T])): U8",
    "let l: ({(S[W]): U8} val | {(S[H]): U8} val) = {(t) => 1 }",
    "a lambda parameter must specify a type or be inferable from context",
    "|"));

  // Its parameter can be either tuple.
  DO(check_members("struct S[X: Any val]\n  new create() => None\n",
    "fun apply(t: (U8, S[$T])): U8",
    "let l: ({((U8, S[W])): U8} val | {((U8, S[H])): U8} val) = {(t) => 1 }",
    NULL, "|"));
}

// An argument that takes its type from the parameters of a union's methods
// needs a type that is valid for all of them.
TEST_F(JoinedSignatureTest, ArgumentTakesItsTypeFromAllMembersOfAUnion)
{
  const std::string decls =
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "class C\n"
    "  fun i1() => None\n"
    "class val K\n"
    "  new val create() => None\n"
    "  fun num(n: U8): U8 => n\n"
    "  fun run(w: W): U8 => 1\n";

  static const struct { const char* a; const char* b; const char* arg;
    const char* error; } cases[] =
  {
    {"Array[S[W]] val", "Array[S[H]] val", "[]", no_context},
    {"Array[S[W]] val", "Array[S[H]] val", "(0; [])", no_context},
    {"Array[S[W]] val", "Array[S[H]] val", "if true then [] else [] end",
      no_context},
    {"Array[S[W]] val", "Array[S[H]] val", "recover [] end", no_context},
    {"Array[W] val", "Array[H] val", "[P]", no_context},
    {"Array[U8] ref", "Array[U8] val", "[1; 2]", no_context},
    {"Array[{(W): U8} val] val", "Array[{(H): U8} val] val",
      "[{(w: W): U8 => 1}]", no_context},
    // The conflict is in another part of the union.
    {"(U8 | Array[W] val)", "(U8 | Array[H] val)", "1", no_context},
    {"(U8 | Array[W] val)", "(U8 | Array[H] val)", "(-1) + 3", no_context},
    {"({(U8): U8} val | Array[W] val)", "({(U8): U8} val | Array[H] val)",
      "{(n) => n}", no_context},
    {"({(U8): U8} val | Array[W] val)", "({(U8): U8} val | Array[H] val)",
      "K~num()", no_context},
    {"(Array[W] | Array[H])", "Array[W]", "[]", no_context},
    // These have a type of their own.
    {"Array[W] val", "Array[H] val", "[as W: P]", NULL},
    {"Array[W] val", "Array[H] val", "recover val Array[W] end", NULL},
    {"(U8 | Array[W] val)", "(U8 | Array[H] val)", "U8(1)", NULL},
    {"(U8 | Array[W] val)", "(U8 | Array[H] val)", "1 + U8(2)", NULL},
    {"Array[U8] ref", "Array[U8] val", "recover Array[U8] end", NULL},
    {"({(U8): U8} val | Array[W] val)", "({(U8): U8} val | Array[H] val)",
      "{box(n: U8): U8 => n} val", NULL},
    // The types join.
    {"{(W): U8} val", "{(H): U8} val", "{(w: W): U8 => 1}", NULL},
    {"{(W): U8} val", "{(H): U8} val", "K~run()", NULL},
    // An Array[U8] ref is both.
    {"Seq[U8] ref", "Array[U8] box", "[1; 2]", NULL},
    {"(Seq[U8] ref | None)", "(Array[U8] box | U8)", "[]", NULL},
    // A value that is both types of a branch has the narrower capability.
    {"({(U8): U8} val | Seq[U8] box)", "({(U8): U8} val | Array[U8] tag)",
      "[1]", NULL},
    {"({(U8): U8} val | I1 box)", "({(U8): U8} val | None)", "{(n) => n}",
      NULL},
    {"({(U8): U8} val | I1 box)", "({(U8): U8} val | I2 box)", "{(n) => n}",
      NULL},
    {"({(U8): U8} val | I1 box)", "({(U8): U8} val | C tag)", "K~num()", NULL},
    // No value is in the other branch.
    {"(U8 | C ref)", "(U8 | C val)", "1", NULL},
    {"(Array[U8] val | C ref)", "(Array[U8] val | C val)", "[1; 2]", NULL},
    {"({(U8): U8} val | C ref)", "({(U8): U8} val | C val)", "K~num()", NULL},
    {"({(U8): U8} val | C ref)", "({(U8): U8} val | C val)", "{(n) => n}",
      NULL},
    {"({(U8): U8} val | (C ref, U8))", "({(U8): U8} val | (C val, U8))",
      "{(n) => n}", NULL}
  };

  for(const auto& c : cases)
  {
    std::string all = decls +
      "interface val A\n"
      "  fun f(p: " + c.a + ")\n"
      "  fun g(n: U8, p: " + c.a + ")\n"
      "  fun apply(p: " + c.a + ")\n"
      "  fun a()\n"
      "interface val B\n"
      "  fun f(p: " + c.b + ")\n"
      "  fun g(n: U8, p: " + c.b + ")\n"
      "  fun apply(p: " + c.b + ")\n"
      "  fun b()\n";

    for(const char* call : {"x.f($)", "x.g(where p = $, n = 1)", "x($)",
      "x~g(1, $)"})
    {
      // A partial application on a union can't store a recovered array.
      if((c.error == NULL) && (strstr(call, "~") != NULL) &&
        (strstr(c.arg, "[") != NULL))
        continue;

      DO(check_types(all, {"(A | B)", "(B | A)"},
        with(call, "$", c.arg).c_str(), c.error));
    }
  }
}

// The type arguments of a call can be inferred from the arguments. That doesn't
// change which types the other arguments can get.
TEST_F(JoinedSignatureTest, ArgumentOfAGenericMethodTakesItsTypeFromAllMembers)
{
  static const struct { const char* a; const char* b; const char* arg;
    const char* error; } cases[] =
  {
    {"Array[{(W): U8} val] val", "Array[{(H): U8} val] val",
      "[{(t) => t.area(where w = 1, h = 2)}]", no_context},
    {"Array[S[W]] val", "Array[S[H]] val", "[]", no_context},
    {"({(U8): U8} val | Array[W] val)", "({(U8): U8} val | Array[H] val)",
      "{(n) => n}", no_context},
    {"({(U8): U8} val | Array[W] val)", "({(U8): U8} val | Array[H] val)",
      "K~num()", no_context},
    {"(U8 | Array[W] val)", "(U8 | Array[H] val)", "1", no_context},
    // The types are the same if X is a U8.
    {"({(U8): U8} val | Array[X] val)", "({(U8): U8} val | Array[U8] val)",
      "{(n) => n}", NULL},
    {"({(U8): U8} val | C ref)", "({(U8): U8} val | C val)", "{(n) => n}",
      NULL}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(
      "struct S[X: Any val]\n"
      "  new create() => None\n"
      "class C\n"
      "class val K\n"
      "  new val create() => None\n"
      "  fun num(n: U8): U8 => n\n"
      "interface val A\n"
      "  fun f[X: Any val](q: X, p: ") + c.a + ")\n"
      "  fun a()\n"
      "interface val B\n"
      "  fun f[X: Any val](q: X, p: " + c.b + ")\n"
      "  fun b()\n";

    for(const char* call : {"x.f(U8(1), $)", "x.f[U8](1, $)",
      "x.f(where p = $, q = U8(1))"})
      DO(check_types(decls, {"(A | B)", "(B | A)"},
        with(call, "$", c.arg).c_str(), c.error));
  }
}

// The parts of these arguments that get no type don't give more errors.
TEST_F(JoinedSignatureTest, ArgumentWithoutATypeGivesOneError)
{
  static const struct { const char* a; const char* b; const char* body;
    const char* advice; } cases[] =
  {
    {"(U8, Array[W] val)", "(U8, Array[H] val)", "x.f((1, []))",
      "write the type of the elements"},
    {"Array[W] val", "Array[H] val", "x.f([P])",
      "write the type of the elements"},
    {"{()} ref", "{()} val", "x.f({() => None})",
      "write all types and capabilities of the lambda"},
    {"({(U8): U8} val | Array[W])", "({(U8): U8} val | Array[H])",
      "x.f(K~num())", "assign the partial application to a variable"},
    {"(U8 | Array[W])", "(U8 | Array[H])", "x.f(1)",
      "give the argument a type of its own"},
    {"Array[W] val", "Array[H] val", "x.>f([])",
      "write the type of the elements"},
    {"Array[W] val", "Array[H] val", "x(0) = []",
      "write the type of the elements"}
  };

  for(const auto& c : cases)
  {
    for(const char* type : {"(A | B)", "(B | A)"})
    {
      std::string src = std::string(prelude) +
        "class val K\n"
        "  new val create() => None\n"
        "  fun num(n: U8): U8 => n\n"
        "interface val A\n"
        "  fun f(p: " + c.a + ")\n"
        "  fun update(i: U8, value: " + c.a + ")\n"
        "  fun a()\n"
        "interface val B\n"
        "  fun f(p: " + c.b + ")\n"
        "  fun update(i: U8, value: " + c.b + ")\n"
        "  fun b()\n"
        "primitive Q\n"
        "  fun q(x: " + type + ") =>\n"
        "    " + c.body + "\n";
      DO(check(src, no_context));
      ASSERT_EQ((size_t)1, errors_get_count(opt.check.errors)) << src;
      bool found = false;

      for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
        e = e->frame)
        found = found || (strstr(e->msg, c.advice) != NULL);

      ASSERT_TRUE(found) << src;
    }
  }
}

// The type for an array has to be one that `Array` can be looked up from.
TEST_F(JoinedSignatureTest, ArrayGetsAnInterfaceFromAllMembers)
{
  const char* decls =
    "interface val A\n"
    "  fun f(p: (Seq[U8] ref | None))\n"
    "  fun g(p: (Seq[{(U8): U8} val] ref | None))\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(p: (Seq[U8] ref | U8))\n"
    "  fun g(p: (Seq[{(U8): U8} val] ref | String))\n"
    "  fun b()\n";

  for(const char* body : {"x.f([1; 2])", "x.f([])", "x.f([U8(1)])",
    "x.g([{(n) => n}])"})
    DO(check_types(decls, {"(A | B)", "(B | A)"}, body, NULL));
}

// Two of these types can conflict in a part that the third one doesn't have.
TEST_F(JoinedSignatureTest, ThirdMemberDecidesTheTypeOfAnArgument)
{
  const char* decls =
    "interface val A\n"
    "  fun f(p: ({(U8): U8} val | Array[W] val))\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(p: ({(U8): U8} val | Array[H] val))\n"
    "  fun b()\n"
    "interface val D\n"
    "  fun f(p: ({(U8): U8} val | None))\n"
    "  fun d()\n";

  DO(check_types(decls, {"(A | B | D)", "(A | D | B)", "(B | A | D)",
    "(B | D | A)", "(D | A | B)", "(D | B | A)"}, "x.f({(n) => n})", NULL));
}

// The first two types have an intersection that is enough for the third one.
// But no member alone takes less than the third one, so all three count.
TEST_F(JoinedSignatureTest, ThirdMemberAddsAConflictForAnArgument)
{
  static const struct { const char* a; const char* b; const char* d;
    const char* arg; } cases[] =
  {
    {"(Array[H] val | None)", "(Array[H] val | U8)", "(Array[W] val | U16)",
      "[]"},
    {"(Array[H] val | None)", "(Array[H] val | U8)", "(Array[W] val | U16)",
      "[P]"},
    {"((U8, Array[H] val) | (U8, W))", "(Array[H] val | (U8, Array[H] val))",
      "((U8, Array[W] val) | U16)", "(1, [])"}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(
      "interface val A\n"
      "  fun f(p: ") + c.a + ")\n  fun a()\n"
      "interface val B\n"
      "  fun f(p: " + c.b + ")\n  fun b()\n"
      "interface val D\n"
      "  fun f(p: " + c.d + ")\n  fun d()\n";
    DO(check_types(decls, {"(A | B | D)", "(A | D | B)", "(B | A | D)",
      "(B | D | A)", "(D | A | B)", "(D | B | A)"},
      with("x.f($)", "$", c.arg).c_str(), no_context));
  }
}

// The union can be the constraint of a type parameter, or have an intersection
// as a member.
TEST_F(JoinedSignatureTest, ArgumentOnATypeThatLeadsToAUnion)
{
  const std::string decls =
    "interface val A\n"
    "  fun f(p: Array[W] val)\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(p: Array[H] val)\n"
    "  fun b()\n"
    "interface val D\n"
    "  fun f(p: Array[W] val)\n"
    "  fun d()\n"
    "type AB is (A | B)\n";

  for(const char* type : {"(A | B)", "(B | A)", "AB"})
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q[T: " + type + "](x: T) => x.f([])\n", no_context));

  DO(check_types(decls, {"((A & D) | B)", "(B | (D & A))"}, "x.f([])",
    no_context));
}

// No union can have a struct or a bare type, and no intersection can have a
// class, not even if they are equivalent.
TEST_F(JoinedSignatureTest, MembersReturnTypesThatCantBeCombined)
{
  const char* decls =
    "type TS[X: Any val] is (U8, S[X])\n"
    "type TN[X: Any val] is ((U8, S[X]) | None)\n"
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "class val C[X: Any val]\n"
    "  new val create() => None\n";

  static const joined_case_t in_both[] =
  {
    {"fun f(): S[$T]", "x.f()"},
    {"fun f(): Pointer[$T]", "x.f()"},
    {"fun f(): @{($T): U8}", "x.f()"}
  };

  for(const auto& c : in_both)
  {
    DO(check_members(decls, c.method, c.body, no_type, "|"));
    DO(check_members(decls, c.method, c.body, no_type, "&"));
  }

  // A union can have two tuples with different structs, pointers or bare
  // lambdas.
  static const joined_case_t tuples[] =
  {
    {"fun f(): (U8, S[$T])", "x.f()"},
    {"fun f(): (U8, Pointer[$T])", "x.f()"},
    {"fun f(): (U8, @{($T): U8})", "x.f()"},
    {"fun f(): ((U8, S[$T]) | None)", "x.f()"},
    {"fun f(): TS[$T]", "x.f()"},
    {"fun f(): (TN[$T] | U8)", "x.f()"}
  };

  for(const auto& c : tuples)
  {
    DO(check_members(decls, c.method, c.body, NULL, "|"));
    DO(check_members(decls, c.method, c.body, no_type, "&"));
  }

  DO(check_members(decls, "fun f(): C[$T]", "x.f()", NULL, "|"));
  DO(check_members(decls, "fun f(): C[$T]", "x.f()", no_type, "&"));
  DO(check_members(decls, "fun f(): (C[$T] | None)", "x.f()", NULL, "|"));
  DO(check_members(decls, "fun f(): (C[$T] | None)", "x.f()", no_type, "&"));
}

// An argument that fits the parameter of one member of a union fits the
// other's. So the types don't have to be combined.
TEST_F(JoinedSignatureTest, MembersTakeTypesThatCantBeCombined)
{
  const char* decls =
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "class val C[X: Any val]\n"
    "  new val create() => None\n";

  static const joined_case_t cases[] =
  {
    {"fun f(s: C[$T]): U8", "x.f(C[W]) + x.f(C[H])"},
    {"fun f(s: C[$T], n: U8): U8", "let g = x~f(C[W])\n    g(1)"}
  };

  DO(check_members(decls, "fun f(s: S[$T]): U8", "x.f(S[W]) + x.f(S[H])", NULL,
    "|"));
  DO(check_members(decls, "fun f(s: S[$T]): U8", "x.f(S[W])", no_call, "&"));
  DO(check_members(decls, "fun f(s: S[$T] = S[$T]): U8", "x.f()", NULL, "|"));
  DO(check_members(decls, "fun f(s: S[$T] = S[$T]): U8", "x.f()", NULL, "&"));

  for(size_t i = 0; i < 2; i++)
  {
    DO(check_members(decls, cases[i].method, cases[i].body, NULL, "|"));
    DO(check_members(decls, cases[i].method, cases[i].body, NULL, "&"));
  }
}

// No intersection has a C ref and a C iso. But an argument is consumed, so each
// one that fits a C iso fits a C ref.
TEST_F(JoinedSignatureTest, OneParameterTakesEachArgumentOfTheOther)
{
  const char* decls =
    "class C\n"
    "interface val A\n"
    "  fun f(c: C ref): W\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(c: C iso): H\n"
    "  fun b()\n";
  auto types = {"(A | B)", "(B | A)", "(A & B)", "(B & A)"};

  DO(check_types(decls, types, "x.f(C)", NULL));
  DO(check_types(decls, types, "(x~f())(recover C end).area(1, 2)", NULL));
  DO(check_types(decls, types, "x.f(C)" BY_NAME, disagree));

  // No union has a struct.
  DO(check_types(
    "struct C\n"
    "interface val A\n"
    "  fun f(c: C ref): W\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(c: C iso): H\n"
    "  fun b()\n", {"(A & B)", "(B & A)"}, "x.f(C)", NULL));
}

// Array[W] and Array[H] have no intersection. That is an error even if the
// other members of the unions include them.
TEST_F(JoinedSignatureTest, PartOfAnIntersectionOfUnionsHasNoType)
{
  auto isect = {"(A & B)", "(B & A)"};
  auto either = {"(A | B)", "(B | A)"};
  auto three = {"(A & B & D)", "(A & D & B)", "(B & A & D)", "(B & D & A)",
    "(D & A & B)", "(D & B & A)"};

  static const char* const pairs[][2] =
  {
    {"(Array[W] | Array[H] | None)", "(Array[W] | None)"},
    {"(None | Array[H] | Array[W])", "(Array[W] | None)"},
    {"(Array[W] | Array[H])", "Array[W]"},
    {"AW", "(Array[W] | None)"},
    {"(Array[H] | None)", "(Array[W] | None)"},
    {"((Array[W] | Array[H]) | None)", "(None | Array[W])"}
  };

  for(const auto& p : pairs)
  {
    std::string results = std::string(
      "type AW is (Array[H] | (Array[W] | None))\n"
      "interface val A\n"
      "  fun f(): ") + p[0] + "\n  fun a()\n"
      "interface val B\n"
      "  fun f(): " + p[1] + "\n  fun b()\n"
      "interface val D\n"
      "  fun f(): (Array[W] | None | U8 | U16)\n"
      "  fun d()\n";
    DO(check_types(results, isect, "x.f()", no_type));
    DO(check_types(results, isect, "x~f()", no_type));
    DO(check_types(results, three, "x.f()", no_type));

    // Only an argument that takes its type from the parameters needs one that
    // is valid.
    std::string params = std::string(
      "type AW is (Array[H] | (Array[W] | None))\n"
      "interface val A\n"
      "  fun f(p: ") + p[0] + ")\n  fun a()\n"
      "interface val B\n"
      "  fun f(p: " + p[1] + ")\n  fun b()\n";
    DO(check_types(params, either, "x.f(Array[W])", NULL));
    DO(check_types(params, either, "x.f([as W: P])", NULL));
    DO(check_types(params, either, "x.f([])", no_context));
  }

  // One result is narrower than the other. Then it is the result.
  DO(check_types(
    "interface val B\n"
    "  fun f(): Array[H]\n"
    "  fun b()\n"
    "interface val D\n"
    "  fun f(): (Array[W] | U8 | None)\n"
    "  fun d()\n", {"(D & B)", "(B & D)"}, "let r: Array[H] = x.f()", NULL));
}

// The intersection of two unions has the intersection of each two equivalent
// members, and the members of one that are subtypes of the other.
TEST_F(JoinedSignatureTest, IntersectionsOfUnions)
{
  auto types = {"(A & B)", "(B & A)"};

  DO(check_types(
    "interface val A\n"
    "  fun f(): W\n"
    "interface val B\n"
    "  fun f(): (W | H)\n", types, "x.f()" BY_NAME, disagree));
  DO(check_types(
    "class val K1\n"
    "  new val create() => None\n"
    "  fun k() => None\n"
    "interface val K2\n"
    "  fun k()\n"
    "interface val A\n"
    "  fun f(): ((U8, W) | K1)\n"
    "interface val B\n"
    "  fun f(): ((U8, H) | K2)\n", types,
    "let r: U8 = match \\exhaustive\\ x.f()\n"
    "    | let s: K1 => 1 | (let n: U8, let y: W) => 2 end", NULL));
}

// Z returns a type that includes the ones that can't be combined.
TEST_F(JoinedSignatureTest, OneMemberCoversTypesThatCantBeCombined)
{
  static const char* const orders[] = {"X | Y | Z", "X | Z | Y", "Y | X | Z",
    "Y | Z | X", "Z | X | Y", "Z | Y | X"};

  static const char* const results[][3] =
  {
    {"Pointer[W]", "Pointer[H]", "Pointer[W] tag"},
    {"Array[W] box", "Array[H] box", "Array[W] ref"},
    {"((H, S[H]) | None)", "(None | (W, S[W]))", "(H, S[H])"}
  };

  for(size_t i = 0; i < 3; i++)
  {
    for(const char* order : orders)
    {
      std::string type = order;

      if(i > 0)
        type = with(type, "|", "&");

      check(std::string(prelude) +
        "struct S[T: Any val]\n  new create() => None\n"
        "interface val X\n  fun f(): " + results[i][0] + "\n"
        "interface val Y\n  fun f(): " + results[i][1] + "\n"
        "interface val Z\n  fun f(): " + results[i][2] + "\n"
        "primitive Q\n"
        "  fun q(x: (" + type + ")) => x.f()\n", NULL);
    }
  }
}

// One member of the union is a union, or an intersection, whose own members
// have types that can't be combined.
TEST_F(JoinedSignatureTest, NestedMembersWithTypesThatCantBeCombined)
{
  auto types = {"(D | (A & B))", "(D | (B & A))", "((A & B) | D)",
    "((B & A) | D)", "(AB | D)", "(D | AB)"};
  const char* decls =
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "interface val A\n"
    "  fun f(): S[W]\n"
    "  fun p(s: S[W])\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(): S[H]\n"
    "  fun p(s: S[H])\n"
    "  fun b()\n"
    "interface val D\n"
    "  fun f(): S[W]\n"
    "  fun p(s: S[W])\n"
    "  fun d()\n"
    "type AB is (A | B)\n"
    "interface val E\n"
    "  fun f(): S[H]\n"
    "  fun p(s: S[H])\n"
    "  fun e()\n";

  DO(check_types(decls, types, "x.f()", no_type));
  DO(check_types(decls, types, "x~p()", "can't partially apply 'p' of"));
  DO(check_types(decls, types, "@g(addressof x.p)",
    "can't take the address of 'p' of"));

  // An argument for a member of the intersection needs a type for both of its
  // members, also if the other members of the union have a conflict too.
  DO(check_types(decls, {"(D | E | (A & B))", "(D | (A & B) | E)",
    "(E | D | (A & B))", "(E | (A & B) | D)", "((A & B) | D | E)",
    "((A & B) | E | D)", "(D | (A & B))"}, "x.p(S[W])", "can't call 'p' of"));
}

// No type joins the results, or the parameters, of X and Y. The call is valid
// only if joining each of them with the type of Z gives the type of Z.
TEST_F(JoinedSignatureTest, OneMemberCoversNestedMembers)
{
  auto types = {"((X & Y) | Z)", "((Y & X) | Z)", "(Z | (X & Y))",
    "(Z | (Y & X))", "(XY | Z)", "(Z | XY)"};

  static const struct { const char* x; const char* y; const char* z;
    bool covers; } cases[] =
  {
    {"Pointer[W]", "Pointer[H]", "Pointer[W] tag", true},
    {"Array[W]", "Array[H]", "Any", true},
    {"Array[W]", "Array[H]", "(Array[W] | Array[H])", true},
    {"(Array[W] | Array[H] | None)", "(Array[W] | None)", "Any", true},
    {"(Array[W] | Array[H] | None)", "(Array[W] | None)",
      "(Array[W] | Array[H] | None)", true},
    {"(Array[W] | Array[H] | None)", "(Array[W] | None)",
      "(None | Array[H] | Array[W])", true},
    {"(Array[W] | Array[H] | None)", "(Array[W] | None)", "R", true},
    {"R", "(Array[W] | None)", "R", true},
    {"Pointer[W]", "Pointer[H]", "PT", true},
    {"Array[W]", "Array[H]", "AT", true},
    // Joining Z's type with X's or Y's gives another type.
    {"(Array[W] | Array[H] | None)", "(Array[W] | None)", "(Array[W] | None)",
      false},
    {"(Array[W] | Array[H] | None)", "(Array[W] | None)",
      "(Array[W] | None | U8)", false},
    {"Array[W]", "Array[H]", "Array[W]", false},
    {"S[W]", "S[H]", "S[W]", false}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(
      "struct S[T: Any val]\n"
      "  new create() => None\n"
      "type XY is (X & Y)\n"
      "type R is (Array[W] | Array[H] | None)\n"
      "type PT is Pointer[W] tag\n"
      "type AT is Any\n"
      "interface val X\n"
      "  fun f(): ") + c.x + "\n  fun x()\n"
      "interface val Y\n"
      "  fun f(): " + c.y + "\n  fun y()\n"
      "interface val Z\n"
      "  fun f(): " + c.z + "\n  fun z()\n";
    DO(check_types(decls, types,
      (std::string("let r: ") + c.z + " = x.f()").c_str(),
      c.covers ? NULL : no_type));
  }

  // For a parameter, the type of Z has to be narrower.
  static const struct { const char* x; const char* y; const char* z;
    bool covers; } params[] =
  {
    {"S[W] tag", "S[H] tag", "S[W] ref", true},
    {"S[W] tag", "S[H] tag", "SR", true},
    // An argument that fits a C iso fits a C ref.
    {"S[W] ref", "S[H] ref", "S[W] iso", true},
    {"S[U8] ref", "S[U8] val", "S[U8] iso", true},
    {"S[W] ref", "S[H] ref", "S[W] tag", false},
    {"S[W]", "S[H]", "S[W]", false}
  };

  for(const auto& c : params)
  {
    std::string decls = std::string(
      "struct S[T: Any val]\n"
      "  new create() => None\n"
      "type XY is (X & Y)\n"
      "type SR is S[W] ref\n"
      "interface val X\n"
      "  fun f(p: ") + c.x + ")\n  fun x()\n"
      "interface val Y\n"
      "  fun f(p: " + c.y + ")\n  fun y()\n"
      "interface val Z\n"
      "  fun f(p: " + c.z + ")\n  fun z()\n";
    DO(check_types(decls, types, "x~f()",
      c.covers ? NULL : "can't partially apply 'f' of"));
  }

  // Generic methods with other names for their type parameter.
  DO(check_types(
    "struct S[T: Any val]\n"
    "  new create() => None\n"
    "type XY is (X & Y)\n"
    "interface val X\n"
    "  fun f[J: Any val](p: S[(J, W)] tag)\n  fun x()\n"
    "interface val Y\n"
    "  fun f[K: Any val](p: S[(K, H)] tag)\n  fun y()\n"
    "interface val Z\n"
    "  fun f[L: Any val](p: S[(L, W)] ref)\n  fun z()\n",
    types, "x~f[U8]()", NULL));

  // V says nothing about the parameter.
  DO(check_types(
    "struct S[T: Any val]\n"
    "  new create() => None\n"
    "interface val X\n"
    "  fun f(p: S[W] tag)\n  fun x()\n"
    "interface val Y\n"
    "  fun f(p: S[H] tag)\n  fun y()\n"
    "interface val V\n"
    "  fun f()\n  fun v()\n"
    "interface val Z\n"
    "  fun f(p: S[W] ref)\n  fun z()\n",
    {"((X & Y & V) | Z)", "((V & X & Y) | Z)", "(Z | (X & V & Y))"}, "x~f()",
    NULL));

  // The joined type is more specific than the one of Z.
  check(std::string(prelude) +
    "class val Two[M1: Any val, M2: Any val]\n"
    "  new val create() => None\n"
    "interface val X[N: Any val]\n"
    "  fun f(): Two[N, F64]\n  fun x()\n"
    "interface val Y[N: Any val]\n"
    "  fun f(): Two[F64, N]\n  fun y()\n"
    "interface val Z\n"
    "  fun f(): Two[F64, F64]\n  fun z()\n"
    "primitive Q\n"
    "  fun q[N: Any val](x: ((X[N] & Y[N]) | Z)) =>\n"
    "    iftype N <: F64 then x.f() end\n", NULL);
}

// A partial application without an argument for a parameter, and an addressof,
// have the type of the parameter in a new signature.
TEST_F(JoinedSignatureTest, NewSignatureNeedsATypeForEachParameter)
{
  const char* decls =
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "class val C[X: Any val]\n"
    "  new val create() => None\n";
  const char* partial = "can't partially apply 'f' of";
  const char* address = "can't take the address of 'f' of";

  DO(check_members(decls, "fun f(s: C[$T])", "x~f()", partial, "|"));
  DO(check_members(decls, "fun f(s: C[$T])", "x~f()", NULL, "&"));
  DO(check_members(decls, "fun f(n: U8, s: S[$T])", "x~f(1)", partial, "|"));
  DO(check_members(decls, "fun f(n: U8, s: S[$T])", "x~f(1)", partial, "&"));
  DO(check_members(decls, "fun f(s: C[$T])", "@g(addressof x.f)", address,
    "|"));
  DO(check_members(decls, "fun f(s: S[$T])", "@g(addressof x.f)", address,
    "&"));
  DO(check_members(decls, "fun f[Z: Any val](z: Z, s: S[$T])",
    "@g(addressof x.f[U8])", address, "|"));
  DO(check_members(decls, "fun f(s: $T)", "@g(addressof x.f)", NULL, "|"));
  DO(check_members(decls, "fun f(s: $T)", "@g(addressof x.f)", NULL, "&"));
}

// The receiver is a type parameter whose constraint has the members.
TEST_F(JoinedSignatureTest, ReceiverIsATypeParameter)
{
  for(const char* op : {"|", "&"})
  {
    for(int order = 0; order < 2; order++)
    {
      std::string type = std::string(order ? "(B " : "(A ") + op +
        (order ? " A)" : " B)");
      std::string src = std::string(prelude) +
        "interface R[X: Any val]\n"
        "  fun g(): X\n"
        "interface A\n"
        "  fun f(): this->R[W]\n"
        "interface B\n"
        "  fun f(): this->R[H]\n"
        "primitive Q\n"
        "  fun q[X: " + type + "](x: X) =>\n"
        "    x.f().g().area(";

      DO(check(src + "where w = 1, h = 2)\n", disagree));
      DO(check(src + "1, 2)\n", NULL));
    }
  }
}

// The type parameters of the methods have different names.
TEST_F(JoinedSignatureTest, GenericMethodsWithOtherNames)
{
  for(const char* op : {"|", "&"})
  {
    for(int order = 0; order < 2; order++)
    {
      std::string src = std::string(prelude) +
        "interface val A\n"
        "  fun f[X: Any val](x: X): (X, W)\n"
        "interface val B\n"
        "  fun f[Y: Any val](y: Y): (Y, H)\n"
        "primitive Q\n"
        "  fun q(x: " + (order ? "(B " : "(A ") + op + (order ? " A)" : " B)") +
        ") =>\n"
        "    let n: U8 = x.f[U8](1)._1\n"
        "    x.f(U8(1))._2.area(";

      DO(check(src + "where w = 1, h = 2)\n", disagree));
      DO(check(src + "1, 2)\n", NULL));
    }
  }
}

// O's method doesn't fit B's. So the call uses A's and B's, wherever O is.
TEST_F(JoinedSignatureTest, UnionWithAnIntersection)
{
  for(const char* type : {"((O & A) | B)", "((A & O) | B)", "(B | (O & A))",
    "(B | (A & O))"})
  {
    std::string src = std::string(prelude) +
      "interface val O\n"
      "  fun f(x: U16): W\n"
      "  fun o()\n"
      "interface val A\n"
      "  fun f(x: U8): W\n"
      "interface val B\n"
      "  fun f(x: U8): H\n"
      "  fun b()\n"
      "primitive Q\n"
      "  fun q(x: " + type + ") =>\n"
      "    x.f(U8(1)).area(";

    DO(check(src + "where w = 1, h = 2)\n", disagree));
    DO(check(src + "1, 2)\n", NULL));
  }
}

// The intersection has two methods that the call can use, and each counts.
TEST_F(JoinedSignatureTest, UnionWithAnIntersectionOfThree)
{
  DO(check_types(
    "interface val O\n"
    "  fun f(x: U16): Any val\n"
    "  fun o()\n"
    "interface val A\n"
    "  fun f(x: U8): W\n"
    "interface val A2\n"
    "  fun f(x: U8): H\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(x: U8): W\n"
    "  fun b()\n",
    {"((O & A & A2) | B)", "((O & A2 & A) | B)", "(B | (O & A & A2))",
    "(B | (O & A2 & A))"}, "x.f(U8(1))" BY_NAME, disagree));

  DO(check_types(
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "interface val O\n"
    "  fun f(x: U16): U16\n"
    "  fun o()\n"
    "interface val A\n"
    "  fun f(x: U8): S[W]\n"
    "interface val A2\n"
    "  fun f(x: U8): S[H]\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(x: U8): S[W]\n"
    "  fun b()\n",
    {"((O & A & A2) | B)", "((O & A2 & A) | B)", "(B | (O & A & A2))",
    "(B | (O & A2 & A))"}, "x.f(U8(1))", no_type));
}

// The value of each pattern is the only value of its primitive, whichever type
// arguments the primitive has.
TEST_F(JoinedSignatureTest, ResultIsAPatternForAPrimitive)
{
  DO(check_members("primitive G[X: Any val]\n", "fun f(): G[$T]",
    "let v: (G[W] | None) = G[W]\n"
    "    let r: U8 = match v | x.f() => 1 | None => 2 end", NULL, "|"));

  // A value isn't always equal to itself.
  DO(check_members("primitive G[X: Any val]\n"
    "  fun eq(that: Any val): Bool => false\n", "fun f(): G[$T]",
    "let v: G[W] = G[W]\n"
    "    let r: U8 = match \\exhaustive\\ v | x.f() => 1 end",
    "match marked \\exhaustive\\ is not exhaustive", "|"));

  // These have two values, and the match takes only one of them.
  for(const char* union_type : {"(G1 | G2)", "(G[U8] | G[U16])"})
  {
    std::string type = union_type;
    std::string first = type.substr(1, type.find(' ') - 1);
    std::string src =
      "primitive G[X: Any val]\n"
      "  fun eq(that: Any val): Bool => this is that\n"
      "primitive G1\n"
      "  fun eq(that: Any val): Bool => this is that\n"
      "primitive G2\n"
      "  fun eq(that: Any val): Bool => this is that\n"
      "primitive Q\n"
      "  fun f(): " + type + " => " + first + "\n"
      "  fun q(v: " + type + "): U8 =>\n"
      "    match \\exhaustive\\ v | f() => 1 end\n";

    DO(check(src, "match marked \\exhaustive\\ is not exhaustive"));
  }
}

// Two branches of an if give equivalent tuples.
TEST_F(JoinedSignatureTest, BranchesWithEquivalentTuples)
{
  for(int order = 0; order < 2; order++)
  {
    std::string src = std::string(prelude) +
      "primitive Q\n"
      "  fun q(w: (U8, W), h: (U8, H), c: Bool) =>\n"
      "    let x = if c then " + (order ? "h else w" : "w else h") + " end\n"
      "    let y: (U8, W) = x\n"
      "    x._2.area(";

    DO(check(src + "where w = 1, h = 2)\n", disagree));
    DO(check(src + "x._1, 2)\n", NULL));

    // No tuple joins these, so x has both types.
    for(const char* error : {(const char*)NULL, "can't lookup by name"})
      DO(check(std::string(prelude) +
        "struct S[X: Any val]\n"
        "  new create() => None\n"
        "primitive Q\n"
        "  fun q(w: (U8, S[W]), h: (U8, S[H]), c: Bool) =>\n"
        "    let x = if c then " + (order ? "h else w" : "w else h") + " end\n"
        "    " + (error ? "x._1" : "let y: (U8, S[W]) = x") + "\n", error));

    // Unions with tuples, and aliases of those.
    DO(check(std::string(prelude) +
      "type TV[X: Any val] is ((U8, X) | (U16, X))\n"
      "primitive Q\n"
      "  fun q(w: ((U8, W) | (U16, W)), h: TV[H], c: Bool) =>\n"
      "    let x = if c then " + (order ? "h else w" : "w else h") + " end\n"
      "    (let n, let y) = x\n"
      "    y" BY_NAME "\n", disagree));
  }
}

// The error shows what each method returns or takes.
TEST_F(JoinedSignatureTest, ErrorsShowTheTypeOfEachMember)
{
  const char* src =
    "interface val W\n"
    "  fun area(w: U8, h: U8): U8\n"
    "interface val H\n"
    "  fun area(h: U8, w: U8): U8\n"
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "interface val A\n"
    "  fun f(s: S[W]): S[W]\n"
    "interface val B\n"
    "  fun f(s: S[H]): S[H]\n"
    "interface val C\n"
    "  fun f(s: S[W])\n"
    "interface val D\n"
    "  fun f(s: S[H])\n"
    "primitive Q\n"
    "  fun q(x: (A | B)) => x.f(S[W])\n"
    "  fun r(x: (C | D)) => x~f()\n";

  const char* errs[] = {
    "can't use 'f' of (A val | B val): the 'f' methods return types that can't "
      "be combined into one type",
    "can't partially apply 'f' of (C val | D val): the 'f' methods take types "
      "for parameter 1 that can't be combined into one type", NULL};
  const char* frame1[] = {"this returns S[W val] ref",
    "this returns S[H val] ref", "match on the receiver first", NULL};
  const char* frame2[] = {"this takes S[W val] ref", "this takes S[H val] ref",
    "pass an argument for this parameter, or give the receiver one of the "
      "types first", NULL};
  const char** frames[] = {frame1, frame2, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(JoinedSignatureTest, TypeArgumentIsTheTypeParameterOfTheMethod)
{
  // The call in A1's f is on members whose type argument is the X of that same
  // f. The call's own type argument for X is U8, and the results still have the
  // outer X.
  const char* src =
    "interface val W[A: Any val]\n"
    "  fun area(w: A, h: A): U8\n"
    "interface val H[A: Any val]\n"
    "  fun area(h: A, w: A): U8\n"
    "primitive Make\n"
    "  fun apply[Z: Any val](): MEMBERS ? => error\n"
    "trait val A1[Y: Any val]\n"
    "  fun f[X: Any val](x: X): W[Y] ? =>\n"
    "    Make[X]()?.f[U8](1)?.area(CALL)\n"
    "    error\n"
    "trait val A2[Y: Any val]\n"
    "  fun f[X: Any val](x: X): W[Y] ?\n"
    "trait val A3[Y: Any val]\n"
    "  fun f[X: Any val](x: X): H[Y] ?\n";
  const char* members[] =
  {
    "(A1[Z] | A2[Z] | A3[Z])",
    "(A3[Z] | A2[Z] | A1[Z])",
    "(A1[Z] & A2[Z] & A3[Z])",
    "(A3[Z] & A2[Z] & A1[Z])",
    "((A1[Z] & A3[Z]) | A2[Z])",
    "(A2[Z] | (A1[Z] & A3[Z]))",
  };

  for(size_t i = 0; i < (sizeof(members) / sizeof(members[0])); i++)
  {
    std::string with_members = with(src, "MEMBERS", members[i]);
    DO(check(with(with_members, "CALL", "x, x"), NULL));
    DO(check(with(with_members, "CALL", "x, U8(1)"),
      "argument not assignable to parameter"));
    DO(check(with(with_members, "CALL", "where w = x, h = x"), disagree));
  }
}

TEST_F(JoinedSignatureTest, OtherMemberNamesTheTypeParameterOfTheMethod)
{
  // In A's f, the f of B[X] returns a W of that X, and not of the call's own
  // type argument. So its area doesn't take a U8.
  const char* src =
    "interface val W[Q: Any val]\n"
    "  fun area(w: Q, h: Q): U8\n"
    "interface val H[Q: Any val]\n"
    "  fun area(h: Q, w: Q): U8\n"
    "primitive Make\n"
    "  fun apply[Z: Any val](): MEMBERS ? => error\n"
    "trait val A\n"
    "  fun f[X: Any val](x: X): W[X] ? =>\n"
    "    Make[X]()?.f[U8](1)?.area(U8(1), U8(1))\n"
    "    error\n"
    "trait val C\n"
    "  fun f[X: Any val](x: X): H[X] ?\n"
    "trait val B[Y: Any val]\n"
    "  fun f[X: Any val](x: X): W[Y] ?\n";

  const char* no_fit = "argument not assignable to parameter";
  DO(check(with(src, "MEMBERS", "((A & C) | B[U8])"), NULL));
  DO(check(with(src, "MEMBERS", "((A & C) | B[Z])"), no_fit));
  DO(check(with(src, "MEMBERS", "(B[Z] | (A & C))"), no_fit));
  DO(check(with(src, "MEMBERS", "(A & C)"), NULL));
}

// If A can only be a C val, T[A] and C have equivalent methods, and so do
// Has[A] and HasC.
static const char* const narrowed_types =
  "type Opt[X: Any #any] is (X | None)\n"
  "type Arr[X: Any #any] is Array[X]\n"
  "interface I1\n"
  "  fun i()\n"
  "interface I2\n"
  "  fun i()\n"
  "class val G[X: Any #any]\n"
  "  new val create() => None\n"
  "class Two[X: Any #any, Y: Any #any]\n"
  "trait T[A: T[A] #any]\n"
  "  fun same(): A\n"
  "  fun opt(): (A | None)\n"
  "  fun arr(): Array[A]\n"
  "  fun pair(): (A, Array[A])\n"
  "  fun opts(): Array[(None | A)]\n"
  "  fun pairs(): Array[(A, U8)]\n"
  "  fun aliased(): Array[Opt[A]]\n"
  "  fun second(): Two[(U8 | None), A]\n"
  "  fun fns(): Array[{(A): A} val]\n"
  "  fun generic_fns(): Array[{[X: Any val](A, X): A} val]\n"
  "  fun with_alias(): Array[(Opt[A] | U8)]\n"
  "  fun named(): Array[(A | C val)]\n"
  "  fun take(x: A): A\n"
  "  fun take_opt(x: (A | None)): A\n"
  "class val C is T[C val]\n"
  "  new val create() => None\n"
  "  fun same(): C val => C\n"
  "  fun opt(): (C val | None) => C\n"
  "  fun arr(): Array[C val]^ => [C]\n"
  "  fun pair(): (C val, Array[C val]) => (C, [C])\n"
  "  fun opts(): Array[(C val | None)] => [None]\n"
  "  fun pairs(): Array[(C val, U8)] => [(C, U8(1))]\n"
  "  fun aliased(): Array[(None | C val)] => [None]\n"
  "  fun second(): Two[(None | U8), C val] => Two[(U8 | None), C val]\n"
  "  fun fns(): Array[{(C val): C val} val] => []\n"
  "  fun generic_fns(): Array[{[Y: Any val](C val, Y): C val} val] => []\n"
  "  fun with_alias(): Array[(C val | None | U8)] => []\n"
  "  fun named(): Array[C val] => []\n"
  "  fun take(x: C val): C val => x\n"
  "  fun take_opt(x: (C val | None)): C val => C\n"
  "trait V[A: V[A] #any]\n"
  "  fun viewed(): this->Array[A] ?\n"
  "  fun viewed_arg(): Array[this->A] ?\n"
  "class D is V[D box]\n"
  "  new create() => None\n"
  "  fun viewed(): this->Array[D box] ? => error\n"
  "  fun viewed_arg(): Array[this->D box] ? => error\n"
  "interface Has[X: Any #any]\n"
  "  fun one(): X\n"
  "  fun many(): Array[X]\n"
  "  fun alias(): Arr[X]\n"
  "interface HasC\n"
  "  fun one(): C val\n"
  "  fun many(): Array[C val]\n"
  "  fun alias(): Array[C val]\n";

TEST_F(JoinedSignatureTest, ResultKeepsATypeParameterThatIsOneType)
{
  // Outside of the iftype, an Array[C val] isn't an Array[A]. So these also
  // test that the type parameter is the one that stays.
  struct { const char* constraint; const char* receiver; const char* call;
    const char* result; } cases[] =
  {
    // In the branch, the constraint of A combines T[A] and C.
    {"T[A] val", "A", "arr", "Array[A]"},
    {"T[A] val", "A", "opts", "Array[(A | None)]"},
    {"T[A] val", "A", "pairs", "Array[(A, U8)]"},
    {"T[A] val", "A", "aliased", "Array[(A | None)]"},
    {"T[A] val", "A", "second", "Two[(U8 | None), A]"},
    {"T[A] val", "A", "fns", "Array[{(A): A} val]"},
    {"T[A] val", "A", "generic_fns", "Array[{[Z: Any val](A, Z): A} val]"},
    {"T[A] val", "A", "with_alias", "Array[(A | None | U8)]"},
    {"T[A] val", "A", "named", "Array[(A | C val)]"},

    // The order of the members doesn't matter.
    {"T[A] val", "(Has[A] & HasC)", "many", "Array[A]"},
    {"T[A] val", "(HasC & Has[A])", "many", "Array[A]"},
    {"T[A] val", "(Has[A] | HasC)", "many", "Array[A]"},
    {"T[A] val", "(HasC | Has[A])", "many", "Array[A]"},
    {"T[A] val", "(Has[A] & HasC)", "alias", "Array[A]"},
    {"T[A] val", "(HasC & Has[A])", "alias", "Array[A]"},
    {"T[A] val", "(HasC | Has[A])", "alias", "Array[A]"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.receiver) + "." + c.call);
    TearDown();
    SetUp();

    std::string src = std::string(narrowed_types) + "primitive P\n"
      "  fun f[A: " + c.constraint + "](x: " + c.receiver + "): " + c.result +
      " ? =>\n    let r = iftype A <: C val then x." + c.call +
      "() else error end\n    r\n";
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(JoinedSignatureTest, CallOnATypeParameterThatIsOneType)
{
  for(const char* body : {
    "f[A: T[A] val](a: A): A => iftype A <: C val then a.same() else a end",
    "f[A: T[A] val](a: A): (A | None) =>\n"
      "    iftype A <: C val then a.opt() else None end",
    "f[A: T[A] val](a: A): (A, Array[A]) =>\n"
      "    iftype A <: C val then a.pair() else (a, [a]) end",
    "f[A: T[A] val](a: A): A => iftype A <: C val then a.take(a) else a end",
    "f[A: T[A] val](a: A): A => iftype A <: C val then a.take(C) else a end",
    "f[A: T[A] val](a: A): A =>\n"
      "    iftype A <: C val then a.take_opt(a) else a end",

    // The result is also a C there.
    "f[A: T[A] val](a: A) =>\n"
      "    iftype A <: C val then let c: C val = a.same() end",
    "f[A: T[A] val](a: A) =>\n"
      "    iftype A <: C val then let c: Array[C val] = a.arr() end",

    // Both results have the same viewpoint.
    "f[A: (D box & V[A] box)](a: A) => a~viewed()",
    "f[A: (V[A] box & D box)](a: A) => a~viewed()",
    "f[A: (D box & V[A] box)](a: A) => a~viewed_arg()",
    "f[A: (V[A] box & D box)](a: A) => a~viewed_arg()",

    // The constraint itself makes A one type.
    "f[A: (T[A] val & C val)](a: A): Array[A] => a.arr()",
    "f[A: (C val & T[A] val)](a: A): Array[A] => a.arr()"})
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string(narrowed_types) + "primitive P\n  fun " +
      body + "\n";
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(JoinedSignatureTest, TypeParameterStaysOnlyForTheTypeThatItIs)
{
  // An A can go where an Any val is expected, but the result isn't an A.
  for(const char* receiver : {"(G1[A] | H1)", "(H1 | G1[A])"})
  {
    SCOPED_TRACE(receiver);
    TearDown();
    SetUp();

    std::string src = std::string(narrowed_types) +
      "interface G1[X: Any #any]\n  fun m(): X\n  fun g()\n"
      "interface H1\n  fun m(): Any val\n  fun h()\n"
      "primitive P\n  fun f[A: T[A] val](x: " + receiver + ") =>\n"
      "    let y: A = x.m()\n";
    const char* errs[] = {"right side must be a subtype of left side", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

TEST_F(JoinedSignatureTest, TypeParameterThatIsTwoEquivalentTypes)
{
  // A is equivalent to both, so it's the result in every order.
  struct { const char* constraint; const char* call; } forms[] = {
    {"(G[I1] val & G[I2] val)", "x.one()"},
    {"(G[I2] val & G[I1] val)", "x.one()"},
    {"Any val", "iftype A <: G[I1] val then x.one() else error end"},
    {"Any val", "iftype A <: G[I2] val then x.one() else error end"}};

  for(const auto& form : forms)
  {
    for(const char* receiver : {"(S[A] & S[G[I1] val] & S[G[I2] val])",
      "(S[A] & S[G[I2] val] & S[G[I1] val])",
      "(S[G[I1] val] & S[A] & S[G[I2] val])",
      "(S[G[I2] val] & S[A] & S[G[I1] val])",
      "(S[G[I1] val] & S[G[I2] val] & S[A])",
      "(S[G[I2] val] & S[G[I1] val] & S[A])"})
    {
      SCOPED_TRACE(std::string(form.constraint) + " " + form.call + " " +
        receiver);
      TearDown();
      SetUp();

      std::string src = std::string(narrowed_types) +
        "interface S[X: Any #any]\n  fun one(): Array[X]\n"
        "primitive P\n  fun f[A: " + form.constraint + "](x: " + receiver +
        "): Array[A] ? =>\n    if false then error end\n    let r = " +
        form.call + "\n    r\n";
      DO(test_compile(src.c_str(), "expr"));
    }
  }

  // Without A, only the order could choose one.
  TearDown();
  SetUp();
  std::string src = std::string(narrowed_types) +
    "interface S[X: Any #any]\n  fun one(): X\n"
    "primitive P\n  fun f(x: (S[G[I1] val] & S[G[I2] val])) => x.one()\n";
  const char* errs[] = {no_type, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
}

TEST_F(JoinedSignatureTest, MostSpecificOfThreeTypes)
{
  // Two[A, A] is more specific than the other two, and neither of those is more
  // specific than the other.
  for(const char* receiver : {
    "(S[Two[A, C val]] & S[Two[C val, A]] & S[Two[A, A]])",
    "(S[Two[C val, A]] & S[Two[A, C val]] & S[Two[A, A]])",
    "(S[Two[A, C val]] & S[Two[A, A]] & S[Two[C val, A]])",
    "(S[Two[C val, A]] & S[Two[A, A]] & S[Two[A, C val]])",
    "(S[Two[A, A]] & S[Two[A, C val]] & S[Two[C val, A]])",
    "(S[Two[A, A]] & S[Two[C val, A]] & S[Two[A, C val]])"})
  {
    SCOPED_TRACE(receiver);
    TearDown();
    SetUp();

    std::string src = std::string(narrowed_types) +
      "interface S[X: Any #any]\n  fun one(): X\n  fun take(x: X)\n"
      "primitive P\n  fun f[A: T[A] val](x: " + receiver +
      "): Two[A, A] ? =>\n"
      "    let r = iftype A <: C val then x.one() else error end\n"
      "    r\n"
      "  fun g[A: T[A] val](x: " + receiver + ") =>\n"
      "    iftype A <: C val then x~take() end\n";
    DO(test_compile(src.c_str(), "expr"));
  }

  for(const char* receiver : {"(S[Two[A, C val]] & S[Two[C val, A]])",
    "(S[Two[C val, A]] & S[Two[A, C val]])",
    "(S[Two[A, C val]] & S[Two[C val, A]] & S[Two[C val, C val]])",
    "(S[Two[C val, C val]] & S[Two[C val, A]] & S[Two[A, C val]])"})
  {
    SCOPED_TRACE(receiver);
    TearDown();
    SetUp();

    std::string src = std::string(narrowed_types) +
      "interface S[X: Any #any]\n  fun one(): X\n"
      "primitive P\n  fun f[A: T[A] val](x: " + receiver + ") =>\n"
      "    iftype A <: C val then x.one() end\n";
    const char* errs[] = {no_type, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

TEST_F(JoinedSignatureTest, MostSpecificTypeOfNestedMembers)
{
  // The most specific type can have parts from several members, and a member
  // can be an intersection without a most specific type of its own.
  const char* first = "S[(Two[A, C val], Array[C val])]";
  const char* second = "S[(Two[C val, A], Array[A])]";
  const char* third = "S[(Two[A, A], Array[C val])]";
  std::vector<std::string> tuples = {first, second, third};
  std::sort(tuples.begin(), tuples.end());
  std::vector<std::pair<std::string, std::string>> cases;

  do
    cases.push_back({"(" + tuples[0] + " & " + tuples[1] + " & " + tuples[2] +
      ")", "(Two[A, A], Array[A])"});
  while(std::next_permutation(tuples.begin(), tuples.end()));

  cases.push_back({"(S[Two[A, A]] | (S[Two[A, C val]] & S[Two[C val, A]]))",
    "Two[A, A]"});
  cases.push_back({"((S[Two[A, C val]] & S[Two[C val, A]]) | S[Two[A, A]])",
    "Two[A, A]"});

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.first);
    TearDown();
    SetUp();

    std::string src = std::string(narrowed_types) +
      "interface S[X: Any #any]\n  fun one(): X\n"
      "primitive P\n  fun f[A: T[A] val](x: " + c.first + "): " + c.second +
      " ? =>\n"
      "    let r = iftype A <: C val then x.one() else error end\n"
      "    r\n";
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(JoinedSignatureTest, TypeParameterReplacesEachMemberThatItIs)
{
  // Two[A, A] is the same as both of the others, which aren't the same as each
  // other. The order doesn't decide which types the union has.
  for(const char* receiver : {
    "(S[Two[A, C val]] | S[Two[C val, A]] | S[Two[A, A]])",
    "(S[Two[A, C val]] | S[Two[A, A]] | S[Two[C val, A]])",
    "(S[Two[A, A]] | S[Two[C val, A]] | S[Two[A, C val]])"})
  {
    SCOPED_TRACE(receiver);
    TearDown();
    SetUp();

    std::string src = std::string(narrowed_types) +
      "interface S[X: Any #any]\n  fun one(): X\n"
      "primitive P\n  fun f[A: T[A] val](x: " + receiver +
      "): Two[A, A] ? =>\n"
      "    let r = iftype A <: C val then x.one() else error end\n"
      "    r\n";
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(JoinedSignatureTest, ResultThatIsALongChainOfAliasesOfATypeParameter)
{
  // The two results are the same alias, and only the type argument differs. So
  // the comparison doesn't have to look at what the aliases name.
  std::string src =
    "class Two[X: Any #any, Y: Any #any]\n"
    "type L0[X: Any #any] is Array[X]\n";

  for(int i = 1; i < 25; i++)
  {
    std::string p = "Two[L" + std::to_string(i - 1) + "[X], ";
    src += "type L" + std::to_string(i) + "[X: Any #any] is (" + p + "U8] | " +
      p + "U16])\n";
  }

  src += "trait T[A: T[A] #any]\n"
    "  fun m(): L24[A]\n"
    "class val C is T[C val]\n"
    "  new val create() => None\n"
    "  fun m(): L24[C val] => m()\n"
    "primitive P\n"
    "  fun f[A: T[A] val](a: A): (L24[A] | None) =>\n"
    "    iftype A <: C val then a.m() end\n";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(JoinedSignatureTest, ResultsWithGenericLambdaInsideItself)
{
  // The two results have to be the same type. The aliases put a generic lambda
  // type inside a copy of itself. W and H are subtypes of each other, but not
  // the same type.
  const char* prelude =
    "interface val W\n  fun area(w: U8, h: U8): U8\n"
    "interface val H\n  fun area(h: U8, w: U8): U8\n"
    "type Ph[Z] is U8\n"
    "type L[X] is {[Y](Y, U8): X}\n"
    "type R[X, Z] is (None | {[Y](Y): Array[R[Y, Z]]})\n"
    "type S[X, Z] is (None | {[Y](Y, Z): Array[S[Y, Z]]})\n"
    "interface One[X: Any #any]\n  fun one(): X\n"
    "primitive P\n  fun f(x: (One[Array[";

  const struct { const char* a; const char* b; bool same; } rows[] =
  {
    {"L[L[U8]]", "{[Y](Y, U8): {[Z](Z, Ph[Y]): U8}}", true},
    {"{[Y](Y, U8): L[L[Y]]}",
      "{[Y](Y, U8): {[Z](Z, U8): {[V](V, Ph[Z]): Y}}}", true},
    {"L[L[W]]", "{[Y](Y, U8): {[Z](Z, Ph[Y]): H}}", false},
    {"R[U8, U16]", "R[U8, String]", true},
    {"S[U8, W]", "S[U8, H]", false}
  };

  for(const auto& row : rows)
  {
    for(bool swap : {false, true})
    {
      std::string src = std::string(prelude) + (swap ? row.b : row.a) +
        "]] & One[Array[" + (swap ? row.a : row.b) + "]])) => x.one()\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(row.same)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        const char* errs[] = {
          "return types that can't be combined into one type", NULL};
        DO(test_expected_errors(src.c_str(), "expr", errs));
      }
    }
  }
}

TEST_F(JoinedSignatureTest, TypeParameterReplacesTypeInsideNestedLambda)
{
  // In the iftype, A and C are equivalent, so the result with an A is used.
  // `L[L[Y]]` is a generic lambda type inside a copy of itself.
  const struct { const char* a; const char* c; bool ok; } rows[] =
  {
    {"(A, L[L[Y]])", "(C val, {[Z](Z, U8): {[W](W, Ph[Z]): Y}})", true},
    {"(A, L[L[Y]])", "(C val, {[Z](Z, U8): {[W](W, Ph[Z]): Z}})", false},

    // The union with an A is used, also inside another lambda type.
    {"L[L[(Y, (A | C val))]]",
      "{[Z](Z, U8): {[W](W, Ph[Z]): (Y, C val)}}", true},
    {"L[L[(Y, (A | C val))]]",
      "{[Z](Z, U8): {[W](W, Ph[Z]): (Z, C val)}}", false}
  };

  for(const auto& row : rows)
  {
    std::string a = std::string("Array[{[Y](Y, U8): ") + row.a + "}]";
    std::string c = std::string("Array[{[Y](Y, U8): ") + row.c + "}]";

    for(bool swap : {false, true})
    {
      std::string src = std::string(narrowed_types) +
        "type Ph[Z] is U8\n"
        "type L[X] is {[Y](Y, U8): X}\n"
        "interface S[X: Any #any]\n  fun one(): X\n"
        "primitive P\n  fun f[A: T[A] val](x: (S[" + (swap ? c : a) +
        "] & S[" + (swap ? a : c) + "])): " + a + " ? =>\n"
        "    let r = iftype A <: C val then x.one() else error end\n"
        "    r\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(row.ok)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        const char* errs[] = {
          "return types that can't be combined into one type", NULL};
        DO(test_expected_errors(src.c_str(), "expr", errs));
      }
    }
  }
}

TEST_F(JoinedSignatureTest, TypeParameterReplacesTypeInsideManyNestedLambdas)
{
  // Each M has the one before it twice, inside a new generic lambda type. The
  // work multiplies at each level if what was found for the first one isn't
  // used for the second.
  std::string aliases = "type M0[X, Z] is (X, Z)\n";

  for(int i = 1; i <= 20; i++)
  {
    std::string before = "M" + std::to_string(i - 1);
    aliases += "type M" + std::to_string(i) + "[X, Z] is {[Y](Y): (Array[(" +
      before + "[Y, Z], U8)] | Array[(" + before + "[Y, Z], U16)])}\n";
  }

  std::string a = "Array[(M20[U8, A] | M20[U8, C val])]";
  std::string c = "Array[M20[U8, C val]]";

  for(bool swap : {false, true})
  {
    std::string src = std::string(narrowed_types) + aliases +
      "interface S[X: Any #any]\n  fun one(): X\n"
      "primitive P\n  fun f[A: T[A] val](x: (S[" + (swap ? c : a) +
      "] & S[" + (swap ? a : c) + "])): " + a + " ? =>\n"
      "    let r = iftype A <: C val then x.one() else error end\n"
      "    r\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(JoinedSignatureTest, ResultsThatAreLongChainsOfAliases)
{
  // Each P and the Q with the same number are the same type. Comparing them
  // again wherever they occur takes twice as long with each number.
  std::string src = std::string(narrowed_types) +
    "interface S[X: Any #any]\n  fun one(): X\n"
    "type P0[X: Any #any] is (X | None)\n"
    "type Q0[X: Any #any] is (X | None)\n";

  for(int i = 1; i < 25; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);

    for(const char* t : {"P", "Q"})
      src += "type " + (t + n) + "[X: Any #any] is (Array[" + (t + p) +
        "[X]], Array[" + (t + p) + "[X]])\n";
  }

  src += "primitive P\n"
    "  fun f[A: T[A] val](x: (S[Array[P24[A]]] | S[Array[Q24[C val]]])) =>\n"
    "    iftype A <: C val then x.one() end\n"
    "  fun g(x: (S[Array[P24[C val]]] | S[Array[Q24[C val]]])) => x.one()\n";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(JoinedSignatureTest, IntersectionOfTwoTypeParametersThatAreOneType)
{
  // An intersection can't have both A and B, and only their order could choose
  // one.
  for(const char* receiver : {"(Has[A] & Has[B])", "(Has[B] & Has[A])",
    "(Has[A] & Has[B] & HasC)", "(HasC & Has[A] & Has[B])",
    "(Has[A] & HasC & Has[B])"})
  {
    for(const char* method : {"one", "many"})
    {
      SCOPED_TRACE(std::string(receiver) + "." + method);
      TearDown();
      SetUp();

      std::string src = std::string(narrowed_types) + "primitive P\n"
        "  fun f[A: T[A] val, B: T[B] val](x: " + receiver + ") =>\n"
        "    iftype (A, B) <: (C val, C val) then x." + method + "() end\n";
      const char* errs[] = {no_type, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

TEST_F(JoinedSignatureTest, IntersectionOfUnionAndOneOfItsMembers)
{
  // Only Wide's method takes a type argument that isn't a W. A receiver that
  // can be only a Wide has it, whichever methods the union has.
  const std::string decls =
    "class Wide\n"
    "  fun f[Z: Any val]() => None\n"
    "class Tag\n"
    "  fun tag f[Z: W val]() => None\n"
    "class Box\n"
    "  fun f[Z: W val]() => None\n";

  for(const char* constraint : {"((Wide | Tag) & Wide)",
    "((Tag | Wide) & Wide)", "(Wide & (Wide | Tag))", "(Wide & (Tag | Wide))",
    "((Wide | Box) & Wide)", "((Box | Wide) & Wide)"})
    check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q[X: " + constraint + "](x: X) => x.f[U8]()\n", NULL);
}

TEST_F(JoinedSignatureTest, UnionOfIntersectionWithOneMethodForATypeArgument)
{
  // Of the intersection's methods, only Each's takes a type argument that isn't
  // a W. It counts wherever it is, also when a more specific method than the
  // ones before it follows.
  const std::string decls =
    "interface Less\n"
    "  fun tag f[Z: W val](): (U8 | None)\n"
    "interface More\n"
    "  fun tag f[Z: W val](): U8\n"
    "interface Each\n"
    "  fun ref f[Z: Any val](): (U8 | None)\n";

  for(const char* isect : {"(Less & Each & More)", "(Less & More & Each)",
    "(Each & Less & More)", "(Each & More & Less)", "(More & Less & Each)",
    "(More & Each & Less)"})
  {
    for(const char* type : {"($I | Each)", "(Each | $I)", "$I"})
    {
      std::string receiver = with(type, "$I", isect);
      check_types(decls, {receiver.c_str()}, "x.f[U8]()", NULL);
    }
  }
}

TEST_F(JoinedSignatureTest, MethodThatTheReceiverCantCallNextToATypeArgument)
{
  // Only Text's and Few's methods take a String. A ref can't call the one of
  // Text, and Few's doesn't take the type argument.
  const std::string decls =
    "interface Num\n"
    "  fun tag f[Z: Any val](x: U8): U8\n"
    "interface Text\n"
    "  fun val f[Z: Any val](x: (U8 | String)): U8\n"
    "interface Few\n"
    "  fun box f[Z: W val](x: (U8 | String)): U8\n";

  for(const char* receiver : {"(Num ref & Few ref & Text ref)",
    "(Num ref & Text ref & Few ref)", "(Text ref & Few ref & Num ref)",
    "(Few ref & Text ref & Num ref)"})
  {
    check_types(decls, {receiver}, "x.f[U8](U8(1))", NULL);
    check_types(decls, {receiver}, "x.f[U8](\"\")",
      "argument not assignable to parameter");
  }
}

TEST_F(JoinedSignatureTest, NestedMethodThatTheReceiverCantCall)
{
  // Of Mut and Str, a val can only call Str's method, and that one doesn't
  // take a U8. Num's method has the same types as Mut's and Str's together.
  const std::string decls =
    "interface val Mut\n"
    "  fun ref f(x: U8): String\n"
    "interface val Str\n"
    "  fun f(x: String): String\n"
    "interface val Num\n"
    "  fun f(x: U8): (String | None)\n"
    "interface val Non\n"
    "  fun f(x: None): (String | None)\n";

  for(const char* constraint : {"(((Mut & Str) | Num) & Non)",
    "((Num | (Str & Mut)) & Non)", "(Non & ((Mut & Str) | Num))",
    "(Non & (Num | (Mut & Str)))"})
  {
    std::string src = std::string(prelude) + decls + "primitive Q\n"
      "  fun q[X: " + constraint + "](x: X) => x.f";
    check(src + "(None)\n", NULL);
    check(src + "(U8(1))\n", "argument not assignable to parameter");
  }
}

TEST_F(JoinedSignatureTest, UnionWithAnIntersectionThatRejectsATypeArgument)
{
  // An object can be an intersection of the two whose methods take only a W.
  const std::string decls =
    "interface One\n"
    "  fun f[Z: Any val](x: U8): (U8 | None)\n"
    "interface Few\n"
    "  fun f[Z: W val](x: U8): U8\n"
    "interface FewTag\n"
    "  fun tag f[Z: W val](x: (U8 | None)): (U8 | None)\n"
    "interface Two\n"
    "  fun f[Z: Any val](x: U8): (U8 | U16 | None)\n";

  check_types(decls, {"(One | (Few & FewTag) | Two)",
    "(One | (FewTag & Few) | Two)", "((Few & FewTag) | One | Two)",
    "(Two | One | (FewTag & Few))"}, "x.f[U8](1)",
    "type argument is outside its constraint");
}

TEST_F(JoinedSignatureTest, TypeArgumentThatAMemberOfANestedUnionRejects)
{
  // P is a W, but it isn't an Other, so TakesOther's method doesn't take it.
  // Both unions have TakesW first, with the same constraint.
  const std::string decls =
    "interface val Other\n"
    "  fun other()\n"
    "interface val TakesOther\n"
    "  fun f[Z: Other](x: Z): None\n"
    "interface val TakesW\n"
    "  fun f[Z: W](x: Z): None\n"
    "interface val TakesAny\n"
    "  fun f[Z: Any val](x: Z): None\n"
    "type WAny is (TakesW | TakesAny)\n"
    "type WOther is (TakesW | TakesOther)\n";

  for(const char* body : {"x.f(P)", "x.f[P](P)", "x.>f(P)", "x~f(P)",
    "x.f(where x = P)"})
  {
    check_types(decls, {"(WAny | WOther)", "(WOther | WAny)"}, body,
      "type argument is outside its constraint");
    check_types(decls, {"WAny", "(WAny | WAny)", "(WAny | TakesW)"}, body,
      NULL);
  }
}

TEST_F(JoinedSignatureTest, TypeArgumentThatAMemberOfANestedIntersectionTakes)
{
  const std::string decls =
    "interface val Other\n"
    "  fun other()\n"
    "interface val TakesOther\n"
    "  fun f[Z: Other](x: Z): None\n"
    "interface val TakesW\n"
    "  fun f[Z: W](x: Z): None\n"
    "type Both is (TakesOther & TakesW)\n";

  for(const char* body : {"x.f(P)", "x.f[P](P)", "x~f(P)"})
    check_types(decls, {"(TakesOther & Both)", "(Both & TakesOther)",
      "(TakesW & Both)", "(Both & TakesW)"}, body, NULL);
}

TEST_F(JoinedSignatureTest, ClassInAnIntersectionNextToTheSameMethod)
{
  // Only K tells that T is a U8, which the type that x.f() has to have needs.
  // The intersection that K is in starts with a method that's there already.
  const std::string decls =
    "interface val A\n"
    "  fun f(): U8\n"
    "trait val D[T: Any val]\n"
    "  fun f(): T\n"
    "class val K is D[U8]\n"
    "  fun f(): U8 => 1\n"
    "type AK is (A & K)\n"
    "type KA is (K & A)\n";

  for(const char* constraint : {"(A & AK & D[T])", "(AK & A & D[T])",
    "(A & KA & D[T])", "(KA & A & D[T])", "(D[T] & A & AK)", "(A & K & D[T])",
    "(A & AK & AK & D[T])"})
    check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q[T: Any val, X: " + constraint + "](x: X) =>\n"
      "    let y: T = x.f()\n", NULL);
}

TEST_F(JoinedSignatureTest, ClassesInAUnionBeforeTheMethodThatStays)
{
  // The receiver can't call R's method. A's method has a type of its own, so it
  // stays, but the classes still have to tell that T is a U8.
  const std::string decls =
    "trait val D[T: Any val]\n"
    "  fun f(x: U8): T\n"
    "interface val A\n"
    "  fun f(x: (U8 | None)): U8\n"
    "interface val B\n"
    "  fun f(x: U8): None\n"
    "interface val R\n"
    "  fun ref f(x: U8): U8 ?\n"
    "class val K is D[U8]\n"
    "  fun f(x: U8): U8 => x\n"
    "class val K1 is D[U8]\n"
    "  fun f(x: (U8 | None)): U8 => 1\n"
    "type AB is (A | B)\n"
    "type KK is (K1 | K)\n";

  for(const char* constraint : {"(AB & KK & A & D[T] & R)",
    "(A & AB & KK & D[T] & R)", "(AB & KK & A & D[T])", "(R & A & KK & D[T])"})
    check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q[T: Any val, X: " + constraint + "](x: X) =>\n"
      "    let y: T = x.f(1)\n", NULL);
}

// A match compares with the eq method of the object that the pattern is. If
// that can be any member of a union, the value has to fit the parameter of each
// one. An object of an intersection takes what fits one of them.
TEST_F(JoinedSignatureTest, EqOfAPatternTakesTypesThatCantBeCombined)
{
  static const char* const cant_match = "types that can't be combined into one "
    "type";
  static const char* const caps = "this capture violates capabilities";
  static const struct { const char* a; const char* b; const char* d;
    const char* pattern; const char* value; const char* error; } cases[] =
  {
    // Equivalent structs and pointers.
    {"S[W]", "S[H]", "None", "(A & B)", "S[W]", NULL},
    {"S[W]", "S[H]", "None", "(B & A)", "S[H]", NULL},
    {"S[W]", "S[H]", "None", "(A | B)", "S[W]", NULL},
    {"Pointer[W] tag", "Pointer[H] tag", "None", "(A & B)", "Pointer[W] tag",
      NULL},
    // The wider one is enough in an intersection.
    {"S[W] ref", "S[H] tag", "None", "(A & B)", "S[W] val", NULL},
    {"S[W] tag", "S[H] tag", "S[W] ref", "(A & B & D)", "S[W] val", NULL},
    // S[U8] isn't equivalent to S[W] or S[H].
    {"S[W]", "S[U8]", "S[W]", "((A & B) | D)", "S[W]", cant_match},
    {"S[W]", "S[U8]", "S[W]", "(D | (A & B))", "S[W]", cant_match},
    {"S[W]", "S[U8]", "None", "(A & B)", "S[W]", cant_match},
    {"S[W]", "S[H]", "S[U8]", "(A & B & D)", "S[W]", cant_match},
    {"S[W]", "S[U8]", "S[H]", "(A & B & D)", "S[W]", cant_match},
    // An object of (A & B) doesn't take the type of D.
    {"S[W] ref", "S[H] ref", "S[W] tag", "((A & B) | D)", "S[W] val", caps},
    {"S[W] ref", "S[H] ref", "S[W] tag", "((B & A) | D)", "S[W] val", caps},
    {"S[W] ref", "S[H] ref", "S[W] tag", "(D | (A & B))", "S[W] val", caps},
    {"S[W] ref", "S[H] ref", "S[W] tag", "(D | (B & A))", "S[W] val", caps},
    {"S[W] ref", "S[H] ref", "S[W] tag", "(AB | D)", "S[W] val", caps},
    {"S[W] ref", "S[H] ref", "S[W] tag", "((A & B) | D)", "S[W] ref", NULL},
    {"S[W] tag", "S[H] tag", "S[W] ref", "((A & B) | D)", "S[W] ref", NULL},
    // Each object has the method of D too.
    {"S[W] ref", "S[H] ref", "S[W] tag", "((A & D) | (B & D))", "S[W] val",
      NULL},
    {"S[W] ref", "S[H] ref", "S[W] tag", "((D & B) | (A & D))", "S[W] val",
      NULL}
  };

  for(const auto& c : cases)
  {
    check(std::string(prelude) +
      "struct S[T: Any val]\n"
      "  new create() => None\n"
      "type AB is (A & B)\n"
      "interface val A\n"
      "  fun eq(that: " + c.a + "): Bool\n"
      "  fun a()\n"
      "interface val B\n"
      "  fun eq(that: " + c.b + "): Bool\n"
      "  fun b()\n"
      "interface val D\n"
      "  fun eq(that: " + c.d + "): Bool\n"
      "  fun d()\n"
      "primitive Q\n"
      "  fun q(p: " + c.pattern + ", x: " + c.value + "): U8 =>\n"
      "    match x | p => 1 else 0 end\n", c.error);
  }

  // A pattern works if the value fits a branch of the types of both methods. An
  // Array[W] and an Array[H] are one type for the match.
  static const struct { const char* a; const char* b; const char* value;
    const char* error; } parts[] =
  {
    {"(Array[W] | None)", "(Array[H] | U8)", "Array[W]", NULL},
    {"(Array[W] | None)", "(Array[H] | U8)", "Array[H]", NULL},
    {"(Array[W] | None)", "(Array[U8] | U8)", "Array[W]", cant_match},
    {"(U8, (Array[W] | None))", "(U8, (Array[H] | U8))", "(U8, Array[W])",
      NULL},
    // The iso fits both, and Array[H] iso takes fewer arguments.
    {"(Array[W] ref | None)", "(Array[H] iso | U8)", "Array[W] iso", NULL},
    // No value is a C ref and a C val.
    {"(C ref | None)", "(C val | U8 | None)", "None", NULL},
    {"(CR | None)", "(C val | U8 | None)", "None", NULL},
    {"((C ref, U8) | None)", "((C val, U8) | U8 | None)", "None", NULL},
    {"((I1 ref & I2 ref) | None)", "(C val | U8 | None)", "None", NULL},
    {"(U8, (Array[W] | None))", "T2", "(U8, Array[W])", NULL}
  };

  for(const auto& c : parts)
  {
    for(const char* pattern : {"(A | B)", "(B | A)"})
      check(std::string(prelude) +
        "class C\n"
        "type CR is C ref\n"
        "type T2 is (U8, (Array[H] | U8))\n"
        "interface I1\n"
        "  fun i1()\n"
        "interface I2\n"
        "  fun i2()\n"
        "interface val A\n"
        "  fun eq(that: " + c.a + "): Bool\n"
        "  fun a()\n"
        "interface val B\n"
        "  fun eq(that: " + c.b + "): Bool\n"
        "  fun b()\n"
        "primitive Q\n"
        "  fun q(p: " + pattern + ", x: " + c.value + "): U8 =>\n"
        "    match consume x | p => 1 else 0 end\n", c.error);
  }

  // A consumed iso fits each of them, so the types of C and D are enough.
  for(const char* pattern : {"((A & B) | C | D)", "((B & A) | D | C)",
    "(C | (A & B) | D)", "(D | C | (B & A))"})
    check(std::string(prelude) +
      "interface val A\n"
      "  fun eq(that: Pointer[W] ref): Bool\n"
      "  fun a()\n"
      "interface val B\n"
      "  fun eq(that: Pointer[W] val): Bool\n"
      "  fun b()\n"
      "interface val C\n"
      "  fun eq(that: Pointer[W] iso): Bool\n"
      "  fun c()\n"
      "interface val D\n"
      "  fun eq(that: Pointer[H] iso): Bool\n"
      "  fun d()\n"
      "primitive Q\n"
      "  fun q(p: " + pattern + ", x: Pointer[W] iso): U8 =>\n"
      "    match consume x | p => 1 else 0 end\n", NULL);
}

// Members that have a type together count as one member with that type,
// wherever they are in the whole type.
TEST_F(JoinedSignatureTest, NestedMembersWithATypeCountAsOne)
{
  const char* decls =
    "interface val J1\n"
    "  fun i(): U8\n"
    "interface val J2\n"
    "  fun j(): U8\n"
    "class val K[X: Any val]\n"
    "  new val create() => None\n"
    "  fun i(): U8 => 1\n"
    "  fun j(): U8 => 2\n"
    "interface val A\n"
    "  fun eq(that: J1): Bool\n"
    "  fun f(): (Array[H] box | None)\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun eq(that: J2): Bool\n"
    "  fun f(): (Array[W] box | U8)\n"
    "  fun b()\n"
    "interface val C\n"
    "  fun f(): Array[W] val\n"
    "  fun c()\n"
    "interface val D\n"
    "  fun eq(that: K[W]): Bool\n"
    "  fun f(): U8\n"
    "  fun d()\n"
    "interface val E\n"
    "  fun eq(that: K[H]): Bool\n"
    "  fun f(): (Array[H] box | None | U8)\n"
    "  fun e()\n";

  // (A & B) takes a J1 or a J2, and a K[W] is both. D and E take
  // equivalent types.
  for(const char* type : {"(D | E | (A & B))", "(E | D | (B & A))",
    "((A & B) | D | E)", "(D | (A & B) | E)", "(E | (B & A) | D)"})
    check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q(p: " + type + ", x: K[W]): U8 =>\n"
      "    match x | p => 1 else 0 end\n", NULL);

  // (A & B & C) returns an Array[W] val, and (C & D) has no result. The result
  // of E includes those of all the others.
  DO(check_types(decls, {"((A & B & C) | (C & D) | E)",
    "((A & C & B) | (C & D) | E)", "((C & B & A) | (D & C) | E)",
    "((C & D) | (A & B & C) | E)", "((C & D) | E | (A & B & C))",
    "(E | (A & B & C) | (D & C))", "(E | (C & D) | (B & C & A))"},
    "let r: (Array[H] box | None | U8) = x.f()", NULL));
}

// Two ways to write one union are the same type, also with tuples.
TEST_F(JoinedSignatureTest, OneUnionWrittenInTwoWays)
{
  static const char* const pairs[][2] =
  {
    {"(Array[W] | Array[H] | (U8, U8))", "((U8, U8) | Array[H] | Array[W])"},
    {"(Array[W] | Array[H] | (U8, U8))", "(Array[H] | (U8, U8) | Array[W])"},
    {"(Array[W] | Array[H] | (U8, U8))", "(Array[W] | Array[H] | TU)"},
    {"(Array[W] | Array[H] | (U8, U8))", "(AWH | (U8, U8))"},
    {"(Array[W] | Array[H] | (U8, U8))", "(TU | AWH)"},
    {"(Array[W] | Array[H] | (U8, U8))", "(Array[WW] | Array[H] | (U8, U8))"},
    {"(Array[W] | Array[H] | ((U8 | None), U8))",
      "(Array[W] | Array[H] | ((None | U8), U8))"},
    {"(Array[W] | Array[H] | (Array[(U8 | None)], U8))",
      "(Array[W] | Array[H] | (Array[(None | U8)], U8))"}
  };

  for(const auto& p : pairs)
  {
    std::string decls = std::string(
      "type TU is (U8, U8)\n"
      "type WW is W\n"
      "type AWH is (Array[W] | Array[H])\n"
      "interface val A\n"
      "  fun f(): ") + p[0] + "\n  fun g(p: " + p[0] + ")\n  fun a()\n"
      "interface val B\n"
      "  fun f(): " + p[1] + "\n  fun g(p: " + p[1] + ")\n  fun b()\n";
    DO(check_types(decls, {"(A & B)", "(B & A)"}, "x.f()", NULL));
    DO(check_types(decls, {"(A | B)", "(B | A)"}, "x~g()", NULL));
  }
}

// An object of the intersection can have a default argument for the parameter
// that Without doesn't have. So only X and Y say what the parameter takes.
TEST_F(JoinedSignatureTest, EqOfAPatternWithoutAParameter)
{
  static const char* const names[] = {"X", "Y", "Without"};
  size_t order[] = {0, 1, 2};

  do
  {
    check(std::string(prelude) +
      "struct S[T: Any val]\n"
      "  new create() => None\n"
      "interface val X\n"
      "  fun eq(that: S[W] box): Bool\n"
      "  fun x()\n"
      "interface val Y\n"
      "  fun eq(that: S[H] box): Bool\n"
      "  fun y()\n"
      "interface val Without\n"
      "  fun eq(): Bool\n"
      "  fun w()\n"
      "primitive Q\n"
      "  fun q(p: (" + names[order[0]] + " & " + names[order[1]] + " & " +
      names[order[2]] + "), x: S[W]): U8 =>\n"
      "    match x | p => 1 else 0 end\n", NULL);
  } while(std::next_permutation(order, order + 3));
}

// The constraint of a type parameter can have a union in an intersection. The
// result of (A | B) is narrower than the other two, so it is the result. That
// can't depend on which two are joined first.
TEST_F(JoinedSignatureTest, NarrowestResultInAnyOrder)
{
  const std::string decls =
    "interface val A\n"
    "  fun f(): Array[W] box\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(): Array[H] box\n"
    "  fun b()\n"
    "interface val C\n"
    "  fun f(): None\n"
    "  fun c()\n"
    "interface val D\n"
    "  fun f(): U8\n"
    "  fun d()\n";

  std::string members[] = {"(A | B)", "(A | C)", "(A | D)"};
  std::sort(members, members + 3);

  do
  {
    check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q[Z: (" + members[0] + " & " + members[1] + " & " + members[2] +
      ")](z: Z) =>\n"
      "    let r: (Array[W] box | Array[H] box) = z.f()\n", NULL);
  } while(std::next_permutation(members, members + 3));
}

// The result of Y includes the one of Z, so it doesn't count. The ones of X and
// Z have no intersection. But X and Y together have a result that fits Z.
TEST_F(JoinedSignatureTest, IntersectionOfThreeInAnyOrder)
{
  const char* decls =
    "interface val X\n"
    "  fun f(): (Array[H] | U8)\n"
    "  fun g(p: (Array[H] | U8))\n"
    "  fun x()\n"
    "interface val Y\n"
    "  fun f(): (None | Array[H] | String)\n"
    "  fun g(p: (None | Array[H] | String))\n"
    "  fun y()\n"
    "interface val Z\n"
    "  fun f(): (None | Array[H] | Array[W])\n"
    "  fun g(p: (None | Array[H] | Array[W]))\n"
    "  fun z()\n";

  DO(check_types(decls, {"(X & Y & Z)", "(X & Z & Y)", "(Y & X & Z)",
    "(Y & Z & X)", "(Z & X & Y)", "(Z & Y & X)"}, "x.f()", no_type));
  DO(check_types(decls, {"(X | Y | Z)", "(X | Z | Y)", "(Y | X | Z)",
    "(Y | Z | X)", "(Z | X | Y)", "(Z | Y | X)"}, "x.g(Array[H])", NULL));
}

// Two results can conflict only in a part that the third one has no value for.
// So all three have to be intersected at once.
TEST_F(JoinedSignatureTest, ThirdMemberDecidesAConflict)
{
  static const struct { const char* x; const char* y; const char* z;
    const char* result; } cases[] =
  {
    // Each two of these conflict. Only U8 is in all three.
    {"(K1[W] | K2[W] | U8)", "(K1[H] | K3[W] | U8)", "(K2[H] | K3[H] | U8)",
      "U8"},
    {"((K1[W] | K2[W] | U8), U8)", "((K1[H] | K3[W] | U8), U8)",
      "((K2[H] | K3[H] | U8), U8)", "(U8, U8)"},
    // Only U8 is in all three.
    {"(Array[W] | U8)", "(Array[H] | U8 | None)", "(U8 | None | String)",
      "U8"},
    {"(Array[W] | U8 | String)", "(Array[H] | U8 | None)",
      "(U8 | None | String)", "U8"},
    {"(Array[W] | String | None)", "(Array[H] | String | None)",
      "(String | None | U8)", "(String | None)"},
    // The same in an element of a tuple.
    {"((Array[W] | U8 | String), U8)", "((Array[H] | U8 | None), U8)",
      "((U8 | None | String), U8)", "(U8, U8)"},
    // The same with aliases of tuples. The name of an alias doesn't matter.
    {"(T1 | None)", "(T2 | U16)", "(T3 | U32)", "(U8, U8)"},
    {"(T3 | None)", "(T2 | U16)", "(T1 | U32)", "(U8, U8)"},
    {"(T2 | None)", "(T3 | U16)", "(T1 | U32)", "(U8, U8)"},
    // The same with recursive aliases.
    {"R1", "T2", "T3", "(U8, U8)"},
    {"T3", "(R1 | U16)", "T2", "(U8, U8)"},
    {"R2", "(Array[H] | U8 | None)", "(None | String)", "None"},
    // Neither tuple is an Any val, but their intersection is one.
    {"(((C ref | U8), U8) | None)", "(((U8 | String ref), U8) | None)",
      "(Any val | None)", "((U8, U8) | None)"},
    // Each two tuples have an intersection, but all three have none.
    {"(((K1[W] | K2[W]), U8) | None)", "(((K1[W] | K3[W]), U8) | None)",
      "(((K2[W] | K3[W]), U8) | None)", "None"},
    // X and Y are one union, written in two ways.
    {"(Array[W] | Array[H] | String)", "(Array[H] | Array[W] | String)",
      "(Array[W] box | U8)", "(Array[W] | Array[H])"},
    // C ref and C val differ only by their capability. That doesn't leave out a
    // part of a result, also if the other ones include it.
    {"(C ref | None)", "(C ref | U8)", "(C ref | C val)", NULL},
    // The part with an Array[W] and an Array[H] is in all three.
    {"(Array[W] | U8)", "(String | None | Array[H])",
      "(Array[W] | U8 | Array[H] box)", NULL},
    {"(Array[W] | U8)", "(Array[H] | None)", "(Array[W] box | String)", NULL}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(
      "class C\n"
      "class val K1[T: Any val]\n"
      "class val K2[T: Any val]\n"
      "class val K3[T: Any val]\n"
      "type T1 is ((Array[W] | U8 | String), U8)\n"
      "type T2 is ((Array[H] | U8 | None), U8)\n"
      "type T3 is ((U8 | None | String), U8)\n"
      "type R1 is ((Array[W] | U8 | Array[R1] val), U8)\n"
      "type R2 is (Array[W] | None | Array[R2] val)\n"
      "interface val X\n"
      "  fun f(): ") + c.x + "\n  fun x()\n"
      "interface val Y\n"
      "  fun f(): " + c.y + "\n  fun y()\n"
      "interface val Z\n"
      "  fun f(): " + c.z + "\n  fun z()\n";
    std::string body = std::string("let r: ") +
      ((c.result != NULL) ? c.result : "Any tag") + " = x.f()";
    DO(check_types(decls, {"(X & Y & Z)", "(X & Z & Y)", "(Y & X & Z)",
      "(Y & Z & X)", "(Z & X & Y)", "(Z & Y & X)"}, body.c_str(),
      (c.result != NULL) ? NULL : no_type));
  }
}

// With too many branches, a call is an error. The number of branches doesn't
// depend on the order of the types.
TEST_F(JoinedSignatureTest, IntersectionOfUnionsWithManyBranches)
{
  // A value of the result can have the types of up to three of the `shared`
  // interfaces.
  static const struct { int shared; const char* error; } cases[] =
  {
    {8, NULL},
    {20, too_many_types}
  };

  for(const auto& c : cases)
  {
    std::string decls;
    std::string all;

    for(int i = 0; i < c.shared; i++)
    {
      std::string n = std::to_string(i);
      decls += "interface val P" + n + "\n  fun p" + n + "()\n";
      all += "P" + n + " | ";
    }

    static const char* own[] = {"U8", "(U16 | U32)", "String"};

    for(int i = 0; i < 3; i++)
    {
      std::string n = std::to_string(i);
      decls += "interface val M" + n + "\n  fun f(): (" + all + own[i] +
        ")\n  fun m" + n + "()\n";
    }

    DO(check_types(decls, {"(M0 & M1 & M2)", "(M0 & M2 & M1)",
      "(M1 & M0 & M2)", "(M1 & M2 & M0)", "(M2 & M0 & M1)", "(M2 & M1 & M0)"},
      "let r: Any val = x.f()", c.error));
  }
}

// X2's result includes the one of X. So the type of Z only has to cover the
// other members of the intersection, in each order of those.
TEST_F(JoinedSignatureTest, MemberCoversWhatCounts)
{
  const char* decls =
    "struct S[T: Any val]\n"
    "  new create() => None\n"
    "interface val X\n"
    "  fun f(): (Array[W] | Array[H])\n"
    "  fun p(s: S[W] ref)\n"
    "  fun x()\n"
    "interface val X2\n"
    "  fun f(): (U8 | Array[H])\n"
    "  fun p(s: S[W] tag)\n"
    "  fun x2()\n"
    "interface val Y\n"
    "  fun f(): Array[W]\n"
    "  fun p(s: S[H] tag)\n"
    "  fun y()\n"
    "interface val Z\n"
    "  fun f(): (Array[W] | Array[H])\n"
    "  fun p(s: S[W] val)\n"
    "  fun z()\n";
  auto types = {"((X & X2 & Y) | Z)", "((X & Y & X2) | Z)",
    "((X2 & X & Y) | Z)", "((X2 & Y & X) | Z)", "((Y & X & X2) | Z)",
    "(Z | (Y & X2 & X))"};

  DO(check_types(decls, types, "x.f()", NULL));
  DO(check_types(decls, types, "x~p()", NULL));
}

// Each of these has an Array[W] and an Array[H] to join, however deep the
// constraint is, on the left side or on the right side.
TEST_F(JoinedSignatureTest, NestedConstraintWithoutAResult)
{
  std::string decls;
  std::string constraint = "L0";
  std::string right = "L0";

  for(int i = 0; i <= 24; i++)
  {
    std::string n = std::to_string(i);
    decls += "interface val L" + n + "\n"
      "  fun f(): Array[" + (((i % 2) == 0) ? "H" : "W") + "]\n"
      "  fun m" + n + "()\n";

    if(i == 0)
      continue;

    const char* op = ((i % 2) == 0) ? " | " : " & ";
    constraint = "(" + constraint + op + "L" + n + ")";
    right = "(L" + n + op + right + ")";

    if((i <= 6) || (i == 24))
    {
      check(std::string(prelude) + decls + "primitive Q\n"
        "  fun q[Z: " + constraint + "](z: Z) => z.f()\n", no_type);
      check(std::string(prelude) + decls + "primitive Q\n"
        "  fun q[Z: " + right + "](z: Z) => z.f()\n", no_type);
    }
  }
}

// The types of X and Z have the same names, but they are in different packages.
// X with Y has too many branches, and X with Z doesn't. The order of the `use`
// commands doesn't matter either.
TEST_F(JoinedSignatureTest, LimitOnBranchesDoesNotDependOnOrder)
{
  std::string p1;
  std::string p2;
  std::string y;
  std::string names;
  std::string others;

  for(int i = 0; i < 40; i++)
  {
    std::string n = std::to_string(i);
    p1 += "interface val S" + n + "\n  fun s" + n + "()\n";
    p2 += "class val S" + n + "\n";
    y += "interface val O" + n + "\n  fun o" + n + "()\n";
    names += "S" + n + " | ";
    others += "O" + n + " | ";
  }

  p1 += "interface val X\n  fun f(): (" + names + "U8)\n  fun x()\n";
  p2 += "interface val Z\n  fun f(): (" + names + "U8)\n  fun z()\n";
  y += "interface val Y\n  fun f(): (" + others + "U8)\n  fun y()\n";

  for(const char* uses : {"use p1 = \"p1\"\nuse p2 = \"p2\"\n",
    "use p2 = \"p2\"\nuse p1 = \"p1\"\n"})
  {
    TearDown();
    SetUp();
    add_module("p1", p1.c_str());
    add_module("p2", p2.c_str());

    std::string src = std::string(uses) + prelude + y + "primitive Q\n";
    size_t count = 0;

    for(const char* type : {"(p1.X & Y & p2.Z)", "(p1.X & p2.Z & Y)",
      "(Y & p1.X & p2.Z)", "(Y & p2.Z & p1.X)", "(p2.Z & p1.X & Y)",
      "(p2.Z & Y & p1.X)"})
      src += "  fun q" + std::to_string(count++) + "(x: " + type + ") =>\n"
        "    let r: Any val = x.f()\n";

    DO(test_error(src.c_str(), "expr"));
    ASSERT_EQ(count, errors_get_count(opt.check.errors));

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
      ASSERT_NE((void*)NULL, strstr(e->msg, too_many_types)) << e->msg;
  }
}

// The results of Tr and E name the type parameter, so the one of (C1 | C2) adds
// nothing to them. Without it, the two have an intersection.
TEST_F(JoinedSignatureTest, ResultThatOthersCoverBeforeTheyAreIntersected)
{
  const std::string decls =
    "trait val Tr[A: Any val]\n"
    "  fun f(): (Array[A] val | None)\n"
    "trait val E[A: Any val]\n"
    "  fun f(): (Array[A] val | U8)\n"
    "class val C1 is (Tr[C1] & E[C1])\n"
    "  new val create() => None\n"
    "  fun f(): Array[C1] val => recover val Array[C1] end\n"
    "class val C2 is (Tr[C2] & E[C2])\n"
    "  new val create() => None\n"
    "  fun f(): Array[C2] val => recover val Array[C2] end\n";

  check(std::string(prelude) + decls + "primitive Q\n"
    "  fun q[T: (Tr[T] & (C1 | C2) & E[T])](x: T) =>\n"
    "    let r: Any val = x.f()\n", NULL);
}

// Types for results and parameters with different capabilities.
static const char* const cap_types =
  "interface I1\n"
  "  fun i1()\n"
  "interface I2\n"
  "  fun i2()\n"
  "interface I3\n"
  "  fun i3()\n"
  "interface Any1\n"
  "interface Any2\n"
  "class CC is (I1 & I2)\n"
  "  new create() => None\n"
  "  fun i1() => None\n"
  "  fun i2() => None\n"
  "class C3\n"
  "  fun i3() => None\n"
  "class Origin\n"
  "type AI1 is I1\n"
  "type I13 is (I1 val & I3 val)\n";

static const char* const not_sub = "right side must be a subtype of left side";

// A value with both types has the narrower one of their capabilities.
TEST_F(JoinedSignatureTest, ResultsWithDifferentCapabilities)
{
  // The result is a `fits`, and no `too_much`.
  static const struct { const char* a; const char* b; const char* fits;
    const char* too_much; } cases[] =
  {
    {"I1 val", "I2 box", "(I1 val & I2 val)", "I1 ref"},
    {"I1 ref", "I2 box", "(I1 ref & I2 ref)", "I1 val"},
    {"I1 box", "I2 tag", "(I1 box & I2 box)", "I2 val"},
    {"I1 val", "I2 tag", "(I1 val & I2 val)", "I2 ref"},
    {"I1 trn", "I2 box", "(I1 box & I2 box)", "I2 ref"},
    {"I1 iso", "I2 tag", "(I1 tag & I2 tag)", "I1 box"},
    {"AI1 val", "I2 box", "(I1 val & I2 val)", "I1 ref"},
    // A `^` only changes an iso or a trn, and a trn! is a box.
    {"I1 val^", "I2 box", "(I1 val & I2 val)", "I1 ref"},
    {"I1 ref", "I2 box^", "(I1 ref & I2 ref)", "I1 val"},
    {"I1 ref^", "CC box", "CC ref", "CC val"},
    {"I1 trn!", "I2 tag", "(I1 box & I2 box)", "I2 val"},
    {"I1 iso!", "I2 ref", "(I1 ref & I2 ref)", "I2 val"},
    {"(I1 val^, U8)", "(CC box, U8)", "(CC val, U8)", "(CC ref, U8)"},
    // A class provides the type. Then the value is of that class.
    {"I1 val", "CC box", "CC val", "CC ref"},
    {"I1 box", "CC tag", "CC box", "CC val"},
    {"I1 ref", "CC box", "CC ref", "CC val"},
    // Several members.
    {"(I1 val & I3 val)", "I2 box", "(I1 val & I2 val & I3 val)", "I2 ref"},
    {"I13", "I2 box", "(I1 val & I2 val & I3 val)", "I2 ref"},
    {"(AI1 val & I3 val)", "I2 box", "(I1 val & I2 val & I3 val)", "I2 ref"},
    {"(I1 val & I2 val)", "CC box", "CC val", "CC ref"},
    {"(I1 box & I2 box)", "CC tag", "CC box", "CC val"},
    // Each branch of a union by itself.
    {"(I1 val | None)", "(I2 box | None)", "((I1 val & I2 val) | None)",
      "(I2 val | U8)"},
    {"(I1 val | None)", "(CC box | None)", "(CC val | None)",
      "(CC ref | None)"},
    {"(I1 val | U8)", "(C3 box | U8)", "U8", "I1 val"},
    {"(I13 | None)", "(I2 box | U8)", "(I1 val & I2 val & I3 val)", "I2 ref"},
    // Elements of tuples.
    {"(I1 val, U8)", "(I2 box, U8)", "((I1 val & I2 val), U8)",
      "(I1 ref, U8)"},
    {"(U8, (I1 val, U8))", "(U8, (CC box, U8))", "(U8, (CC val, U8))",
      "(U8, (CC ref, U8))"},
    // An interface without methods applies to each element.
    {"Any1 val", "(I1 box, U8)", "(I1 val, U8)", "(I1 ref, U8)"},
    {"Any1 val", "(CC box, (I1 tag, U8))", "(CC val, (I1 val, U8))",
      "(CC ref, (I1 val, U8))"},
    {"(Any1 val & Any2 val)", "(I1 box, U8)", "(I1 val, U8)", "(I1 ref, U8)"},
    {"(Any1 val | None)", "((I1 box, U8) | U16)", "((I1 val, U8) | U16)",
      "(I1 val, U8)"}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(cap_types) +
      "interface A\n  fun f(): " + c.a + "\n  fun a()\n"
      "interface B\n  fun f(): " + c.b + "\n  fun b()\n";

    for(const char* call : {"x.f()", "x~f()()"})
    {
      DO(check_types(decls, {"(A & B)", "(B & A)"},
        (std::string("let r: ") + c.fits + " = " + call).c_str(), NULL));
      DO(check_types(decls, {"(A & B)", "(B & A)"},
        (std::string("let r: ") + c.too_much + " = " + call).c_str(), not_sub));
    }
  }
}

// Without a `^`, no capability fits both types. But a method that returns a
// consumed iso can have both results, so it's an error, also if other members
// of a union are left.
TEST_F(JoinedSignatureTest, ResultsWithCapabilitiesThatExcludeEachOther)
{
  static const char* const pairs[][2] =
  {
    {"I1 ref", "I2 val"},
    {"I1 ref", "CC val"},
    {"CC ref", "CC val"},
    {"I1 iso", "I2 ref"},
    {"I1 iso^", "I2 val"},
    {"I1 iso^", "CC val"},
    {"Any1 ref", "Any2 val"},
    {"(I1 ref & I3 ref)", "I2 val"},
    {"(I1 ref | None)", "(I2 val | None)"},
    {"(I1 ref | None)", "(CC val | None)"},
    {"((I1 ref, U8) | None)", "((CC val, U8) | None)"},
    {"(Any1 ref | None)", "((I1 val, U8) | None)"},
    {"(I1 ref, U8)", "(CC val, U8)"},
    {"Any1 ref", "(I1 val, U8)"},
    {"Any1 val", "(I1 ref, U8)"}
  };

  for(const auto& p : pairs)
  {
    std::string decls = std::string(cap_types) +
      "interface A\n  fun f(): " + p[0] + "\n  fun a()\n"
      "interface B\n  fun f(): " + p[1] + "\n  fun b()\n";
    DO(check_types(decls, {"(A & B)", "(B & A)"}, "x.f()", no_type));
  }
}

// No value has both types, whatever their capabilities are.
TEST_F(JoinedSignatureTest, ResultsWithoutAValueAndWithDifferentCapabilities)
{
  static const char* const pairs[][2] =
  {
    // The class doesn't provide the interface.
    {"I1 val", "C3 box"},
    // A tuple isn't an interface that has methods.
    {"I1 val", "(I1 box, U8)"}
  };

  for(const auto& p : pairs)
  {
    std::string decls = std::string(cap_types) +
      "interface A\n  fun f(): " + p[0] + "\n  fun a()\n"
      "interface B\n  fun f(): " + p[1] + "\n  fun b()\n";
    DO(check_types(decls, {"(A & B)", "(B & A)"}, "x.f()", no_type));
  }
}

// The result has the viewpoint, if any, of the type whose capability it gets.
// That capability is right whatever the viewpoint starts from.
TEST_F(JoinedSignatureTest, ResultsThatAreViewpointsWithDifferentCapabilities)
{
  static const struct { const char* a; const char* b; const char* fits;
    const char* too_much; } cases[] =
  {
    {"$->I1 ref", "$->I2 box", "($->I1 ref & $->I2 ref)", "I1 ref"},
    {"$->I1 ref", "I2 box", "($->I1 ref & $->I2 ref)", "I2 val"},
    {"$->I1 ref", "I2 tag", "($->I1 ref & $->I2 ref)", "I2 ref"},
    {"$->$->I1 ref", "$->$->I2 box", "($->$->I1 ref & $->$->I2 ref)",
      "I1 ref"},
    {"($->I1 ref & $->I3 ref)", "I2 box",
      "($->I1 ref & $->I2 ref & $->I3 ref)", "I2 ref"},
    {"$->I1 box", "I2 val", "(I1 val & I2 val)", "I1 ref"},
    {"$->I1 val", "$->I2 box", "(I1 val & I2 val)", "I1 ref"},
    {"$->I1 trn!", "I2 tag", "($->I1 box & $->I2 box)", "I2 ref"},
    {"$->I1 ref", "$->CC box", "$->CC ref", "CC ref"},
    {"$->I1 ref", "CC box", "$->CC ref", "CC val"},
    {"($->I1 ref | None)", "(I2 box | None)",
      "(($->I1 ref & $->I2 ref) | None)", "(I2 val | None)"},
    {"($->I1 ref, U8)", "(I2 box, U8)", "(($->I1 ref & $->I2 ref), U8)",
      "(I2 val, U8)"},
    {"$->Any1 ref", "(I1 box, CC tag)", "($->I1 ref, $->CC ref)",
      "(I1 val, CC tag)"},
    {"$->I1 ref", "I2 val", NULL, NULL},
    {"$->I1 box", "I2 ref", NULL, NULL},
    {"$->I1 ref", "CC val", NULL, NULL}
  };

  for(const auto& c : cases)
  {
    // The viewpoint of a type parameter, and the one of a field.
    static const struct { const char* origin; const char* decls; } uses[] =
    {
      {"T", "interface A[T: Origin #read]\n  fun f(): $A\n  fun a()\n"
        "interface B[T: Origin #read]\n  fun f(): $B\n  fun b()\n"
        "primitive Q\n"
        "  fun q[T: Origin #read](x: $X) =>\n    $DO\n"},
      {"this", "interface A\n  fun f(): $A\n  fun a()\n"
        "interface B\n  fun f(): $B\n  fun b()\n"
        "class Q\n"
        "  var x: $X\n"
        "  new create(x': $X) => x = x'\n"
        "  fun q() =>\n    $DO\n"}
    };

    for(const auto& u : uses)
    {
      bool is_this = strcmp(u.origin, "this") == 0;

      for(const char* x : {"(A[T] & B[T])", "(B[T] & A[T])"})
      {
        std::string src = with(u.decls, "$X",
          is_this ? with(x, "[T]", "") : x);
        src = with(with(src, "$A", with(c.a, "$", u.origin)), "$B",
          with(c.b, "$", u.origin));
        src = std::string(prelude) + cap_types + src;

        if(c.fits == NULL)
        {
          DO(check(with(src, "$DO", "x.f()"), no_type));
          continue;
        }

        DO(check(with(src, "$DO", "let r: " + with(c.fits, "$", u.origin) +
          " = x.f()"), NULL));
        DO(check(with(src, "$DO", std::string("let r: ") + c.too_much +
          " = x.f()"), not_sub));
      }
    }
  }
}

// T->T->I2 ref always has the capability of T->I1 ref. If the capability of an
// I3 box has to change, only the order could pick which of the two viewpoints
// it gets, so that's an error.
TEST_F(JoinedSignatureTest, ResultsWithTwoViewpointsAndOneCapability)
{
  const std::string decls = std::string(cap_types) +
    "interface A[T: Origin #read]\n  fun f(): T->I1 ref\n  fun a()\n"
    "interface B[T: Origin #read]\n  fun f(): T->T->I2 ref\n  fun b()\n"
    "interface C[T: Origin #read]\n  fun f(): T->I2 ref\n  fun c()\n"
    "interface D[T: Origin #read]\n  fun f(): I3 box\n  fun d()\n";

  static const struct { const char* x; const char* body; const char* error; }
    cases[] =
  {
    {"(A[T] & B[T])", "let r: (T->I1 ref & T->T->I2 ref) = x.f()", NULL},
    {"(B[T] & A[T])", "let r: (T->I1 ref & T->T->I2 ref) = x.f()", NULL},
    {"(A[T] & B[T] & D[T])", "x.f()", no_type},
    {"(B[T] & D[T] & A[T])", "x.f()", no_type},
    {"(D[T] & B[T] & A[T])", "x.f()", no_type},
    // Two members with one viewpoint.
    {"(A[T] & C[T] & D[T])",
      "let r: (T->I1 ref & T->I2 ref & T->I3 ref) = x.f()", NULL},
    {"(D[T] & C[T] & A[T])",
      "let r: (T->I1 ref & T->I2 ref & T->I3 ref) = x.f()", NULL}
  };

  for(const auto& c : cases)
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q[T: Origin #read](x: " + c.x + ") =>\n    " + c.body + "\n",
      c.error));
}

// If T is a ref, A returns an I1 trn^. A trn^ doesn't narrow other types, so
// there's no result with an I2 tag.
TEST_F(JoinedSignatureTest, ResultsWithAnEphemeralViewpoint)
{
  for(const char* a : {"View[T, I1 trn]^", "T->I1 trn^"})
  {
    const std::string decls = std::string(cap_types) +
      "type View[T: Origin #read, X: Any #any] is T->X\n"
      "interface A[T: Origin #read]\n  fun f(): " + a + "\n  fun a()\n"
      "interface B[T: Origin #read]\n  fun f(): I2 tag\n  fun b()\n";

    for(const char* x : {"(A[T] & B[T])", "(B[T] & A[T])"})
      DO(check(std::string(prelude) + decls + "primitive Q\n"
        "  fun q[T: Origin #read](x: " + x + ") =>\n    x.f()\n", no_type));
  }
}

// The operand of a match on a pattern of type (A | B) needs the types that the
// eq methods of both take.
TEST_F(JoinedSignatureTest, EqOfAPatternTakesTypesWithDifferentCapabilities)
{
  static const char* const cant_match = "take types that can't be combined "
    "into one type";
  static const char* const caps = "this capture violates capabilities";
  static const struct { const char* a; const char* b; const char* value;
    const char* error; } cases[] =
  {
    {"I1 val", "I2 box", "CC val", NULL},
    {"I1 val", "I2 box", "(CC val | None)", NULL},
    {"I1 val", "I2 box", "CC ref", caps},
    {"I1 val", "CC box", "CC val", NULL},
    {"I1 val", "CC box", "CC ref", caps},
    {"(I1 val & I3 val)", "I2 box", "(I1 val & I2 val & I3 val)", NULL},
    {"(I1 val | None)", "(I2 box | None)", "(CC val | None)", NULL},
    {"(I1 val, U8)", "(I2 box, U8)", "(CC val, U8)", NULL},
    {"Any1 val", "(I1 box, U8)", "(CC val, U8)", NULL},
    {"I1 ref", "I2 val", "CC val", cant_match}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(cap_types) +
      "interface val A\n  fun eq(that: " + c.a + "): Bool\n  fun a()\n"
      "interface val B\n  fun eq(that: " + c.b + "): Bool\n  fun b()\n";

    for(const char* pattern : {"(A | B)", "(B | A)"})
      DO(check(std::string(prelude) + decls + "primitive Q\n"
        "  fun q(p: " + pattern + ", x: " + c.value + "): U8 =>\n"
        "    match x | p => 1 else 0 end\n", c.error));
  }
}

// The type for an argument without one of its own is narrowed like a result.
TEST_F(JoinedSignatureTest, ArgumentsForParametersWithDifferentCapabilities)
{
  static const struct { const char* a; const char* b; const char* error; }
    pairs[] =
  {
    {"(I1 val & I3 val)", "I2 box", NULL},
    {"(I1 val & I3 val)", "I2 ref", NULL},
    {"Any1 val", "(I1 box, U8)", NULL},
    {"I1 val", "CC box", NULL},
    // A part of the union has two types that aren't one.
    {"Array[W] box", "Array[H] box", no_context}
  };

  for(const auto& c : pairs)
  {
    std::string decls = std::string(cap_types) +
      "interface val A\n  fun f(p: (Array[U8] val | " + c.a + "))\n  fun a()\n"
      "interface val B\n  fun f(p: (Array[U8] val | " + c.b + "))\n  fun b()\n";
    DO(check_types(decls, {"(A | B)", "(B | A)"}, "x.f([1])", c.error));
  }

  static const struct { const char* a; const char* b; const char* d;
    const char* arg; const char* error; } cases[] =
  {
    {"Seq[U8] ref", "Array[U8] box", "Any1 tag", "[1]", NULL},
    {"Array[W] box", "Array[W] tag", "Seq[W] ref", "[]", NULL},
    // The two arrays aren't one type, and nothing says which one stays.
    {"Array[W] box", "Array[H] box", "Seq[W] ref", "[]", no_context}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(cap_types) +
      "interface val A\n  fun f(p: " + c.a + ")\n  fun a()\n"
      "interface val B\n  fun f(p: " + c.b + ")\n  fun b()\n"
      "interface val D\n  fun f(p: " + c.d + ")\n  fun d()\n";
    DO(check_types(decls, {"(A | B | D)", "(A | D | B)", "(B | A | D)",
      "(B | D | A)", "(D | A | B)", "(D | B | A)"},
      with("x.f($)", "$", c.arg).c_str(), c.error));
  }
}

TEST_F(JoinedSignatureTest, ResultsOfThreeMembersWithDifferentCapabilities)
{
  static const struct { const char* a; const char* b; const char* d;
    const char* fits; const char* error; } cases[] =
  {
    {"I1 val", "I2 box", "I3 tag", "(I1 val & I2 val & I3 val)", NULL},
    {"I1 box", "I2 box", "I3 ref", "(I1 ref & I2 ref & I3 ref)", NULL},
    {"I1 val", "I2 box", "CC tag", "CC val", NULL},
    {"I1 tag", "CC box", "I2 ref", "CC ref", NULL},
    {"Any1 val", "(I1 box, U8)", "(I2 tag, U8)", "((I1 val & I2 val), U8)",
      NULL},
    // The two arrays aren't one type, and nothing says which one stays.
    {"Array[W] box", "Array[H] box", "Seq[W] ref", NULL, no_type},
    {"I1 ref", "I2 box", "I3 val", NULL, no_type}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(cap_types) +
      "interface A\n  fun f(): " + c.a + "\n  fun a()\n"
      "interface B\n  fun f(): " + c.b + "\n  fun b()\n"
      "interface D\n  fun f(): " + c.d + "\n  fun d()\n";
    std::string body = (c.fits == NULL) ? "x.f()" :
      std::string("let r: ") + c.fits + " = x.f()";
    DO(check_types(decls, {"(A & B & D)", "(A & D & B)", "(B & A & D)",
      "(B & D & A)", "(D & A & B)", "(D & B & A)"}, body.c_str(), c.error));
  }
}

// (I1 & I3) has all that J has, and so J doesn't count. But J alone has more
// than I1. Only I1 names the parameter `a`.
TEST_F(JoinedSignatureTest, ResultThatOnlyAnIntersectionStandsFor)
{
  for(const char* caps : {"val val", "val box", "box val"})
  {
    std::string cap = std::string(caps).substr(0, 3);
    std::string j_cap = std::string(caps).substr(4);
    std::string decls =
      "interface I1\n  fun i1(a: U8): U8\n"
      "interface I3\n  fun i3(): U8\n"
      "interface J\n  fun i1(b: U8): U8\n  fun i3(): (U8 | None)\n"
      "interface A\n"
      "  fun f(): ((I1 " + cap + " & I3 " + cap + ") | U8)\n  fun a()\n"
      "interface B\n"
      "  fun f(): (J " + j_cap + " | U16)\n  fun b()\n";
    DO(check_types(decls, {"(A & B)", "(B & A)"},
      "let r: (I1 val & I3 val) = x.f()",
      NULL));
    DO(check_types(decls, {"(A & B)", "(B & A)"}, "x.f().i1(where a = 1)",
      NULL));
  }
}

// The narrower capability is also the one that later viewpoints start from.
TEST_F(JoinedSignatureTest, NarrowedResultBelowAnotherViewpoint)
{
  const std::string decls = std::string(cap_types) +
    "interface A\n  fun f(): I1 val\n  fun a()\n"
    "interface B\n  fun f(): this->I2\n  fun b()\n";

  for(const char* x : {"(A box & B box)", "(B box & A box)"})
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q(x: " + x + ") =>\n"
      "    let r = x.f()\n"
      "    let g = {()(r) => let s: I2 val = r }\n"
      "    let o = object\n"
      "        let y: (I1 val & I2 val) = r\n"
      "        fun z() => let s: I2 val = y\n"
      "      end\n", NULL));
}

// Parameters that are viewpoints are narrowed like results that are viewpoints.
TEST_F(JoinedSignatureTest, ParametersThatAreViewpoints)
{
  static const struct { const char* a; const char* b; const char* body;
    const char* error; } cases[] =
  {
    {"fun f(p: ({(U8): U8} box | T->I1 ref))",
      "fun f(p: ({(U8): U8} box | I2 box))", "x.f({(n) => n})", NULL},
    {"fun f(p: ({(U8): U8} box | T->I1 ref))",
      "fun f(p: ({(U8): U8} box | I2 val))", "x.f({(n) => n})", no_context},
    {"fun eq(that: T->I1 ref): Bool", "fun eq(that: I2 box): Bool",
      "match v | x => None end", NULL},
    {"fun eq(that: T->I1 ref): Bool", "fun eq(that: I2 val): Bool",
      "match v | x => None end", "types that can't be combined into one type"}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(cap_types) +
      "interface val A[T: Origin #read]\n  " + c.a + "\n  fun a()\n"
      "interface val B[T: Origin #read]\n  " + c.b + "\n  fun b()\n";

    for(const char* x : {"(A[T] | B[T])", "(B[T] | A[T])"})
      DO(check(std::string(prelude) + decls + "primitive Q\n"
        "  fun q[T: Origin #read](x: " + x + ", v: T->CC ref) =>\n"
        "    " + c.body + "\n", c.error));
  }
}

// The class of the value is known from two members. Its capability comes from
// the third one. It's an error if that one doesn't decide it, or if the two
// aren't one class.
TEST_F(JoinedSignatureTest, ResultsOfOneClassBelowTwoViewpoints)
{
  static const struct { const char* a; const char* b; const char* d;
    const char* fits; const char* error; } cases[] =
  {
    {"T->CC box", "U->CC box", "I1 val", "CC val", NULL},
    {"T->CC box", "U->CC box", "I1 val", "CC ref", not_sub},
    {"T->CC box", "U->CC box", "I1 box", NULL, no_type},
    {"T->Array[W] box", "U->Array[H] box", "Seq[W] val", NULL, no_type}
  };

  for(const auto& c : cases)
  {
    std::string params = "[T: Origin #read, U: Origin #read]";
    std::string decls = std::string(cap_types) +
      "interface A" + params + "\n  fun f(): " + c.a + "\n  fun a()\n"
      "interface B" + params + "\n  fun f(): " + c.b + "\n  fun b()\n"
      "interface D" + params + "\n  fun f(): " + c.d + "\n  fun d()\n";
    std::string body = (c.fits == NULL) ? "x.f()" :
      std::string("let r: ") + c.fits + " = x.f()";

    for(const char* x : {"(A[T, U] & B[T, U] & D[T, U])",
      "(B[T, U] & D[T, U] & A[T, U])", "(D[T, U] & B[T, U] & A[T, U])"})
      DO(check(std::string(prelude) + decls + "primitive Q\n"
        "  fun q" + params + "(x: " + x + ") =>\n    " + body + "\n",
        c.error));
  }
}

// A and B together return what C returns alone. C still counts next to D,
// because only its result is narrower than D's.
TEST_F(JoinedSignatureTest, MemberThatReturnsWhatOthersReturnTogether)
{
  const std::string decls =
    "interface A\n  fun f(): Array[W] box\n  fun a()\n"
    "interface B\n  fun f(): Seq[W] ref\n  fun b()\n"
    "interface C\n  fun ref f(): Array[W] ref\n  fun c()\n"
    "interface D\n  fun f(): Array[H] box\n  fun d()\n";
  std::vector<std::string> members = {"A", "B", "C", "D"};

  do
  {
    std::string x = "(" + members[0] + " & " + members[1] + " & " +
      members[2] + " & " + members[3] + ")";
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q(x: " + x + ") =>\n    let r: Array[W] ref = x.f()\n", NULL));
  } while(std::next_permutation(members.begin(), members.end()));
}

// Only this->I1 ref decides the capability of the I3. Of this->I1 ref and
// this->I2 trn, neither is written with the narrower one.
TEST_F(JoinedSignatureTest, ResultsThatAreViewpointsOfThis)
{
  static const struct { const char* kind; const char* b; const char* body;
    const char* error; } cases[] =
  {
    {"primitive", "box",
      "let r: (this->I1 ref & this->I2 ref & this->I3 ref) = x.f()", NULL},
    {"class", "box",
      "let r: (this->I1 ref & this->I2 ref & this->I3 ref) = x.f()", NULL},
    {"primitive", "trn", "x.f()", no_type},
    {"class", "trn", "x.f()", no_type}
  };

  for(const auto& c : cases)
  {
    std::string b = std::string("B[this->I2 ") + c.b + "]";
    const std::string decls = std::string(cap_types) +
      "interface A[X: Any1 #any]\n  fun f(): X\n  fun a()\n"
      "interface B[X: Any1 #any]\n  fun f(): X\n  fun b()\n"
      "interface D\n  fun f(): I3 tag\n  fun d()\n";

    for(const std::string& x : {"(A[this->I1 ref] & " + b + " & D)",
      "(D & " + b + " & A[this->I1 ref])"})
      DO(check(std::string(prelude) + decls + c.kind + " Q\n"
        "  fun q(x: " + x + ") =>\n    " + c.body + "\n", c.error));
  }
}

// The result is a trn, and not the box that a variable for it has.
TEST_F(JoinedSignatureTest, NarrowedResultIsATrn)
{
  static const struct { const char* a; const char* error; } cases[] =
  {
    {"I1 trn", NULL},
    {"I1 box", "receiver type is not a subtype of target type"}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(cap_types) +
      "interface M\n  fun ref m()\n"
      "interface A\n  fun f(): " + c.a + "\n  fun a()\n"
      "interface B\n  fun f(): M box\n  fun b()\n";
    DO(check_types(decls, {"(A & B)", "(B & A)"}, "x.f().m()", c.error));
  }
}

// The two viewpoints always give one capability, but they aren't the same.
TEST_F(JoinedSignatureTest, ResultsWithTwoViewpointsInAnotherOrder)
{
  const std::string params = "[T: Origin #read, U: Origin #read]";
  const std::string decls = std::string(cap_types) +
    "interface A" + params + "\n  fun f(): T->U->I1 ref\n  fun a()\n"
    "interface B" + params + "\n  fun f(): U->T->I2 ref\n  fun b()\n"
    "interface D" + params + "\n  fun f(): I3 box\n  fun d()\n";

  for(const char* x : {"(A[T, U] & B[T, U] & D[T, U])",
    "(B[T, U] & D[T, U] & A[T, U])", "(D[T, U] & B[T, U] & A[T, U])"})
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q" + params + "(x: " + x + ") =>\n    x.f()\n", no_type));
}

// T->U->I1 ref is always a val if T is one, and so is the I2 val.
TEST_F(JoinedSignatureTest, ResultsWithAViewpointAndItsOnlyCapability)
{
  const std::string params = "[T: Origin val, U: Origin #read]";
  const std::string decls = std::string(cap_types) +
    "interface A" + params + "\n  fun f(): T->U->I1 ref\n  fun a()\n"
    "interface B" + params + "\n  fun f(): I2 val\n  fun b()\n"
    "interface C" + params + "\n  fun f(): T->T->U->I1 ref\n  fun c()\n"
    "interface D" + params + "\n  fun f(): I3 box\n  fun d()\n";
  std::vector<std::string> members = {"A", "B", "C", "D"};

  do
  {
    std::string x;

    for(const auto& m : members)
      x += (x.empty() ? "(" : " & ") + m + "[T, U]";

    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q" + params + "(x: " + x + ")) =>\n"
      "    let r: (I1 val & I2 val & I3 val) = x.f()\n", NULL));
  } while(std::next_permutation(members.begin(), members.end()));
}

// The same for an argument that takes its type from the parameters.
TEST_F(JoinedSignatureTest, ParametersWithAViewpointAndItsOnlyCapability)
{
  const std::string params = "[T: Origin val, U: Origin #read]";
  const std::string decls = std::string(cap_types) +
    "interface val A" + params + "\n"
    "  fun f(p: (Array[U8] val | T->U->I1 ref))\n  fun a()\n"
    "interface val B" + params + "\n"
    "  fun f(p: (Array[U8] val | I2 val))\n  fun b()\n"
    "interface val D" + params + "\n"
    "  fun f(p: (Array[U8] val | I3 box))\n  fun d()\n";
  std::vector<std::string> members = {"A", "B", "D"};

  do
  {
    std::string x = "(" + members[0] + "[T, U] | " + members[1] +
      "[T, U] | " + members[2] + "[T, U])";
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q" + params + "(x: " + x + ") =>\n    x.f([1])\n", NULL));
  } while(std::next_permutation(members.begin(), members.end()));
}

// G has the result of C only from both of its members, so C still counts next
// to D.
TEST_F(JoinedSignatureTest, NestedMembersThatOnlyReturnATypeTogether)
{
  const std::string decls =
    "interface P1\n  fun f(): Array[W] box ?\n"
    "interface P2\n  fun f(): Array[W] box\n"
    "interface R\n  fun f(): Seq[W] ref\n"
    "type G is ((P1 | P2) & R)\n"
    "interface A\n  fun f(): Seq[W] box\n"
    "interface C\n  fun ref f(): Array[W] ref\n"
    "interface D\n  fun f(): Array[H] box\n";
  std::vector<std::string> members = {"A", "C", "D", "G"};

  do
  {
    std::string x = "(" + members[0] + " & " + members[1] + " & " +
      members[2] + " & " + members[3] + ")";
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q[X: " + x + "](x: X) =>\n    x.f()\n", NULL));
  } while(std::next_permutation(members.begin(), members.end()));
}

// The `this` of each method is a view of its own member of the receiver, but
// all of them have one capability.
TEST_F(JoinedSignatureTest, ResultsOfAFieldReadThroughThis)
{
  const std::string decls = std::string(cap_types) +
    "interface A\n  fun f(): this->I1\n  fun a()\n"
    "interface B\n  fun f(): this->I2\n  fun b()\n"
    "interface D\n  fun f(): I3 tag\n  fun d()\n";

  for(const char* cap : {"box", "ref", "val"})
  {
    for(const char* x : {"(A $ & B $ & D $)", "(D $ & B $ & A $)",
      "(B $ & D $ & A $)"})
    {
      std::string type = with(x, "$", cap);
      DO(check(std::string(prelude) + decls + "class Q\n"
        "  let x: " + type + "\n"
        "  new create(x': " + type + ") => x = x'\n"
        "  fun q() =>\n    let r: (I1 box & I2 box & I3 box) = x.f()\n", NULL));
    }
  }
}

// A union doesn't lose one of two equivalent tuples. If their elements can be
// in a union, it has one tuple with those. If not, it has both.
TEST_F(JoinedSignatureTest, UnionsWithEquivalentTuples)
{
  const std::string decls =
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "type TW is (W, U8)\n"
    "type TH is (H, U8)\n"
    "type OW is (TW | None)\n"
    "type G[X: Any val] is (X, U8)\n";

  static const struct { const char* a; const char* b; const char* body;
    const char* error; } cases[] =
  {
    {"(W, U8)", "(H, U8)", "x._1.area(1, x._2)", NULL},
    {"(W, U8)", "(H, U8)", "x._1" BY_NAME, disagree},
    {"(W, U8)", "(H, U8)", "(let y, let n) = x\n    y" BY_NAME, disagree},
    {"(W, U8)", "(H, U8)", "let y: ((W | H), U8) = x", NULL},
    {"((U8, W), U8)", "((U8, H), U8)", "x._1._2" BY_NAME, disagree},
    {"(Array[W], U8)", "(Array[H], U8)", "x._1", NULL},
    // Aliases.
    {"TW", "TH", "x._1" BY_NAME, disagree},
    {"TW", "(H, U8)", "x._1" BY_NAME, disagree},
    {"G[W]", "G[H]", "x._1" BY_NAME, disagree},
    // Other members stay.
    {"OW", "TH", "match x | (let y: (W | H), _) => y.area(1, 2) end", NULL},
    {"OW", "TH", "match x | (let y: W, _) => y" BY_NAME " end", NULL},
    {"(U16, U8)", "((W, U8) | (H, U8))",
      "match x | (let y: (W | H), let n: U8) => y" BY_NAME " end", disagree},
    // Not equivalent.
    {"(W, U8)", "(H, U16)", "x._1", "can't lookup by name"},
    {"(Array[U8] ref, U8)", "(Array[U8] val, U8)", "x._1",
      "can't lookup by name"},
    // No union can have the elements.
    {"(U8, S[W])", "(U8, S[H])", "let y: (U8, S[H]) = x", NULL},
    {"(U8, S[W])", "(U8, S[H])", "x._1", "can't lookup by name"},
    {"(U8, S[W])", "(U8, S[H])", "(let n, let s) = x",
      "a struct can't be a member of a union type"},
    {"(U8, @{(W): U8})", "(U8, @{(H): U8})", "x._1", "can't lookup by name"},
    {"(U8, S[W])", "(U8, S[W])", "x._1", NULL}
  };

  for(const auto& c : cases)
  {
    std::string one = std::string("(") + c.a + " | " + c.b + ")";
    std::string other = std::string("(") + c.b + " | " + c.a + ")";
    DO(check_types(decls, {one.c_str(), other.c_str()}, c.body, c.error));
  }
}

// The results of calls, also if they are in another order.
TEST_F(JoinedSignatureTest, ResultsThatAreUnionsOfEquivalentTuples)
{
  const std::string decls =
    "class val Box1[X: Any val]\n"
    "  new val create() => None\n"
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "interface val A\n"
    "  fun f(): ((Array[W] val, U8) | (Array[H] val, U8))\n"
    "  fun g(): (U8, Box1[W] val)\n"
    "  fun s(): ((U8, S[W]) | (U8, S[H]))\n"
    "  fun a()\n"
    "interface val B\n"
    "  fun f(): ((Array[H] val, U8) | (Array[W] val, U8))\n"
    "  fun g(): (U8, Box1[H] val)\n"
    "  fun s(): ((U8, S[H]) | (U8, S[W]))\n"
    "  fun b()\n"
    "interface val C\n"
    "  fun f(): None\n"
    "  fun g(): ((U8, Box1[W] val) | (U8, Box1[H] val))\n"
    "  fun s(): None\n"
    "  fun c()\n";

  auto isect = {"(A & B)", "(B & A)"};
  auto covered = {"((A & B) | C)", "((B & A) | C)", "(C | (A & B))",
    "(C | (B & A))"};
  DO(check_types(decls, isect,
    "let r: ((Array[W] val | Array[H] val), U8) = x.f()", NULL));
  DO(check_types(decls, isect, "x.f()._1", NULL));
  DO(check_types(decls, isect, "x.g()", no_type));
  DO(check_types(decls, isect,
    "let r: ((U8, S[W]) | (U8, S[H])) = x.s()", NULL));
  DO(check_types(decls, covered, "x.g()._1", NULL));
  DO(check_types(decls, covered,
    "let r: (U8, (Box1[W] val | Box1[H] val)) = x.g()", NULL));
}

// In a type argument, a `C ref` beside a `C box` counts, also if the union has
// tuples that are joined.
TEST_F(JoinedSignatureTest, TypeArgumentsWithEquivalentTuples)
{
  const std::string decls =
    "class C\n"
    "class Cell[A: Any #any]\n"
    "type T is (C ref | C box | (W, U8) | (H, U8))\n"
    "type E is ((C box, W) | ((C ref | C box), H))\n"
    "type F is (((C ref | C box | W), U8) | ((C ref | C box | H), U8))\n";

  static const struct { const char* from; const char* to; bool ok; } cases[] =
  {
    {"((W, U8) | (H, U8))", "((H, U8) | (W, U8))", true},
    {"((W, U8) | (H, U8))", "((W | H), U8)", true},
    {"((W, U8) | (H, U8))", "(W, U8)", true},
    {"T", "(C ref | C box | (W, U8) | (H, U8))", true},
    {"(C ref | C box | (W, U8) | (H, U8))", "T", true},
    {"(C ref | C box | (W, U8) | (H, U8))", "(C box | (W, U8) | (H, U8))",
      false},
    {"(C box | (W, U8) | (H, U8))", "(C ref | C box | (H, U8) | (W, U8))",
      false},
    {"E", "((C box, W) | ((C ref | C box), H))", true},
    {"E", "(C box, (W | H))", false},
    {"(((C ref | C box), C box) | (C box, (C ref | C box)))",
      "((C ref | C box), (C ref | C box))", false},
    {"(((C ref | C box | W), U8) | ((C ref | C box | H), U8))",
      "((C ref | C box | W), U8)", true},
    {"(((C box | C ref | W), U8) | ((H | C ref | C box), U8))",
      "((C ref | C box | W), U8)", true},
    {"F", "((C ref | C box | W), U8)", true},
    {"F", "((C box | W), U8)", false},
    {"((C box, W) | ((C ref | C box), H))", "(C box, (W | H))", false}
  };

  for(const auto& c : cases)
  {
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q(x: Cell[" + c.from + "]): Cell[" + c.to + "] => x\n",
      c.ok ? NULL : "function body isn't the result type"));
  }
}

// The tuple with S[A, A] can be joined with each of the other two tuples, and
// those can't be joined with each other.
TEST_F(JoinedSignatureTest, TuplesThatOnlyAThirdOneJoins)
{
  std::vector<std::string> tuples = {"(U8, S[A, C val])", "(U8, S[C val, A])",
    "(U8, S[A, A])"};

  std::sort(tuples.begin(), tuples.end());

  do
  {
    DO(check(std::string(prelude) +
      "class val C\n"
      "struct S[X: Any #any, Y: Any #any]\n"
      "  new create() => None\n"
      "primitive Q\n"
      "  fun q[A: Any val](x: (U8, S[A, A])) =>\n"
      "    iftype A <: C val then\n"
      "      let y: (" + tuples[0] + " | " + tuples[1] + " | " + tuples[2] +
      ") = x\n"
      "      y._1\n"
      "    end\n", NULL));
  } while(std::next_permutation(tuples.begin(), tuples.end()));
}

// Three tuples, and tuples in the body of one alias.
TEST_F(JoinedSignatureTest, SeveralEquivalentTuples)
{
  const std::string decls =
    "interface val V\n"
    "  fun area(w: U8, h: U8): U8\n"
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "class iso I\n"
    "type Two is ((W, U8) | (H, U8))\n"
    "type Structs is ((U8, S[W]) | (U8, S[H]))\n"
    "type SW is S[W]\n"
    "type SH is S[H]\n"
    "class C\n"
    "class D\n"
    "class K\n"
    "  let f: Two = (P, 1)\n"
    "  let g: Array[Two] = []\n";

  static const struct { const char* type; const char* body;
    const char* error; } cases[] =
  {
    {"((W, U8) | (H, U8) | (V, U8))", "x._1.area(1, 2)", NULL},
    {"((H, U8) | (V, U8) | (W, U8))", "x._1" BY_NAME, disagree},
    {"((W, V) | (V, W) | (H, H))", "x._1.area(1, x._2.area(1, 2))", NULL},
    {"Two", "x._1.area(1, 2)", NULL},
    {"Two", "x._1" BY_NAME, disagree},
    {"(Two | None)", "match x | (let y: (W | H), _) => y.area(1, 2) end",
      NULL},
    {"K", "x.f._1.area(1, 2)", NULL},
    {"K", "x.f._1" BY_NAME, disagree},
    {"K", "try x.g(0)?._1.area(1, 2) end", NULL},
    {"K", "try x.g(0)?._1" BY_NAME " end", disagree},
    {"Structs", "x._1", "can't lookup by name"},
    {"(Two | (U16, U16))", "x._1", "can't lookup by name"},
    {"((U8, SW) | (U8, SH))", "x._1", "can't lookup by name"},
    {"((U8, SW) | (U8, SH))", "let y: ((U8, S[H]) | (U8, S[W])) = x", NULL},
    {"((C box, W) | ((C ref | C box), H))", "x._2.area(1, 2)", NULL},
    {"((C box, W) | ((C ref | C box), H))", "x._2" BY_NAME, disagree},
    {"((W, U8) | (H, U8) | box->(D ref | None))",
      "let y: ((H, U8) | (W, U8) | D box | None) = x", NULL},
    {"((W, S[W]) | (H, S[W]))", "x._1.area(1, 2)", NULL},
    {"((W, S[W]) | (H, S[W]) | (W, S[H]))", "x._1", "can't lookup by name"},
    {"((W, S[H]) | (W, S[W]) | (H, S[W]))",
      "let y: ((H, S[H]) | (H, S[W])) = x", NULL},
    {"((W, I) | (H, I))", "x._1.area(1, 2)", NULL},
    {"((W, I) | (H, I))", "let y: ((W | H), I) = consume x", NULL},
    {"((W, I) | (H, I))", "let y: ((W | H), I) = x",
      "right side must be a subtype of left side"}
  };

  for(const auto& c : cases)
    DO(check_types(decls, {c.type}, c.body, c.error));
}

// Types for the tests of unions of three or more tuples. V is equivalent to W
// and H.
static const char* const tuple_class_decls =
  "interface val V\n"
  "  fun area(a: U8, b: U8): U8\n"
  "struct S[X]\n"
  "class C\n"
  "class Cell[X]\n"
  "class Box[T]\n"
  "  new create(x: T) => None\n"
  "primitive Same\n"
  "  fun same[T](x: T, y: T) => None\n";

static std::string union_of(const std::vector<std::string>& types)
{
  std::string result = "(";

  for(size_t i = 0; i < types.size(); i++)
    result += ((i > 0) ? " | " : "") + types[i];

  return result + ")";
}

// In the branch, an element that is a struct can have one type for all three
// tuples, or only for two of them. No pair of tuples is joined without the
// third, so the order doesn't matter.
TEST_F(JoinedSignatureTest, TupleClassIsJoinedAsAWholeInEachOrder)
{
  static const struct { const char* slot; bool joins; } cases[] =
  {
    {"S[U8] val", false},
    {"S[B] val", false},
    {"S[A] val", true}
  };

  for(const auto& c : cases)
  {
    std::vector<std::string> tuples =
      {"(W, S[A] val)", std::string("(H, ") + c.slot + ")",
        c.joins ? "(V, S[U8] val)" : "(V, S[B] val)"};

    // S[A] is more specific than S[U8], but neither S[A] nor S[B] is more
    // specific than the other one.
    std::string written = union_of(tuples);
    std::sort(tuples.begin(), tuples.end());

    do
    {
      std::string src = std::string(prelude) + tuple_class_decls +
        "primitive Q\n"
        "  fun q[A: Any val, B: Any val](x: " + written + ") =>\n"
        "    iftype (A, B) <: (U8, U8) then\n"
        "      let y: " + written + " = x\n"
        "      let z: " + union_of(tuples) + " = x\n"
        "      Same.same(Box(y), Box(z))\n";

      DO(check(src + "    end\n", NULL));
      DO(check(src + "      z._1\n    end\n",
        c.joins ? NULL : "can't lookup by name"));
    } while(std::next_permutation(tuples.begin(), tuples.end()));
  }
}

// The same without an iftype, with two classes of tuples in one union. One
// class can't be joined, and that doesn't change the other.
TEST_F(JoinedSignatureTest, TupleClassesInOneUnionAreSeparate)
{
  std::vector<std::string> tuples =
    {"(W, S[W] val)", "(H, S[H] val)", "(V, U16)", "(W, U16)"};
  std::string written = union_of(tuples);
  std::sort(tuples.begin(), tuples.end());

  do
  {
    // Two arguments for one type parameter have to be the same type, so here,
    // it counts whether the last two tuples are joined.
    DO(check(std::string(prelude) + tuple_class_decls + "primitive Q\n"
      "  fun q(x: Cell[" + written + "], y: Cell[" + union_of(tuples) + "],\n"
      "    z: Cell[((W, S[W] val) | (H, S[H] val) | ((V | W), U16))]) =>\n"
      "    Same.same(x, y)\n"
      "    Same.same(y, z)\n", NULL));
  } while(std::next_permutation(tuples.begin(), tuples.end()));
}

// W and H are equivalent to V, but no union can have both S[W] and S[H].
#define TUPLES_WITH_TWO_STRUCTS \
  "((W, S[W] val) | (H, S[W] val) | (V, S[H] val))"

// An alias can name some of the tuples of a class. The type is the same as if
// they were written there, in any order.
TEST_F(JoinedSignatureTest, AliasForAPartOfATupleClass)
{
  const std::string decls = std::string(tuple_class_decls) +
    "type WH is ((W, S[W] val) | (H, S[W] val))\n"
    "type HV is ((H, S[W] val) | (V, S[H] val))\n"
    "type Pair[X: Any val, Y: Any val] is ((X, S[W] val) | (Y, S[W] val))\n"
    "type Nested is (WH | None)\n"
    "type VS is (V, S[H] val)\n"
    "type WH2 is WH\n"
    "type Id[X] is X\n"
    "type With[X: Any val] is\n"
    "  ((W, S[W] val) | (H, S[W] val) | (X, S[H] val))\n"
    "type With2[X: Any val] is With[X]\n"
    "type Or[X] is (X | VS)\n"
    "type OrWritten[X] is (X | (W, S[W] val) | (H, S[W] val))\n"
    "type CellOf[X] is Cell[((W, S[W] val) | (H, S[W] val) | X)]\n"
    "class val Either[X]\n"
    "  new val create() => None\n"
    "  fun f(): (X | VS) ? => error\n"
    "  fun g(): (this->X | VS) ? => error\n"
    "  fun h(): Or[X] ? => error\n"
    "  fun i(): (Id[X] | VS) ? => error\n"
    "type Gives[X] is {(): (X | VS) ?} val\n"
    "type CellOr[X] is Cell[(X | VS)]\n";
  const std::string written = TUPLES_WITH_TWO_STRUCTS;

  for(const char* type : {"(WH | (V, S[H] val))", "((V, S[H] val) | WH)",
    "((W, S[W] val) | HV)", "(HV | WH)", "(Pair[W, H] | (V, S[H] val))",
    "((W, S[W] val) | (H, S[W] val) | VS)", "(WH2 | VS)", "(Id[WH] | VS)",
    "With[V]", "With2[V]", "Or[WH]", "Or[WH2]",
    "Or[((W, S[W] val) | (H, S[W] val))]", "OrWritten[VS]"})
  {
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q(x: " + written + ", y: " + type + ") =>\n"
      "    Same.same(Box(x), Box(y))\n"
      "  fun r(x: Cell[" + written + "], y: Cell[" + type + "]) =>\n"
      "    Same.same(x, y)\n", NULL));
  }

  // All tuples of these classes become one.
  DO(check(std::string(prelude) + decls + "primitive Q\n"
    "  fun q(x: (Nested | (V, S[W] val)),\n"
    "    y: (((W | H | V), S[W] val) | None))\n"
    "  =>\n"
    "    Same.same(Box(x), Box(y))\n"
    "  fun r(x: WH, y: Cell[WH], z: Cell[((W | H), S[W] val)]) =>\n"
    "    x._1\n"
    "    Same.same(y, z)\n"
    // In a type argument, in an element of a tuple, and through a type
    // parameter.
    "  fun s(x: CellOf[VS], y: Cell[" + written + "]) => Same.same(x, y)\n"
    "  fun t(x: Cell[((WH, U8) | (VS, U8))],\n"
    "    y: Cell[((((W, S[W] val) | (H, S[W] val)), U8) | (VS, U8))]) =>\n"
    "    Same.same(x, y)\n"
    "  fun u(x: Either[WH], y: Either[((W, S[W] val) | (H, S[W] val))],\n"
    "    z: Either[Pair[W, H]]) ? =>\n"
    "    Same.same(x, y)\n"
    "    Same.same(Box(x.f()?), Box(y.f()?))\n"
    "    Same.same(Box(x.g()?), Box(y.g()?))\n"
    "    Same.same(Box(x.f()?), Box(z.f()?))\n"
    "    Same.same(Box(x.f()?), Box(x.h()?))\n"
    "    Same.same(Box(x.f()?), Box(x.i()?))\n"
    "    Same.same(Box(y.f()?), Box(y.h()?))\n"
    "    Same.same(Box(x.g()?), Box(z.g()?))\n"
    "  fun w(x: Gives[WH], y: {(): (WH | VS) ?} val) => Same.same(x, y)\n"
    // In an expression, the type arguments are in another kind of node.
    "  fun v(x: CellOr[((W, S[W] val) | (H, S[W] val))]) =>\n"
    "    Same.same(x, CellOr[((W, S[W] val) | (H, S[W] val))])\n"
    "    None\n", NULL));

  // If some of the tuples are one tuple before the others are there, that's
  // another type. So is the type of an `if` in which another `if` has them.
  for(const char* body : {
    "  fun q(x: Cell[" TUPLES_WITH_TWO_STRUCTS "],\n"
    "    y: Cell[(((W | H), S[W] val) | VS)]) =>\n"
    "    Same.same(x, y)\n",

    "  fun q(c: Bool, x: (W, S[W] val), y: (H, S[W] val), z: VS) =>\n"
    "    Same.same(Box(if c then (if c then x else y end) else z end),\n"
    "      Box(if c then x else (if c then y else z end) end))\n"})
  {
    DO(check(std::string(prelude) + decls + "primitive Q\n" + body,
      "the arguments give conflicting types"));
  }

  // These have the same types at each position, but not in the same tuples.
  DO(check(std::string(prelude) + decls + "primitive Q\n"
    "  fun q(x: Cell[((W, S[W] val) | (H, S[H] val))],\n"
    "    y: Cell[((W, S[H] val) | (H, S[W] val))]) =>\n"
    "    Same.same(x, y)\n", "the arguments give conflicting types"));

  // These have another type at the second position.
  DO(check(std::string(prelude) + decls + "primitive Q\n"
    "  fun q(x: Cell[" + written + "],\n"
    "    y: Cell[((W, S[W] val) | (H, S[W] val) | (V, S[V] val))]) =>\n"
    "    Same.same(x, y)\n", "the arguments give conflicting types"));
}

// A type that the methods of both members state is the type of the call, with
// the members that a value doesn't need.
TEST_F(JoinedSignatureTest, TypeThatAllMembersStateDoesNotChange)
{
  const std::string type = "((C box, W) | ((C ref | C box), H))";

  DO(check(std::string(prelude) + tuple_class_decls +
    "interface I1\n"
    "  fun f(): " + type + "\n"
    "  fun a() => None\n"
    "interface I2\n"
    "  fun f(): " + type + "\n"
    "  fun b() => None\n"
    "interface L1\n"
    "  fun apply(x: " + type + ")\n"
    "interface L2\n"
    "  fun apply(x: " + type + ")\n"
    "primitive Q\n"
    "  fun q(v: (I1 | I2)): Box[" + type + "] => Box(v.f())\n"
    "  fun r() =>\n"
    "    let g: (L1 | L2) = {(x)\n"
    "      => let z: Box[" + type + "] = Box(x) }\n", NULL));
}

// If the members of one type include those of another one, the result is the
// same in each order.
TEST_F(JoinedSignatureTest, TypeThatIncludesTheOtherOneInEachOrder)
{
  const std::string one = "(C box, W)";
  const std::string all = "(((C ref | C box), H) | (C box, W))";

  DO(check(std::string(prelude) + tuple_class_decls +
    "interface I1\n"
    "  fun f(): " + one + "\n"
    "  fun a() => None\n"
    "interface I2\n"
    "  fun f(): " + all + "\n"
    "  fun b() => None\n"
    "interface L1\n"
    "  fun apply(x: " + one + ")\n"
    "interface L2\n"
    "  fun apply(x: " + all + ")\n"
    "primitive Q\n"
    "  fun q(u: (I1 | I2), v: (I2 | I1), j: Box[(C box, (W | H))]) =>\n"
    "    Same.same(Box(u.f()), Box(v.f()))\n"
    "    Same.same(Box(u.f()), j)\n"
    "  fun r() =>\n"
    "    let g: (L1 | L2) = {(x) => let z: Box[(C box, (W | H))] = Box(x) }\n"
    "    let h: (L2 | L1) = {(x) => let z: Box[(C box, (W | H))] = Box(x) }\n",
    NULL));
}

// The same if a third type adds nothing.
TEST_F(JoinedSignatureTest, TypeThatAddsNothingInEachOrder)
{
  std::vector<std::string> names = {"J0", "J1", "J2"};

  do
  {
    DO(check(std::string(prelude) + tuple_class_decls +
      "trait P0\n"
      "trait P1\n"
      "trait P2\n"
      "interface J0\n"
      "  fun f(x: P0): (C box, W)\n"
      "interface J1\n"
      "  fun f(x: P1): ((C ref | C box), H)\n"
      "interface J2\n"
      "  fun f(x: P2): (C val, W)\n"
      "primitive Q\n"
      "  fun q(v: " + union_of(names) + ", p: (P0 & P1 & P2)):\n"
      "    Box[(C box, (W | H))] => Box(v.f(p))\n", NULL));
  } while(std::next_permutation(names.begin(), names.end()));
}

// The element type that an array literal gets from a union of array types.
TEST_F(JoinedSignatureTest, ArrayLiteralGetsAllTuplesOfAClass)
{
  std::vector<std::string> tuples =
    {"(H, S[B] val)", "(V, S[U8] val)", "(W, S[A] val)"};

  do
  {
    DO(check(std::string(prelude) + tuple_class_decls + "primitive Q\n"
      "  fun q[A: Any val, B: Any val]() =>\n"
      "    iftype (A, B) <: (U8, U8) then\n"
      "      let y: (Array[" + tuples[0] + "] | Array[" + tuples[1] +
      "] | Array[" + tuples[2] + "]) = [\"\"]\n"
      "    end\n", "array element not a subtype of specified array type"));
    bool found = false;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->frame)
      found = found || ((strstr(e->msg, "(W val, S[A val] val)") != NULL) &&
        (strstr(e->msg, "(H val, S[B val] val)") != NULL) &&
        (strstr(e->msg, "(V val, S[U8 val] val)") != NULL));

    EXPECT_TRUE(found);
  } while(std::next_permutation(tuples.begin(), tuples.end()));
}

// A recursive alias isn't the same type as what it names, and two of those
// aren't the same type either. So an element with one is the same in each
// order.
TEST_F(JoinedSignatureTest, ElementsWithRecursiveAliasesInEachOrder)
{
  const std::string decls = std::string(tuple_class_decls) +
    "type R1 is (W | Array[R1] val)\n"
    "type R2 is (W | Array[R2] val)\n"
    "type Tup is ((W, U8) | (Array[Tup] val, U8))\n";

  static const struct { const char* a; const char* b; } cases[] =
  {
    {"(W, R1)", "(H, (W | Array[R1] val))"},
    {"(W, R1)", "(H, R2)"},
    {"(W, Cell[R1])", "(H, Cell[(W | Array[R1] val)])"},
    {"(W, S[R1] val)", "(H, S[(W | Array[R1] val)] val)"}
  };

  for(const auto& c : cases)
  {
    DO(check(std::string(prelude) + decls + "primitive Q\n"
      "  fun q(c: Bool, x: " + c.a + ", y: " + c.b + ",\n"
      "    t: " + union_of({c.a, c.b}) + ", u: " + union_of({c.b, c.a}) +
      ") =>\n"
      "    Same.same(Box(t), Box(u))\n"
      "    Same.same(Box(if c then x else y end), "
      "Box(if c then y else x end))\n", NULL));
  }
}

// A union of two recursive aliases for equivalent tuples isn't the same type as
// the tuple that those would join to, neither by itself nor in a type argument.
// A value of it still has the joined elements.
TEST_F(JoinedSignatureTest, RecursiveAliasesForEquivalentTuples)
{
  const std::string decls = std::string(prelude) + tuple_class_decls +
    "type R1 is (W, (None | Array[R1]))\n"
    "type R2 is (H, (None | Array[R2]))\n"
    "type Ra is R1\n"
    "type J is ((W | H), (None | Array[R1] | Array[R2]))\n"
    "primitive Q\n"
    "  fun q(x: (R1 | R2), y: (R2 | Ra), j: J, cx: Cell[(R1 | R2)],\n"
    "    cy: Cell[(R2 | Ra)], cj: Cell[J], b: Bool, r1: R1, r2: R2) =>\n";

  for(const char* body : {
    "    Same.same(x, y)\n",
    "    Same.same(cx, cy)\n",
    "    let a: J = x\n    let b': (R1 | R2) = j\n",
    "    let w: (W | H) = x._1\n",
    "    (let w: (W | H), _) = x\n",
    "    let w: (W | H) = (if b then r1 else r2 end)._1\n",
    "    match x | (let w: W, _) => w.area(1, 2) end\n"})
  {
    DO(check(decls + body, NULL));
  }

  DO(check(decls + "    Same.same(x, j)\n",
    "the arguments give conflicting types for type parameter 'T'"));
  DO(check(decls + "    Same.same(cx, cj)\n",
    "the arguments give conflicting types for type parameter 'T'"));
}

// A parameter that is a tuple takes the elements of the joined tuple.
TEST_F(JoinedSignatureTest, InferFromRecursiveAliasesForEquivalentTuples)
{
  for(const char* call : {"first(x)", "first(y)", "second(x)", "cell(c)",
    "first(if b then r1 else r2 end)"})
  {
    DO(check(std::string(prelude) + tuple_class_decls +
      "type R1 is (W, (None | Array[R1]))\n"
      "type R2 is (H, (None | Array[R2]))\n"
      "primitive Q\n"
      "  fun first[X](x: (X, Any)) => None\n"
      "  fun second[X](x: (Any, X)) => None\n"
      "  fun cell[X, Y](x: Cell[(X, Y)]) => None\n"
      "  fun q(x: (R1 | R2), y: (R2 | R1), c: Cell[(R1 | R2)], b: Bool,\n"
      "    r1: R1, r2: R2) =>\n"
      "    " + call + "\n", NULL));
  }
}

// To find out whether the tuples in the body are equivalent, ponyc compares
// unions that have the alias again.
TEST_F(JoinedSignatureTest, RecursiveAliasInTheTuplesThatItsBodyJoins)
{
  static const char* const decls[] =
  {
    "type R is ((Array[(R | U8)], W) | (Array[(R | U8)], H) | None)\n"
    "type Q is R\n",
    "type R is ((W, Array[(R | U8)], W) | (W, Array[(U8 | R)], H) | None)\n"
    "type Q is (U8 | R)\n",
    "type R is ((W, Array[(R! | U8)] iso, W) | (W, Array[(U8 | R!)] iso, H) |\n"
    "  None)\n"
    "type Q is R!\n"
  };

  for(const char* d : decls)
  {
    DO(check(std::string(prelude) + tuple_class_decls + d +
      "primitive P2\n"
      "  fun f(x: Cell[(R | U8)]): Cell[(U8 | R)] => x\n"
      "  fun g(x: Cell[(Q | U8)], y: Cell[(U8 | Q)]) => Same.same(x, y)\n",
      NULL));
  }
}

// Whether the tuples in a union are equivalent can depend on the union itself:
// one of them has an interface with a method that returns it, or an alias for
// it. Then both answers are consistent, so there isn't one.
TEST_F(JoinedSignatureTest, TuplesThatAreEquivalentIfTheirUnionSaysSo)
{
  static const char* const no_answer = "can't tell whether the tuples in";
  static const char* const both = "((I1, U8) | (I2, U8))";
  static const char* const joined = "((I1 | I2), U8)";
  static const struct { const char* first; const char* second;
    const char* error; } methods[] =
  {
    {both, joined, no_answer},
    {both, both, no_answer},
    {both, "((I2, U8) | (I1, U8))", no_answer},
    {both, "Both", no_answer},
    {"Both", "Both", no_answer},
    {"(Cell[Both] | None)", "(None | Cell[Both])", no_answer},
    {"(Tree[Both] | None)", "(Tree[Both] | None)", no_answer},
    {both, "(I2, U8)", no_answer},
    // The other type shows that the two differ, or doesn't need the union.
    {both, "U8", NULL},
    {both, "(String, String)", NULL},
    {both, "(U8, U8, U8)", NULL},
    {both, "((I1, U8) | (I2, U8) | None)", NULL},
    {both, "Any val", NULL},
    {joined, joined, NULL}
  };

  for(const auto& m : methods)
  {
    for(const char* in : {"", "Array["})
    {
      std::string end = (*in == '\0') ? "" : "] val";

      for(bool swap : {false, true})
      {
        std::string first = std::string(in) + (swap ? m.second : m.first) + end;
        std::string second = std::string(in) + (swap ? m.first : m.second) +
          end;
        DO(check("class val Cell[X]\n"
          "type Tree[X] is (X | Array[Tree[X]] val)\n"
          "type Both is ((I1, U8) | (I2, U8))\n"
          "interface val I1\n"
          "  fun f(): " + first + "\n"
          "interface val I2\n"
          "  fun f(): " + second + "\n", m.error));
        DO(check("class val Cell[X]\n"
          "type Tree[X] is (X | Array[Tree[X]] val)\n"
          "type Both is ((I1, U8) | (I2, U8))\n"
          "interface val I1\n"
          "  fun f(x: " + first + ")\n"
          "interface val I2\n"
          "  fun f(x: " + second + ")\n", m.error));
      }
    }
  }

  static const struct { const char* decls; const char* error; } aliases[] =
  {
    {"type R is (None | ((W, S[R] val) | (H, S[Q] val)))\n"
      "type Q is (None | ((W, S[Q] val) | (H, S[R] val)))\n", no_answer},
    {"type R is ((Array[(R | U8)], W) | (Array[(Q | U8)], H) | None)\n"
      "type Q is ((Array[(Q | U8)], W) | (Array[(R | U8)], H) | None)\n",
      no_answer},
    // One alias is the same type as itself, whatever its tuples become.
    {"type R is ((W, (None | Array[R])) | (H, (None | Array[R])))\n", NULL},
    {"type R is (None | (W, Array[R]) | (H, Array[Q]))\n"
      "type Q is R\n", NULL},
    {"type R is (None | (W, Array[R] iso) | (H, Array[R] iso))\n", NULL},
    {"type R[X] is (None | (W, X, Array[R[X]]) | (H, X, Array[R[X]]))\n"
      "type Q is R[U8]\n", NULL},
    // The methods have the alias, and W2 and H2 are equivalent.
    {"interface W2\n"
      "  fun ref f(x: R): (R | W)\n"
      "interface H2\n"
      "  fun ref f(x: R): (W | R)\n"
      "type R is (None | (W2, Array[R]) | (H2, Array[R]))\n", NULL},
    {"interface W2\n"
      "  fun ref f(x: R)\n"
      "interface H2\n"
      "  fun ref f(x: R)\n"
      "type R is (None | (W2, Array[R] iso) | (H2, Array[R] iso))\n", NULL},
    {"interface W2\n"
      "  fun ref f(x: R)\n"
      "interface H2\n"
      "  fun ref f(x: R)\n"
      "type R is (None | (W2, Array[R] trn) | (H2, Array[R] trn))\n", NULL},
    // W and H are equivalent, so the two type arguments make no difference.
    {"type R[X] is (None | (X, Array[R[W]]) | (X, Array[R[H]]))\n"
      "type Q is R[W]\n"
      "primitive Use\n"
      "  fun f(x: Q, y: R[H]) => None\n", NULL}
  };

  for(const auto& a : aliases)
  {
    DO(check(std::string(prelude) + tuple_class_decls + a.decls,
      a.error));
  }
}

// A type parameter can fit a union without fitting one of its members. So X
// doesn't show that the results of G1 and G2 differ.
TEST_F(JoinedSignatureTest, TuplesWithoutAnAnswerNextToATypeParameter)
{
  DO(check("primitive P1\n"
    "primitive P2\n"
    "interface val G1[X: (P1 | P2)]\n"
    "  fun f(): (((I1 | I2), U8) | X)\n"
    "interface val G2\n"
    "  fun f(): ((I1, U8) | (I2, U8) | P1 | P2)\n"
    "interface val I1\n"
    "  fun m[X: (P1 | P2)](): (G1[X] | G2)\n"
    "interface val I2\n"
    "  fun m[X: (P1 | P2)](): G2\n", "can't tell whether the tuples in"));
}

// The comparison of each pair of interfaces leads to all the others. With
// `differ`, the second element shows that no two tuples are equivalent.
TEST_F(JoinedSignatureTest, ManyInterfacesWithOneUnionInBoundedTime)
{
  const int count = 14;

  for(bool differ : {false, true})
  {
    std::string src;

    for(int i = 0; i < count; i++)
    {
      std::string n = std::to_string(i);
      src += "primitive P" + n + "\ninterface val Shape" + n + "\n  fun f(): (";

      for(int j = 0; j < count; j++)
      {
        std::string m = std::to_string((i + j) % count);
        src += std::string(j > 0 ? " | " : "") + "(Shape" + m + ", " +
          (differ ? ("P" + m) : "U8") + ")";
      }

      src += ")\n";
    }

    DO(check(src, differ ? NULL : "can't tell whether the tuples in"));
  }
}

// The result of `f` has no answer, but `z` shows that the two interfaces
// differ. The comparison of `h` needs a lot of work if it comes between them.
TEST_F(JoinedSignatureTest, MethodThatDiffersAfterTuplesWithoutAnAnswer)
{
  const int count = 15;
  std::string families;

  for(const char* family : {"Left", "Right"})
  {
    for(int i = 0; i < count; i++)
    {
      std::string n = std::to_string(i);
      families += std::string("interface val ") + family + n + "\n  fun k" + n +
        "(): U8\n";

      for(int j = 0; j < count; j++)
      {
        std::string m = std::to_string(j);
        families += "  fun m" + m + "(): " + family + m + "\n";
      }
    }
  }

  const std::string first[] = {"  fun f(): Both\n", "  fun h(): Left0\n",
    "  fun z(): String\n"};
  const std::string second[] = {"  fun f(): Both\n", "  fun h(): Right0\n",
    "  fun z(): U8\n"};
  const int orders[][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {2, 0, 1}};

  for(const auto& o : orders)
  {
    DO(check(families + "type Both is ((I1, U8) | (I2, U8))\n"
      "interface val I1\n" + first[o[0]] + first[o[1]] + first[o[2]] +
      "interface val I2\n" + second[o[0]] + second[o[1]] + second[o[2]],
      NULL));
  }
}

// I3 and I4 are only equivalent if the three tuples in U are. The method `a`
// compares them as U and V first, and that doesn't settle it for `b`.
TEST_F(JoinedSignatureTest, TuplesWithoutAnAnswerInEachOrderOfMethods)
{
  for(const char* v : {"U", "V"})
  {
    for(bool swap : {false, true})
    {
      std::string src =
        "type U is ((X1, U8) | (X2, U8) | (X3, U8))\n"
        "type V is U\n"
        "interface val I3\n"
        "  fun g(): U\n"
        "interface val I4\n"
        "  fun g(): ((X1 | X2 | X3), U8)\n";

      for(int i = 1; i <= 3; i++)
      {
        std::string a = std::string("  fun a(): ") + ((i == 2) ? v : "U") +
          "\n";
        std::string b = (i == 1) ? "  fun b(x: I3): I3\n" :
          "  fun b(x: I4): I4\n";
        src += "interface val X" + std::to_string(i) + "\n" +
          (swap ? (b + a) : (a + b));
      }

      DO(check(src, "can't tell whether the tuples in"));
    }
  }
}

// Each alias stays, so the union is fine where it's written. A value of it is
// one tuple or not, and ponyc can't tell.
TEST_F(JoinedSignatureTest, RecursiveAliasesForUndecidedTuples)
{
  const std::string decls =
    "interface val Grow1[X]\n"
    "  fun f(x: Grow1[Array[X] val] val)\n"
    "interface val Grow2[X]\n"
    "  fun f(x: Grow2[Array[X] val] val)\n"
    "type R1 is (Grow1[U8], (None | Array[R1] val))\n"
    "type R2 is (Grow2[U8], (None | Array[R2] val))\n"
    "primitive Q\n"
    "  fun q(x: (R1 | R2)) => ";

  DO(check(decls + "None\n", NULL));
  DO(check(decls + "x._1\n", "can't tell whether the tuples in"));
  DO(check(decls + "\n    match x | (let a: Grow1[U8], _) => None end\n", NULL));
}

// Inside an iftype, one parameter has the type parameter where the other one
// has its type argument. Equivalent tuples next to it are joined too.
TEST_F(JoinedSignatureTest, JoinedTuplesNextToANarrowedTypeParameter)
{
  static const struct { const char* a; const char* b; bool same; } cases[] =
  {
    {"(A, ((W1 | H1), U8))", "(F64, (((W | H), U8), U8))", true},
    {"(A, (((W | H), U8), U8))", "(F64, ((W1 | H1), U8))", true},
    {"(A, (((W | H), U8), U8))", "(F64, (((W | H), U8), U8))", true},
    {"(A, ((W1 | H1), U8))", "(F64, (((W | V), U8), U8))", false}
  };

  for(const auto& c : cases)
  {
    for(const char* receiver : {"(A1[A] | A2)", "(A2 | A1[A])"})
    {
      DO(check(std::string(prelude) +
        "interface val V\n"
        "  fun v(): U8\n"
        "type W1 is (W, U8)\n"
        "type H1 is (H, U8)\n"
        "primitive A1[A: Any val]\n"
        "  fun f(x: Array[" + c.a + "]): U8 => 1\n"
        "primitive A2\n"
        "  fun f(x: Array[" + c.b + "]): U8 => 2\n"
        "primitive Q\n"
        "  fun q[A: Any val](c: " + receiver + ", a: A) =>\n"
        "    iftype A <: F64 then\n"
        "      c.f([(a, ((P, 1), 2))])\n"
        "    end\n", c.same ? NULL :
        "they take types for parameter 1 that can't be combined into one type"));
    }
  }
}

// A joined element loses a member if another one is more specific in the
// branch. So the value can leave the branch. That is also so through an alias.
TEST_F(JoinedSignatureTest, JoinedElementKeepsTheMoreSpecificMember)
{
  static const struct { const char* a; const char* b; const char* joined; }
    cases[] =
  {
    {"((Array[A] val | W), U8)", "((Array[U8] val | H), U8)",
      "((Array[A] val | W | H), U8)"},
    {"(W, TA[A])", "(H, (Array[U8] val | Cell[U8] val))", "((W | H), TA[A])"},
    {"((A | W), U8)", "((U8 | H), U8)", "((A | W | H), U8)"}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string written = order ? union_of({c.b, c.a}) :
        union_of({c.a, c.b});

      DO(check(std::string(prelude) + tuple_class_decls +
        "type TA[X: Any val] is (Array[X] val | Cell[X] val)\n"
        "primitive Q\n"
        "  fun q[A: Any val](x: " + written + "): (Box[" + c.joined +
        "] | None) =>\n"
        "    let b =\n"
        "      iftype A <: U8 then\n"
        "        let y: " + written + " = x\n"
        "        Box(y)\n"
        "      else\n"
        "        None\n"
        "      end\n"
        "    b\n", NULL));
    }
  }
}

// The type of an expression comes from all of its values, in any order.
TEST_F(JoinedSignatureTest, ExpressionsJoinTheTuplesOfAllTheirValues)
{
  static const char* const cases[] =
  {
    "if a then $1 elseif b then $2 else $3 end",
    "match a | true if b => $1 | true => $2 else $3 end",
    "[$1; $2; $3]"
  };

  for(const char* c : cases)
  {
    std::vector<std::string> values = {"h", "t", "w"};
    std::string first;

    do
    {
      std::string value = c;

      for(size_t i = 0; i < values.size(); i++)
        value = with(value, ("$" + std::to_string(i + 1)).c_str(), values[i]);

      if(first.empty())
        first = value;

      // All three can be one tuple.
      DO(check(std::string(prelude) + tuple_class_decls + "primitive Q\n"
        "  fun q(a: Bool, b: Bool, w: (W, U8), h: (H, U8), t: (V, U8)) =>\n"
        "    let y: Box[((W | H | V), U8)] = Box(" +
        (((value[0] == '[') ? "try " : "") + value +
        ((value[0] == '[') ? "(0)? else w end" : "")) + ")\n", NULL));

      DO(check(std::string(prelude) + tuple_class_decls + "primitive Q\n"
        "  fun q[A: Any val, B: Any val](a: Bool, b: Bool, w: (W, S[A] val),\n"
        "    h: (H, S[B] val), t: (V, S[U8] val)) =>\n"
        "    iftype (A, B) <: (U8, U8) then\n"
        "      let r = " + first + "\n"
        "      let s = " + value + "\n"
        "      Same.same(Box(r), Box(s))\n"
        "    end\n", NULL));
    } while(std::next_permutation(values.begin(), values.end()));
  }
}

// The result of a method of a union, and the parameter of a lambda whose type
// comes from a union. Each has the tuples of all members.
TEST_F(JoinedSignatureTest, SignaturesJoinTheTuplesOfAllMembers)
{
  std::vector<std::string> names = {"I1", "I2", "I3"};
  std::vector<std::string> tuples =
    {"(W, S[A] val)", "(H, S[B] val)", "(V, S[U8] val)"};
  std::vector<size_t> order = {0, 1, 2};

  do
  {
    std::string receiver = "(";
    std::string lambda = "(";

    for(size_t i : order)
    {
      std::string sep = (i == order.back()) ? ")" : " | ";
      receiver += names[i] + "[A, B]" + sep;
      lambda += "{(" + tuples[i] + ")}" + sep;
    }

    DO(check(std::string(prelude) + tuple_class_decls +
      "interface val I1[A: Any val, B: Any val]\n"
      "  fun f(): " + tuples[0] + "\n"
      "interface val I2[A: Any val, B: Any val]\n"
      "  fun f(): " + tuples[1] + "\n"
      "interface val I3[A: Any val, B: Any val]\n"
      "  fun f(): " + tuples[2] + "\n"
      "primitive Q\n"
      "  fun q[A: Any val, B: Any val](\n"
      "    u: (I1[A, B] | I2[A, B] | I3[A, B]), t: " + union_of(tuples) +
      ") =>\n"
      "    iftype (A, B) <: (U8, U8) then\n"
      "      let y: " + union_of(tuples) + " = t\n"
      "      let v: " + receiver + " = u\n"
      "      Same.same(Box(v.f()), Box(y))\n"
      "      let g: " + lambda + " = {(x) => Same.same(Box(x), Box(t)) }\n"
      "    end\n", NULL));

    // The lambda's parameter isn't a String, and the error names its type.
    DO(check(std::string(prelude) + tuple_class_decls + "primitive Q\n"
      "  fun q[A: Any val, B: Any val]() =>\n"
      "    iftype (A, B) <: (U8, U8) then\n"
      "      let g: " + lambda + " = {(x) => let s: String = x }\n"
      "    end\n", "right side must be a subtype of left side"));

    bool found = false;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->frame)
      found = found || ((strstr(e->msg, "(W val, S[A val] val)") != NULL) &&
        (strstr(e->msg, "(H val, S[B val] val)") != NULL) &&
        (strstr(e->msg, "(V val, S[U8 val] val)") != NULL));

    EXPECT_TRUE(found);
  } while(std::next_permutation(order.begin(), order.end()));
}

// If nothing can satisfy the conditions around the code, every two types that
// name the type parameter are subtypes of each other. Then its declared
// constraint counts. `joined` is the type that the union becomes.
TEST_F(JoinedSignatureTest, TuplesInABranchThatNothingCanSatisfy)
{
  static const struct { const char* params; const char* conditions[2];
    const char* type; const char* joined; } cases[] =
  {
    {"A: Any val", {"A <: U8", "A <: U16"}, "((W, A) | (H, U8) | (V, U16))",
      NULL},
    {"A: U8", {"A <: U16", NULL}, "((W, A) | (H, U8))", "((W | H), A)"},
    {"A: String val", {"A <: U8", NULL}, "((W, A) | (H, String) | (V, U8))",
      "(((W | H), A) | (V, U8))"},
    // B isn't connected to A, so its condition still counts.
    {"A: U8, B: Any val", {"B <: U8", "A <: U16"},
      "((W, A, B) | (H, A, U8))", "((W | H), A, B)"},
    // Nothing satisfies the constraints themselves.
    {"A: U8, B: (A & U16)", {NULL, NULL}, "((W, B) | (H, U8) | (V, U16))",
      NULL},
    {"A: U8, B: (A & U16)", {NULL, NULL}, "((W, B) | (W, B) | (V, U16))",
      NULL}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(prelude) + tuple_class_decls +
      "primitive Q\n"
      "  fun q[" + c.params + "](x: " + c.type + ") =>\n";
    std::string ends;

    for(const char* condition : c.conditions)
    {
      if(condition == NULL)
        continue;

      src += std::string("    iftype ") + condition + " then\n";
      ends += "    end\n";
    }

    src += std::string("    let y: ") + c.type + " = x\n";

    if(c.joined != NULL)
    {
      DO(check(src + "    let z: " + c.joined + " = y\n"
        "    Same.same(Box(y), Box(z))\n" + ends, NULL));
    } else {
      DO(check(src + "    y._1\n" + ends, "can't lookup by name"));
    }
  }
}

// ponyc can't tell whether Grow1 and Grow2 are equivalent, so it can't tell
// which type a union of two tuples with them is. Each program has one error, at
// the line that is given.
TEST_F(JoinedSignatureTest, UnionOfTuplesThatCannotBeComparedIsAnError)
{
  // TwoGuard keeps the comparison of R5 with R3 from getting an answer.
  const std::string decls = std::string(tuple_class_decls) +
    TWO_GUARD_TYPE
    "interface val Grow1[X]\n"
    "  fun f(x: Grow1[Array[X] val] val)\n"
    "interface val Grow2[X]\n"
    "  fun f(x: Grow2[Array[X] val] val)\n"
    "interface val Mid\n"
    "  fun turn(): Mid\n"
    "  fun swap(): Mid\n"
    TWO_GUARD_IN_INTERFACE
    "interface val R5[V0, V1, V2, V3, V4]\n"
    "  fun turn(): R5[V1, V2, V3, V4, V0]\n"
    "  fun swap(): R5[V1, V0, V2, V3, V4]\n"
    TWO_GUARD_IN_INTERFACE
    "interface val R3[V0, V1, V2]\n"
    "  fun turn(): R3[V1, V2, V0]\n"
    "  fun swap(): R3[V1, V0, V2]\n"
    TWO_GUARD_IN_INTERFACE
    "type OfR5 is R5[U8, U16, U32, U64, U128]\n"
    "type OfR3 is R3[U8, U16, U32]\n"
    "type G1 is Grow1[U8] val\n"
    "type G2 is Grow2[U8] val\n"
    "type Pair[X: Any val] is (X, U8)\n"
    "type Either[X: Any val, Y: Any val] is ((X, U8) | (Y, U8))\n";

  // The lines count from the first one after `decls`.
  static const struct { size_t line; const char* code; } errors[] =
  {
    {2, "primitive Q\n"
      "  fun q(x: ((G1, U8) | (G2, U8))) =>\n"
      "    let y = x\n"
      "    let z = y\n"
      "    None\n"},

    {1, "type Two is ((G1, U8) | (G2, U8))\n"
      "primitive Q\n"
      "  fun q(x: Two, y: Two) => None\n"},

    {2, "primitive Q\n"
      "  fun q(x: Either[G1, G2]) => let y = x\n"},

    {2, "primitive Q\n"
      "  fun q(x: Cell[((G1, U8) | (G2, U8))]) => None\n"},

    {2, "primitive Q\n"
      "  fun q(x: Cell[(Pair[G1] | Pair[G2])]) => None\n"},

    {2, "primitive Q\n"
      "  fun q[A: Array[((G1, U8) | (G2, U8))]](x: A) => None\n"},

    {2, "class K\n"
      "  let f: ((G1, U8) | (G2, U8))\n"
      "  new create(x: (G1, U8)) => f = x\n"
      "  fun g() => let y = f\n"},

    // In what an alias with type arguments stands for.
    {3, "type N[X: Any val] is Cell[((X, U8) | (G2, U8))]\n"
      "primitive Q\n"
      "  fun q() => let c = N[G1]\n"},

    {3, "type N[X: Any val] is (Either[X, G2] | None)\n"
      "primitive Q\n"
      "  fun q(x: N[G1]) => None\n"},

    {3, "type N[X: Any val] is (U8, Either[X, G2])\n"
      "primitive Q\n"
      "  fun q(x: N[G1]) => None\n"},

    {3, "type N[X: Any val] is Array[((X, U8) | (G2, U8))]\n"
      "primitive Q\n"
      "  fun q(x: N[G1]) => None\n"},

    {3, "type N[X: Any val] is ((X, U8) | (G2, U8) | Array[N[X]])\n"
      "primitive Q\n"
      "  fun q(x: N[G1]) => None\n"},

    // The alias and the union around it have the same tuples.
    {2, "primitive Q\n"
      "  fun q(x: (Either[G1, G2] | (String, U16) | None)) => None\n"},

    // The body of an alias without type arguments has the error, also if the
    // alias is used in a union with the same tuples.
    {1, "type Two is ((G1, U8) | (G2, U8))\n"
      "primitive Q\n"
      "  fun q(x: (Two | (G1, U8))) => None\n"},

    {1, "type Two is ((G1, U8) | (G2, U8))\n"
      "type Also is Two\n"
      "primitive Q\n"
      "  fun q(x: (Also | (G1, U8))) => None\n"},

    // The alias is defined later.
    {2, "type Uses is (Two | (G1, U8))\n"
      "type Two is ((G1, U8) | (G2, U8))\n"
      "primitive Q\n"
      "  fun q(x: Uses) => None\n"},

    // In the body of an alias with type parameters, also if nothing uses it, and
    // in a lambda type or a constraint there.
    {1, "type Or[X] is ((G1, U8) | (G2, U8) | (X, U16))\n"
      "primitive Q\n"},

    {1, "type L[X] is {(Cell[((G1, U8) | (G2, U8) | (X, U16))])} val\n"
      "primitive Q\n"
      "  fun q(x: L[U8]) => None\n"},

    {1, "type Co[Y, X: (Cell[((G1, U8) | (G2, U8) | Y)] | None)] is Cell[X]\n"
      "primitive Q\n"
      "  fun q(x: Co[None, None]) => None\n"},

    {2, "type Three[X, Y, Z] is ((X, U8) | (Y, U8) | (Z, U8))\n"
      "type More[X] is (Three[X, G1, G2] | (G1, U8))\n"
      "primitive Q\n"
      "  fun q(x: More[U8]) => None\n"},

    // A method that two classes inherit.
    {2, "trait Tr[X: Any val]\n"
      "  fun f(x: ((X, U8) | (G2, U8))) => None\n"
      "class K is Tr[G1]\n"
      "class L is Tr[G1]\n"},

    {2, "trait Tr[X: Any val]\n"
      "  fun f(): ((X, U8) | (G2, U8))\n"
      "trait Us is Tr[G1]\n"},

    {2, "trait Tr[X: Any val]\n"
      "  fun f[A: Array[((X, U8) | (G2, U8))]](x: A) => None\n"
      "class K is Tr[G1]\n"},

    {2, "primitive Q\n"
      "  fun q(x: (((G1, U8), U8) | ((G2, U8), U8) | String)) => None\n"},

    // The type arguments of the receiver, or the condition of an iftype, give
    // an expression a type that isn't written.
    {5, "class Z[X: Any val]\n"
      "  fun f(): ((X, U8) | (G2, U8)) ? => error\n"
      "primitive Q\n"
      "  fun q(z: Z[G1]) ? =>\n"
      "    z.f()?\n"},

    {4, "primitive Q\n"
      "  fun q[A: Any val](x: ((A, G1) | (U8, G2))) =>\n"
      "    iftype A <: U8 then\n"
      "      let y = x\n"
      "    end\n"},

    // The same without growing type arguments.
    {2, "primitive Q\n"
      "  fun q(x: ((OfR5, U8) | (OfR3, U8))) => None\n"}
  };

  size_t lines = 0;

  for(char c : std::string(prelude) + decls)
    lines += (c == '\n') ? 1 : 0;

  for(const auto& e : errors)
  {
    std::string src = std::string(prelude) + decls + e.code;
    DO(check(src, "can't tell whether the tuples in"));
    EXPECT_EQ(1U, errors_get_count(opt.check.errors)) << src;
    EXPECT_EQ(lines + e.line, errors_get_first(opt.check.errors)->line) << src;
  }

  // In a comparison, the type arguments can put the tuples in one union. This
  // can't tell whether the two types are the same one. If another member shows
  // that they aren't, it can.
  const std::string generic = "class val Holder[X: Any val]\n"
    "  new val create() => None\n"
    "  fun a(): Cell[((X, U8) | (G2, U8))] => Cell[((X, U8) | (G2, U8))]\n"
    "  fun b(): Cell[((X, U8) | (G2, U8) | C)] =>\n"
    "    Cell[((X, U8) | (G2, U8) | C)]\n"
    "primitive Q\n"
    "  fun q(h: Holder[G1], y: Cell[((G1 | G2), U8)],\n"
    "    z: Cell[(((G1 | G2), U8) | None)]) =>\n";

  DO(check(std::string(prelude) + decls + generic + "    Same.same(h.a(), y)\n",
    "could not infer the type arguments of 'same'"));
  bool undecided = false;

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->frame)
    undecided = undecided ||
      (strstr(e->msg, "can't tell whether Cell[((G1, U8 val) | ") != NULL);

  EXPECT_TRUE(undecided);
  DO(check(std::string(prelude) + decls + generic + "    Same.same(h.b(), z)\n",
    "the arguments give conflicting types"));

  // An inherited method has a note that names the type.
  DO(check(std::string(prelude) + decls + "trait Tr[X: Any val]\n"
    "  fun f(x: ((X, U8) | (G2, U8))) => None\n"
    "class K is Tr[G1]\n", "can't tell whether the tuples in"));
  bool named = false;

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->frame)
    named = named || (strcmp(e->msg, "K gets this method") == 0);

  EXPECT_TRUE(named);

  const char* valid[] =
  {
    // As OfR5 and OfR3, but ponyc can compare these.
    "interface val N5[V0, V1, V2, V3, V4]\n"
    "  fun turn(): N5[V1, V2, V3, V4, V0]\n"
    "  fun swap(): N5[V1, V0, V2, V3, V4]\n"
    "interface val N3[V0, V1, V2]\n"
    "  fun turn(): N3[V1, V2, V0]\n"
    "  fun swap(): N3[V1, V0, V2]\n"
    "type OfN5 is N5[U8, U16, U32, U64, U128]\n"
    "type OfN3 is N3[U8, U16, U32]\n"
    "primitive Q\n"
    "  fun q(x: ((OfN5, U8) | (OfN3, U8))): OfN3 => x._1\n",

    // ponyc can't compare OfR5 with OfR3, but each is equivalent to Mid.
    "primitive Q\n"
    "  fun q(x: ((OfR5, U8) | (OfR3, U8) | (Mid, U8))) => x._1\n",
    "primitive Q\n"
    "  fun q(x: ((OfR5, U8) | (Mid, U8) | (OfR3, U8))) => x._1\n",
    "primitive Q\n"
    "  fun q(x: ((OfR3, U8) | (OfR5, U8) | (Mid, U8))) => x._1\n",
    "primitive Q\n"
    "  fun q(x: ((OfR3, U8) | (Mid, U8) | (OfR5, U8))) => x._1\n",
    "primitive Q\n"
    "  fun q(x: ((Mid, U8) | (OfR3, U8) | (OfR5, U8))) => x._1\n",
    "primitive Q\n"
    "  fun q(x: ((Mid, U8) | (OfR5, U8) | (OfR3, U8))) => x._1\n",

    // Another element shows that the tuples aren't equivalent.
    "primitive Q\n"
    "  fun q(x: ((G1, U8) | (G2, U16))) => None\n",

    "primitive Q\n"
    "  fun q(x: ((G1, U8) | (G1, U8) | (G2, U8, U8))) => None\n",

    // Nothing needs the type of the `if`.
    "primitive Q\n"
    "  fun q(c: Bool, x: (G1, U8), y: (G2, U8)) =>\n"
    "    if c then x else y end\n"
    "    None\n"
  };

  for(const char* v : valid)
    DO(check(std::string(prelude) + decls + v, NULL));
}

// Elements that are one type give one member.
TEST_F(JoinedSignatureTest, JoinedElementsThatAreOneTypeAreOneMember)
{
  // One struct, written in two ways.
  for(const char* type : {"((W, S[A] val) | (H, S[A val] val))",
    "((H, S[A val] val) | (W, S[A] val))"})
  {
    DO(check(std::string(prelude) + tuple_class_decls + "primitive Q\n"
      "  fun q[A: Any val](x: " + type + "): U8 => x._1.area(1, 2)\n", NULL));
  }

  // A value doesn't need the `C ref` beside the `C box`.
  for(const char* value : {"if c then a else b end", "if c then b else a end"})
  {
    DO(check(std::string(prelude) + tuple_class_decls + "primitive Q\n"
      "  fun q(c: Bool, a: (C box, W), b: ((C ref | C box), H)):\n"
      "    Box[(C box, (W | H))] =>\n"
      "    Box(" + value + ")\n", NULL));
  }
}

// The elements of an array literal can be either tuple.
TEST_F(JoinedSignatureTest, ArrayOfEquivalentTuples)
{
  DO(check_types(
    "struct S[X: Any val]\n"
    "  new create() => None\n",
    {"(Array[(U8, S[W])] | Array[(U8, S[H])])",
      "(Array[(U8, S[H])] | Array[(U8, S[W])])"},
    "let y: (Array[(U8, S[W])] | Array[(U8, S[H])]) = [(1, S[W])]", NULL));
}

// A type has one tuple in place of equivalent ones, wherever it's written.
TEST_F(JoinedSignatureTest, EquivalentTuplesAreOneTuple)
{
  std::string src = std::string(prelude) +
    "type OneW is (W, U8)\n"
    "type OneH is (H, U8)\n"
    "type Two is ((W, U8) | (H, U8))\n"
    "type Three is ((W, U8, U8) | (H, U8, U8))\n"
    "type OtherW is ((U16, U16) | (W, U8))\n"
    "type OtherH is ((H, U8) | (U32, U32))\n"
    "class Cell[X: Any #any]\n"
    "type Maybe[X: Any val] is ((X, U8) | None)\n"
    "type Mix[X: Any val, Y: Any val] is (Maybe[X] | (Y, U8))\n"
    "type Either[X: Any val, Y: Any val] is ((X, U8) | (Y, U8))\n"
    "class K\n"
    "  fun f(written: ((W, U8) | (H, U8)), names: (OneW | OneH),\n"
    "    none: (OneW | OneH | None), body: Two, triple: Three,\n"
    "    generic: Either[W, H], other: (OtherW | OtherH),\n"
    "    swapped: (OtherH | OtherW), mix: Mix[W, H],\n"
    "    nested: Cell[(((W, U8), U8) | ((H, U8), U8))]) =>\n"
    "    let body' = body\n"
    "    let triple' = triple\n"
    "    let generic' = generic\n"
    "    let mix' = mix\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src.c_str(), "expr"));

  ASSERT_ID(TK_TUPLETYPE, type_of("written"));
  ASSERT_ID(TK_TUPLETYPE, type_of("names"));
  ASSERT_ID(TK_UNIONTYPE, type_of("none"));
  ASSERT_EQ(2U, ast_childcount(type_of("none")));

  for(const char* name : {"other", "swapped"})
  {
    ASSERT_ID(TK_UNIONTYPE, type_of(name));
    ASSERT_EQ(3U, ast_childcount(type_of(name)));
  }

  ast_t* typearg = ast_child(ast_childidx(type_of("nested"), 2));
  ASSERT_ID(TK_TUPLETYPE, typearg);
  ASSERT_ID(TK_TUPLETYPE, ast_child(typearg));

  ast_t* mix = type_of("mix'");

  if(ast_id(mix) == TK_TYPEALIASREF)
    mix = typealias_unfold(mix);

  ASSERT_ID(TK_UNIONTYPE, mix);
  ASSERT_EQ(2U, ast_childcount(mix));

  for(const char* name : {"body'", "triple'", "generic'"})
  {
    ast_t* type = type_of(name);

    if(ast_id(type) == TK_TYPEALIASREF)
      type = typealias_unfold(type);

    ASSERT_ID(TK_TUPLETYPE, type);
    ASSERT_ID(TK_UNIONTYPE, ast_child(type));
  }
}

// Type arguments come from each of several equivalent tuples, and from the one
// in the body of an alias.
TEST_F(JoinedSignatureTest, TypeArgumentsFromEquivalentTuples)
{
  const std::string decls =
    "struct S[X: Any val]\n"
    "  new create() => None\n"
    "type Two is ((W, U8) | (H, U8))\n"
    "primitive Infer\n"
    "  fun size[N: Any val](a: Array[(N, U8)]) => None\n"
    "  fun first[N: Any val](t: (N, S[W])): N => t._1\n"
    "  fun second[N: Any val](t: (U8, S[N])) => None\n";

  DO(check_types(decls +
    "type OneW is (W, U8)\n"
    "type OneH is (H, U8)\n"
    "type NestedW is (OneW, U8)\n"
    "type NestedH is (OneH, U8)\n"
    "primitive Nested\n"
    "  fun first[N: Any val](t: ((N, U8), U8)): N => t._1._1\n",
    {"(NestedW | NestedH)", "(NestedH | NestedW)"},
    "Nested.first(x)" BY_NAME, disagree));
  DO(check(std::string(prelude) +
    "type OneW is (W, U8)\n"
    "type OneH is (H, U8)\n"
    "primitive Pair\n"
    "  fun same[N: Any val](a: (N, U8), b: (N, U8)) => None\n"
    "primitive Q\n"
    "  fun q(x: ((OneW, U8) | (OneH, U8)),\n"
    "    y: (((W, U8), U8) | ((H, U8), U8))) => Pair.same(x, y)\n", NULL));
  DO(check_types(decls +
    "type SW is S[W]\n"
    "primitive Args\n"
    "  fun one[N: Any val](a: Array[(N, S[W])]) => None\n",
    {"Array[((W, S[W]) | (H, SW))]"}, "Args.one(x)", NULL));
  DO(check_types(decls +
    "type OneW is (W, U8)\n"
    "type OneH is (H, U8)\n"
    "type Either[X: Any val, Y: Any val] is ((X, U8) | (Y, U8))\n",
    {"Array[(OneW | OneH)]", "Array[Either[W, H]]", "Array[Two]",
      "Array[((W, U8) | (H, U8))]"},
    "Infer.size(x)", NULL));
  DO(check_types(decls,
    {"((U8, S[W]) | (U8, S[H]))", "((U8, S[H]) | (U8, S[W]))"},
    "Infer.first(x)", NULL));
  DO(check_types(decls,
    {"((U8, S[W]) | (U8, S[H]))", "((U8, S[H]) | (U8, S[W]))"},
    "Infer.second(x)", "the arguments give conflicting types"));
  DO(check_types(decls,
    {"((U8, S[W]) | (U16, S[H]))", "((U16, S[H]) | (U8, S[W]))"},
    "Infer.first(x)",
    "could not infer the type arguments"));
}

// A lambda in a tuple gets the parameter type from both tuples of an alias.
TEST_F(JoinedSignatureTest, LambdaInAnEquivalentTupleOfAnAlias)
{
  for(const char* body : {"((U8, {(W): U8} val) | (U8, {(H): U8} val))",
    "((U8, {(H): U8} val) | (U8, {(W): U8} val))"})
  {
    std::string src = std::string(prelude) + "type T is " + body + "\n"
      "primitive Q\n"
      "  fun q(): T =>\n"
      "    (1, {(a) => a";
    DO(check(src + BY_NAME " })\n", disagree));
    DO(check(src + ".area(1, 2) })\n", NULL));
  }
}

// Inside the iftype, A is a C val, so Array[A] is more specific than Array[C].
// Only the more specific one stays in the joined tuple. Outside the iftype, the
// other one isn't a subtype of the result type.
TEST_F(JoinedSignatureTest, ElementsKeepTheMoreSpecificType)
{
  for(const char* branches : {"x else y", "y else x"})
  {
    DO(check(std::string(prelude) +
      "class val C\n"
      "primitive Q\n"
      "  fun q[A: Any val](c: Bool, x: ((Array[A] val | W), U8),\n"
      "    y: ((Array[C val] val | H), U8)):\n"
      "    ((Array[A] val | W | H), U8) ?\n"
      "  =>\n"
      "    let r = iftype A <: C val then\n"
      "      if c then " + branches + " end\n"
      "    else\n"
      "      error\n"
      "    end\n"
      "    r\n", NULL));
  }
}

// Where A can only be a V, a result type that names A can replace one that
// names V. It can't if the two differ in another way, or if each names A where
// the other names V. Then the call has both.
TEST_F(JoinedSignatureTest, WhichResultTypeIsMoreSpecificInAnIftype)
{
  const std::string decls =
    "interface Make\n"
    "  new box create()\n"
    "interface val MakeVal\n"
    "  new val create()\n"
    "class C\n"
    "  new ref create() => None\n"
    "class val V\n"
    "  new val create() => None\n"
    "class val Boxed\n"
    "  new val create() => None\n"
    "trait val T1\n"
    "trait val T2\n"
    "class val Box[X: Any #any]\n"
    "  new val create() => None\n"
    "class val Two[X: Any #any, Y: Any #any]\n"
    "  new val create() => None\n"
    "type Same[X] is X\n"
    "type Duplicate is (MakeVal val | MakeVal val)\n"
    // The type argument for X makes the type parameter of the lambda type
    // constructable or not in Rec, WithT1 and WithSame, and through Outer. In
    // the other recursive aliases it doesn't.
    "type Rec[X: Any val] is (None | {[Z: X](Z)} val | Box[Rec[X]])\n"
    "type Outer[X: Any val] is (None | Box[Rec[X]] | Box[Outer[X]])\n"
    "type Plain[X: Any val] is (None | {(X)} val | Box[Plain[X]])\n"
    "type WithT1[X: Any val] is\n"
    "  (None | {[Z: (X & T1)](Z)} val | Box[WithT1[X]])\n"
    "type WithSame[X: Any val] is\n"
    "  (None | {[Z: Same[X]](Z)} val | Box[WithSame[X]])\n"
    "type WithMake[X: Any val] is\n"
    "  (None | {[Z: (X & MakeVal val)](Z)} val | Box[WithMake[X]])\n"
    "type InUnion[X: Any val] is\n"
    "  (None | {[Z: (X | None)](Z)} val | Box[InUnion[X]])\n"
    "type OrNone[X: Any val] is (X | None)\n"
    "type InAliasUnion[X: Any val] is\n"
    "  (None | {[Z: OrNone[X]](Z)} val | Box[InAliasUnion[X]])\n"
    "type InDuplicate[X: Any val] is\n"
    "  (None | {[Z: (X | X)](Z)} val | Box[InDuplicate[X]])\n"
    "type InBox[X: Any val] is\n"
    "  (None | {[Z: Box[X] val](Z)} val | Box[InBox[X]])\n"
    // These two aren't recursive, and Tree is.
    "type Lambda[X: Any val] is {[Z: X](Z)} val\n"
    "type Lambda2[X: Any val, Y: Any val] is {[Z: (X & Y)](Z)} val\n"
    "type Tree is Box[(Tree | None)]\n";

  struct specific_case_t
  {
    // The type parameters, and the condition of the iftype.
    const char* params;
    const char* condition;
    const char* type;
    const char* other;
    bool more_specific;
  };

  const char* const a = "A: Any val";
  const char* const make = "A: MakeVal val";
  const char* const view = "U: Make #read, A: Any #read";

  const specific_case_t cases[] =
  {
    {a, "A <: V", "Box[A]", "Box[V]", true},
    {a, "A <: V", "Two[A, A]", "Two[A, V]", true},
    {a, "A <: V", "Two[A, V]", "Two[V, A]", false},

    // A viewpoint that names a type parameter, and a type that names none.
    {"A: Any #read", "A <: C ref", "Box[box->A]", "Box[C box]", true},
    {view, "A <: C ref", "Box[U->A]", "Box[U->C ref]", true},

    // Tree is recursive, so it is compared as one type.
    {a, "A <: Tree", "Box[A]", "Box[Tree]", true},
    {a, "A <: Tree", "Box[(A | T1)]", "Box[(Tree | T1)]", true},
    {a, "A <: Tree", "Box[(A | Tree)]", "Box[Tree]", true},

    // Two unions, and a union and one type.
    {a, "A <: V", "Box[(A | T1)]", "Box[(V | T1)]", true},
    {a, "A <: V", "Box[A]", "Box[(A | V)]", true},
    {a, "A <: V", "Box[(A | V)]", "Box[V]", true},
    {a, "A <: V", "Box[Box[(A | V)]]", "Box[Box[V]]", true},

    // Only the order of the members differs in the second type argument.
    {a, "A <: V", "Two[A, (T1 | T2)]", "Two[V, (T2 | T1)]", true},

    // An intersection and one type.
    {a, "A <: V", "Box[{(A): A} val]",
      "Box[({(A): A} val & {(V): V} val)]", true},
    {a, "A <: V", "Box[({(A): A} val & {(V): V} val)]",
      "Box[{(V): V} val]", true},
    {a, "A <: V", "Two[A, (T1 & T1)]", "Two[V, T1]", false},
    {a, "A <: V", "Two[A, T1]", "Two[V, (T1 & T1)]", false},

    // The same in a lambda type, with its own type parameter in the members.
    {a, "A <: V",
      "Box[{[Z: Any val](Z, A): ({(Z): V} val & {(Z): V} val)} val]",
      "Box[{[Z: Any val](Z, V): {(Z): V} val} val]", false},

    // A union and an intersection. The intersection counts as one type.
    {a, "A <: V", "Box[({(A): A} val | ({(A): V} val & {(V): A} val))]",
      "Box[({(A): V} val & {(V): A} val)]", true},

    // V makes a type parameter constructable. A only does if its declared
    // constraint does, as in `make`.
    {a, "A <: V", "Box[{[Z: A](Z)} val]", "Box[{[Z: V](Z)} val]", false},
    {make, "A <: V", "Box[{[Z: A](Z)} val]", "Box[{[Z: V](Z)} val]", true},
    {a, "A <: V", "Box[Rec[A]]", "Box[Rec[V]]", false},
    {make, "A <: V", "Box[Rec[A]]", "Box[Rec[V]]", true},
    {a, "A <: V", "Box[Outer[A]]", "Box[Outer[V]]", false},
    {make, "A <: V", "Box[Outer[A]]", "Box[Outer[V]]", true},
    {a, "A <: V", "Box[Plain[A]]", "Box[Plain[V]]", true},

    {a, "A <: V", "Box[{[Z: (A & T1)](Z)} val]",
      "Box[{[Z: (V & T1)](Z)} val]", false},
    {a, "A <: V", "Box[WithT1[A]]", "Box[WithT1[V]]", false},
    {a, "A <: V", "Box[WithSame[A]]", "Box[WithSame[V]]", false},
    {a, "A <: V", "Box[WithMake[A]]", "Box[WithMake[V]]", true},
    {a, "A <: V", "Box[InUnion[A]]", "Box[InUnion[V]]", true},
    {a, "A <: V", "Box[InAliasUnion[A]]", "Box[InAliasUnion[V]]", true},
    {a, "A <: V", "Box[InDuplicate[A]]", "Box[InDuplicate[V]]", true},
    {a, "A <: V", "Box[InBox[A]]", "Box[InBox[V]]", true},
    {a, "A <: V", "Box[Lambda[A]]", "Box[Lambda[V]]", false},
    {make, "A <: V", "Box[Lambda[A]]", "Box[Lambda[V]]", true},
    {a, "A <: V", "Box[Lambda[A]]", "Box[{[Z: V](Z)} val]", false},
    {a, "A <: V", "Two[A, Lambda[V]]", "Two[V, {[Z: V](Z)} val]", true},
    {a, "A <: V", "Two[A, {[Z: V](Z)} val]", "Two[V, Lambda[V]]", true},
    {a, "A <: V", "Box[Lambda2[A, MakeVal val]]",
      "Box[Lambda2[V, MakeVal val]]", true},
    {a, "A <: V", "Box[Lambda2[A, T1]]", "Box[Lambda2[V, T1]]", false},

    // The type parameters of two lambda types count as the same.
    {a, "A <: V", "Two[A, {[Z: Any val, Y: Box[Z]](): Y} val]",
      "Two[V, {[Z: Any val, Y: Box[Z]](): Box[Z]} val]", true},
    {a, "A <: V", "Two[A, {[Z: V](): Z} val]", "Two[V, {[Z: V](): V} val]",
      true},

    // In a constraint, the compiler reduces Duplicate to a MakeVal, but that
    // type parameter isn't constructable. Elsewhere, Duplicate keeps both
    // members, so it isn't the same type as MakeVal.
    {a, "A <: V", "Two[A, {[Z: Duplicate](Z)} val]",
      "Two[V, {[Z: MakeVal val](Z)} val]", false},
    {a, "A <: V", "Two[A, Rec[Duplicate]]", "Two[V, Rec[MakeVal val]]", false},
    {a, "A <: V", "Two[A, Plain[Duplicate]]", "Two[V, Plain[MakeVal val]]",
      false},
    {a, "A <: V", "Two[A, Duplicate]", "Two[V, MakeVal val]", false},
    {a, "A <: V", "Two[A, Duplicate]", "Two[V, Duplicate]", true},

    // Only one of the two has a default, or lets a call infer the type
    // argument.
    {a, "A <: V", "Two[A, {[Z: Any val = V](Z)} val]",
      "Two[V, {[Z: Any val](Z)} val]", false},
    {a, "A <: V", "Two[A, {[Z: Any val](Same[Z])} val]",
      "Two[V, {[Z: Any val](Z)} val]", false},

  };

  for(const auto& c : cases)
  {
    for(const char* receiver : {"(I1[$A] | I2[$A])", "(I2[$A] | I1[$A])",
      "(I1[$A] & I2[$A])", "(I2[$A] & I1[$A])"})
    {
      std::string params = c.params;
      std::string args = (params[0] == 'U') ? "U, A" : "A";
      std::string recv = receiver;

      for(size_t i; (i = recv.find("$A")) != std::string::npos; )
        recv.replace(i, 2, args);

      std::string type = c.type;
      std::string both = type + " | " + c.other;
      std::string src = decls +
        "interface val I1[" + params + "]\n"
        "  fun f(): " + type + "\n"
        "interface val I2[" + params + "]\n"
        "  fun f(): " + c.other + "\n"
        "primitive Q\n"
        "  fun q[" + params + "](x: " + recv + "): ($R | None) =>\n"
        "    let out = iftype " + c.condition + " then x.f() else None end\n"
        "    out\n";
      SCOPED_TRACE(both + " of " + recv);

      // Two classes can't be in an intersection.
      if(!c.more_specific && (recv.find(" & I") != std::string::npos))
      {
        src.replace(src.find("$R"), 2, both);
        DO(check(src, no_type));
        continue;
      }

      std::string one = src;
      one.replace(one.find("$R"), 2, type);
      DO(check(one, c.more_specific ? NULL :
        "function body isn't the result type"));
      one = src;
      one.replace(one.find("$R"), 2, c.other);
      DO(check(one, "function body isn't the result type"));
      src.replace(src.find("$R"), 2, both);
      DO(check(src, NULL));
    }
  }
}

// The type argument of an interface doesn't make a type parameter of a lambda
// type in it constructable, also if the interface gives it to an alias. A
// concrete type that the program writes as the type argument of an alias does.
// So it doesn't matter if the members are one interface or two with the same
// text.
TEST_F(JoinedSignatureTest, LambdaResultTypesOfGenericInterfacesInAnIftype)
{
  const std::string decls =
    "interface val MakeVal\n"
    "  new val create()\n"
    "class val V\n"
    "  new val create() => None\n"
    "class val Box[X: Any #any]\n"
    "  let n: U8 = 0\n"
    "type Lambda[X: Any val] is {[Z: X](Z)} val\n"
    "type Nested[X: Any val] is Lambda[X]\n"
    "type Both[X: Any val] is {[Z: (X & Any val)](Z)} val\n"
    "type Rec[X: Any val] is (None | {[Z: X](Z)} val | Box[Rec[X]])\n"
    "type Id[X: Any val] is X\n"
    "type Renamed[X: Any val] is {[Z: Id[X]](Z)} val\n"
    "type RenamedBoth[X: Any val] is {[Z: (Id[X] & Any val)](Z)} val\n";

  for(const char* type : {"{[Z: X](Z)} val", "Lambda[X]", "Nested[X]",
    "Both[X]", "Rec[X]", "Lambda[(X | V)]", "Lambda[(X | U8)]",
    "{(Lambda[X])} val", "Lambda[Id[X]]", "Renamed[X]",
    "RenamedBoth[X]"})
  {
    std::string of_a = type;
    of_a.replace(of_a.find('X'), 1, "A");

    for(const char* receiver : {"(I[A] | I[V])", "(I[V] | I[A])",
      "(I[A] | J[V])", "(J[V] | I[A])", "(I[A] | J[V] | I[V])",
      "(J[V] | I[V] | I[A])", "(I[V] | I[A] | J[V])", "(I[A] & I[V])",
      "(J[V] & I[A])"})
    {
      for(const char* constraint : {"Any val", "MakeVal val"})
      {
        DO(check(decls +
          "interface val I[X: Any val]\n"
          "  fun f(): Box[" + type + "]\n"
          "interface val J[X: Any val]\n"
          "  fun f(): Box[" + type + "]\n"
          "primitive Q\n"
          "  fun q[A: " + constraint + "](x: " + receiver + ") =>\n"
          "    iftype A <: V then\n"
          "      let y: Box[" + of_a + "] = x.f()\n"
          "      x.f().n\n"
          "    end\n", NULL));
      }
    }
  }
}

static const char* const lambda_decls =
  "interface val MakeVal\n"
  "  new val create()\n"
  "class val M\n"
  "  new val create() => None\n"
  "class val V\n"
  "  new val create() => None\n"
  "class val Box[X: Any #any]\n"
  "  let n: U8 = 0\n"
  "type Lambda[X: Any val, Y: Any val] is {[Z: X](Z, Y)} val\n";

// An M takes the place of the X of T, but first the X of C does, which is
// constructable in the first two. The `Lambda[X, Y]` is written in T, so only
// the X of T counts.
TEST_F(JoinedSignatureTest, LambdaResultTypeOfAnInheritedMethodInAnIftype)
{
  for(const char* c : {"class val C[X: MakeVal val, Y: Any val] is T[X, Y]\n",
    "trait val C[X: MakeVal val, Y: Any val] is T[X, Y]\n",
    "class val C[X: Any val, Y: Any val] is T[X, Y]\n"})
  {
    DO(check(std::string(lambda_decls) +
      "trait val T[X: Any val, Y: Any val]\n"
      "  fun f(): Box[Lambda[X, Y]] => Box[Lambda[X, Y]]\n" + c +
      "interface val J[X: Any val, Y: Any val]\n"
      "  fun f(): Box[Lambda[X, Y]]\n"
      "  fun other()\n"
      "primitive Q\n"
      "  fun q[A: Any val](x: (C[M, A] | J[M, V])) =>\n"
      "    iftype A <: V then\n"
      "      x.f().n\n"
      "    end\n", NULL));
  }
}

// With V for X, the two lambda types of I have the same text. The type
// parameter of one of them is constructable and the one of the other isn't. The
// order of the members doesn't matter.
TEST_F(JoinedSignatureTest, LambdaResultTypesWithTheSameTextInAnyOrder)
{
  const std::string written = "(Array[Lambda[V, Y]] val, U8)";
  const std::string open = "(Array[Lambda[X, Y]] val, U16)";

  for(const std::string& type : {"(" + written + " | " + open + ")",
    "(" + open + " | " + written + ")"})
  {
    DO(check(std::string(lambda_decls) +
      "interface val I[X: Any val, Y: Any val]\n"
      "  fun f(): Box[(" + written + " | " + open + ")]\n"
      "  fun one()\n"
      "interface val J[X: Any val, Y: Any val]\n"
      "  fun f(): Box[" + type + "]\n"
      "  fun two()\n"
      "primitive Q\n"
      "  fun q[A: Any val](x: (I[V, A] | J[V, V])) =>\n"
      "    iftype A <: V then\n"
      "      x.f().n\n"
      "    end\n", NULL));
  }
}

// With V for X, two members of the union have the same text. A match has to
// keep them apart if they are different types.
TEST_F(JoinedSignatureTest, MatchOnLambdaTypesWithTheSameText)
{
  const char* pairs[][2] =
  {
    {"(Box[Lambda[X, U8]], U8)", "(Box[Lambda[V, U8]], U8)"},
    {"(Box[(Lambda[X, U8] | U8)], U8)", "(Box[(Lambda[V, U8] | U8)], U8)"},

    // Id only renames X, so these two are the same type.
    {"(Box[Id[X]], U8)", "(Box[V], U8)"}
  };
  const char* patterns[] = {"Box[Lambda[V, U8]]", "Box[(Lambda[V, U8] | U8)]",
    "Box[V]"};

  for(size_t i = 0; i < 3; i++)
  {
    for(int order = 0; order < 2; order++)
    {
      DO(check(std::string(lambda_decls) +
        "type Id[X: Any val] is X\n"
        "interface val I[X: Any val]\n"
        "  fun f(): (" + pairs[i][order] + " | " + pairs[i][1 - order] +
        " | None)\n"
        "primitive Q\n"
        "  fun q(x: I[V]) =>\n"
        "    match x.f()\n"
        "    | (let a: " + patterns[i] + ", let b: U8) => None\n"
        "    end\n", NULL));
    }
  }
}

// I and J have the same two members, in a different order. Both members have to
// stay: if one of them were left out as a repeat of the other, the order would
// decide which one.
TEST_F(JoinedSignatureTest, MembersWithTheSameTextInAnyOrder)
{
  const char* types[][2] =
  {
    {"(Lambda[X, Y] | Lambda[V, Y])", "(Lambda[V, Y] | Lambda[X, Y])"},
    {"(Lambda[X, Y] & Lambda[V, Y])", "(Lambda[V, Y] & Lambda[X, Y])"},
    {"(Id[Lambda[X, Y]] | Lambda[V, Y])", "(Lambda[V, Y] | Id[Lambda[X, Y]])"},
    {"Or[Lambda[X, Y], Lambda[V, Y]]", "Or[Lambda[V, Y], Lambda[X, Y]]"}
  };

  for(const auto& pair : types)
  {
    DO(check(std::string(lambda_decls) +
      "type Id[X: Any val] is X\n"
      "type Or[R: Any val, T: Any val] is (R | T)\n"
      "interface val I[X: Any val, Y: Any val]\n"
      "  fun f(): Box[" + pair[0] + "]\n"
      "  fun one()\n"
      "interface val J[X: Any val, Y: Any val]\n"
      "  fun f(): Box[" + pair[1] + "]\n"
      "  fun two()\n"
      "primitive Q\n"
      "  fun q[A: Any val](x: (I[V, A] | J[V, V])) =>\n"
      "    iftype A <: V then\n"
      "      x.f().n\n"
      "    end\n", NULL));
  }
}

// Only the type parameter of J's lambda type is constructable, so the call
// gives both types, and a union has no fields. A union in the type argument of
// the alias isn't constructable, also when it becomes one type.
TEST_F(JoinedSignatureTest, LambdaResultTypesOfAnInterfaceAndAWrittenOne)
{
  std::string src = std::string(lambda_decls) +
    "type Id[X: Any val] is X\n"
    "interface val I[X: Any val, Y: Any val]\n"
    "  fun f(): Box[$I]\n"
    "interface val J\n"
    "  fun f(): Box[$T]\n"
    "primitive Q\n"
    "  fun q[A: Any val](x: (I[V, A] | J)) =>\n"
    "    iftype A <: V then\n"
    "      x.f().n\n"
    "    end\n";

  for(const char* type : {"Lambda[V, V]", "Lambda[Id[V], Id[V]]",
    "{[Z: V](Z, V)} val"})
  {
    for(const char* generic : {"Lambda[X, Y]", "Lambda[(X | V), Y]"})
    {
      std::string one = src;
      one.replace(one.find("$I"), 2, generic);
      one.replace(one.find("$T"), 2, type);
      DO(check(one, "can't lookup field n in"));
    }
  }

  // A union can't have a struct in it.
  DO(check(std::string(lambda_decls) +
    "struct S[X: Any #any]\n"
    "interface val I[X: Any val]\n"
    "  fun f(): S[Lambda[X, U8]] tag\n"
    "primitive Q\n"
    "  fun q(x: I[V], y: S[Lambda[V, U8]] tag, b: Bool) =>\n"
    "    let z = if b then x.f() else y end\n",
    "a struct can't be a member of a union type"));
}

// A union isn't constructable, and that stays so when an M for the X makes it
// one type. So all of these lambda types agree.
TEST_F(JoinedSignatureTest, LambdaResultTypesWithAUnionInTheAlias)
{
  for(const char* type : {"Lambda[(X | M), Y]", "Lambda[(M | X), Y]",
    "Lambda[(Id[X] | M), Y]", "OrM[X, Y]", "{[Z: (X | M)](Z, Y)} val"})
  {
    DO(check(std::string(lambda_decls) +
      "type Id[X: Any val] is X\n"
      "type OrM[X: Any val, Y: Any val] is {[Z: (X | M)](Z, Y)} val\n"
      "interface val I[X: Any val, Y: Any val]\n"
      "  fun f(): Box[" + type + "]\n"
      "  fun one()\n"
      "interface val J[X: Any val, Y: Any val]\n"
      "  fun f(): Box[Lambda[X, Y]]\n"
      "  fun two()\n"
      "primitive Q\n"
      "  fun q[A: Any val](x: (I[M, A] | J[M, V])) =>\n"
      "    iftype A <: V then\n"
      "      x.f().n\n"
      "    end\n", NULL));
  }
}

// The two arguments give B two different types. A written type argument accepts
// both.
TEST_F(JoinedSignatureTest, InferredTypeArgumentFromTwoLambdaTypes)
{
  for(const char* args : {"(x.f(), y)", "(y, x.f())"})
  {
    std::string src = std::string(lambda_decls) +
      "interface val I[X: Any val]\n"
      "  fun f(): Box[Lambda[X, U8]]\n"
      "primitive Q\n"
      "  fun two[B: Any val](a: Box[B], b: Box[B]) => None\n"
      "  fun q(x: I[V], y: Box[Lambda[V, U8]]) =>\n"
      "    two";
    DO(check(src + args + "\n",
      "the arguments give conflicting types for type parameter 'B'"));
    DO(check(src + "[Lambda[V, U8]]" + args + "\n", NULL));
  }
}

// The lambda types of `one` and `two` agree, and the one of `three` doesn't
// agree with them. So the `if` has two types in each order, and one that
// accepts all three can be written.
TEST_F(JoinedSignatureTest, ThreeLambdaTypesInAnyOrder)
{
  std::string values[] = {"g.one()", "g.two()", "g.three()"};

  do
  {
    std::string src = std::string(lambda_decls) +
      "type Alias[X: Any val, Y: Any val] is Lambda[X, Y]\n"
      "interface val G[X: Any val]\n"
      "  fun one(): Box[Lambda[X, U8]]\n"
      "  fun two(): Box[Alias[X, U8]]\n"
      "  fun three(): Box[Lambda[V, U8]]\n"
      "primitive Q\n"
      "  fun q(g: G[V], n: U8) =>\n"
      "    let y$T = if n == 0 then " + values[0] + " elseif n == 1 then " +
      values[1] + " else " + values[2] + " end\n"
      "    y.n\n";
    std::string declared = src;
    src.replace(src.find("$T"), 2, "");
    declared.replace(declared.find("$T"), 2, ": Box[Lambda[V, U8]]");
    DO(check(src, "can't lookup field n in"));
    DO(check(declared, NULL));
  } while(std::next_permutation(std::begin(values), std::end(values)));
}

// A union isn't constructable, also when it only has one type in it. The type
// parameters of the types in `never` aren't constructable, and the ones in
// `always` are. So a value of type Box[T] for a T from each of them gives an
// `if` two types, and values for two from the same one give it one type.
TEST_F(JoinedSignatureTest, LambdaTypesWithAUnionOfOneTypeInAnyOrder)
{
  const std::string decls = std::string(lambda_decls) +
    "type Id[X: Any val] is X\n"
    "type Twice[X: Any val] is Lambda[(X | X), U8]\n"
    "type Union[X: Any val = (V | V)] is Lambda[X, U8]\n"
    "type OrV[X: Any val, Y: Any val = (X | V)] is Lambda[Y, U8]\n"
    "type Same[X: Any val, Y: Any val = X] is Lambda[Y, U8]\n"
    "type IdOr[X: Any val, Y: Any val = Id[(X | V)]] is Lambda[Y, U8]\n"
    "type IdId[X: Any val, Y: Any val = Id[Id[X]]] is Lambda[Y, U8]\n";
  const std::string never[] = {"Lambda[(V | V), U8]", "Lambda[(V | Id[V]), U8]",
    "Lambda[(V | V | V), U8]", "Twice[V]", "{[Z: (V | V)](Z, U8)} val",
    "Union", "OrV[V]", "OrV[V, (V | V)]", "Same[(V | V)]", "IdOr[V]",
    "IdOr[V, Id[(V | V)]]", "IdId[(V | V)]"};
  const std::string always[] = {"Lambda[V, U8]", "Lambda[Id[V], U8]",
    "{[Z: V](Z, U8)} val", "OrV[V, V]", "Same[V]",
    "IdOr[V, V]", "IdId[V]"};

  bool in_literal = false;
  auto src = [&](std::vector<std::string> types, const char* declared)
  {
    std::string params;
    std::string values;

    for(size_t i = 0; i < types.size(); i++)
    {
      std::string n = std::to_string(i);
      params += "a" + n + ": Box[" + types[i] + "], ";
      values += (i + 1 == types.size()) ? ("else a" + n + " end\n") :
        ((i == 0) ? "if" : "elseif") + (" b == " + n) + " then a" + n + " ";
    }

    std::string fun = "(" + params + "b: U8): U8 =>\n"
      "    let y" + declared + " = " + values + "    y.n\n";

    if(!in_literal)
      return decls + "primitive Q\n  fun q" + fun;

    return decls + "primitive Q\n  fun q() =>\n    object val\n  fun f" +
      fun + "    end\n";
  };

  const char* two_types = "can't lookup field n in";
  const char* declared = ": Box[Lambda[V, U8]]";

  // The body of an object literal goes through the passes later.
  for(bool literal : {false, true})
  {
    in_literal = literal;

    for(const auto& n : never)
    {
      SCOPED_TRACE(n);
      DO(check(src({n, never[0]}, ""), NULL));
      DO(check(src({never[0], n}, ""), NULL));
      DO(check(src({n, always[0]}, ""), two_types));
      DO(check(src({always[0], n}, ""), two_types));
      DO(check(src({always[0], n}, declared), NULL));
    }

    for(const auto& a : always)
    {
      SCOPED_TRACE(a);
      DO(check(src({a, always[0]}, ""), NULL));
      DO(check(src({always[0], a}, ""), NULL));
      DO(check(src({a, never[0]}, ""), two_types));
      DO(check(src({never[0], a}, ""), two_types));
    }

    for(const char* n : {"Lambda[(V | V), U8]", "Union"})
    {
      std::vector<std::string> three = {always[0], always[2], n};
      std::sort(three.begin(), three.end());

      do
      {
        DO(check(src(three, ""), two_types));
        DO(check(src(three, declared), NULL));
      } while(std::next_permutation(three.begin(), three.end()));
    }
  }
}

// The order of the types in a union doesn't matter, also if two of them have
// the same text.
TEST_F(JoinedSignatureTest, MembersWithAUnionOfOneTypeInAnyOrder)
{
  const char* types[][2] =
  {
    {"(Lambda[(V | V), Y] | Lambda[V, Y])",
      "(Lambda[V, Y] | Lambda[(V | V), Y])"},
    {"(Lambda[(V | V), Y] & Lambda[V, Y])",
      "(Lambda[V, Y] & Lambda[(V | V), Y])"}
  };

  for(const auto& pair : types)
  {
    DO(check(std::string(lambda_decls) +
      "interface val I[Y: Any val]\n"
      "  fun f(): Box[" + pair[0] + "]\n"
      "  fun one()\n"
      "interface val J[Y: Any val]\n"
      "  fun f(): Box[" + pair[1] + "]\n"
      "  fun two()\n"
      "primitive Q\n"
      "  fun q[A: Any val](x: (I[A] | J[V])) =>\n"
      "    iftype A <: V then\n"
      "      x.f().n\n"
      "    end\n", NULL));
  }
}

// The type arguments of Swaps change places at each level. So a lambda type in
// the result of I has the M that I writes, and none in the result of J does.
TEST_F(JoinedSignatureTest, LambdaResultTypesOfARecursiveAliasThatSwaps)
{
  for(const char* receiver : {"(I[M, A] | J[M, V])", "(J[M, V] | I[M, A])"})
  {
    DO(check(std::string(lambda_decls) +
      "type Swaps[X: Any val, W: Any val, Y: Any val] is\n"
      "  (None | {[Z: X](Z, Y)} val | Array[Swaps[W, X, Y]] val)\n"
      "interface val I[X: Any val, Y: Any val]\n"
      "  fun f(): Box[Swaps[X, M, Y]]\n"
      "  fun one()\n"
      "interface val J[X: Any val, Y: Any val]\n"
      "  fun f(): Box[Swaps[X, X, Y]]\n"
      "  fun two()\n"
      "primitive Q\n"
      "  fun q[A: Any val](x: " + receiver + ") =>\n"
      "    iftype A <: V then\n"
      "      x.f().n\n"
      "    end\n", "can't lookup field n in"));
  }
}

// The V in the type of `s.get()` took the place of the X of Source, which isn't
// constructable. The call of `infer` gives it to B, and then to the X of J.
// Those are constructable, so the lambda type of J is a `Lambda[V, U8]`.
TEST_F(JoinedSignatureTest, InferredTypeArgumentOfALambdaTypeInAnIftype)
{
  DO(check(std::string(lambda_decls) +
    "class val Two[X: Any #any, Y: Any #any]\n"
    "  let n: U8 = 0\n"
    "type Boxed[X: Any val] is Box[X]\n"
    "interface val Source[X: Any val]\n"
    "  fun get(): Boxed[X]\n"
    "interface val J[X: MakeVal val]\n"
    "  fun f(): Two[X, Lambda[X, U8]]\n"
    "interface val K[X: MakeVal val]\n"
    "  fun f(): Two[X, {[Z: V](Z, U8)} val]\n"
    "primitive Q\n"
    "  fun infer[B: MakeVal val](x: Box[B]): J[B] ? => error\n"
    "  fun q[A: MakeVal val](s: Source[V], k: K[A], b: Bool) ? =>\n"
    "    iftype A <: V then\n"
    "      let x = if b then infer(s.get())? else k end\n"
    "      x.f().n\n"
    "    end\n", NULL));
}

// L and M have the same text. If a type is more specific than one of two types
// that are the same, it is more specific than the other one, too.
TEST_F(JoinedSignatureTest, ResultTypesFromTwoAliasesInAnyOrder)
{
  const std::string decls =
    "class val V\n"
    "  new val create() => None\n"
    "class val Box[X: Any #any]\n"
    "  new val create() => None\n"
    "type L[X: Any val] is {[Z: X](Z)} val\n"
    "type M[X: Any val] is {[Z: X](Z)} val\n"
    "interface val I1[A: Any val]\n"
    "  fun f(): Box[L[A]]\n"
    "interface val I2\n"
    "  fun f(): Box[M[V]]\n"
    "interface val I3\n"
    "  fun f(): Box[L[V]]\n"
    "interface val I4\n"
    "  fun f(): Box[{[Z: V](Z)} val]\n"
    "primitive Q\n"
    "  fun q[A: Any val](x: ";
  std::vector<std::string> members = {"I1[A]", "I2", "I3", "I4"};
  std::sort(members.begin(), members.end());

  do
  {
    std::string receiver = "(" + members[0] + " | " + members[1] + " | " +
      members[2] + " | " + members[3] + ")";
    std::string src = decls + receiver + "): $R =>\n"
      "    let out = iftype A <: V then x.f() else None end\n"
      "    out\n";
    std::string one = src;
    one.replace(one.find("$R"), 2, "(Box[L[A]] | None)");
    DO(check(one, "function body isn't the result type"));
    src.replace(src.find("$R"), 2, "(Box[L[A]] | Box[M[V]] | None)");
    DO(check(src, NULL));
  } while(std::next_permutation(members.begin(), members.end()));
}

// Z can only be a V, also without an iftype. The two types are the same, but
// their type arguments aren't written the same. No type is an intersection of
// two classes, so the call needs to find that one is more specific.
TEST_F(JoinedSignatureTest, LambdaTypeWithItsOwnTypeParameterOfOneType)
{
  static const char* const cases[][2] =
  {
    {"{[Z: V](): Z} val", "{[Z: V](): V} val"},
    {"{[Z: (V | V)](): Z} val", "{[Z: (V | V)](): V} val"},
    {"{[Z: V, Y: Z](): Y} val", "{[Z: V, Y: Z](): V} val"},
    {"GivesZ", "GivesV"},
    {"Alias[U8]", "GivesV"},
    {"{(): GivesZ} val", "{(): GivesV} val"},
    {"{(GivesZ)} val", "{(GivesV)} val"},
    {"GivesOf[V]", "GivesV"}
  };

  for(const auto& c : cases)
  {
    for(const char* receiver : {"(I1 & I2)", "(I2 & I1)"})
    {
      DO(check(std::string(
        "class val V\n"
        "class val Box[X: Any #any]\n"
        "type GivesZ is {[Z: V](): Z} val\n"
        "type GivesV is {[Z: V](): V} val\n"
        "type Alias[X: Any val] is GivesZ\n"
        "type GivesOf[X: Any val] is {[Z: X](): Z} val\n"
        "interface val I1\n"
        "  fun f(): Box[") + c[0] + "]\n"
        "interface val I2\n"
        "  fun f(): Box[" + c[1] + "]\n"
        "primitive Q\n"
        "  fun q(x: " + receiver + ") => x.f()\n", NULL));
    }
  }
}

// The two result types have the same values, whatever X is in Phantom. The
// lambda types in them have different rules for the type argument of a call. So
// neither type can replace the other, in either order of the members, and `y`
// isn't a field of one type.
TEST_F(JoinedSignatureTest, EquivalentResultTypesWithDifferentLambdaTypes)
{
  const std::string decls =
    "interface val MakeVal\n"
    "  new val create()\n"
    "class val V\n"
    "class val Box[X: Any #any]\n"
    "class val Two[X: Any val, Y: Any val]\n"
    "  let y: Y\n"
    "  new val create(y': Y) => y = y'\n"
    "type Same[X] is X\n"
    "type Duplicate is (MakeVal val | MakeVal val)\n"
    "type Rec[X: Any val] is (None | {[Z: X](Z)} val | Box[Rec[X]])\n"
    "type Phantom[X: Any val] is (None | Box[Phantom[X]])\n";

  const char* const cases[][2] =
  {
    {"{[Z: Any val = V](Z)} val", "{[Z: Any val](Z)} val"},
    {"{[Z: Any val](Same[Z])} val", "{[Z: Any val](Z)} val"},
    {"{[Z: Duplicate](Z)} val", "{[Z: MakeVal val](Z)} val"},
    {"Rec[Duplicate]", "Rec[MakeVal val]"}
  };

  for(const auto& c : cases)
  {
    for(const char* receiver : {"(I1[A] | I2)", "(I2 | I1[A])"})
    {
      SCOPED_TRACE(std::string(c[0]) + " of " + receiver);
      std::string src = decls +
        "interface val I1[A: Any val]\n"
        "  fun f(): Two[Phantom[A], " + c[0] + "]\n"
        "interface val I2\n"
        "  fun f(): Two[Phantom[V], $Y]\n"
        "primitive Q\n"
        "  fun q[A: Any val](x: " + receiver + ") =>\n"
        "    iftype A <: V then x.f().y end\n";
      std::string same = src;
      same.replace(same.find("$Y"), 2, c[0]);
      DO(check(same, NULL));
      src.replace(src.find("$Y"), 2, c[1]);
      DO(check(src, "can't lookup field y"));
    }
  }
}

// The branches have equivalent types, and only one of the lambda types has a
// default type argument. The `if` has both types, in either order.
TEST_F(JoinedSignatureTest, BranchesWithDifferentGenericLambdaTypes)
{
  const std::string decls =
    "type WithDefault is {[Z: Any val = U8](): None} val\n"
    "type NoDefault is {[Z: Any val](): None} val\n"
    "class val Holder[T: Any val]\n"
    "  let handler: T\n"
    "  new val create(handler': T) => handler = handler'\n"
    "struct S[T: Any val]\n"
    "  new create() => None\n"
    "primitive Q\n"
    "  fun q(c: Bool, a: Holder[WithDefault], b: Holder[NoDefault]) =>\n"
    "    let x = ";

  for(const char* value : {"if c then a else b end",
    "if c then b else a end"})
  {
    DO(check(decls + value + "\n    x.handler\n",
      "can't lookup field handler"));
    std::string typed = decls + value + "\n    x.handler[U8]()\n";
    typed.replace(typed.find("let x"), 5, "let x: Holder[NoDefault]");
    DO(check(typed, NULL));
  }

  for(const char* value : {
    "if c then S[WithDefault] else S[NoDefault] end",
    "if c then S[NoDefault] else S[WithDefault] end"})
    DO(check(decls + value + "\n", "a struct can't be a member of a union"));
}

// ponyc can't compare Five[...] and Three[...], because there are too many
// combinations of their type arguments, and TwoGuard keeps the comparison from
// getting an answer in another way. The third type shows how they're related:
// both are equivalent to Plain, and Longer is between the other two.
TEST_F(JoinedSignatureTest, ThirdMemberSettlesTwoThatCannotBeCompared)
{
  const std::string decls =
    TWO_GUARD_TYPE
    "interface val Five[A, B, C, D, E]\n"
    "  fun turn(): Five[B, C, D, E, A]\n"
    "  fun swap(): Five[B, A, C, D, E]\n"
    TWO_GUARD_IN_INTERFACE
    "interface val Longest[A, B, C, D, E]\n"
    "  fun turn(): Longest[B, C, D, E, A]\n"
    "  fun swap(): Longest[B, A, C, D, E]\n"
    TWO_GUARD_IN_INTERFACE
    "  fun more(): None\n"
    "  fun most(): None\n"
    "interface val Three[A, B, C]\n"
    "  fun turn(): Three[B, C, A]\n"
    "  fun swap(): Three[B, A, C]\n"
    TWO_GUARD_IN_INTERFACE
    "interface val Plain\n"
    "  fun turn(): Plain\n"
    "  fun swap(): Plain\n"
    TWO_GUARD_IN_INTERFACE
    "interface val Longer\n"
    "  fun turn(): Longer\n"
    "  fun swap(): Longer\n"
    TWO_GUARD_IN_INTERFACE
    "  fun more(): None\n"
    "interface val Get[X: Any val]\n"
    "  fun get(): X\n"
    "interface val Put[X: Any val]\n"
    "  fun put(x: X)\n"
    "type N5 is Five[U8, U16, U32, U64, U128]\n"
    "type L5 is Longest[U8, U16, U32, U64, U128]\n"
    "type N3 is Three[U8, U16, U32]\n"
    "primitive Q\n";
  const size_t orders[][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0},
    {2, 0, 1}, {2, 1, 0}};
  const struct { const char* types[3]; const char* all; } groups[] = {
    {{"N5", "N3", "Plain"}, "Plain"}, {{"L5", "N3", "Longer"}, "N3"}};

  for(const auto& g : groups)
  {
    for(const auto& o : orders)
    {
      std::string a = g.types[o[0]];
      std::string b = g.types[o[1]];
      std::string c = g.types[o[2]];
      std::string all = g.all;
      std::string got = "x: (Get[" + a + "] | Get[" + b + "] | Get[" + c + "])";

      DO(check(decls +
        "  fun q(" + got + "): " + all + " => x.get()\n"
        "  fun r(b: Bool, " + got + "): (" + all + " | None) =>\n"
        "    if b then x.get() end\n"
        "  fun s(" + got + ") => let y = [x.get(); None]\n"
        "  fun t(x: (Get[None] | Get[" + a + "] | Get[" + b + "] | Get[" + c +
        "])): (" + all + " | None) => x.get()\n"
        "  fun u(x: (Get[(" + a + ", U8)] | Get[(" + b + ", U8)] | Get[(" + c +
        ", U8)])): (" + all + ", U8) => x.get()\n"
        "  fun v(x: (Put[" + a + "] & Put[" + b + "] & Put[" + c + "]), y: " +
        all + ") => x.put(y)\n", NULL));
    }
  }

  // The results can be unions.
  for(const auto& o : orders)
  {
    const char* results[] = {"(N5 | None)", "(N3 | String)", "Plain"};
    std::string types;

    for(size_t i = 0; i < 3; i++)
    {
      std::string n = std::to_string(i);
      types += "interface val C" + n + "\n  fun get(): " + results[o[i]] +
        "\n  fun own" + n + "()\n";
    }

    DO(check(types + decls +
      "  fun q(x: (C0 | C1 | C2)): (Plain | None | String) => x.get()\n",
      NULL));
  }

  // The argument for a parameter is consumed, so an iso fits a box.
  DO(check("class val C0\n  fun put(x: L5 iso) => None\n"
    "class val C1\n  fun put(x: N3 box) => None\n"
    "class val C2\n  fun put(x: Longer ref) => None\n" + decls +
    "  fun q(x: (C0 | C1 | C2), y: L5 iso) => x.put(consume y)\n"
    "  fun r(x: (C1 | C0 | C2), y: L5 iso) => x.put(consume y)\n", NULL));

  // Without a third type, nothing settles it.
  for(const char* type : {"(Get[N5] | Get[N3])", "(Get[N3] | Get[N5])",
    "(Get[N5] | Get[String] | Get[N3])"})
  {
    DO(check(decls + "  fun q(x: " + type + ") => x.get()\n",
      "types that can't be combined into one type"));
  }

  // Without TwoGuard, ponyc can compare the two.
  for(const char* type : {"(Get[N5] | Get[N3])", "(Get[N3] | Get[N5])"})
  {
    DO(check(std::string(
      "interface val Five[A, B, C, D, E]\n"
      "  fun turn(): Five[B, C, D, E, A]\n"
      "  fun swap(): Five[B, A, C, D, E]\n"
      "interface val Three[A, B, C]\n"
      "  fun turn(): Three[B, C, A]\n"
      "  fun swap(): Three[B, A, C]\n"
      "interface val Get[X: Any val]\n"
      "  fun get(): X\n"
      "type N5 is Five[U8, U16, U32, U64, U128]\n"
      "type N3 is Three[U8, U16, U32]\n"
      "primitive Q\n"
      "  fun q(x: ") + type + "): N3 => x.get()\n", NULL));
  }
}

// If the comparison of two types is too large to finish, the call is an error.
// Each member of one union is compared with the members of the other up to the
// same one. If they're in reverse order, that's about count * count / 2
// comparisons, and GUARD_WORK_LIMIT is 100,000.
TEST_F(JoinedSignatureTest, TooLargeToDecideWhichResultTypeIsMoreSpecific)
{
  const size_t count = 460;
  std::string decls = "class val V\nclass val Box[X: Any val]\n";
  std::string forward;
  std::string backward;

  for(size_t i = 0; i < count; i++)
  {
    std::string name = "N" + std::to_string(i);
    decls += "primitive " + name + "\n";
    forward += " | " + name;
    backward = " | " + name + backward;
  }

  std::string first = "Box[(A" + forward + ")]";
  std::string second = "Box[(V" + backward + ")]";

  auto call = [&](const std::string& a, const std::string& b,
    const std::string& receiver, const char* body)
  {
    return std::string(prelude) + decls +
      "interface val I1[A: Any val]\n"
      "  fun f(): " + a + "\n"
      "interface val I2\n"
      "  fun f(): " + b + "\n"
      "primitive Q\n"
      "  fun q[A: Any val](x: " + receiver + ") =>\n"
      "    " + body + "\n";
  };

  for(const char* receiver : {"(I1[A] | I2)", "(I2 | I1[A])"})
  {
    DO(check(call(first, second, receiver, "iftype A <: V then x.f() end"),
      no_type));

    // Two equivalent tuples are joined without finding out which one is more
    // specific, so code can read the element.
    std::string all = "(" + first + " | " + second + " | W | H)";

    for(const std::string& type : {all, std::string("(W | H)")})
    {
      std::string body = "iftype A <: V then let e: " + type +
        " = x.f()._1 end";
      DO(check(call("((" + first + " | W), U8)", "((" + second + " | H), U8)",
        receiver, body.c_str()),
        (type == all) ? NULL : "right side must be a subtype of left side"));
    }
  }

  // The same size in the same order.
  DO(check(call(first, "Box[(V" + forward + ")]", "(I1[A] | I2)",
    "iftype A <: V then x.f() end"), NULL));

  // Without the iftype, A isn't equivalent to another type. So neither type is
  // more specific, and they don't have to be compared for that.
  DO(check(call(first, second, "(I1[A] | I2)", "x.f()"), NULL));
}

// The elements of the outer tuples are aliases for tuples with a lambda type.
TEST_F(JoinedSignatureTest, LambdaInANestedEquivalentTuple)
{
  for(const char* type : {"((TW, U8) | (TH, U8))", "((TH, U8) | (TW, U8))"})
  {
    std::string src = std::string(prelude) +
      "type TW is ({(W): U8} val, U8)\n"
      "type TH is ({(H): U8} val, U8)\n"
      "primitive Q\n"
      "  fun q() =>\n"
      "    let x: " + type + " = (({(a) => a";
    DO(check(src + BY_NAME " }, 1), 1)\n", disagree));
    DO(check(src + ".area(1, 2) }, 1), 1)\n", NULL));
  }
}

// Each method of the members of a union or an intersection takes one of two
// equivalent tuples that can't be joined.
TEST_F(JoinedSignatureTest, MembersTakeEquivalentTuplesWithStructs)
{
  const std::string decls = "struct S[X: Any val]\n  new create() => None\n";

  for(const char* op : {"&", "|"})
    DO(check_members(decls, "fun f(s: (U8, S[$T])): U8",
      "x.f((U8(1), S[W])) + x.f((U8(1), S[H]))", NULL, op));
}

// The elements of a joined tuple keep the aliases for tuples. An element that
// code reads is one tuple again.
TEST_F(JoinedSignatureTest, ElementsThatAreAliasesForEquivalentTuples)
{
  const std::string decls =
    "type W1 is (W, U8)\n"
    "type H1 is (H, U8)\n"
    "type W2 is (W1, W1)\n"
    "type H2 is (H1, H1)\n"
    "type W3 is (W2, W2)\n"
    "type H3 is (H2, H2)\n";

  static const joined_case_t cases[] =
  {
    {"x._1._2._1", ""},
    {"(let p, _) = x\n    p._2._1", ""},
    {"match x | (let p: (W2 | H2), _) => p._2._1", " end"},
    {"let y: (((W1, W1), (W1, W1)) | H3) = x\n    y._1._2._1", ""}
  };

  for(const auto& c : cases)
  {
    std::string value = c.method;
    DO(check_types(decls, {"(W3 | H3)", "(H3 | W3)"},
      (value + ".area(1, 2)" + c.body).c_str(), NULL));
    DO(check_types(decls, {"(W3 | H3)", "(H3 | W3)"},
      (value + BY_NAME + c.body).c_str(), disagree));
  }
}

// `x` and `y` have equal types. Only one of them uses the aliases, and a tuple
// keeps those as they are written.
TEST_F(JoinedSignatureTest, TypeArgumentsWithAliasesForEquivalentTuples)
{
  const std::string decls = std::string(prelude) +
    "type W1 is (W, U8)\n"
    "type H1 is (H, U8)\n"
    "class Cell[X: Any #any]\n"
    "  let v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive Use\n";

  const std::string aliases = "Cell[((W1 | H1), U8)]";

  static const char* const same[] =
  {
    "Cell[(((W, U8) | (H, U8)), U8)]",
    "Cell[(((W | H), U8), U8)]",
    "Cell[((H1 | W1), U8)]"
  };

  static const char* const uses[] =
  {
    "(c: Bool, x: $X, y: $Y) =>\n    (if c then x else y end).v",
    "(c: Bool, x: $X, y: $Y) =>\n    (match c | true => x | false => y end).v",
    "(x: $X, y: $Y) ? =>\n    [x; y](0)?.v",
    "(c: Bool, x: ($X, U8), y: ($Y, U8)) =>\n"
      "    (if c then x else y end)._1.v",
    "(x: ($X | $Y)) =>\n    x.v",
    "(h: ({($X): None} val | {($Y): None} val)) => None\n"
      "  fun g() => f({(x) => x.v })"
  };

  for(const char* use : uses)
  {
    std::string src = decls + "  fun f" + use + "\n";

    for(const char* type : same)
    {
      DO(check(with(with(src, "$X", aliases), "$Y", type), NULL));
      DO(check(with(with(src, "$X", type), "$Y", aliases), NULL));
    }

    DO(check(with(with(src, "$X", aliases), "$Y", "Cell[((W1 | H1), U16)]"),
      ""));
  }
}

// ponyc can't tell whether the two S types are the same, but R doesn't use its
// Z. So `x` and `y` have the same type.
TEST_F(JoinedSignatureTest, UnusedTypeArgumentsThatCantBeCompared)
{
  static const char* const uses[] =
  {
    "(c: Bool, $PARAMS) =>\n    (if c then x else y end).v",
    "($PARAMS) ? =>\n    [x; y](0)?.v"
  };

  for(const char* use : uses)
  {
    std::string src = std::string(
      "type R[X, Z] is (None | {[Y](Y): Array[R[Y, Z]]})\n"
      "type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "class val Cell[X: Any #any]\n"
      "  let v: U8 = 1\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive Use\n"
      "  fun f") + use + "\n";
    DO(check(with(src, "$PARAMS",
      "x: Cell[R[U8, S[U8, U16]]], y: Cell[R[U8, S[U8, String]]]"), NULL));
  }
}

// The aliases P, Q, R, M, N, S and T name 2^n types, and A has the members of
// all the aliases below it. Joining or comparing all of them would take very
// long.
TEST_F(JoinedSignatureTest, DeepEquivalentTuplesTakeLittleWork)
{
  size_t work[2];

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = std::string(prelude) +
      "interface val V\n"
      "  fun area(a: U8, b: U8): U8\n"
      "type P0 is W\n"
      "type Q0 is H\n"
      "type R0 is V\n"
      "type M0 is (W, U8)\n"
      "type N0 is (H, U8)\n"
      "type S0 is (W, U8)\n"
      "type T0 is (H, U8)\n"
      "class Cell[X: Any #any]\n"
      "type A0 is ((W, U8) | (H, U8))\n";
    size_t levels = (i + 1) * 8;

    for(size_t j = 1; j <= levels; j++)
    {
      std::string now = std::to_string(j) + " is ";
      std::string below = std::to_string(j - 1);

      for(std::string name : {"P", "Q", "R"})
        src += "type " + name + now + "(" + name + below + ", " + name + below +
          ")\n";

      for(std::string name : {"M", "N"})
        src += "type " + name + now + "((" + name + below + " | None), (" +
          name + below + " | None))\n";

      std::string cell = "Cell[(S" + below + " | T" + below + ")]";
      src += "type S" + now + "(W, " + cell + ", " + cell + ")\n";
      src += "type T" + now + "(H, " + cell + ", " + cell + ")\n";
      src += "type A" + now + "(A" + below + " | (A" + below + ", U8))\n";
    }

    std::string top = std::to_string(levels);
    src += "primitive Deep\n"
      "  fun two(x: (P" + top + " | Q" + top + ")): (Q" + top + " | P" + top +
      ") => x\n"
      "  fun three(x: (P" + top + " | Q" + top + " | R" + top + ")) => None\n"
      "  fun unions(x: (M" + top + " | N" + top + ")) => None\n"
      "  fun args(x: (S" + top + " | T" + top + ")) => None\n"
      "  fun all(x: A" + top + ") => None\n";

    size_t before = typealias_unfold_count();
    DO(check(src, NULL));
    work[i] = typealias_unfold_count() - before;
  }

  // If each level doubles the work, that is a factor of 256.
  EXPECT_LT(work[1], work[0] * 8) << work[0] << " " << work[1];
}

// Programs with `body` in a method that has a parameter `x`: a union of the
// types that declare `f` with each of `methods`, or with `join` "&" an
// intersection. There is one program for each order of the types.
static std::vector<std::string> each_order(const std::string& decls,
  const std::vector<std::string>& methods, const char* join,
  const std::string& body)
{
  std::string src = decls;
  std::vector<size_t> order;

  for(size_t i = 0; i < methods.size(); i++)
  {
    std::string n = std::to_string(i);
    src += "interface M" + n + "\n  fun f" + methods[i] + "\n  fun m" + n +
      "()\n";
    order.push_back(i);
  }

  std::vector<std::string> programs;

  do
  {
    std::string type;

    for(size_t i : order)
      type += (type.empty() ? "M" : std::string(" ") + join + " M") +
        std::to_string(i) + " box";

    programs.push_back(std::string(prelude) + src + "primitive Q\n"
      "  fun q(x: (" + type + ")) =>\n    " + body + "\n");
  } while(std::next_permutation(order.begin(), order.end()));

  return programs;
}

static const char* const combination_types =
  "class C\n"
  "interface I1\n  fun i1()\n"
  "interface I2\n  fun i2()\n"
  "interface I3\n  fun i3()\n"
  "type A1 is I1\n"
  "type A3 is I3\n"
  "interface Ex1[Z: Any val]\n  fun nx(): Ex1[Array[Z] val]\n"
  "interface Ex2[Z: Any val]\n  fun nx(): Ex2[Array[Z] val]\n";

// A lambda type with ref and the same one with val have no value together. But
// with iso it stands for both, and only all three types show that. The name of
// a type doesn't matter.
TEST_F(JoinedSignatureTest, NameOfATypeDoesntDecideIfTypesCombine)
{
  const std::string f = "{(U8): U8}";

  for(const char* name : {"Pa", "Pd", "Pz"})
  {
    std::string decls = std::string("primitive Pb\nprimitive Pc\nprimitive ") +
      name + "\n";

    for(const std::string& src : each_order(decls, {"(p: (" + f + " ref | Pb))",
      "(p: (" + f + " val | Pc))", "(p: (" + f + " iso | " + name + "))"}, "|",
      "x.f({(n) => n})"))
      DO(check(src, NULL));
  }
}

TEST_F(JoinedSignatureTest, CombinationOfAllTypesDecides)
{
  static const struct
  {
    std::vector<std::string> methods;
    const char* body;
    const char* error;
  } cases[] =
  {
    // An alias in an intersection has a capability too.
    {{"(p: (U8 | (A1 ref & A3 ref)))", "(p: (U8 | I2 val))"}, "x.f(1)", NULL},

    // The C iso isn't in the combination of the C ref, the C val and the I3.
    {{"(p: (C ref | U8))", "(p: (C val | U8))", "(p: (C iso | I3 box | U8))"},
      "x.f(1)", NULL},

    // Only the two iso types can be the same value.
    {{"(p: (I1 ref | U8))", "(p: (I2 val | U8))", "(p: (I1 iso | U8 | U16))",
      "(p: (I2 iso | U8 | U16 | U32))"}, "x.f(1)", NULL},

    // ponyc can't tell whether an Ex1 is an Ex2, but no iso is a ref.
    {{"(p: (U8, (Ex1[U8] iso | U16)))", "(p: (U8, (Ex2[U8] ref | U16)))"},
      "x.f((1, 2))", NULL},

    {{"(p: ({(U8): U8} ref | U8))", "(p: ({(U8): U8} val | U16))"},
      "x.f({(n) => n})", "that can't be combined into one type"},
    {{"(p: ({(U8): U8} val | Ex1[U8] val))",
      "(p: ({(U8): U8} val | Ex2[U8] val))"}, "x.f({(n) => n})",
      ", but ponyc can't tell whether those types can be combined"}
  };

  for(const auto& c : cases)
  {
    for(const std::string& src : each_order(combination_types, c.methods, "|",
      c.body))
      DO(check(src, c.error));
  }
}

// If ponyc can't tell whether two results combine, or if they have too many
// combinations, the result of another member doesn't make up for it.
TEST_F(JoinedSignatureTest, NoTypeMakesUpForAnUndecidedCombination)
{
  std::string many = combination_types;
  std::string left;
  std::string right;

  for(int i = 0; i < 40; i++)
  {
    std::string n = std::to_string(i);
    many += "interface val L" + n + "\n  fun l" + n + "()\n"
      "interface val R" + n + "\n  fun r" + n + "()\n";
    left += "L" + n + " | ";
    right += "R" + n + " | ";
  }

  left = "(" + left + "None)";
  right = "(" + right + "None)";

  const struct { std::string a; std::string b; const char* error; } cases[] =
  {
    {"Ex1[U8]", "Ex2[U8]", undecided},
    {left, right, too_many_types},
    {"C ref", "C val", NULL},

    // ponyc can only compare these after it has narrowed the capabilities.
    {"Ex1[U8] val", "Ex2[U8] box", undecided},
    {"Ex1[U8] box", "Ex2[U8] val", undecided},

    // The U8 alone would be a type.
    {"(U8 | Ex1[U8] val)", "(U8 | Ex2[U8] val)", undecided},

    // Two positions of a tuple give different answers.
    {"(Ex1[U8] val, Array[W] val)", "(Ex2[U8] val, Array[H] val)", undecided},
    {"(Array[W] val, Ex1[U8] val)", "(Array[H] val, Ex2[U8] val)", undecided},
    {"(" + left + ", Array[W] val)", "(" + right + ", Array[H] val)",
      too_many_types},
    {"(Array[W] val, " + left + ")", "(Array[H] val, " + right + ")",
      too_many_types},
    {"(" + left + ", Ex1[U8] val)", "(" + right + ", Ex2[U8] val)",
      too_many_types},
    {"(Ex1[U8] val, " + left + ")", "(Ex2[U8] val, " + right + ")",
      too_many_types}
  };

  for(const auto& c : cases)
  {
    std::string decls = many + "interface A\n  fun f(): " + c.a +
      "\n  fun a()\ninterface B\n  fun f(): " + c.b + "\n  fun b()\n"
      "interface D\n  fun f(): Any tag\n  fun d()\n";
    DO(check_types(decls, {"((A & B) | D)", "(D | (A & B))", "((B & A) | D)",
      "(D | (B & A))"}, "x.f()", c.error));

    if(c.error != NULL)
      DO(check_types(decls, {"(A & B)", "(B & A)"}, "x.f()", c.error));
  }
}

// There are more than a million ways to take one type of each union, but only
// a few of them have a value.
TEST_F(JoinedSignatureTest, CombinationsWithoutAValueDontCount)
{
  std::string decls;
  std::string all;

  for(int i = 0; i < 10; i++)
  {
    decls += "primitive P" + std::to_string(i) + "\n";
    all += "P" + std::to_string(i) + " | ";
  }

  std::string type;

  for(int i = 0; i < 6; i++)
  {
    std::string n = std::to_string(i);
    decls += "primitive R" + n + "\ninterface M" + n + "\n  fun f(): (" + all +
      "R" + n + ")\n  fun m" + n + "()\n";
    type += (i == 0 ? "(M" : " & M") + n;
  }

  type += ")";
  DO(check_types(decls, {type.c_str()}, "let r: Any val = x.f()", NULL));
}

// One position has no value, and the other one has too many combinations. Both
// only show inside of a tuple at that position. Either order is an error.
TEST_F(JoinedSignatureTest, NestedPositionsGiveTheSameAnswerInEachOrder)
{
  std::string decls = "class A1\nclass A2\nclass A3\n";
  std::string many[3];
  static const char* dead[] = {"(A1 | A2)", "(A2 | A3)", "(A1 | A3)"};

  for(int m = 0; m < 3; m++)
  {
    for(int i = 0; i < 12; i++)
    {
      std::string n = std::to_string(m) + "x" + std::to_string(i);
      decls += "interface J" + n + "\n  fun j" + n + "()\n";
      many[m] += (i == 0 ? "(J" : " | J") + n;
    }

    many[m] += ")";
  }

  for(bool swap : {false, true})
  {
    std::string methods;

    for(int m = 0; m < 3; m++)
    {
      std::string a = std::string("(") + dead[m] + ", U8)";
      std::string b = "(" + many[m] + ", U8)";
      std::string n = std::to_string(m);
      methods += "interface M" + n + "\n  fun f(): ((" + (swap ? b : a) + ", " +
        (swap ? a : b) + ") | None)\n  fun m" + n + "()\n";
    }

    DO(check_types(decls + methods, {"(M0 & M1 & M2)"}, "x.f()",
      too_many_types));
  }
}

// A match only needs to know that `eq` returns a Bool. But that doesn't help if
// ponyc can't tell whether the results of other members combine.
TEST_F(JoinedSignatureTest, EqWithCombinationsThatPonycCantTell)
{
  static const struct
  {
    std::vector<std::string> methods;
    const char* join;
    const char* error;
  } cases[] =
  {
    {{"(that: (U8 | (A1 ref & A3 ref))): Bool", "(that: (U8 | I2 val)): Bool"},
      "|", NULL},
    {{"(that: (U8 | Ex1[U8] val)): Bool", "(that: (U8 | Ex2[U8] val)): Bool"},
      "|", "take types, but ponyc can't tell whether those types can be"},
    {{"(that: U8): Ex1[U8]", "(that: U8): Ex2[U8]"}, "&", undecided}
  };

  for(const auto& c : cases)
  {
    for(std::string src : each_order(combination_types, c.methods, c.join,
      "match U8(1) | x => None end"))
    {
      // each_order makes methods with the name `f`.
      DO(check(with(src, "fun f(", "fun eq("), c.error));
    }
  }
}

// The last position has no value for any combination of the unions. So ponyc
// doesn't have to make the types of the other one, which takes long.
TEST_F(JoinedSignatureTest, PositionWithoutAValueEndsATuple)
{
  std::string decls;
  std::string types[3];

  for(int k = 0; k < 4; k++)
  {
    for(int m = 0; m < 3; m++)
    {
      std::string many;

      for(int i = 0; i < 6; i++)
      {
        std::string name = "N" + std::to_string(k) + "x" + std::to_string(m) +
          "x" + std::to_string(i);
        decls += "interface val " + name + "\n  fun " + with(name, "N", "n") +
          "()\n";
        many += (i == 0 ? "(" : " | ") + name;
      }

      static const char* dead[] = {"(U8 | U16)", "(U16 | U32)", "(U8 | U32)"};
      types[m] += std::string("(") + dead[m] + ", " + many + ")) | ";
    }
  }

  for(int m = 0; m < 3; m++)
  {
    std::string n = std::to_string(m);
    decls += "interface val M" + n + "\n  fun f(): (" + types[m] +
      "String)\n  fun m" + n + "()\n";
  }

  DO(check_types(decls, {"(M0 & M1 & M2)", "(M2 & M0 & M1)"},
    "let r: String = x.f()", NULL));
}

// Programs in which each of `types` is the type of a result, of a part of a
// parameter or of a part of the parameter of an eq method. `use` is "ret",
// "par" or "eq". With "array", it's the type of a whole parameter, and the
// argument is an array literal. For a result, `gives` is a type that it has.
// There is one program for each order of the types.
static std::vector<std::string> each_order_below_views(const std::string& use,
  const std::vector<std::string>& types, const std::string& gives,
  const std::string& condition)
{
  std::string src = std::string(prelude) + combination_types +
    "class Boxed\n"
    "class Key\n"
    "type AV[O: Any #read, X: Any #any] is O->X\n"
    "interface HasStr\n  fun item(): String val\n"
    "interface HasValues\n  fun values(): Iterator[U8]^\n"
    "class Wrap[X: Any val]\n"
    "  let _x: X\n"
    "  new create(x: X) => _x = x\n"
    "  fun item(): X => _x\n"
    "class K is (I1 & I2 & I3)\n"
    "  fun i1() => None\n  fun i2() => None\n  fun i3() => None\n"
    "interface Tx1[Z: Any val]\n  fun nx(): Tx1[Array[Z] val] ?\n"
    "interface Tx2[Z: Any val]\n  fun nx(): Tx2[Array[Z] val] ?\n"
    "class Bx\n  fun nx(): Tx2[Array[U8] val] ? => error\n"
    "primitive Get\n  fun apply[X: Any #any](): X ? => error\n";
  std::string method = "  fun f(p: (U8 | X))\n";
  std::string body = "x.f(1)";
  std::vector<size_t> order;

  if(use == "ret")
  {
    method = "  fun f(): X\n";
    body = gives.empty() ? "x.f()" : ("let r: " + gives + " = x.f()");
  } else if(use == "array") {
    method = "  fun f(p: X)\n";
    body = "x.f([1])";
  } else if(use == "eq") {
    method = "  fun eq(that: (U8 | X)): Bool\n";
    body = "match U8(1) | x => None end";
  }

  for(size_t i = 0; i < types.size(); i++)
  {
    std::string n = std::to_string(i);
    src += "interface val M" + n + "[X: Any #any]\n" + method + "  fun m" + n +
      "()\n";
    order.push_back(i);
  }

  std::vector<std::string> programs;

  do
  {
    std::string type;

    for(size_t i : order)
      type += (type.empty() ? "M" : ((use == "ret") ? " & M" : " | M")) +
        std::to_string(i) + "[" + types[i] + "] val";

    programs.push_back(src + "primitive Q\n"
      "  fun q[T: Boxed #read, U: T, V: Boxed #read, S: Boxed #any,\n"
      "    Y: Any val, N: (Key val & Boxed val), E: (Bx val & Tx1[U8] val),\n"
      "    Z: K #read, G: I1 #read]() =>\n"
      "    iftype " + condition + " then\n"
      "      try\n"
      "        let x = Get[(" + type + ")]()?\n"
      "        " + body + "\n"
      "      end\n"
      "    end\n");
  } while(std::next_permutation(order.begin(), order.end()));

  return programs;
}

// A viewpoint can give a type several capabilities. What the types are together
// depends on all cases of the viewpoints.
TEST_F(JoinedSignatureTest, CapabilitiesForEachCaseOfTheViewpoints)
{
  static const char* const any = "Y <: Any val";
  static const char* const no = "that can't be combined into one type";
  static const char* const unknown = ", but ponyc can't tell whether those "
    "types can be combined into one type";

  static const struct
  {
    std::vector<std::string> types;
    const char* gives;
    const char* ret;
    const char* par;
    const char* eq;
    const char* condition;
  } cases[] =
  {
    // It's a val in each case.
    {{"T->I1 box", "I2 val"}, "(I1 val & I2 val)", NULL, NULL, NULL, any},

    // It's a val in each case, but no type is always a val.
    {{"val->S->I1 iso", "val->S->I2 box"}, "(I1 val & I2 val)", NULL, NULL,
      NULL, "S <: (Boxed iso | Boxed box)"},

    // It always has the capability of the first type.
    {{"T->I1 ref", "I2 box"}, "(T->I1 ref & T->I2 ref)", NULL, NULL, NULL,
      any},
    {{"T->I1 ref", "I2 box", "I3 tag"},
      "(T->I1 ref & T->I2 ref & T->I3 ref)", NULL, NULL, NULL, any},
    {{"AV[T, I1 iso]!", "I2 tag"}, "(AV[T, I1 iso]! & AV[T, I2 iso]!)", NULL,
      NULL, NULL, any},
    {{"AV[T, I1 iso]!", "AV[T, I2 iso]"}, "AV[T, I2 iso]!", NULL, NULL, NULL,
      any},
    {{"S^->(I1 ref, String ref)", "(I2 box, String box)"},
      "S^->(I1 ref, String ref)", NULL, NULL, NULL,
      "S <: (Boxed iso | Boxed ref)"},
    {{"this->I1 ref", "I2 box"}, "(this->I1 ref & this->I2 ref)", NULL, NULL,
      NULL, any},
    {{"T->I1 ref", "K box"}, "T->K ref", NULL, NULL, NULL, any},

    // A T and a U always have the same capability. An interface can keep its
    // own viewpoint, but nothing says which one a class has. For eq methods,
    // equivalent types count as one.
    {{"T->I1 ref", "U->I2 ref"}, "(T->I1 ref & U->I2 ref)", NULL, NULL, NULL,
      any},
    {{"T->K ref", "U->K ref"}, "", no, no, NULL, any},

    // An interface can't keep its own viewpoint next to an I2 box. That's so
    // for equivalent ones too, in each order.
    {{"T->I1 ref", "U->I2 ref", "I3 box"}, "", no, no, no, any},
    {{"T->I1 ref", "U->I1 ref", "I2 box"}, "", no, no, NULL, any},

    // No value has both, in any case.
    {{"T->I1 ref", "I2 iso"}, "", no, NULL, NULL, any},
    {{"this->I1 ref", "I2 iso"}, "", no, NULL, NULL, any},
    {{"T->V->I1 ref", "I2 iso"}, "", no, NULL, NULL, any},
    {{"Z", "I1 iso"}, "", no, NULL, NULL, any},

    // No value has both in some cases.
    {{"T->I1 ref", "I2 val"}, "", no, no, no, any},
    {{"T->I1 ref", "V->I2 ref"}, "", no, no, no, any},

    // `this` can be a ref.
    {{"this->I1 ref", "I2 val"}, "", no, no, no, any},

    // A Wrap[Y] is only a HasStr if Y is a String.
    {{"Wrap[Y] val", "HasStr box"}, "", no, no, no, any},

    // There is no such T or N, so there is no case to check. Only types with
    // the same viewpoints and the same written capability are fine.
    {{"T->I1 ref", "I2 iso"}, "", no, no, no, "T <: Boxed iso"},
    {{"N->I1 ref", "I2 iso"}, "", no, no, no, any},
    {{"N->I1 ref", "I2 box"}, "", no, no, no, any},
    {{"N->I1 ref", "N->I2 ref"}, "(N->I1 ref & N->I2 ref)", NULL, NULL, NULL,
      any},

    // ponyc can't tell whether there is an E.
    {{"E->I1 ref", "I2 box"}, "", unknown, unknown, unknown, any},
    {{"E->I1 ref", "E->I2 ref"}, "(E->I1 ref & E->I2 ref)", NULL, NULL, NULL,
      any}
  };

  for(const auto& c : cases)
  {
    for(const std::string& src : each_order_below_views("ret", c.types, c.gives,
      c.condition))
      DO(check(src, c.ret));

    for(const std::string& src : each_order_below_views("par", c.types, "",
      c.condition))
      DO(check(src, c.par));

    for(const std::string& src : each_order_below_views("eq", c.types, "",
      c.condition))
      DO(check(src, c.eq));
  }
}

// An argument that takes its type from the parameter needs one for all members.
// Two equivalent types with different viewpoints can't both go with a third
// one, whichever comes last.
TEST_F(JoinedSignatureTest, WholeParametersBelowViewpoints)
{
  static const struct
  {
    std::vector<std::string> types;
    const char* error;
  } cases[] =
  {
    {{"T->Seq[U8] ref", "U->Seq[U8] ref"}, NULL},
    {{"T->Array[U8] ref", "Seq[U8] box"}, NULL},

    // An Array has a method `values`, and a Seq doesn't.
    {{"T->Seq[U8] ref", "U->Seq[U8] ref", "HasValues box"},
      "that can't be combined into one type"},
    {{"T->Array[U8] ref", "U->Array[U8] ref"},
      "that can't be combined into one type"},
    {{"T->Seq[U8] ref", "V->Seq[U8] ref"},
      "that can't be combined into one type"}
  };

  for(const auto& c : cases)
  {
    for(const std::string& src : each_order_below_views("array", c.types, "",
      "Y <: Any val"))
      DO(check(src, c.error));
  }
}

// Each origin multiplies the cases by three. There is a limit, so this doesn't
// take long. Types with the same viewpoints don't need the cases.
TEST_F(JoinedSignatureTest, LimitOnCasesOfTheViewpoints)
{
  for(int count : {6, 7, 12})
  {
    std::string params;
    std::string views;

    for(int i = 0; i < count; i++)
    {
      std::string name = "O" + std::to_string(i);
      params += (i == 0 ? "" : ", ") + name + ": Boxed #read";
      views += name + "->";
    }

    std::string first = "M0[" + views + "I1 ref]";
    std::string second = "M1[" + views + "I2 ref]";

    for(const std::string& type : {first + " & M1[I2 box]",
      "M1[I2 box] & " + first, first + " & " + second, second + " & " + first})
    {
      bool same = type.find("box") == std::string::npos;

      // Later checks of these two take very long.
      if(same && (count == 12))
        continue;

      DO(check(std::string(prelude) + combination_types + "class Boxed\n"
        "interface M0[X: Any #any]\n  fun f(): X\n  fun m0()\n"
        "interface M1[X: Any #any]\n  fun f(): X\n  fun m1()\n"
        "primitive Q\n"
        "  fun q[" + params + "](x: (" + type + ")) =>\n    x.f()\n",
        (same || (count == 6)) ? NULL : too_many_types));
    }
  }
}

// Four origins with three capabilities and three with two always give 648
// cases. So the order of the types doesn't decide whether that's too many.
TEST_F(JoinedSignatureTest, LimitOnCasesDoesNotDependOnOrder)
{
  for(std::string src : each_order_below_views("ret",
    {"T->V->O3->O4->I1 box", "B1->B2->B3->I2 box", "I3 val"}, "",
    "(B1, B2, B3) <: ((Boxed val | Boxed box), (Boxed val | Boxed box), "
    "(Boxed val | Boxed box))"))
  {
    src = with(src, "G: I1 #read]", "G: I1 #read,\n"
      "    O3: Boxed #read, O4: Boxed #read, B1: Boxed #read,\n"
      "    B2: Boxed #read, B3: Boxed #read]");
    DO(check(src, NULL));
  }
}

// The advice for a type parameter with an intersection as its constraint is the
// same as for the intersection.
TEST_F(JoinedSignatureTest, AdviceForAReceiverThatIsATypeParameter)
{
  const char* src =
    "class Boxed\n"
    "class C\n"
    "interface A[T: Boxed #read]\n  fun f(): T->C ref\n  fun a()\n"
    "interface B[U: Boxed #read]\n  fun f(): U->C ref\n  fun b()\n"
    "primitive Q\n"
    "  fun q[T: Boxed #read, U: T, X: (A[T] val & B[U] val)](x: X) =>\n"
    "    x.f()\n";

  const char* errs[] = {"the 'f' methods return types that can't be combined "
    "into one type", NULL};
  const char* frame[] = {"this returns", "this returns",
    "give the receiver one of the types first", NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// Each position of a tuple can have a value in some case of a viewpoint while
// no case has one for all positions. Then a parameter doesn't need the tuple.
TEST_F(JoinedSignatureTest, TuplesWithoutAValueInAnyCase)
{
  static const char* const any = "Y <: Any val";
  static const char* const ref_or_val = "S <: (Boxed ref | Boxed val)";
  static const char* const no = "that can't be combined into one type";
  static const char* const unknown = ", but ponyc can't tell whether those "
    "types can be combined into one type";

  static const struct
  {
    std::vector<std::string> types;
    const char* error;
    const char* condition;
  } cases[] =
  {
    // The first position needs a val, and the second one a ref.
    {{"(S->I1 ref, S->I1 ref)", "(I2 val, I2 ref)"}, NULL, ref_or_val},
    {{"(S->I1 ref, S->I1 ref)", "(I2 val, Any tag)", "(Any tag, I2 ref)"}, NULL,
      ref_or_val},

    // Only the first and the last position exclude each other.
    {{"(S->I1 ref, U8, S->I1 ref)", "(I2 val, U8, I2 ref)"}, NULL, ref_or_val},

    // At least one of the two positions is inside of a nested tuple.
    {{"((S->I1 ref, U8), S->I1 ref)", "((I2 val, U8), I2 ref)"}, NULL,
      ref_or_val},
    {{"((S->I1 ref, U8), (U8, S->I1 ref))", "((I2 val, U8), (U8, I2 ref))"},
      NULL, ref_or_val},

    // The viewpoint is above the tuple, or the origins always have the same
    // capability, or the elements are a type parameter that is always a K.
    {{"S->(I1 ref, I1 ref)", "(I2 val, I2 ref)"}, NULL, ref_or_val},
    {{"(T->I1 ref, U->I1 ref)", "(I2 val, I2 ref)"}, NULL,
      "T <: (Boxed ref | Boxed val)"},
    {{"(Z, Z)", "(I1 val, I1 ref)"}, NULL, "Z <: (K ref | K val)"},

    // A G can be a (K ref | K val). Then a (G, G) can have a K val and a K ref.
    {{"(G, G)", "(I2 val, I2 ref)"}, no, "G <: (I1 ref | I1 val)"},
    {{"((G, U8), G)", "((I2 val, U8), I2 ref)"}, no, "G <: (I1 ref | I1 val)"},
    {{"(G, S->I1 ref)", "(I2 val, I2 ref)"}, no,
      "(G, S) <: ((I1 ref | I1 val), (Boxed ref | Boxed val))"},

    // An element is a union. No part of it has a value next to the other
    // position.
    {{"(((S->I1 ref, U8) | S->I1 ref), S->I1 ref)",
      "(((I2 val, U8) | I2 val), I2 ref)"}, NULL, ref_or_val},
    {{"((S->I1 ref | S->I3 ref), S->I1 ref)", "(I2 val, I2 ref)"}, NULL,
      ref_or_val},

    // An interface without methods is part of each position of the tuple next
    // to it.
    {{"((I1 val, I1 ref), U8)", "(S->Any ref, U8)"}, NULL, ref_or_val},
    {{"((I1 val, U8), I1 ref)", "(S->Any ref, S->I2 ref)"}, NULL, ref_or_val},

    // The members of an element that is an intersection count too.
    {{"((S->I1 ref & S->I3 ref), S->I1 ref)", "(I2 val, I2 ref)"}, NULL,
      ref_or_val},

    // ponyc can't tell whether the last position has a value. That doesn't
    // matter.
    {{"(S->I1 ref, S->I1 ref, Ex1[U8] val)", "(I2 val, I2 ref, Ex2[U8] val)"},
      NULL, ref_or_val},
    {{"(S->I1 ref, S->I1 ref, E->I1 ref)", "(I2 val, I2 ref, I2 box)"}, NULL,
      ref_or_val},

    // If there is no case, the tuple isn't one without a value.
    {{"(N->I1 ref, N->I1 ref)", "(I2 val, I2 ref)"}, no, any},
    {{"(E->I1 ref, E->I1 ref)", "(I2 val, I2 ref)"}, unknown, any},

    // The last position has a conflict of its own. That doesn't matter either.
    {{"(S->I1 ref, S->I1 ref, Array[W] val)", "(I2 val, I2 ref, Array[H] val)"},
      NULL, ref_or_val},

    // Both positions have a value in the same case.
    {{"(S->I1 ref, S->I1 ref)", "(I2 val, I2 val)"}, no, ref_or_val},
    {{"(S->I1 ref, S->I1 ref)", "(I2 ref, I2 ref)"}, no, ref_or_val},
    {{"(T->I1 ref, T->I1 ref)", "(I2 val, I2 box)"}, no, any},
    {{"((S->I1 ref, U8), S->I1 ref)", "((I2 val, U8), I2 val)"}, no,
      ref_or_val},
    {{"((I1 val, U8), I1 val)", "(S->Any ref, S->I2 ref)"}, no, ref_or_val},
    {{"(((S->I1 ref, U8) | S->I1 ref), S->I1 ref)",
      "(((I2 val, U8) | I2 ref), I2 ref)"}, no, ref_or_val},

    // T and V can have different capabilities.
    {{"(T->I1 ref, V->I1 ref)", "(I2 val, I2 ref)"}, no, any},

    // The S->I1 ref goes with the I2 ref of the union if S is a ref, and with
    // the I2 val if S is a val.
    {{"(S->I1 ref, S->I1 ref)", "((I2 val | I2 ref), (I2 val | I2 ref))"}, no,
      ref_or_val},
    {{"(S->I1 ref, S->I1 ref)", "((I2 val | I2 ref), I2 ref)"}, no, ref_or_val}
  };

  for(const auto& c : cases)
  {
    for(const std::string& src : each_order_below_views("par", c.types, "",
      c.condition))
      DO(check(src, c.error));

    for(const std::string& src : each_order_below_views("eq", c.types, "",
      c.condition))
      DO(check(src, c.error));

    // A result can't drop a tuple because of capabilities, even if there is a
    // U8 left.
    std::vector<std::string> results;

    for(const std::string& type : c.types)
      results.push_back("(U8 | " + type + ")");

    for(const std::string& src : each_order_below_views("ret", results, "",
      c.condition))
      DO(check(src, "combined into one type"));
  }
}

// If a tuple has no value, the argument gets its type from the other parts.
TEST_F(JoinedSignatureTest, TypeThatIsLeftNextToATupleWithoutAValue)
{
  for(std::string src : each_order_below_views("par",
    {"({(U8): U8} val | (S->I1 ref, S->I1 ref))",
    "({(U8): U8} val | (I2 val, I2 ref))"}, "",
    "S <: (Boxed ref | Boxed val)"))
    DO(check(with(src, "x.f(1)", "x.f({(n) => n})"), NULL));
}

// The cases of all positions multiply: 3 for each Boxed #read, so 729 for 6
// positions and 2,187 for 7. The cases with a value count too, so the limit is
// the same for an I2 val and an I2 ref.
TEST_F(JoinedSignatureTest, LimitOnCasesOfAllPositions)
{
  for(const char* other : {"I2 val", "I2 ref"})
  {
    for(int count : {6, 7})
    {
      std::string params;
      std::string views;
      std::string others;

      for(int i = 0; i < count; i++)
      {
        std::string name = "O" + std::to_string(i);
        std::string comma = (i == 0) ? "" : ", ";
        params += comma + name + ": Boxed #read";
        views += comma + name + "->I1 ref";
        others += comma + other;
      }

      std::string first = "M0[(" + views + ")]";
      std::string second = "M1[(" + others + ")]";

      for(const std::string& type : {first + " | " + second,
        second + " | " + first})
        DO(check(std::string(prelude) + combination_types + "class Boxed\n"
          "interface M0[X: Any #any]\n  fun f(p: (U8 | X))\n  fun m0()\n"
          "interface M1[X: Any #any]\n  fun f(p: (U8 | X))\n  fun m1()\n"
          "primitive Q\n"
          "  fun q[" + params + "](x: (" + type + ")) =>\n    x.f(1)\n",
          (count == 6) ? "that can't be combined into one type" :
          "that have too many combinations to check"));
    }
  }
}

// A position that always has a value doesn't add cases, also inside of a nested
// tuple.
TEST_F(JoinedSignatureTest, LimitIgnoresPositionsThatAlwaysHaveAValue)
{
  const std::string views = "T->V->O1->O2->O3->O4->";

  static const struct { const char* a; const char* b; } cases[] =
  {
    {"(S->I1 ref, %I1 ref, S->I1 ref)", "(I2 val, %I3 ref, I2 ref)"},
    {"((S->I1 ref, %I1 ref), S->I1 ref)", "((I2 val, %I3 ref), I2 ref)"}
  };

  for(const auto& c : cases)
  {
    for(std::string src : each_order_below_views("par", {with(c.a, "%", views),
      with(c.b, "%", views)}, "", "S <: (Boxed ref | Boxed val)"))
      DO(check(with(src, "G: I1 #read]", "G: I1 #read,\n"
        "    O1: Boxed #read, O2: Boxed #read, O3: Boxed #read,\n"
        "    O4: Boxed #read]"), NULL));
  }
}

// A receiver with an intersection of groups of methods can come first or last
// in a union, and the groups can come in each order. The argument needs the
// same type each time.
TEST_F(JoinedSignatureTest, GroupsOfMethodsInEachOrder)
{
  std::string views;
  std::string params;

  for(int i = 0; i < 7; i++)
  {
    views += "O" + std::to_string(i) + "->";
    params += "O" + std::to_string(i) + ": Boxed #read, ";
  }

  static const char* const unknown = ", but ponyc can't tell whether those "
    "types can be combined into one type";

  const struct { std::string a; std::string b; std::string c; const char* error;
  } cases[] =
  {
    // An argument for the group needs a (U8 | (I1 val & I2 val)).
    {"(U8 | I1 val)", "(U8 | I2 box)", "String", NULL},

    // No type joins the two arrays. The other member takes a U8.
    {"Array[W] val", "Array[H] val", "U8", NULL},

    // No C is a ref and a val, so a literal for the group needs a U8.
    {"(U8 | C ref)", "(U8 | C val)", "String", NULL},

    {"(U8 | Ex1[U8] val)", "(U8 | Ex2[U8] val)", "U16", unknown},
    {"(U8 | " + views + "I1 ref)", "(U8 | I2 box)", "U16",
      "that have too many combinations to check"}
  };

  for(const auto& c : cases)
  {
    std::string m0 = "M0[" + c.a + "] box";
    std::string m1 = "M1[" + c.b + "] box";
    std::string m2 = "M2[" + c.c + "] box";

    for(const std::string& group : {"(" + m0 + " | " + m1 + ") & " + m2,
      m2 + " & (" + m1 + " | " + m0 + ")"})
    {
      for(const char* receiver : {"R", "(R | M3[(U8 | C iso)] box)",
        "(M3[(U8 | C iso)] box | R)"})
      {
        std::string src = std::string(prelude) + combination_types +
          "class Boxed\n";

        for(int i = 0; i < 4; i++)
          src += "interface M" + std::to_string(i) + "[X: Any #any]\n"
            "  fun f(p: X)\n  fun m" + std::to_string(i) + "()\n";

        DO(check(src + "primitive Q\n  fun q[" + params + "R: (" + group +
          ")](x: " + receiver + ") =>\n    x.f(1)\n", c.error));
      }
    }
  }
}

// The method of a value with an intersection type takes what any member takes.
// A group of methods of a union takes what all of them take.
TEST_F(JoinedSignatureTest, ArgumentForAnIntersectionOfGroups)
{
  static const char* const no = "argument not assignable to parameter";

  static const struct
  {
    const char* a;
    const char* b;
    const char* c;
    const char* body;
    const char* error;
  } cases[] =
  {
    // The argument fits the group.
    {"({(U8): U8} val | I1 val)", "({(U8): U8} box | I2 box)", "U16",
      "x.f({(n) => n})", NULL},
    {"({(U8): U8} val | I1 val)", "({(U8): U8} box | I2 box)", "U16",
      "x.f({(n: U8): U8 => n} val)", NULL},
    {"(U8 | String)", "(U8 | U32)", "U16", "x.f(U8(1))", NULL},
    {"C ref", "C val", "U16", "x.f(recover C end)", NULL},

    // It fits the other member.
    {"C ref", "C val", "U8", "x.f(1)", NULL},
    {"C ref", "C val", "U8", "x.f(U8(1))", NULL},
    {"I1 ref", "I2 val", "{(U8): U8} val", "x.f({(n) => n})", NULL},
    {"U8", "U16", "S", "x.f(S)", NULL},

    // Each member of its type fits another one.
    {"(U8 | String)", "(U8 | U32)", "U16", "x.f(if true then U8(1) else U16(1) "
      "end)", NULL},
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "let a: (U8 | U16) = U8(1)\n"
      "    x.f(a)", NULL},

    // The 1 can be a U8 or a U16.
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "x.f(1)",
      "Multiple possible types for literal"},

    // Each type argument that a Y can have fits another one.
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "x.f(y)", NULL},

    // An alias is the same as the union.
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "let a: Al = U8(1)\n"
      "    x.f(a)", NULL},

    // It only fits one method of the group.
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "x.f(OnlyI1)", no},
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "let a: (U8 | OnlyI1) = U8(1)\n"
      "    x.f(a)", no},

    // A U32 fits neither the whole group nor the other member.
    {"(U8 | String)", "(U8 | U32)", "U16", "x.f(U32(1))", no},
    {"(U8 | String)", "(U8 | U32)", "U16", "x.f(if true then U8(1) else U32(1) "
      "end)", no},
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "let a: (U8 | U32) = U8(1)\n"
      "    x.f(a)", no},

    // A partial application takes the same arguments as a call.
    {"(U8 | I1 val)", "(U8 | I2 box)", "String", "x~f(1)", NULL},
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "let g = x~f(U8(1))\n    g()",
      NULL},
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "x~f(1)",
      "Multiple possible types for literal"},
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "x~f(OnlyI1)", no},

    // Without an argument, its parameter has the type in the joined signature.
    {"U8", "U16", "U32", "let g = x~f()\n    g(U32(1))", NULL},
    {"C ref", "C val", "U8", "let g: {(U8)} = x~f()", NULL},
    {"(U8 | I1 val)", "(U8 | I2 box)", "U16", "x~f(U16(1))", NULL}
  };

  for(const auto& c : cases)
  {
    for(const char* group : {"(M0 box | M1 box) & M2 box",
      "M2 box & (M0 box | M1 box)", "M2 box & (M1 box | M0 box)"})
      DO(check(std::string(prelude) + combination_types +
        "struct S\n"
        "type Al is (U8 | U16)\n"
        "primitive OnlyI1\n  fun i1() => None\n"
        "interface M0\n  fun f(p: " + c.a + ")\n  fun m0()\n"
        "interface M1\n  fun f(p: " + c.b + ")\n  fun m1()\n"
        "interface M2\n  fun f(p: " + c.c + ")\n  fun m2()\n"
        "primitive Q\n  fun q[R: (" + group + "), Y: (U8 | U16)]"
        "(x: R, y: Y) =>\n    " + c.body +
        "\n", c.error));
  }
}

// Each group of an intersection can be one of a union.
TEST_F(JoinedSignatureTest, GroupsOfMethodsOfTwoUnions)
{
  static const struct { const char* arg; const char* error; } cases[] =
  {
    {"{(n) => n}", NULL},
    {"[U8(1)]", NULL},
    {"recover C end", "argument not assignable to parameter"}
  };

  for(const auto& c : cases)
  {
    for(const char* group : {"(M0 box | M1 box) & (M2 box | M3 box)",
      "(M2 box | M3 box) & (M0 box | M1 box)"})
      DO(check(std::string(prelude) + combination_types +
        "interface M0\n  fun f(p: ({(U8): U8} val | I1 val))\n  fun m0()\n"
        "interface M1\n  fun f(p: ({(U8): U8} box | I2 box))\n  fun m1()\n"
        "interface M2\n  fun f(p: (Array[U8] ref | I1 val))\n  fun m2()\n"
        "interface M3\n  fun f(p: (Array[U8] box | I2 box))\n  fun m3()\n"
        "primitive Q\n  fun q[R: (" + group + ")](x: R) =>\n    x.f(" +
        c.arg + ")\n", c.error));
  }
}

// The other ways to call such a method, each with an argument that fits the
// group and with one that doesn't.
TEST_F(JoinedSignatureTest, CallsOfGroupsOfMethods)
{
  static const char* const no = "argument not assignable to parameter";

  static const struct
  {
    const char* group;
    const char* receiver;
    const char* body;
    const char* error;
  } cases[] =
  {
    // All three members of the union have to take the argument.
    {"(M0 box | M1 box | M2 box) & M3 box", "R", "x.f(Both)", NULL},
    {"(M0 box | M1 box | M2 box) & M3 box", "R", "x.f(U8(1))", no},
    {"M4 box & M3 box & (M0 box | M1 box)", "R", "x.f(U8(1))", NULL},

    // The receiver is a union with the group in it.
    {"(M0 box | M1 box) & M3 box", "(R | M5 box)", "x.f(U8(1))", NULL},
    {"(M0 box | M1 box) & M3 box", "(M5 box | R)", "x.f(U8(1))", NULL},
    {"(M0 box | M1 box) & M3 box", "(R | M5 box)", "x.f(U16(1))", no},

    // The second parameter, which not every member has.
    {"(N0 box | N1 box) & N2 box", "R", "x.f(1, U8(1))", NULL},
    {"(N0 box | N1 box) & N2 box", "R", "x.f(1, U32(1))", no},
    {"(N0 box | N1 box) & N3 box", "R", "x.f(1, 1)", NULL},
    {"N3 box & (N0 box | N1 box)", "R", "x.f(1, 1)", NULL},

    {"(M0 box | M1 box) & M3 box", "R", "x(U8(1))", NULL},
    {"(M0 box | M1 box) & M3 box", "R", "x(OnlyI1)", no},
    {"(M0 box | M1 box) & M3 box", "R", "x.g[String val](\"a\", U8(1))", NULL},
    {"(M0 box | M1 box) & M3 box", "R", "x.g[String val](\"a\", OnlyI1)", no},
    {"(M0 box | M1 box) & M3 box", "R", "x.f(where p = U8(1))", NULL}
  };

  static const struct { const char* name; const char* type; } members[] =
  {
    {"M0", "(U8 | I1 val)"}, {"M1", "(U8 | I2 box)"},
    {"M2", "(I1 val | I2 box)"}, {"M3", "U16"}, {"M4", "String"},
    {"M5", "(U8 | String)"}
  };

  std::string decls = std::string(prelude) + combination_types +
    "primitive OnlyI1\n  fun i1() => None\n"
    "primitive Both\n  fun i1() => None\n  fun i2() => None\n"
    "interface N0\n  fun f(o: U8, p: (U8 | I1 val))\n  fun n0()\n"
    "interface N1\n  fun f(o: U8, p: (U8 | I2 box))\n  fun n1()\n"
    "interface N2\n  fun f(o: U8, p: U16)\n  fun n2()\n"
    "interface N3\n  fun f(o: U8)\n  fun n3()\n";

  for(const auto& m : members)
    decls += std::string("interface ") + m.name + "\n"
      "  fun f(p: " + m.type + ")\n"
      "  fun apply(p: " + m.type + ")\n"
      "  fun g[A: Any val](a: A, p: " + m.type + ")\n"
      "  fun m" + (m.name + 1) + "()\n";

  for(const auto& c : cases)
    DO(check(decls + "primitive Q\n  fun q[R: (" + c.group + ")](x: " +
      c.receiver + ") =>\n    " + c.body + "\n", c.error));
}

// Whether two results combine into one type doesn't depend on whether they are
// written with aliases.
TEST_F(JoinedSignatureTest, ResultsWrittenAsAliases)
{
  static const struct { const char* a; const char* b; const char* error; }
  cases[] =
  {
    // A T and a U always have the same capability, so these are equivalent. But
    // both name a type parameter, so neither is more specific.
    {"T->K ref", "U->K ref", no_type},
    {"T->K ref", "View[U, K ref]", no_type},
    {"View[T, K ref]", "View[U, K ref]", no_type},
    {"ViewK[T]", "U->K ref", no_type},
    {"ViewK[T]", "ViewK[U]", no_type},
    {"T->K ref", "View[U, K ref]!", no_type},
    {"T->K ref", "Nested[U]", no_type},
    {"Array[View[T, Array[N]]]", "Array[U->Array[F64]]", no_type},
    {"T->Array[T->K ref] ref", "U->Array[ViewK[T]] ref", no_type},

    // These are the same type.
    {"T->K ref", "View[T, K ref]", NULL},
    {"ViewK[T]", "View[T, K ref]", NULL},
    {"N", "Same[N]", NULL},
    {"(K ref | T->K ref)", "(K ref | ViewK[T])", NULL},

    // An N can only be an F64. So it's more specific than an F64.
    {"N", "F64", NULL},
    {"Same[N]", "F64", NULL},
    {"N", "Number1", NULL},
    {"Same[N]", "Number1", NULL},
    {"Array[N]", "List1[F64]", NULL},
    {"List1[N]", "Array[F64]", NULL},
    {"(Same[N], U8)", "(Number1, U8)", NULL},
    {"Array[T->Array[N]]", "Array[T->Array[F64]]", NULL},
    {"Array[T->Array[N]]", "Array[View[T, Array[F64]]]", NULL},
    {"Array[View[T, Array[N]]]", "Array[T->Array[F64]]", NULL},
    {"Array[View[T, Array[N]]]", "Array[ViewF[T]]", NULL},
    {"Array[(T->Array[N] | None)]", "Array[Maybe[T]]", NULL},
    {"Array[(T->Array[N], None)]", "Array[Pair[T]]", NULL},

    // Each and Other lead to each other, so they are recursive. Both isn't.
    {"Array[Both[N]]", "Array[(Each[F64] | Other[F64, F64])]", NULL},

    // A recursive alias is one type, also if it names a union.
    {"Array[V]", "Array[Array[(F64 | Rec)] val]", NULL},
    {"Array[V]", "Array[Rec]", NULL}
  };

  for(const auto& c : cases)
  {
    for(bool swap : {false, true})
      DO(check(std::string(prelude) +
        "class Boxed\n"
        "class K\n"
        "type View[O: Any #read, X: Any #any] is O->X\n"
        "type ViewK[O: Any #read] is O->K ref\n"
        "type ViewF[O: Any #read] is O->Array[F64]\n"
        "type Nested[O: Any #read] is ViewK[O]\n"
        "type Maybe[O: Any #read] is (ViewF[O] | None)\n"
        "type Pair[O: Any #read] is (ViewF[O], None)\n"
        "type Same[X: Any #any] is X\n"
        "type Number1 is F64\n"
        "type List1[X: Any val] is Array[X] ref\n"
        "type Rec is (Array[(F64 | Rec)] val | Array[(Rec | F64)] val)\n"
        "class C[X: Any #any]\n"
        "class E[X: Any #any]\n"
        "type F[X: Any #any] is (C[X] ref | E[C[X]] ref)\n"
        "type Each[X: Any #any] is (F[Other[U8, X]] | E[X] ref)\n"
        "type Other[X: Any #any, Y: Any #any] is (F[Each[X]] | C[Y] ref)\n"
        "type Both[X: Any #any] is (Each[X] | Other[X, X])\n"
        "primitive Get\n  fun apply[X: Any #any](): X ? => error\n"
        "interface R0[X: Any #any]\n  fun f(): X\n  fun r0()\n"
        "interface R1[X: Any #any]\n  fun f(): X\n  fun r1()\n"
        "primitive Q\n"
        "  fun q[T: Boxed #read, U: T, N: Any val, V: Any val]() =>\n"
        "    iftype (N, V) <: (F64, Array[(F64 | Rec)] val) then\n"
        "      try Get[(R0[" + (swap ? c.b : c.a) + "] box & R1[" +
        (swap ? c.a : c.b) + "] box)]()?.f() end\n"
        "    end\n", c.error));
  }
}

// Two viewpoints of a recursive alias, such as O->Tree[X], aren't two uses of
// the alias. They are compared by the types that they give.
TEST_F(JoinedSignatureTest, ViewpointsOfARecursiveAlias)
{
  static const struct { const char* receiver; const char* error; } cases[] =
  {
    {"(R0[C[O->Tree[X]]] | R1[C[O->X]])", NULL},
    {"(R0[C[In[O, X]]] | R1[C[C[O->X]]])", NULL},
    {"(R0[C[O->Tree[X]]] & R1[C[O->X]])", no_type},
    {"(R1[C[O->X]] & R0[C[O->Tree[X]]])", no_type},
    {"(R0[C[In[O, X]]] & R1[C[C[O->X]]])", no_type},
    {"(R0[C[O->Tree[X]]] & R1[C[O->Tree[X]]])", NULL}
  };

  for(const auto& c : cases)
    DO(check(std::string(prelude) +
      "class Boxed\n"
      "class C[X: Any #any]\n"
      "type Tree[X: Any #any] is (None | Array[Tree[X]] | C[X])\n"
      "type In[O: Boxed #read, X: Any #any] is C[O->Tree[X]]\n"
      "interface R0[X: Any #any]\n  fun f(): X\n  fun r0()\n"
      "interface R1[X: Any #any]\n  fun f(): X\n  fun r1()\n"
      "primitive Q\n"
      "  fun q[O: Boxed #read, X: Any val](r: " + c.receiver + ") =>\n"
      "    r.f()\n", c.error));
}

// T->WR ref and U->HR ref are equivalent, but neither is more specific. So both
// stay in the result, also if one is written as an alias.
TEST_F(JoinedSignatureTest, MembersWrittenAsAliases)
{
  static const struct { const char* receiver; const char* call; } uses[] =
  {
    {"(R0[$A] box | R1[$B] box)", ".f()"},
    {"(R0[(U8, $A)] box | R1[(U8, $B)] box)", ".f()._2"},
    {"(R0[Array[$A]] box | R1[Array[$B]] box)", ".f()(0)?"}
  };

  for(const auto& use : uses)
  {
    for(const char* b : {"U->HR ref", "ViewH[U]"})
    {
      for(bool swap : {false, true})
      {
        std::string receiver = with(with(use.receiver, "$A",
          swap ? b : "T->WR ref"), "$B", swap ? "T->WR ref" : b);
        DO(check(std::string(prelude) +
          "class Boxed\n"
          "interface ref WR\n  fun area(w: U8, h: U8): U8\n"
          "interface ref HR\n  fun area(h: U8, w: U8): U8\n"
          "type ViewH[O: Any #read] is O->HR ref\n"
          "primitive Get\n  fun apply[X: Any #any](): X ? => error\n"
          "interface R0[X: Any #any]\n  fun f(): X\n  fun r0()\n"
          "interface R1[X: Any #any]\n  fun f(): X\n  fun r1()\n"
          "primitive Q\n"
          "  fun q[T: Boxed #read, U: T]() =>\n"
          "    try Get[" + receiver + "]()?" + use.call + BY_NAME + " end\n",
          disagree));
      }
    }
  }
}

// Without an argument for a parameter, a partial application's lambda and the
// function of an addressof take what every member of a union takes.
TEST_F(JoinedSignatureTest, NewSignatureTakesWhatEveryMemberTakes)
{
  // `needed` is the type of the parameter, and `more` is a type that not every
  // member takes. Without `needed`, the types can't be combined.
  static const struct
  {
    const char* a;
    const char* b;
    const char* needed;
    const char* more;
  } cases[] =
  {
    {"I1 ref", "I2 box", "(I1 ref & I2 ref)", "I1 ref"},
    {"I1 val", "I2 box", "(I1 val & I2 val)", "I2 box"},
    {"I1 tag", "I2 val", "(I1 val & I2 val)", "I2 val"},
    {"(U8 | I1 val)", "(U8 | I2 box)", "(U8 | (I1 val & I2 val))",
      "(U8 | I1 val)"},
    {"(I1 ref | None)", "(I1 val | None)", "None", "(None | I1 ref)"},
    {"(I1 ref, U8)", "(I2 box, U8)", "((I1 ref & I2 ref), U8)",
      "(I1 ref, U8)"},
    {"I1 ref", "I2 ref", "(I1 ref & I2 ref)", "I1 ref"},
    {"I1 ref", "I1 val", NULL, NULL},
    {"I1 iso", "I2 ref", NULL, NULL},
    {"U8", "String", NULL, NULL}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(
      "interface I1\n  fun i1()\n"
      "interface I2\n  fun i2()\n"
      "interface A\n  fun f(p: ") + c.a + ", n: U8 = 1)\n  fun a()\n"
      "interface B\n  fun f(p: " + c.b + ", n: U8 = 2)\n  fun b()\n";

    for(const char* body : {"let g = x~f()", "let g = x~f(where n = 3)"})
      DO(check_types(decls, {"(A | B)", "(B | A)"}, body, (c.needed != NULL) ?
        NULL : "can't partially apply 'f' of"));

    DO(check_types(decls, {"(A | B)", "(B | A)"}, "@g(addressof x.f)",
      (c.needed != NULL) ? NULL : "can't take the address of 'f' of"));

    if(c.needed == NULL)
      continue;

    std::string rest = ")} = x~f(where n = 3)";
    DO(check_types(decls, {"(A | B)", "(B | A)"},
      (std::string("let g: {(") + c.needed + rest).c_str(), NULL));
    DO(check_types(decls, {"(A | B)", "(B | A)"},
      (std::string("let g: {(") + c.more + rest).c_str(),
      "right side must be a subtype of left side"));
  }
}

// The lambda of a partial application is outside the iftype that makes the two
// types fit.
TEST_F(JoinedSignatureTest, PartialApplicationThatOnlyFitsInsideAnIftype)
{
  static const struct { const char* other; const char* error; } cases[] =
  {
    {"I1 ref", "can't partially apply 'f': outside the iftype, the 'f' methods "
      "take types for parameter 2 that can't be combined into one type"},
    {"X", NULL}
  };

  for(const auto& c : cases)
    DO(check(std::string(prelude) +
      "interface I1\n  fun i1()\n"
      "class A[X: Any #any]\n  fun f(n: U8, p: X, m: U8 = 1) => None\n"
      "class B[X: Any #any]\n  fun f(n: U8, p: " + c.other +
      ", m: U8 = 2) => None\n"
      "primitive Q[X: Any #any]\n"
      "  fun q(x: (A[X] | B[X])) =>\n"
      "    iftype X <: I1 ref then let g = x~f(1) end\n", c.error));
}

// $N is (I1 ref & I2 ref), which fits both an I1 ref and an I2 box. Each
// method has its own type parameter.
TEST_F(JoinedSignatureTest, NewSignatureHasTheTypeArguments)
{
  const char* partial = "can't partially apply 'f' of";
  const char* address = "can't take the address of 'f' of";

  static const struct
  {
    const char* a;
    const char* b;
    const char* body;
    bool ok;
  } cases[] =
  {
    // The members' types join for these type arguments, and not for others.
    {"f[T: Any val](p: T)", "f[U: Any val](p: U8)",
      "let g: {(U8)} = x~f[U8]()", true},
    {"f[T: Any val](p: T)", "f[U: Any val](p: U8)", "@h(addressof x.f[U8])",
      true},
    {"f[T: Any val](p: T)", "f[U: Any val](p: U8)", "let g = x~f[U16]()",
      false},
    {"f[T: Any val](p: T)", "f[U: Any val](p: U8)", "@h(addressof x.f[U16])",
      false},
    {"f[T: Any val = U8](p: T)", "f[U: Any val = U8](p: U8)",
      "let g: {(U8)} = x~f()", true},

    // They combine for all type arguments.
    {"f[T: Any val](p: (I1 ref, T))", "f[U: Any val](p: (I2 box, U))",
      "let g: {(($N, U8))} = x~f[U8]()", true},
    {"f[T: Any val](p: (I1 ref, T))", "f[U: Any val](p: (I2 box, U))",
      "@k(addressof x.f[U8])", true},
    {"f[T: Any val](p: (I1 ref | T))", "f[U: Any val](p: (I2 box | U))",
      "let g: {(($N | U8))} = x~f[U8]()", true},
    {"f[T: Any val](n: T, p: I1 ref)", "f[U: Any val](n: U, p: I2 box)",
      "let g: {($N)} = x~f(U8(1))", true},

    // The function pointer has the type without type parameters too.
    {"f(p: (I1 ref, U8))", "f(p: (I2 box, U8))", "@k(addressof x.f)", true}
  };

  for(const auto& c : cases)
  {
    std::string decls = std::string(
      "use @h[None](p: @{((A | B), U8)})\n"
      "use @k[None](p: @{((A | B), ((I1 ref & I2 ref), U8))})\n"
      "interface I1\n  fun i1()\n"
      "interface I2\n  fun i2()\n"
      "class A\n  fun ") + c.a + " => None\n"
      "class B\n  fun " + c.b + " => None\n";
    const char* error = (c.body[0] == '@') ? address : partial;
    SCOPED_TRACE(c.body);

    for(const char* type : {"(A | B)", "(B | A)"})
      DO(check(decls + "primitive Q\n  fun q(x: " + type + ") =>\n    " +
        with(c.body, "$N", "(I1 ref & I2 ref)") + "\n",
        c.ok ? NULL : error));
  }
}

// The type parameter X has no method outside the iftype.
TEST_F(JoinedSignatureTest, NewSignatureOfANarrowedReceiver)
{
  DO(check(std::string(prelude) +
    "interface I1\n  fun i1()\n"
    "interface I2\n  fun i2()\n"
    "class A\n  fun f(p: I1 ref, r: I2 box) => None\n"
    "class B\n  fun f(p: I2 box, r: I1 ref) => None\n"
    "primitive Q\n"
    "  fun q[X: Any #any](x: X) =>\n"
    "    iftype X <: (A | B) then\n"
    "      let g: {((I1 ref & I2 ref), (I1 ref & I2 ref))} = x~f()\n"
    "    end\n", NULL));
  DO(check(std::string(prelude) +
    "interface I1\n  fun i1()\n"
    "interface I2\n  fun i2()\n"
    "class A\n  fun f[T: Any val](p: (I1 ref, T)) => None\n"
    "class B\n  fun f[U: Any val](p: (I2 box, U)) => None\n"
    "primitive Q\n"
    "  fun q[X: Any #any](x: X) =>\n"
    "    iftype X <: (A | B) then\n"
    "      let g: {(((I1 ref & I2 ref), U8))} = x~f[U8]()\n"
    "    end\n", NULL));
}

// The error says why there is no type for the new signature: here, ponyc can't
// tell whether a value can be both an Ex1 and an Ex2.
TEST_F(JoinedSignatureTest, NewSignatureWithUndecidedTypes)
{
  for(const char* body : {"let g = x~f()", "@g(addressof x.f)"})
    DO(check_types(
      "interface Ex1[Z: Any val]\n  fun nx(): Ex1[Array[Z] val]\n"
      "interface Ex2[Z: Any val]\n  fun nx(): Ex2[Array[Z] val]\n"
      "class A\n  fun f(p: (U8 | Ex1[U8] val)) => None\n"
      "class B\n  fun f(p: (U8 | Ex2[U8] val)) => None\n",
      {"(A | B)", "(B | A)"}, body,
      "take types for parameter 1, but ponyc can't tell"));
}

// The results of an intersection's methods can combine for the type arguments
// of an addressof, and not for others.
TEST_F(JoinedSignatureTest, AddressOfHasTheResultForItsTypeArguments)
{
  const char* decls =
    "interface A\n  fun f[T: Any val](): T\n  fun a()\n"
    "interface B\n  fun f[U: Any val](): U8\n  fun b()\n";

  DO(check_types(decls, {"(A & B)", "(B & A)"}, "@g(addressof x.f[U8])",
    NULL));
  DO(check_types(decls, {"(A & B)", "(B & A)"}, "@g(addressof x.f[U16])",
    no_type));
}

// Each position of the tuples has a value for some X. `none` is true if no X
// gives all of them one. Then no argument and no result is a tuple, and only
// the U8 is left.
TEST_F(JoinedSignatureTest, TuplesThatNeedDifferentTypeArguments)
{
  static const struct
  {
    std::vector<const char*> tuples;
    bool none;
  } cases[] =
  {
    {{"(Array[X] val, Array[X] val)", "(Array[String] val, Empty box)",
      "(Empty box, Array[U16] val)"}, true},
    {{"(Array[X] val, Array[X] val)", "(Array[String] val, Empty box)",
      "(Empty box, Array[String] val)"}, false},

    // X is a String, so Y is one too.
    {{"(Array[X] val, Array[Y] val)", "(Array[String] val, Empty box)",
      "(Array[Y] val, Empty box)", "(Empty box, Array[U16] val)"}, true},
    {{"(Array[X] val, Array[Y] val)", "(Array[String] val, Empty box)",
      "(Empty box, Array[U16] val)"}, false},

    // In a tuple at a position, and in a union there.
    {{"((Array[X] val, U8), Array[X] val)", "((Array[String] val, U8), Empty "
      "box)", "((Empty box, U8), Array[U16] val)"}, true},
    {{"(Array[X] val, (Array[X] val | U8))", "(Array[String] val, Empty box)",
      "(Empty box, Array[U16] val)"}, true},

    // X can be a (String | U16), and then the two elements can differ.
    {{"(X, X)", "(String, Empty box)", "(Empty box, U16)"}, false},

    // An interface without methods is part of each position.
    {{"(Array[X] val, Array[X] val)", "Any val", "(Array[String] val, Empty "
      "box)", "(Empty box, Array[U16] val)"}, true}
  };

  for(const auto& c : cases)
  {
    std::vector<size_t> order;
    std::string decls = "interface Empty\n";

    for(size_t i = 0; i < c.tuples.size(); i++)
    {
      std::string n = std::to_string(i);
      order.push_back(i);
      decls += "interface M" + n + "[X: Any val, Y: Any val]\n"
        "  fun f(p: (U8 | " + c.tuples[i] + "))\n"
        "  fun r(): (U8 | " + c.tuples[i] + ")\n"
        "  fun m" + n + "()\n";
    }

    do
    {
      std::string either;
      std::string both;

      for(size_t i : order)
      {
        std::string member = "M" + std::to_string(i) + "[X, Y] box";
        either += (either.empty() ? "" : " | ") + member;
        both += (both.empty() ? "" : " & ") + member;
      }

      std::string q = std::string(prelude) + decls + "primitive Q\n"
        "  fun q[X: Any val, Y: Any val](x: (";

      for(const char* body : {"x.f(1)", "let g: {(U8)} = x~f()"})
        DO(check(q + either + ")) =>\n    " + body + "\n",
          c.none ? NULL : ""));

      DO(check(q + both + ")) =>\n    let n: U8 = x.r()\n",
        c.none ? NULL : ""));
    } while(std::next_permutation(order.begin(), order.end()));
  }
}

// The capabilities alone don't leave a tuple out of a result: a
// (C iso^, C iso^) fits all three.
TEST_F(JoinedSignatureTest, ResultKeepsTuplesWithDifferentCapabilities)
{
  const char* decls =
    "interface Empty\n"
    "class C\n"
    "interface A\n  fun f(): (U8 | (C ref, C ref))\n  fun a()\n"
    "interface B\n  fun f(): (U8 | (C box, Empty box))\n  fun b()\n"
    "interface D\n  fun f(): (U8 | (Empty box, C val))\n  fun d()\n";

  DO(check_types(decls, {"(A & B & D)", "(D & B & A)", "(B & D & A)"},
    "let n: U8 = x.f()", no_type));
}
