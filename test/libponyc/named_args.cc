#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

#include "util.h"


static const char* const disagree = "don't agree on which parameter has that "
  "name";
static const char* const not_by_name = "can't be passed by name to this "
  "method";
static const char* const ambiguous = "Multiple possible types for literal";
static const char* const no_lambda_type = "a lambda parameter must specify a "
  "type or be inferable from context";
static const char* const other_typeargs = "need different type arguments";
static const char* const other_count = "don't have the same number of";
static const char* const disagree_update = "don't agree on which parameter is "
  "named \"value\"";

struct named_arg_case_t
{
  const char* m1;
  const char* m2;
  const char* call;
  const char* error;
};

class NamedArgsTest : public PassTest
{
protected:
  // Compile `src`, and check that it gives the one error `error`, or none when
  // `error` is NULL.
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
    ASSERT_EQ((void*)NULL, e->next);
  }

  // Check `c` with the members I1 and I2 in both orders. `fun` is the function
  // that makes the call, with $A and $B for the members and $C for the call.
  // `decls` is added as it is.
  void check_both(const named_arg_case_t& c, const std::string& decls,
    const std::string& fun, const std::string& cap)
  {
    // A union doesn't keep an interface that is a strict subtype of another
    // one in it, so give each interface a method that the other doesn't have.
    std::string prelude = decls +
      "interface I1\n  fun one()\n  " + c.m1 + "\n"
      "interface I2\n  fun two()\n  " + c.m2 + "\n";

    for(int order = 0; order < 2; order++)
    {
      std::string a = std::string(order ? "I2 " : "I1 ") + cap;
      std::string b = std::string(order ? "I1 " : "I2 ") + cap;
      std::string f = fun;

      for(size_t i; (i = f.find("$A")) != std::string::npos;)
        f.replace(i, 2, a);

      for(size_t i; (i = f.find("$B")) != std::string::npos;)
        f.replace(i, 2, b);

      f.replace(f.find("$C"), 2, c.call);
      DO(check(prelude + "primitive P\n  " + f + "\n", c.error));
    }
  }
};


TEST_F(NamedArgsTest, IntersectionMembersMustAgree)
{
  const named_arg_case_t cases[] =
  {
    // The same names.
    {"fun f(a: U8, b: U8)", "fun f(a: U8, b: U8)", "x.f(where b = 1, a = 2)",
      NULL},
    // Swapped names.
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)", "x.f(where a = 1, b = 2)",
      disagree},
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)", "x.f(1, 2)", NULL},
    // One name in common.
    {"fun f(a: U8, b: U8 = 0)", "fun f(a: U8, c: U8 = 0)", "x.f(where a = 1)",
      NULL},
    {"fun f(a: U8, b: U8)", "fun f(a: U8, c: U8)", "x.f(1, 2)", NULL},
    // Other forms of call.
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)", "x.>f(where a = 1, b = 2)",
      disagree},
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)", "x~f(where a = 1)",
      disagree},
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)", "x~f(1)", NULL},
    {"fun apply(a: U8, b: U8)", "fun apply(b: U8, a: U8)",
      "x(where a = 1, b = 2)", disagree},
    {"be f(a: U8, b: U8)", "be f(b: U8, a: U8)", "x.f(where a = 1, b = 2)",
      disagree},
    {"fun @f(a: U8, b: U8)", "fun @f(b: U8, a: U8)", "x.f(where a = 1, b = 2)",
      disagree},
    {"be f(a: U8, b: U8)", "be f(b: U8, a: U8)", "x.>f(where a = 1, b = 2)",
      disagree},
    {"be f(a: U8, b: U8)", "be f(b: U8, a: U8)", "x~f(where a = 1)", disagree},
    // The disagreement isn't in the first named argument.
    {"fun f(a: U8, b: U8, c: U8)", "fun f(a: U8, c: U8, b: U8)",
      "x.f(where a = 1, b = 2, c = 3)", "can't pass 'b' by name"},
    // In one order, the argument given by position is the one with the name.
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)", "x.f(1 where b = 2)",
      disagree},
    {"fun update(i: U8, value: U8)", "fun update(i: U8, value: U8)", "x(1) = 2",
      NULL},
    {"fun update(i: U8, value: U8)", "fun update(value: U8, i: U8)", "x(1) = 2",
      disagree_update},
    {"fun update(i: U8, value: U8)", "fun update(value: U8, i: U8)",
      "x.update(1, 2)", NULL},
    // With type arguments, and with type arguments to infer.
    {"fun f[T: Any val](a: T, b: T)", "fun f[T: Any val](b: T, a: T)",
      "x.f[U8](where a = 1, b = 2)", disagree},
    {"fun f[T: Any val](a: T, b: T)", "fun f[T: Any val](b: T, a: T)",
      "x.f(where a = U8(1), b = U8(2))", disagree},
    {"fun f[T: Any val](a: T, b: T)", "fun f[T: Any val](a: T, b: T)",
      "x.f(where b = U8(1), a = U8(2))", NULL}
  };

  for(auto& c : cases)
    DO(check_both(c, "", "fun apply(x: ($A & $B)) => $C", "val"));
}

TEST_F(NamedArgsTest, NameThatOneMemberDoesNotHave)
{
  const char* names[] = {"b", "c"};

  for(auto name : names)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string src = std::string(
        "interface I1\n  fun f(a: U8, b: U8)\n"
        "interface I2\n  fun f(a: U8, c: U8)\n"
        "primitive P\n  fun apply(x: ") +
        (order ? "(I2 val & I1 val)" : "(I1 val & I2 val)") +
        ") => x.f(1 where " + name + " = 2)\n";
      DO(check(src, disagree));
    }
  }
}

TEST_F(NamedArgsTest, PartialApplicationKeepsOnlyAgreedNames)
{
  const named_arg_case_t cases[] =
  {
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)",
      "let p = x~f(); p(where a = 1, b = 2)", not_by_name},
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)", "let p = x~f(); p(1, 2)",
      NULL},
    {"fun f(a: U8, b: U8)", "fun f(a: U8, b: U8)",
      "let p = x~f(); p(where b = 1, a = 2)", NULL},
    {"fun f(a: U8, b: U8)", "fun f(a: U8, c: U8)",
      "let p = x~f(); p(where a = 1)", "not enough arguments"},
    {"fun f(a: U8, b: U8, c: U8)", "fun f(b: U8, a: U8, c: U8)",
      "let p = x~f(1); p(2 where c = 3)", NULL},
    {"fun f(a: U8, b: U8, c: U8)", "fun f(b: U8, a: U8, c: U8)",
      "let p = x~f(where c = 3); p(1, 2)", NULL},
    {"fun f[T: Any val](a: U8, b: U8)", "fun f[T: Any val](b: U8, a: U8)",
      "let p = x~f[U8](); p(where a = 1, b = 2)", not_by_name},
    {"be f(a: U8, b: U8)", "be f(b: U8, a: U8)",
      "let p = x~f(); p(where a = 1, b = 2)", not_by_name}
  };

  for(auto& c : cases)
  {
    DO(check_both(c, "", "fun apply(x: ($A & $B)) => $C", "val"));
    DO(check_both(c, "", "fun apply(x: ($A | $B)) => $C", "val"));
  }
}

TEST_F(NamedArgsTest, NestedMembersMustAgree)
{
  const named_arg_case_t swapped = {"fun f(a: U8, b: U8)",
    "fun f(b: U8, a: U8)", "x.f(where a = 1, b = 2)", disagree};
  const named_arg_case_t same = {"fun f(a: U8, b: U8)",
    "fun f(a: U8, b: U8)", "x.f(where a = 1, b = 2)", NULL};
  const char* decls = "interface I3\n  fun g()\n"
    "class D\n  fun f(a: U8, b: U8) => None\n"
    "type Both[A: Any #any, B: Any #any] is (A & B)\n";
  const char* funs[] =
  {
    "fun apply(x: (Both[$A, $B] & I3 val)) => $C",
    "fun apply(x: (I3 val & Both[$A, $B])) => $C",
    "fun apply(x: (I3 val & $A & $B)) => $C",
    "fun apply[X: (($A | $B) & I3 val)](x: X) => $C",
    "fun apply[X: (I3 val & ($A | $B))](x: X) => $C",
    "fun apply(x: (Both[$A, $B] | D val)) => $C",
    "fun apply(x: (D val | ($A & $B))) => $C",
    "fun apply[X: ($A & $B)](x: X) => $C",
    "fun apply[X: ($A & $B), Y: X](x: Y) => $C"
  };

  for(auto fun : funs)
  {
    DO(check_both(swapped, decls, fun, "val"));
    DO(check_both(same, decls, fun, "val"));
  }
}

TEST_F(NamedArgsTest, UnionMembersMustAgree)
{
  const named_arg_case_t cases[] =
  {
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)", "x.f(where a = 1, b = 2)",
      disagree},
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)", "x.f(1, 2)", NULL},
    // Only the names that the call uses have to agree.
    {"fun f(a: U8, b: U8)", "fun f(a: U8, c: U8)", "x~f(where a = 1)", NULL},
    {"fun f(a: U8, b: U8)", "fun f(c: U8, b: U8)", "x.f(1 where b = 2)", NULL},
    {"fun update(i: U8, value: U8)", "fun update(value: U8, i: U8)", "x(1) = 2",
      disagree_update},
    {"fun f[T: Any val](a: U8, b: U8)", "fun f[T: Any val](b: U8, a: U8)",
      "x.f[U8](where a = 1, b = 2)", disagree},
    {"fun f[T: Any val](a: T, b: T)", "fun f[T: Any val](b: T, a: T)",
      "x.f(where a = U8(1), b = U8(2))", disagree}
  };

  for(auto& c : cases)
  {
    DO(check_both(c, "", "fun apply(x: ($A | $B)) => $C", "val"));
    DO(check_both(c, "", "fun apply[X: ($A | $B)](x: X) => $C", "val"));
  }
}

TEST_F(NamedArgsTest, EquivalentMembersMustAgree)
{
  // I1 and I2 are subtypes of each other. Each function calls `f` on a union or
  // intersection of both. D isn't a subtype of either, and its parameter names
  // agree with the names in $A.
  const char* funs[] =
  {
    // The program writes the union.
    "fun apply(x: ($A | $B)) =>\n    x.$C",
    "fun apply(x: ($A | D | $B)) =>\n    x.$C",
    "fun apply[X: ($A | $B)](x: X) =>\n    x.$C",
    // It is an alias, or has one as a member.
    "fun apply(x: AB) =>\n    x.$C",
    "fun apply(x: (AorD | $B)) =>\n    x.$C",
    "fun apply(x: ($B | AorD)) =>\n    x.$C",
    // A type argument completes it.
    "fun apply(x: Pair[$B]) =>\n    x.first.$C",
    "fun apply(x: Pair[$B]) =>\n    x.second.$C",
    // It is the type of an expression.
    "fun apply(b: Bool, x: $A, y: $B) =>\n"
    "    (if b then x else y end).$C",
    "fun apply(n: U8, x: $A, d: D, y: $B) =>\n"
    "    (match n | 0 => x | 1 => d else y end).$C",
    "fun apply(b: Bool, x: AorD, y: $B) =>\n"
    "    (if b then x else y end).$C",
    "fun apply(x: $A, y: $B) ? =>\n    [x; y](0)?.$C",
    "fun apply[X: Any val](x: X) ? =>\n"
    "    (iftype X <: ($A | $B) then x else error end).$C",
    "fun apply[X: Any val](x: X) ? =>\n"
    "    (iftype X <: ($A & $B) then x else error end).$C",
    "fun apply[X: Any val](x: X) ? =>\n"
    "    (iftype X <: ($A & Other & $B) then x else error end).$C"
  };

  for(auto& fun : funs)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string names1 = "(a: U8, b: U8)";
      std::string names2 = "(b: U8, a: U8)";
      std::string src =
        "interface val I1\n  fun f" + names1 + ": U8\n"
        "interface val I2\n  fun f" + names2 + ": U8\n"
        "interface val Other\n  fun g()\n"
        "class val D\n"
        "  fun f" + (order ? names2 : names1) + ": (U8 | None) => 0\n"
        "type AB is ($A | $B)\n"
        "type AorD is ($A | D)\n"
        "class val Pair[X: Any val]\n"
        "  let first: (X | $A)\n"
        "  let second: ($A | X)\n"
        "  new val create(x: (X | $A)) =>\n    first = x\n    second = x\n"
        "primitive P\n  " + std::string(fun) + "\n";

      for(size_t i; (i = src.find("$A")) != std::string::npos;)
        src.replace(i, 2, order ? "I2" : "I1");

      for(size_t i; (i = src.find("$B")) != std::string::npos;)
        src.replace(i, 2, order ? "I1" : "I2");

      size_t call = src.find("$C");
      std::string named = src;
      std::string by_position = src;
      named.replace(call, 2, "f(where a = 7, b = 9)");
      by_position.replace(call, 2, "f(7, 9)");
      DO(check(named, disagree));
      DO(check(by_position, NULL));
    }
  }
}

TEST_F(NamedArgsTest, RecursiveAliasReplacesATypeThatAMemberOfItIsEquivalentTo)
{
  // Rec counts as one type here. I2 is a strict subtype of it, so a union that
  // has Rec doesn't have I2.
  const char* prelude =
    "interface val I1\n  fun f(a: U8, b: U8): U8\n"
    "interface val I2\n  fun f(b: U8, a: U8): U8\n"
    "class val Box[X: Any #any]\n  fun f(a: U8, b: U8): (U8 | None) => a\n"
    "type Rec is (I1 | Box[Rec])\n"
    "primitive P\n";
  const char* call = " =>\n    x.f(where a = 7, b = 9)\n";

  DO(check(std::string(prelude) + "  fun apply(x: (Rec | I2))" + call, NULL));
  DO(check(std::string(prelude) + "  fun apply(x: (I2 | Rec))" + call, NULL));
  DO(check(std::string(prelude) + "  fun apply(x: (I1 | Box[Rec] | I2))" + call,
    disagree));
}

TEST_F(NamedArgsTest, AliasWithViewpointTypeArgumentReplacesATypeLikeItsMember)
{
  // Al[A] counts as one type, because its members can't be compared without
  // losing the capability of A. I2 is a strict subtype of it. The members of
  // Al[C ref] can be compared.
  const char* prelude =
    "class C\n"
    "interface val I1\n  fun f(a: U8, b: U8): U8\n"
    "interface val I2\n  fun f(b: U8, a: U8): U8\n"
    "class val Box[X: Any #any]\n  fun f(a: U8, b: U8): (U8 | None) => a\n"
    "type Al[X: C #read] is (I1 | Box[X->C])\n"
    "primitive P\n";
  const char* call = " =>\n    x.f(where a = 7, b = 9)\n";
  std::string generic = std::string(prelude) + "  fun apply[A: C #read](x: ";
  std::string plain = std::string(prelude) + "  fun apply(x: ";

  DO(check(generic + "(Al[A] | I2))" + call, NULL));
  DO(check(generic + "(I2 | Al[A]))" + call, NULL));
  DO(check(generic + "(I1 | Box[A->C] | I2))" + call, disagree));
  DO(check(plain + "(Al[C ref] | I2))" + call, disagree));
  DO(check(plain + "(I2 | Al[C ref]))" + call, disagree));
}

TEST_F(NamedArgsTest, AliasWithAliasedTypeArgumentCountsAsItsMembers)
{
  // The `!` doesn't keep the members of Al[A] from being compared, so I2 has to
  // agree with each of them, as it does if they are written out.
  const char* prelude =
    "interface val I1\n  fun f(a: U8, b: U8): U8\n"
    "interface val I2\n  fun f(b: U8, a: U8): U8\n"
    "class val Box[X: Any #any]\n  fun f(a: U8, b: U8): (U8 | None) => a\n"
    "type Al[X: Any #any] is (I1 | Box[X!])\n"
    "primitive P\n";
  const char* call = " =>\n    x.f(where a = 7, b = 9)\n";
  std::string generic = std::string(prelude) + "  fun apply[A: Any #any](x: ";
  std::string plain = std::string(prelude) + "  fun apply(x: ";

  DO(check(generic + "(Al[A] | I2))" + call, disagree));
  DO(check(generic + "(I2 | Al[A]))" + call, disagree));
  DO(check(generic + "(I1 | Box[A!] | I2))" + call, disagree));
  DO(check(plain + "(Al[U8] | I2))" + call, disagree));
  DO(check(plain + "(I2 | Al[U8]))" + call, disagree));
}

TEST_F(NamedArgsTest, ConstructorMembersMustAgree)
{
  const named_arg_case_t cases[] =
  {
    {"new val create(a: U8, b: U8)", "new val create(b: U8, a: U8)",
      "X.create(where a = 1, b = 2)", disagree},
    {"new val create(a: U8, b: U8)", "new val create(b: U8, a: U8)",
      "X(where a = 1, b = 2)", disagree},
    {"new tag create(a: U8, b: U8)", "new tag create(b: U8, a: U8)",
      "X.create(where a = 1, b = 2)", disagree},
    // X val can't be used as X iso^, but a constructor doesn't need that.
    {"new iso create(a: U8, b: U8)", "new iso create(b: U8, a: U8)",
      "X.create(where a = 1, b = 2)", disagree},
    {"new val create(a: U8, b: U8)", "new val create(b: U8, a: U8)",
      "X~create(where a = 1)", disagree},
    {"new val create(a: U8, b: U8)", "new val create(b: U8, a: U8)",
      "let p = X~create(); p(where a = 1, b = 2)", not_by_name},
    {"new val create(a: U8, b: U8)", "new val create(b: U8, a: U8)",
      "X.create(1, 2)", NULL},
    {"new val create(a: U8, b: U8)", "new val create(a: U8, b: U8)",
      "X.create(where b = 1, a = 2)", NULL}
  };

  for(auto& c : cases)
    DO(check_both(c, "", "fun apply[X: ($A & $B)]() => $C", "val"));
}

// A member's names don't matter when the call can't run its method.
TEST_F(NamedArgsTest, MethodThatTheReceiverCannotCallDoesNotCount)
{
  static const char* const caps[] = {"iso", "trn", "ref", "box", "val", "tag"};

  // Whether a receiver can call a method, where a ref or box method can take
  // an iso or trn receiver as ref. The methods are in the order of `caps`.
  struct { const char* cap; const char* use; bool can_call[6]; } receivers[] =
  {
    {"iso", "x", {false, false, true, true, false, true}},
    {"iso", "(consume x)", {true, true, true, true, true, true}},
    {"trn", "x", {false, false, true, true, false, true}},
    {"trn", "(consume x)", {false, true, true, true, true, true}},
    {"ref", "x", {false, false, true, true, false, true}},
    {"box", "x", {false, false, false, true, false, true}},
    {"val", "x", {false, false, false, true, true, true}},
    {"tag", "x", {false, false, false, false, false, true}}
  };

  for(auto& r : receivers)
  {
    for(int other = 0; other < 6; other++)
    {
      // Every receiver can call I1's method.
      std::string src = std::string(
        "interface I1\n  fun tag f(a: U8, b: U8)\n"
        "interface I2\n  fun ") + caps[other] + " f(b: U8, a: U8)\n"
        "primitive P\n  fun apply(x: (I1 " + r.cap + " & I2 " + r.cap +
        ")) => " + r.use + ".f(where a = 1, b = 2)\n";
      DO(check(src, r.can_call[other] ? disagree : NULL));
    }
  }
}

TEST_F(NamedArgsTest, MethodThatRejectsTheTypeArgumentsDoesNotCount)
{
  const named_arg_case_t accepts = {"fun f[T: Any val](a: U8, b: U8)",
    "fun f[T: Any #any](b: U8, a: U8)", "x.f[None](where a = 1, b = 2)",
    disagree};
  DO(check_both(accepts, "", "fun apply(x: ($A & $B)) => $C", "val"));

  const named_arg_case_t rejects = {"fun f[T: Any val](a: U8, b: U8)",
    "fun f[T: Any iso](b: U8, a: U8)", "x.f[None](where a = 1, b = 2)", NULL};
  DO(check_both(rejects, "", "fun apply(x: ($A & $B)) => $C", "val"));
}

// A call on a union has to work for every member, so a method counts even when
// it rejects the type arguments. I1's does, because its type argument needs a
// constructor. That error comes before the one for the names.
TEST_F(NamedArgsTest, UnionMemberThatRejectsTheTypeArgumentsCounts)
{
  const char* prelude =
    "trait val Mk\n  new val create()\n"
    "class val P1 is Mk\n  new val create() => None\n"
    "class val P2 is Mk\n  new val create() => None\n"
    "interface I1\n  fun f[T: Mk val](b: U8, a: U8)\n  fun one()\n"
    "interface I2\n  fun two()\n"
    "class D\n  fun f[T: (P1 val | P2 val)](a: U8, b: U8) => None\n"
    "primitive P\n";

  for(const char* type : {"((I1 val & I2 val) | D val)",
    "(D val | (I1 val & I2 val))"})
  {
    DO(check(std::string(prelude) + "  fun apply(x: " + type + ") =>\n"
      "    x.f[(P1 val | P2 val)](where a = 1, b = 2)\n",
      "a constructable constraint can only be fulfilled by a concrete type "
      "argument"));
    DO(check(std::string(prelude) + "  fun apply(x: " + type + ") =>\n"
      "    x.f[P1](where a = 1, b = 2)\n", disagree));
  }

  DO(check(std::string(prelude) + "  fun apply(x: I1 val) =>\n"
    "    x.f[(P1 val | P2 val)](1, 2)\n",
    "a constructable constraint can only be fulfilled by a concrete type "
    "argument"));
}

// A member still counts when it rejects only a default type argument.
TEST_F(NamedArgsTest, DefaultTypeArgumentDoesNotRuleOutAMember)
{
  const char* decls =
    "interface val IA\n  fun ia()\n"
    "interface val IB\n  fun ib()\n"
    "primitive CA is IA\n  fun ia() => None\n"
    "primitive CB is IB\n  fun ib() => None\n";
  const named_arg_case_t cases[] =
  {
    // Each default fits only its own member.
    {"fun f[T: IA = CA](a: U8, b: U8)", "fun f[T: IB = CB](b: U8, a: U8)",
      "x.f(where a = 1, b = 2)", other_typeargs},
    {"fun f[T: IA = CA](a: U8, b: U8)", "fun f[T: IB = CB](a: U8, b: U8)",
      "x.f(where a = 1, b = 2)", other_typeargs},
    {"fun f[T: IA = CA](a: U8, b: U8)", "fun f[T: IB = CB](b: U8, a: U8)",
      "(let p = x~f(); p(where a = 1, b = 2))", other_typeargs},
    {"new val create[T: IA = CA](a: U8, b: U8)",
      "new val create[T: IB = CB](b: U8, a: U8)", NULL, other_typeargs},
    // The written type argument fits both members.
    {"fun f[S: Any val, T: IA = CA](a: U8, b: U8)",
      "fun f[S: Any val, T: IB = CB](b: U8, a: U8)",
      "x.f[U8](where a = 1, b = 2)", other_typeargs},
    // A member can have more defaults to fill than the other.
    {"fun f[S: Any val](a: U8, b: U8)",
      "fun f[S: Any val, T: IB = CB](b: U8, a: U8)",
      "x.f[U8](where a = 1, b = 2)", other_count}
  };

  for(const named_arg_case_t& c : cases)
  {
    if(c.call != NULL)
    {
      DO(check_both(c, decls, "fun apply(x: ($A & $B)) => $C", "val"));
      continue;
    }

    named_arg_case_t ctor = {c.m1, c.m2, "X(where a = 1, b = 2)", c.error};
    DO(check_both(ctor, decls, "fun apply[X: ($A & $B)]() => $C", "val"));
  }

  // The written type argument fits only I1.
  DO(check(std::string(decls) +
    "interface I1\n  fun f[S: IA, T: IA = CA](a: U8, b: U8)\n"
    "interface I2\n  fun f[S: IB, T: IB = CB](b: U8, a: U8)\n"
    "primitive P\n"
    "  fun apply(x: (I1 val & I2 val)) => x.f[CA](where a = 1, b = 2)\n",
    NULL));
}

TEST_F(NamedArgsTest, InferredTypeArgumentRulesOutAMember)
{
  const std::string decls =
    "interface val IA\n  fun ia()\n"
    "interface val IB\n  fun ib()\n"
    "primitive CA is IA\n  fun ia() => None\n"
    "primitive CB is IB\n  fun ib() => None\n"
    "primitive CAB is (IA & IB)\n  fun ia() => None\n  fun ib() => None\n";
  const char* m1 = "fun f[T: IA](t: T, a: U8, b: U8)";
  const char* m2 = "fun f[T: IB](t: T, b: U8, a: U8)";
  const named_arg_case_t both[] =
  {
    {m1, m2, "x.f(CA where a = 1, b = 2)", NULL},
    {m1, m2, "x.f(CA where b = 1, a = 2)", NULL},
    {m1, m2, "x.f(where t = CA, a = 1, b = 2)", NULL},
    {m1, m2, "x.>f(CA where a = 1, b = 2)", NULL},
    {m1, m2, "x~f(CA where a = 1)", NULL},
    {m1, m2, "(let p = x~f(CA); p(where a = 1, b = 2))", NULL},
    // The type argument fits both.
    {m1, m2, "x.f(CAB where a = 1, b = 2)", disagree},
    {m1, m2, "x.>f(CAB where a = 1, b = 2)", disagree},
    {m1, m2, "x~f(CAB where a = 1)", disagree},
    {m1, m2, "(let p = x~f(CAB); p(where a = 1, b = 2))", not_by_name}
  };

  for(const named_arg_case_t& c : both)
    DO(check_both(c, decls, "fun apply(x: ($A & $B)) => $C", "val"));

  // A behaviour, a constructor and `x(i) = v`.
  struct { const char* m1; const char* m2; const char* fun;
    const char* error; } others[] =
  {
    {"be f[T: IA](t: T, a: U8, b: U8)", "be f[T: IB](t: T, b: U8, a: U8)",
      "fun apply(x: (I1 tag & I2 tag)) => x.f($V where a = 1, b = 2)",
      disagree},
    {"new val create[T: IA](t: T, a: U8, b: U8)",
      "new val create[T: IB](t: T, b: U8, a: U8)",
      "fun apply[X: (I1 val & I2 val)]() => X($V where a = 1, b = 2)",
      disagree},
    {"new val create[T: IA](t: T, a: U8, b: U8)",
      "new val create[T: IB](t: T, b: U8, a: U8)",
      "fun apply[X: (I1 val & I2 val)]() => X~create($V where a = 1)",
      disagree},
    {"fun update[T: IA](t: T, i: U8, value: U8)",
      "fun update[T: IB](t: T, value: U8, i: U8)",
      "fun apply(x: (I1 val & I2 val)) => x($V, 1) = 2", disagree_update}
  };

  for(auto& o : others)
  {
    for(bool fits_both : {false, true})
    {
      std::string fun = o.fun;
      fun.replace(fun.find("$V"), 2, fits_both ? "CAB" : "CA");
      DO(check(decls + "interface I1\n  fun one()\n  " + o.m1 +
        "\ninterface I2\n  fun two()\n  " + o.m2 + "\nprimitive P\n  " + fun +
        "\n", fits_both ? o.error : NULL));
    }
  }

  // The name of a parameter that gets its argument by position doesn't matter.
  DO(check(decls +
    "interface I1\n  fun f[T: IA](t: T, a: U8, b: U8)\n"
    "interface I2\n  fun f[T: IB](u: T, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val)) =>\n"
    "    x.f(CA where a = 1, b = 2)\n", NULL));

  // CA doesn't fit the default CB, so I2's T is CA. Its constraint rejects
  // that, and (CA | CB) too.
  const char* i1[] = {"T: IA", "T: (IA | IB)"};
  const char* i2[] = {"T: IB = CB", "T: IB"};
  const char* arg[] = {"CA", "u"};

  for(size_t i = 0; i < 2; i++)
  {
    DO(check(decls +
      "interface I1\n  fun f[" + i1[i] + "](t: T, a: U8, b: U8)\n"
      "interface I2\n  fun f[" + i2[i] + "](t: T, b: U8, a: U8)\n"
      "primitive P\n  fun apply(x: (I1 val & I2 val), u: (CA | CB)) =>\n"
      "    x.f(" + arg[i] + " where a = 1, b = 2)\n", NULL));
  }

  // Inference uses only `t`. The receiver can't call I3's method.
  DO(check(decls +
    "interface I1\n  fun f[T: IA](t: T, a: U8, b: U8)\n"
    "interface I2\n  fun f[T: IB](t: T, b: U8, a: U8)\n"
    "interface I3\n  fun ref f[T: Any val](a: U8, b: U8, t: T)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val & I3 val)) =>\n"
    "    x.f(CA where a = 1, b = 2)\n", NULL));
}

// The iftype rules I3 out, so the receiver is only an (I1 & I2), and I2's
// method rejects V.
TEST_F(NamedArgsTest, ConstraintRulesOutAMemberOfANarrowedUnion)
{
  DO(check(
    "interface val IA\n  fun ia()\n"
    "interface val IB\n  fun ib()\n"
    "primitive V is IA\n  fun ia() => None\n"
    "interface I1\n  fun f[T: IA](t: T, a: U8, b: U8)\n  fun one()\n"
    "interface I2\n  fun f[T: IB](t: T, b: U8, a: U8)\n  fun two()\n"
    "interface I3\n  fun f[T: IA](t: T, a: U8, b: U8)\n  fun three()\n"
    "primitive P\n"
    "  fun apply[A: (I3 val | (I1 ref & I2 ref))](x: A) =>\n"
    "    iftype A <: Any ref then x.f(V where a = 1, b = 2) end\n", NULL));
}

// Inference runs for each method. A method counts when it accepts the type
// arguments that it gets by itself, even if it rejects the other method's.
TEST_F(NamedArgsTest, MemberThatInfersOtherTypeArgumentsCounts)
{
  const std::string decls =
    "interface val IA\n  fun ia()\n"
    "interface val IB\n  fun ib()\n"
    "primitive CA is IA\n  fun ia() => None\n"
    "primitive CB is IB\n  fun ib() => None\n"
    "class val Holder[T: Any val]\n  fun held() => None\n"
    "interface val Holds\n  fun held()\n"
    "class C\n";
  const named_arg_case_t cases[] =
  {
    // Inference changes the capability of T to fit the constraint.
    {"fun f[T: C box](t: T, a: U8, b: U8)",
      "fun f[T: C ref](t: T, b: U8, a: U8)",
      "x.f(c where a = 1, b = 2)", other_typeargs},
    {"fun f[T: C box](t: T, a: U8, b: U8)",
      "fun f[T: C ref](t: T, b: U8, a: U8)",
      "(let p = x~f(c); p(where a = 1, b = 2))", other_typeargs},
    {"fun f[T: C iso](t: T, a: U8, b: U8)",
      "fun f[T: C val](t: T, b: U8, a: U8)",
      "x.f(recover C end where a = 1, b = 2)", other_typeargs},
    {"fun f[T: C #read](t: T, a: U8, b: U8)",
      "fun f[T: C box](t: T, b: U8, a: U8)",
      "x.f(c where a = 1, b = 2)", other_typeargs},
    // T is Holder[CA] for one and CA for the other.
    {"fun f[T: Holds val](t: T, a: U8, b: U8)",
      "fun f[T: IA](t: Holder[T] val, b: U8, a: U8)",
      "x.f(h where a = 1, b = 2)", other_typeargs},
    {"fun f[T: Holds val](t: T, a: U8, b: U8)",
      "fun f[T: IA](t: Holder[T] val, b: U8, a: U8)",
      "(let p = x~f(h); p(where a = 1, b = 2))", other_typeargs},
    // T gets the argument of another parameter.
    {"fun f[T: IA](t: T, u: Any val)", "fun f[T: IB](u: T, t: Any val)",
      "x.f(where t = CA, u = CB)", other_typeargs},
    {"fun f[T: IA, U: IB](t: T, u: U)", "fun f[T: IB, U: IA](u: T, t: U)",
      "x.f(where t = CA, u = CB)", other_typeargs},
    // Each default fits only its own member.
    {"fun f[S: Any val, T: IA = CA](s: S, a: U8, b: U8)",
      "fun f[S: Any val, T: IB = CB](s: S, b: U8, a: U8)",
      "x.f(CA where a = 1, b = 2)", other_typeargs},
    // Only one method takes a second argument for T.
    {"fun f[T: IA](t: T, a: U8, b: U8)",
      "fun f[T: IA](t: T, b: U8, a: U8, h: Holder[T] val = Holder[T])",
      "x.f(CA where a = 1, b = 2)", disagree},
    // The methods don't have the same number of type parameters.
    {"fun f[S: Any val](s: S, a: U8, b: U8)",
      "fun f[S: Any val, T: IB = CB](s: S, b: U8, a: U8)",
      "x.f(CA where a = 1, b = 2)", other_count},
    {"fun f[S: Any val](s: S, a: U8, b: U8)",
      "fun f(s: Any val, b: U8, a: U8)", "x.f(CA where a = 1, b = 2)",
      other_count}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c, decls,
      "fun apply(x: ($A & $B), h: Holder[CA] val, c: C ref) => $C", "val"));

  // Both constraints accept more than one capability. Inference gives each
  // method one that fits its own constraint.
  const named_arg_case_t sets = {
    "fun f[T: (C ref | CA val)](t: T, a: U8, b: U8)",
    "fun f[T: (C val | CA ref)](t: T, b: U8, a: U8)",
    "x.f(recover C end where a = 1, b = 2)", other_typeargs};
  DO(check_both(sets, decls, "fun apply(x: ($A & $B)) => $C", "val"));
}

// The receiver is an iso or a trn, so a call can run I2's method only if the
// receiver can recover. An argument that isn't sendable rules that out.
TEST_F(NamedArgsTest, ArgumentThatRulesOutRecovery)
{
  const std::string decls = "class Note\n";
  const char* const by_ref = "fun ref f(b: U8, a: U8, n: Note box)";

  struct { const char* cap; const char* runs; } receivers[] =
    {{"trn", "fun box"}, {"iso", "fun tag"}};

  for(auto& r : receivers)
  {
    const std::string m1 = std::string(r.runs) +
      " f(a: U8, b: U8, n: Note box)";
    const named_arg_case_t cases[] =
    {
      {m1.c_str(), by_ref, "x.f(where a = 1, b = 2, n = n)", NULL},
      {m1.c_str(), by_ref, "x.f(where n = n, b = 1, a = 2)", NULL},
      {m1.c_str(), by_ref, "x.>f(where a = 1, b = 2, n = n)", NULL},
      {m1.c_str(), by_ref, "x.f(where a = 1, b = 2, n = (None; n))", NULL},
      {m1.c_str(), by_ref,
        "x.f(where a = 1, b = 2, n = match b | true => n else v end)", NULL},
      // These arguments don't rule it out.
      {m1.c_str(), by_ref,
        "x.f(where a = 1, b = 2, n = match b | true => v else v end)",
        disagree},
      {m1.c_str(), by_ref, "x.f(where a = 1, b = 2, n = v)", disagree},
      {m1.c_str(), by_ref, "x.f(where a = 1, b = 2, n = recover Note end)",
        disagree}
    };

    for(const named_arg_case_t& c : cases)
    {
      DO(check_both(c, decls,
        "fun apply(x: ($A & $B), n: Note ref, v: Note val, b: Bool) => $C",
        r.cap));
    }
  }

  // A ref receiver doesn't need to recover.
  const named_arg_case_t ref = {"fun box f(a: U8, b: U8, n: Note box)", by_ref,
    "x.f(where a = 1, b = 2, n = n)", disagree};
  DO(check_both(ref, decls, "fun apply(x: ($A & $B), n: Note ref) => $C",
    "ref"));

  // The index of `x(n) = v` is an argument too.
  const named_arg_case_t update[] =
  {
    {"fun box update(i: Note box, value: Note box)",
      "fun ref update(value: Note box, i: Note box)", "x(n) = v", NULL},
    {"fun box update(i: Note box, value: Note box)",
      "fun ref update(value: Note box, i: Note box)", "x(v) = v",
      disagree_update}
  };

  for(const named_arg_case_t& c : update)
    DO(check_both(c, decls,
      "fun apply(x: ($A & $B), n: Note ref, v: Note val) => $C", "trn"));
}

// In a recover expression, only a tag method can take an argument that isn't
// sendable on a receiver from outside.
TEST_F(NamedArgsTest, ReceiverFromOutsideARecoverExpression)
{
  const char* m1 = "fun tag f(a: U8, b: U8, n: Any box): Any tag";
  const char* m2 = "fun ref f(b: U8, a: U8, n: Any box): Any tag";
  const char* m2_ref = "fun ref f(b: U8, a: U8, n: Any box): Any ref";
  const named_arg_case_t cases[] =
  {
    {m1, m2, "(let n: Note ref = Note; x.f(where a = 1, b = 2, n = n))", NULL},
    {m1, m2, "x.f(where a = 1, b = 2, n = v)", disagree}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c, "class Note\n",
      "fun apply(x: ($A & $B), v: Note val) =>\n    recover $C; None end",
      "ref"));

  // Neither default stops the receiver from recovering.
  const named_arg_case_t defaults = {
    "fun tag f(a: U8, b: U8, n: Note box = Shared.old())",
    "fun ref f(b: U8, a: U8, n: Note box = Shared.fresh())",
    "x.f(where a = 1, b = 2)", disagree};
  DO(check_both(defaults,
    "class Note\nprimitive Shared\n  fun old(): Note ref => Note\n"
    "  fun fresh(): Note iso^ => recover Note end\n",
    "fun apply(x: ($A & $B)) =>\n    recover $C; None end", "ref"));

  // The result isn't sendable.
  for(const char* type : {"(I1 ref & I2 ref)", "(I2 ref & I1 ref)"})
  {
    DO(check(std::string("class Note\n") +
      "interface I1\n  fun one()\n  " + m1 + "\n"
      "interface I2\n  fun two()\n  " + m2_ref + "\n"
      "primitive P\n  fun apply(x: " + type + ", v: Note val) =>\n"
      "    recover x.f(where a = 1, b = 2, n = v); None end\n", NULL));
  }
}

// A default argument doesn't stop the receiver from recovering, whichever
// member's it is, so both members' methods count.
TEST_F(NamedArgsTest, DefaultArgumentDoesNotRuleOutRecovery)
{
  const char* m1 = "fun box f(a: U8, b: U8, n: Note box = Shared.note())";
  const char* m2 = "fun ref f(b: U8, a: U8, n: Note box = Note)";
  const named_arg_case_t cases[] =
  {
    {m1, m2, "x.f(where a = 1, b = 2)", disagree},
    // The same argument, written in the call.
    {m1, m2, "x.f(where a = 1, b = 2, n = Shared.note())", NULL}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c,
      "class Note\nprimitive Shared\n  fun note(): Note ref => Note\n",
      "fun apply(x: ($A & $B)) => $C", "trn"));
}

// Inside an iftype, an argument that doesn't fit the parameter's type outside
// the iftype is stored as that type. That type is sendable here, so the
// receiver recovers in the lambda.
TEST_F(NamedArgsTest, ArgumentOfAPartialApplicationInAnIftype)
{
  const std::string decls =
    "interface I1\n  fun one()\n"
    "  fun tag f[T: Any val](t: (T | Array[U8] tag), a: U8, b: U8): U8\n"
    "interface I2\n  fun two()\n"
    "  fun ref f[T: Any val](t: (T | Array[U8] tag), b: U8, a: U8): U8\n"
    "primitive P\n  fun apply[A: Any val](x: ";
  const std::string fun = ", c: (String | Array[U8] ref)): U8 =>\n"
    "    iftype A <: String then\n      let p = (consume x)~f[A](c";

  DO(check(decls + "I2 iso" + fun + ", 1); 0\n    else 0 end\n", NULL));

  for(const char* type : {"(I1 iso & I2 iso)", "(I2 iso & I1 iso)"})
    DO(check(decls + type + fun +
      " where a = 1); 0\n    else 0 end\n", disagree));
}

// The argument fits the parameter outside the iftype too, so the lambda stores
// it as a ref, and the receiver can't recover.
TEST_F(NamedArgsTest, RefArgumentOfAPartialApplicationInAnIftype)
{
  const std::string src =
    "class C\n  fun ref f[T: Any val](t: Array[T] tag, a: U8): U8 => a\n"
    "primitive P\n  fun apply[A: Any val](x: C iso, c: Array[A] ref): U8 =>\n"
    "    iftype A <: String then\n      let p = (consume x)~f[A](c, 1); 0\n"
    "    else 0 end\n";

  DO(check(src, "receiver type is not a subtype of target type"));
}

// On a union, the call gives the result of A's method, but the object can be a
// B and run its method. That counts even when the call couldn't use its result.
TEST_F(NamedArgsTest, ResultDoesNotRuleOutAUnionMember)
{
  const std::string decls =
    "class C\n"
    "class A\n  fun ref f(a: U8, b: U8): Any tag => this\n"
    "class B\n  fun ref f(b: U8, a: U8): C ref => C\n"
    "interface I\n  fun ref f(a: U8, b: U8): Any tag\n"
    "interface J\n  fun ref f(b: U8, a: U8): C ref\n"
    "primitive P\n";
  const char* calls[] =
  {
    "  fun apply(x: ($A iso | $B iso)) =>\n    let r = x.f(where a = 1, b = 2)",
    "  fun apply(x: ($A trn | $B trn)) =>\n    let r = x.f(where a = 1, b = 2)",
    "  fun apply(x: ($A | $B)) =>\n"
    "    recover let r = x.f(where a = 1, b = 2); None end",
    "  fun apply[X: ($A iso | $B iso)](x: X) =>\n"
    "    let r = x.f(where a = 1, b = 2)"
  };

  for(const char* call : calls)
  {
    for(bool swap : {false, true})
    {
      std::string fun = call;
      fun.replace(fun.find("$A"), 2, swap ? "B" : "A");
      fun.replace(fun.find("$B"), 2, swap ? "A" : "B");
      DO(check(decls + fun + "\n", disagree));
    }
  }

  // An object of the intersection runs a method that both of its members have.
  for(const char* type : {"((I iso & J iso) | A iso)",
    "(A iso | (J iso & I iso))"})
    DO(check(decls + "  fun apply(x: " + type + ") =>\n"
      "    let r = x.f(where a = 1, b = 2)\n", disagree));
}

// A method counts even when the arguments don't fit its parameters.
TEST_F(NamedArgsTest, ArgumentDoesNotRuleOutAMember)
{
  // Each member takes `t`, but the argument only fits I1's type for it. The
  // call can pass it, because the method of the object takes both types. It
  // can't pass `a` and `b` by name.
  struct { const char* t1; const char* t2; const char* arg;
    const char* by_position = NULL; } cases[] =
  {
    {"C box", "C val", "c"},
    {"C box", "None", "c.>m()"},
    {"C box", "None", "if b then c else C end"},
    {"U8", "None", "n"},
    // An untyped literal needs a parameter with one type for it.
    {"U8", "String", "1"},
    {"U8", "(String | None)", "1 + (2 * 3)"},
    {"I8", "String", "if b then 1 else -2 end"},
    {"(String, U8)", "String", "(s, 1)"},
    {"U8", "U32", "1", ambiguous},
    {"F64", "F32", "1.5", ambiguous},
    {"{(U8): U8} box", "{(U32): U32} box", "{(y) => y}", no_lambda_type}
  };
  const std::string decls = "class C\n  fun m() => None\nclass D\n";
  const char* fun = "fun apply(x: ($A & $B), c: C ref, b: Bool, n: U8, "
    "s: String) => $C";

  for(auto& c : cases)
  {
    const std::string arg(c.arg);
    const std::string m1 = std::string("(t: ") + c.t1 + ", a: U8, b: U8)";
    const std::string m2 = std::string("(t: ") + c.t2 + ", b: U8, a: U8)";
    const std::string f1 = "fun f" + m1, f2 = "fun f" + m2;

    for(const std::string& call : {"x.f(" + arg + ", 1, 2)",
      "x.>f(" + arg + ", 1, 2)", "x~f(" + arg + ")"})
    {
      const named_arg_case_t n = {f1.c_str(), f2.c_str(), call.c_str(),
        c.by_position};
      DO(check_both(n, decls, fun, "val"));
    }

    for(const std::string& call : {"x.f(" + arg + " where a = 1, b = 2)",
      "x.f(where a = 1, b = 2, t = " + arg + ")",
      "x.>f(" + arg + " where a = 1, b = 2)",
      "x~f(" + arg + " where a = 1)"})
    {
      const named_arg_case_t n = {f1.c_str(), f2.c_str(), call.c_str(),
        (c.by_position == no_lambda_type) ? no_lambda_type : disagree};
      DO(check_both(n, decls, fun, "val"));
    }

    // A call on a value finds its method later.
    const std::string a1 = "fun apply" + m1, a2 = "fun apply" + m2;
    const std::string on_value = "x(" + arg + " where a = 1, b = 2)";
    const named_arg_case_t applied = {a1.c_str(), a2.c_str(),
      on_value.c_str(),
      (c.by_position == no_lambda_type) ? no_lambda_type : disagree};
    DO(check_both(applied, decls, fun, "val"));
  }

  // The value of an assignment has a name.
  const named_arg_case_t update = {"fun update(i: String, value: U8)",
    "fun update(value: String, i: String)", "x(s) = n", disagree_update};
  DO(check_both(update, decls, fun, "val"));

  // The receiver can only recover for I2's method if `t` is safe to write to
  // it. The type of an array literal comes from the parameter, so it could be.
  const named_arg_case_t recovers = {
    "fun box f(a: U8, b: U8, t: Array[U8] ref)",
    "fun ref f(b: U8, a: U8, t: Array[U8] val)",
    "x.f(where a = 1, b = 2, t = [1; 2])", disagree};
  DO(check_both(recovers, "", "fun apply(x: ($A & $B)) => $C", "trn"));
}

// A method without a `?` can implement an interface's method that has one. So a
// call without a `?` can run both methods here.
TEST_F(NamedArgsTest, MissingQuestionMarkDoesNotRuleOutAMember)
{
  const named_arg_case_t one_partial = {"fun f(a: U8, b: U8)",
    "fun f(b: U8, a: U8) ?", "x.f(where a = 1, b = 2)", disagree};
  DO(check_both(one_partial, "", "fun apply(x: ($A & $B)) => $C", "val"));
}

// `this` is the receiver's type parameter in the call, not the member that has
// the method.
TEST_F(NamedArgsTest, TypeThatDependsOnThisDoesNotRuleOutAMember)
{
  const named_arg_case_t cases[] =
  {
    {"fun box f(t: this->C, a: U8, b: U8)",
      "fun box f(t: this->C, b: U8, a: U8)", "x.f(c where a = 1, b = 2)",
      disagree},
    {"fun box f[T: Array[this->C] box](t: T, a: U8, b: U8)",
      "fun box f[T: Array[this->C] box](t: T, b: U8, a: U8)",
      "x.f(r where a = 1, b = 2)", disagree},
    {"fun box f[T: Array[this->C] #read](a: U8, b: U8)",
      "fun box f[T: Array[this->C] #read](b: U8, a: U8)",
      "x.f[Array[A->C] box](where a = 1, b = 2)", disagree}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c, "class C\n",
      "fun apply[A: ($A & $B & Con #read)](x: A, c: A->C, r: Array[A->C] box) => $C",
      "#read"));
}

// On a union, the call uses the types of A's method, but the object can be a B
// and run its method. That counts even when it would reject the call if it were
// the only one.
TEST_F(NamedArgsTest, ArgumentsDoNotRuleOutAUnionMember)
{
  struct { const char* m1; const char* m2; const char* call;
    const char* error = disagree; } cases[] =
  {
    {"fun f(t: C iso, a: U8, b: U8)", "fun f(t: (C iso | None), b: U8, a: U8)",
      "x.f(C where a = 1, b = 2)"},
    {"fun f[T: Any val](t: T, a: U8, b: U8)",
      "fun f[T: Any val](t: (T | None), b: U8, a: U8)",
      "x.f(\"\" where a = 1, b = 2)"},
    {"fun f[T: Any val](t: T, a: U8, b: U8)",
      "fun f[T: Any val](t: Any val, b: U8, a: U8)",
      "x.f(\"\" where a = 1, b = 2)"},
    {"fun f[T: Any val = String](t: (T | None), a: U8, b: U8)",
      "fun f[T: Any val = U32](t: (T | None), b: U8, a: U8)",
      "x.f(\"\" where a = 1, b = 2)", other_typeargs},
    {"fun f[T: Any val = None](a: U8, b: U8)",
      "fun f[T: Any val](b: U8, a: U8)", "x.f(where a = 1, b = 2)",
      "not enough type arguments"}
  };

  for(auto& c : cases)
  {
    for(const char* fun : {"fun apply(x: (A | B)) => ",
      "fun apply(x: (B | A)) => ", "fun apply[X: (A | B)](x: X) => "})
    {
      // In the other order, the call uses B's method, which rejects it: the
      // default of T doesn't fit, or T has none.
      if((strstr(c.m1, "Any val = ") != NULL) &&
        (strstr(fun, "(B | A)") != NULL))
        continue;

      DO(check(std::string("class C\nclass A\n  ") + c.m1 +
        " => None\nclass B\n  " + c.m2 + " => None\nprimitive P\n  " + fun +
        c.call + "\n", c.error));
    }
  }

  // The same for a union in an intersection.
  for(const char* type : {"((I1 val | I2 val) & N val)",
    "(N val & (I2 val | I1 val))"})
    DO(check(std::string("class C\n"
      "interface I1\n  fun one()\n  fun f(t: C iso, a: U8, b: U8)\n"
      "interface I2\n  fun two()\n"
      "  fun f(t: (C iso | None), b: U8, a: U8)\n"
      "interface N\n  fun n()\n"
      "primitive P\n  fun apply[X: ") + type + "](x: X) =>\n"
      "    x.f(C where a = 1, b = 2)\n", disagree));
}

// The location that the call passes for I1's default argument isn't a String.
// That doesn't rule out I2, because the program doesn't write the argument. In
// the other order, the location itself is an error.
TEST_F(NamedArgsTest, DefaultLocationDoesNotRuleOutAMember)
{
  const char* src =
    "interface I1\n  fun one()\n"
    "  fun f(a: U8, b: U8, l: SourceLoc = __loc)\n"
    "interface I2\n  fun two()\n"
    "  fun f(b: U8, a: U8, l: String)\n"
    "primitive P\n  fun apply(x: (I1 & I2)) => x.f(where a = 1, b = 2)\n";

  add_source_loc_to_builtin();
  DO(test_error(src, "expr"));
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, strstr(e->msg, disagree)) << e->msg;
}

TEST_F(NamedArgsTest, DefaultLocationForMemberWithAnotherType)
{
  // An object of both types has a method that takes a SourceLoc.
  for(const char* type : {"(I1 & I2)", "(I2 & I1)"})
  {
    TearDown();
    SetUp();
    std::string src =
      "interface I1\n  fun one()\n"
      "  fun f(a: U8, b: U8, l: SourceLoc = __loc)\n"
      "interface I2\n  fun two()\n"
      "  fun f(a: U8, b: U8, l: String)\n"
      "primitive P\n  fun apply(x: " + std::string(type) +
      ") => x.f(where b = 1, a = 2)\n";

    add_source_loc_to_builtin();
    DO(test_compile(src.c_str(), "expr"));
  }
}

// An iso or trn receiver can't recover when the result isn't safe to take out
// of it, unless the call drops the result.
TEST_F(NamedArgsTest, ResultThatRulesOutRecovery)
{
  struct { const char* result; const char* call; const char* error; } cases[] =
  {
    {"Any ref", "let r = x.f(where a = 1, b = 2)", NULL},
    {"Any ref", "x.f(where a = 1, b = 2); None", disagree},
    {"Any ref", "x.>f(where a = 1, b = 2); None", disagree},
    {"Any ref", "let r = x.>f(where a = 1, b = 2)", disagree},
    {"Any val", "let r = x.f(where a = 1, b = 2)", disagree}
  };

  for(auto& c : cases)
  {
    for(const char* type : {"(I1 trn & I2 trn)", "(I2 trn & I1 trn)"})
    {
      DO(check(std::string(
        "interface I1\n  fun one()\n  fun box f(a: U8, b: U8): Any tag\n"
        "interface I2\n  fun two()\n  fun ref f(b: U8, a: U8): ") +
        c.result + "\nprimitive P\n  fun apply(x: " + type + ") =>\n    " +
        c.call + "\n", c.error));
    }
  }

  // A chain drops the result, also when the call resolves to a behaviour.
  for(const char* type : {"(I1 iso & I2 iso)", "(I2 iso & I1 iso)",
    "(I1 trn & I2 trn)", "(I2 trn & I1 trn)"})
  {
    DO(check(std::string(
      "interface I1\n  fun tag one()\n  be f(a: U8, b: U8)\n"
      "interface I2\n  fun ref f(b: U8, a: U8): (None | Any ref)\n"
      "primitive P\n  fun apply(x: ") + type +
      ") =>\n    x.>f(where a = 1, b = 2).one()\n", disagree));
  }

  // The result depends on `this`. I2's method counts when the receiver can call
  // it on its own.
  struct { const char* cap; const char* result; bool can_call; } views[] =
  {
    {"iso", "this->Any ref", false},
    {"iso", "this->Any box", false},
    {"iso", "this->Any val", true},
    {"iso", "this->Any iso", true},
    {"trn", "this->Any ref", true},
    {"trn", "this->Any box", true}
  };

  for(auto& v : views)
  {
    const std::string cap(v.cap);
    const std::string members = std::string(
      "interface I1\n  fun one()\n  fun tag f(a: U8, b: U8): Any tag\n"
      "interface I2\n  fun two()\n  fun box f(b: U8, a: U8): ") + v.result +
      "\nprimitive P\n";

    const char* not_subtype = "receiver type is not a subtype of target type";
    const std::string both = "(I1 " + cap + " & I2 " + cap + ")";

    DO(check(members + "  fun apply(x: I2 " + cap +
      ") =>\n    let r = x.f(1, 2)\n", v.can_call ? NULL : not_subtype));
    DO(check(members + "  fun apply(x: " + both +
      ") =>\n    let r = x.f(where a = 1, b = 2)\n",
      v.can_call ? disagree : NULL));
    DO(check(members + "  fun apply[X: I2 " + cap +
      "](x: X) =>\n    let r = x.f(1, 2)\n",
      v.can_call ? NULL : not_subtype));
    DO(check(members + "  fun apply[X: " + both +
      "](x: X) =>\n    let r = x.f(where a = 1, b = 2)\n",
      v.can_call ? disagree : NULL));
  }

  // `this` is the type parameter in the result, with the capability that the
  // iftype gives it.
  const std::string narrowed =
    "interface I1\n  fun one()\n  fun tag f(a: U8, b: U8): Any tag\n"
    "interface I2\n  fun two()\n  fun box f(b: U8, a: U8): this->Any iso\n"
    "primitive P\n  fun apply[X: ";
  const char* const on_iso =
    "](x: X) =>\n    iftype X <: Any iso then let r = x.f(";
  const char* const from_outside =
    "](x: X) =>\n    iftype X <: Any ref then recover let r = x.f(";
  DO(check(narrowed + "I2 #any" + on_iso + "1, 2) end\n", NULL));
  DO(check(narrowed + "I2 #any" + from_outside + "1, 2); None end end\n",
    NULL));

  for(const char* type : {"(I1 #any & I2 #any)", "(I2 #any & I1 #any)"})
  {
    DO(check(narrowed + type + on_iso + "where a = 1, b = 2) end\n",
      disagree));
    DO(check(narrowed + type + from_outside +
      "where a = 1, b = 2); None end end\n", disagree));
  }

  // The result depends on a type argument that is inferred. It's a Note val
  // here, so I2's method can run.
  const named_arg_case_t inferred = {
    "fun box f[T: Any #any](t: T, a: U8, b: U8): Any tag",
    "fun ref f[T: Any #any](t: T, b: U8, a: U8): T",
    "(let r = x.f(n where a = 1, b = 2))", disagree};
  DO(check_both(inferred, "class val Note\n",
    "fun apply(x: ($A & $B), n: Note) => $C", "trn"));

  // The result depends on a type argument.
  struct { const char* typearg; const char* error; } typeargs[] =
    {{"U8", disagree}, {"Any ref", NULL}};

  for(auto& t : typeargs)
  {
    DO(check(std::string(
      "interface I1\n  fun one()\n"
      "  fun box f[T: Any #any](a: U8, b: U8): Any tag\n"
      "interface I2\n  fun two()\n"
      "  fun ref f[T: Any #any](b: U8, a: U8): T\n"
      "primitive P\n  fun apply(x: (I1 trn & I2 trn)) =>\n"
      "    let r = x.f[") + t.typearg + "](where a = 1, b = 2)\n", t.error));
  }
}

TEST_F(NamedArgsTest, TypeParameterThatIsNarrowedInTwoWays)
{
  // Inside X, a value of A can be a C1 or a C3. Inside Y, it can be a C1 or a
  // C2.
  const std::string src =
    "interface I\n  fun i()\n"
    "interface J\n  fun j()\n"
    "class C1\n  fun f(a: U8, b: U8) => None\n  fun i() => None\n"
    "  fun j() => None\n"
    "class C2\n  fun f(b: U8, a: U8) => None\n  fun j() => None\n"
    "class C3\n  fun f(a: U8, b: U8) => None\n  fun i() => None\n"
    "primitive P\n"
    "  fun apply[A: (C1 val | C2 val | C3 val), X: (A & I val),\n"
    "    Y: (A & J val), Z: ";
  const std::string call = "](z: Z) => z.f(where a = 1, b = 2)\n";

  DO(check(src + "X" + call, NULL));
  DO(check(src + "(X | (A & I val))" + call, NULL));
  DO(check(src + "Y" + call, disagree));
  DO(check(src + "(X | Y)" + call, disagree));
  DO(check(src + "(Y | X)" + call, disagree));
  DO(check(src + "((X | Y) & I val)" + call, NULL));
  DO(check(src + "((X | Y) & J val)" + call, disagree));
}

TEST_F(NamedArgsTest, TypeParameterWithTwoCapabilities)
{
  // A consumed A can run C1's method, and an A! can't.
  const std::string src =
    "class C1\n  fun ref f(a: U8, b: U8) => None\n"
    "class C2\n  fun tag f(b: U8, a: U8) => None\n"
    "class C3\n  fun tag f(b: U8, a: U8) => None\n"
    "primitive P\n"
    "  fun apply[A: (C1 iso | C2 tag), B: (A | C3 tag), D: ";
  const std::string call =
    "](x: D) =>\n    (consume x).f(where a = 1, b = 2)\n";

  DO(check(src + "(B! | A)" + call, disagree));
  DO(check(src + "(A | B!)" + call, disagree));
}

TEST_F(NamedArgsTest, UnionMemberThroughTwoViewpoints)
{
  // A C1 ref is a C1 val here, because of the inner viewpoint.
  DO(check("class C1\n  fun val f(a: U8, b: U8) => None\n"
    "class C2\n  fun tag f(b: U8, a: U8) => None\n"
    "primitive P\n"
    "  fun apply[A: (C1 ref | C2 tag)](x: box->val->A) =>\n"
    "    x.f(where a = 1, b = 2)\n", disagree));
}

TEST_F(NamedArgsTest, SignatureThatDependsOnTheOutermostTypeParameter)
{
  // `Either[X, Y] & Any box` merges `this` to `box` across `X val` and `Y ref`.
  const char* src =
    "interface Q[T: Any #any]\n  fun q(t: T)\n"
    "class Foo\n"
    "interface I1\n  fun f[T: Any #any](a: U8, b: U8)\n"
    "interface I2\n  fun f[T: Q[this->Foo ref] ref](b: U8, a: U8)\n"
    "type Either[M: I2 #read, N: I2 #read] is (M | N)\n"
    "primitive P\n"
    "  fun apply[A: (I1 #read & I2 #read), X: (A & Any val),\n"
    "    Y: (A & Any ref)](x: (Either[X, Y] & Any box)) =>\n"
    "    x.f[Q[Foo box] ref](where a = 1, b = 2)\n";

  // The other error is about a union in an intersection.
  DO(test_error(src, "expr"));
  bool found = false;

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
    found = found || (strstr(e->msg, disagree) != NULL);

  ASSERT_TRUE(found);
}

// A type parameter can't always be each member of a union in its constraint.
// The methods of a member that it can't be don't count.
TEST_F(NamedArgsTest, TypeParameterThatCannotBeAMemberOfItsConstraint)
{
  const std::string decls =
    "interface I1\n  fun f(a: U8, b: U8)\n  fun one()\n"
    "interface I2\n  fun f(b: U8, a: U8)\n  fun two()\n"
    "interface I3\n  fun f(a: U8, b: U8)\n  fun three()\n"
    "class C\n  fun f(a: U8, b: U8) => None\n  fun three() => None\n"
    "class D\n"
    "primitive P\n  fun apply";
  const std::string call = "x.f(where a = 1, b = 2)";

  struct { const char* constraint; const char* narrow; const char* error; }
    cases[] =
  {
    // The capability rules it out.
    {"((I1 ref & I2 ref) | I3 val)", "Any val", NULL},
    {"(I3 val | (I1 ref & I2 ref))", "Any val", NULL},
    {"((I1 ref | I3 val) & (I2 ref | I3 val))", "Any val", NULL},
    // It doesn't.
    {"((I1 ref & I2 ref) | I3 val)", "Any ref", disagree},
    {"((I1 val & I2 val) | I3 val)", "Any val", disagree},
    {"((I1 #read & I2 #read) | I3 val)", "Any val", disagree},
    // A C is neither an I1 nor an I2.
    {"((I1 val & I2 val) | C val)", "C val", NULL},
    // An I3 can also be an I1 and an I2.
    {"((I1 val & I2 val) | C val)", "I3 val", disagree},
    // It can't be any of them, so they all count.
    {"((I1 val & I2 val) | C val)", "D val", disagree}
  };

  for(auto& c : cases)
  {
    const std::string constraint(c.constraint);
    const std::string narrow = std::string("A <: ") + c.narrow;

    DO(check(decls + "[A: " + constraint + "](x: A) =>\n    iftype " + narrow +
      " then " + call + " end\n", c.error));
    DO(check(decls + "[A: " + constraint + "](x: A) => None\n  fun apply[A: " +
      constraint + "](x: A) iftype " + narrow + " => " + call + "\n",
      c.error));
    DO(check(decls + "[B: " + constraint + ", A: B](x: A) =>\n    iftype " +
      narrow + " then " + call + " end\n", c.error));

    // Without the iftype, or in its else branch, nothing narrows it.
    DO(check(decls + "[A: " + constraint + "](x: A) => " + call + "\n",
      disagree));
    DO(check(decls + "[A: " + constraint + "](x: A) =>\n    iftype " + narrow +
      " then None else " + call + " end\n", disagree));
  }

  // The rest of the constraint rules out E without an iftype, because an E
  // isn't an I3. An I2 can be one.
  const std::string e =
    "class E\n  fun f(b: U8, a: U8) => None\n" + decls;
  DO(check(e + "[A: ((I1 val | E val) & I3 val)](x: A) => " + call + "\n",
    NULL));
  DO(check(e + "[A: ((I1 val | I2 val) & I3 val)](x: A) => " + call + "\n",
    disagree));

  // `B!` is never a trn, but B can be one.
  DO(check(
    "interface I1\n  fun box f(a: U8, b: U8)\n  fun one()\n"
    "interface I2\n  fun box f(b: U8, a: U8)\n  fun two()\n"
    "interface I3\n  fun box f(a: U8, b: U8)\n  fun three()\n"
    "primitive P\n"
    "  fun apply[B: ((I1 trn & I2 trn) | I3 val), A: B!](x: A) =>\n"
    "    x.f(where a = 1, b = 2)\n", disagree));
}

// The first name is fine once the arguments have types: only I2 disagrees, and
// `n` rules out its method. The second one isn't.
TEST_F(NamedArgsTest, EveryDisputedNameIsDecided)
{
  for(const char* type : {"(I1 trn & I2 trn & I3 trn)",
    "(I1 trn & I3 trn & I2 trn)"})
  {
    DO(check(std::string(
      "class Note\n"
      "interface I1\n  fun box f(a: U8, b: U8, c: U8, n: Note box)\n"
      "interface I2\n  fun ref f(b: U8, a: U8, c: U8, n: Note box)\n"
      "interface I3\n  fun box f(a: U8, c: U8, b: U8, n: Note box)\n"
      "primitive P\n  fun apply(x: ") + type + ", n: Note ref) =>\n"
      "    x.f(where a = 1, b = 2, c = 3, n = n)\n",
      "can't pass 'b' by name"));

    errormsg_t* note = errors_get_first(opt.check.errors)->frame;
    ASSERT_NE((void*)NULL, note);
    ASSERT_STREQ("parameter 2 is 'c' here", note->msg);
    ASSERT_EQ((void*)NULL, note->frame);
  }
}

// An iso^ stays unique in a partial application, so the arguments that it binds
// can rule out I2's method.
TEST_F(NamedArgsTest, ArgumentsOfAPartialApplicationRuleOutRecovery)
{
  const named_arg_case_t cases[] =
  {
    {"fun tag f(n: Note box, a: U8, b: U8)",
      "fun ref f(n: Note box, b: U8, a: U8)",
      "(let p = make()~f(n); p(where a = 1, b = 2))", NULL},
    {"fun tag f(n: Note box, a: U8, b: U8)",
      "fun ref f(n: Note box, b: U8, a: U8)",
      "(let p = make()~f(v); p(where a = 1, b = 2))", not_by_name},
    {"fun tag f(a: U8, b: U8, n: Note box)",
      "fun ref f(b: U8, a: U8, n: Note box)",
      "(let p = make()~f(where n = n); p(where a = 1, b = 2))", NULL},
    {"fun tag f(a: U8, b: U8, n: Note box)",
      "fun ref f(b: U8, a: U8, n: Note box)",
      "(let p = make()~f(where n = v); p(where a = 1, b = 2))", not_by_name}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c, "class Note\n",
      "fun make(): ($A & $B) => make()\n"
      "  fun apply(n: Note ref, v: Note val) => $C", "iso^"));
}

// In one order of the members, the method that the call resolves to has no `c`,
// or has `c` where the positional argument is. The error is still about `b`,
// because the methods don't agree on it.
TEST_F(NamedArgsTest, DisputedNameComesBeforeALaterName)
{
  const named_arg_case_t cases[] =
  {
    {"fun f(a: U8, b: U8)", "fun f(b: U8, c: U8)", "x.f(where b = 1, c = 2)",
      "can't pass 'b' by name"},
    {"fun f(a: U8, b: U8, c: U8)", "fun f(c: U8, a: U8, b: U8)",
      "x.f(1 where b = 1, c = 2)", "can't pass 'b' by name"}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c, "", "fun apply(x: ($A & $B)) => $C", "val"));

  // No method has `d`.
  const named_arg_case_t unknown = {"fun f(a: U8, b: U8)",
    "fun f(b: U8, a: U8)", "x.f(where a = 1, d = 2)", disagree};
  DO(check_both(unknown, "", "fun apply(x: ($A & $B)) => $C", "val"));
}

// A name that the methods don't agree on is reported before an argument that
// has the wrong type, but after a type argument that isn't valid.
TEST_F(NamedArgsTest, DisputedNamesComeBeforeOtherErrors)
{
  const named_arg_case_t cases[] =
  {
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)",
      "x.f(where a = None, b = 2)", disagree},
    {"fun f(a: U8, b: U8, c: U8)", "fun f(b: U8, a: U8, c: U8)",
      "x.f(where a = 1, b = 2)", disagree},
    {"fun f[T: U8](t: T, a: U8, b: U8)", "fun f[T: U8](t: T, b: U8, a: U8)",
      "x.f(None where a = 1, b = 2)",
      "type argument is outside its constraint"}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c, "", "fun apply(x: ($A & $B)) => $C", "val"));
}

// `((A | B) & C)` is `((A & C) | (B & C))`, so each member of the union counts
// even when the call can't use the whole union.
TEST_F(NamedArgsTest, UnionMembersInAnIntersectionCountSeparately)
{
  const char* decls =
    "interface N\n  fun n()\n"
    "interface Other\n  fun f(a: U8, b: U8): String\n  fun other()\n"
    "interface OnlyU8\n  fun f[T: U8](a: U8, b: U8)\n  fun only_u8()\n";
  const named_arg_case_t swapped = {"fun f(a: U8, b: U8): U8",
    "fun f(b: U8, a: U8): U8", "x.f(where a = 1, b = 2)", disagree};
  const named_arg_case_t same = {"fun f(a: U8, b: U8): U8",
    "fun f(a: U8, b: U8): U8", "x.f(where a = 1, b = 2)", NULL};
  const char* funs[] =
  {
    // N doesn't have the method.
    "fun apply[X: (($A | N val) & $B)](x: X) => $C",
    "fun apply[X: ($A & (N val | $B))](x: X) => $C",
    "fun apply[X: ($A | N val)](x: X) => iftype X <: $B then $C end",
    "fun apply[X: $A](x: X) => iftype X <: ($B | N val) then $C end",
    "fun apply[X: (N val & ($A | $B))](x: X) => $C",
    // No one signature fits both members of the union.
    "fun apply[X: (($A | Other val) & $B)](x: X) => $C"
  };

  for(const char* fun : funs)
  {
    DO(check_both(swapped, decls, fun, "val"));
    DO(check_both(same, decls, fun, "val"));
  }

  named_arg_case_t partial = swapped;
  partial.call = "(let p = x~f(); p(where a = 1, b = 2))";
  partial.error = not_by_name;
  DO(check_both(partial, decls, funs[0], "val"));

  // OnlyU8 rejects the type argument, but the other member accepts it.
  const named_arg_case_t typearg = {"fun f[T: Any val](a: U8, b: U8)",
    "fun f[T: Any val](b: U8, a: U8)", "x.f[U16](where a = 1, b = 2)",
    disagree};
  DO(check_both(typearg, decls,
    "fun apply[X: (($A | OnlyU8 val) & $B)](x: X) => $C", "val"));

  // Only the member that rejects the type argument has other names.
  DO(check(std::string(decls) +
    "interface I1\n  fun f[T: Any val](b: U8, a: U8)\n  fun one()\n"
    "interface I2\n  fun f[T: Any val](b: U8, a: U8)\n  fun two()\n"
    "primitive P\n"
    "  fun apply[X: (I1 val & (I2 val | OnlyU8 val))](x: X) =>\n"
    "    x.f[U16](where a = 1, b = 2)\n", NULL));

  // A[U8]'s specialization is the method that runs, and it has other names.
  DO(check(
    "class val A[T: Any val]\n"
    "  fun f(a: U8, b: U8): (U8 | None) => a\n"
    "  fun f(b: U8, a: U8): U8 iftype T <: U8 => b\n"
    "class val B\n  fun f(a: U8, b: U8) => None\n"
    "interface I\n  fun f(a: U8, b: U8): (U8 | None)\n"
    "primitive P\n"
    "  fun apply[X: ((A[U8] | B) & I val)](x: X) =>\n"
    "    x.f(where a = 1, b = 2)\n", disagree));

  // The same when the other member of the union has no such method.
  DO(check(
    "class val A[T: Any val]\n"
    "  fun f(a: U8, b: U8): (U8 | None) => a\n"
    "  fun f(b: U8, a: U8): U8 iftype T <: U8 => b\n"
    "interface I\n  fun f(a: U8, b: U8): (U8 | None)\n"
    "interface N\n  fun n()\n"
    "primitive P\n"
    "  fun apply[X: ((A[U8] | N val) & I val)](x: X) =>\n"
    "    x.f(where a = 1, b = 2)\n", disagree));
}

// Each member of a union is called on with the capability that it has at the
// call, not the one that the union was written with.
TEST_F(NamedArgsTest, UnionMemberHasTheCapabilityOfTheReceiver)
{
  const char* decls = "class D\n  fun f(a: U8, b: U8) => None\n"
    "class E\n  fun val f(a: U8, b: U8) => None\n";
  const char* call = "(consume x).f(where a = 1, b = 2)";
  const named_arg_case_t val_methods = {"fun val f(a: U8, b: U8)",
    "fun val f(b: U8, a: U8)", call, disagree};

  // The union is ref, but the call is on val.
  DO(check_both(val_methods, decls,
    "fun apply[X: Con val](x: X->(($A & $B) | E ref)) => $C", "ref"));

  // The arrow on I3 doesn't apply to the members next to it.
  DO(check_both(val_methods, std::string(decls) +
    "interface I3\n  fun val f(a: U8, b: U8)\n  fun three()\n",
    "fun apply[X: Con box](x: ((X->I3 val & $A & $B) | E val)) => $C",
    "val"));

  // The constraint is iso, but the call is on iso^. D stops the whole receiver
  // from being iso.
  const named_arg_case_t iso_method = {"fun tag f(a: U8, b: U8)",
    "fun iso f(b: U8, a: U8)", call, disagree};
  const char* tag_d = "class D\n  fun tag f(a: U8, b: U8) => None\n";
  DO(check_both(iso_method, tag_d,
    "fun apply[X: (($A & $B) | D tag)](x: X) => $C", "iso"));
  DO(check_both(iso_method, tag_d,
    "fun apply[Y: (($A & $B) | D tag), X: Y](x: X) => $C", "iso"));

  DO(check_both(val_methods, decls,
    "fun apply[X: (($A & $B) | E iso)](x: X) => $C", "iso"));

  // The union's first member is val, but the whole union isn't.
  const named_arg_case_t val_method = {"fun f(a: U8, b: U8)",
    "fun val f(b: U8, a: U8)", call, disagree};
  DO(check_both(val_method, decls,
    "fun apply(x: (($A & $B) | D ref)) => $C", "val"));

  // The union's members are #read, but I3 makes the intersection around them
  // val, because an I3 is an I1. D stops the whole receiver from being val.
  const std::string i3 =
    "interface I3\n  fun one()\n  fun val f(a: U8, b: U8)\n";
  const char* box_d = "class D\n  fun box f(a: U8, b: U8) => None\n";
  DO(check_both(val_methods, i3,
    "fun apply[X: (I3 val & ($A | $B))](x: X) => $C", "#read"));
  const named_arg_case_t one_val_method = {"fun box f(a: U8, b: U8)",
    "fun val f(b: U8, a: U8)", call, disagree};
  const std::string box_i3 =
    "interface I3\n  fun one()\n  fun box f(a: U8, b: U8)\n";
  DO(check_both(one_val_method, box_i3 + box_d,
    "fun apply[X: ((I3 val & ($A | $B)) | D box)](x: X) => $C", "#read"));
  DO(check_both(one_val_method, box_i3 + box_d,
    "fun apply[X: (I3 val & ($A | $B))](x: (X | D box)) => $C", "#read"));
}

// D's result is only a Foo ref when `this` is ref, as it is in the constraint
// but not at the call.
TEST_F(NamedArgsTest, UnionWithAResultThatDependsOnThis)
{
  const std::string prelude =
    "class Foo\n"
    "interface I1\n  fun f(a: U8, b: U8): Foo ref\n  fun one()\n"
    "interface I3\n  fun f(a: U8, b: U8): Foo ref\n  fun three()\n"
    "interface D\n  fun f(b: U8, a: (U8 | None)): this->Foo\n";
  const char* constraints[] =
  {
    "(I1 ref | D ref)",
    "(D ref | I1 ref)",
    "((I1 ref | D ref) & I3 ref)",
    "(I3 ref & (I1 ref | D ref))"
  };

  for(auto c : constraints)
  {
    const std::string type = prelude + "class C[A: " + c + "]\n"
      "  var z: A\n  new create(z': A) => z = z'\n  fun g() => ";

    DO(check(type + "z.f(where a = 1, b = 2)\n", disagree));
    DO(check(type + "let p = z~f(); p(where a = 1, b = 2)\n", not_by_name));
    DO(check(type + "z.f(1, 2)\n", NULL));
  }
}

// The lambda calls the method on an alias of the receiver, which can't run
// every method that a direct call can.
TEST_F(NamedArgsTest, PartialApplicationCallsAnAliasOfTheReceiver)
{
  struct { const char* cap; const char* receiver; const char* runs; } cases[] =
  {
    {"iso", "(consume x)", "ref box tag"},
    {"trn", "(consume x)", "ref box tag"},
    {"iso", "x", "tag"},
    {"trn", "x", "box tag"},
    {"val", "x", "val box tag"}
  };

  for(auto& c : cases)
  {
    for(std::string cap : {"iso", "trn", "ref", "val", "box", "tag"})
    {
      bool runs = (std::string(c.runs) + " ").find(cap + " ") !=
        std::string::npos;
      std::string other = "fun " + cap + " f(b: U8, a: U8)";
      std::string bound = std::string(c.receiver) + "~f(where a = 1)";
      std::string unbound = "(let p = " + std::string(c.receiver) +
        "~f(); p(where a = 1, b = 2))";

      for(int order = 0; order < 2; order++)
      {
        std::string members = order ?
          std::string("I1 ") + c.cap + " & I2 " + c.cap :
          std::string("I2 ") + c.cap + " & I1 " + c.cap;
        std::string head = "interface I1\n  fun one()\n"
          "  fun tag f(a: U8, b: U8)\n"
          "interface I2\n  fun two()\n  " + other + "\n"
          "primitive P\n  fun apply(x: (" + members + ")) => ";

        DO(check(head + bound + "\n", runs ? disagree : NULL));
        DO(check(head + unbound + "\n", runs ? not_by_name : NULL));
      }
    }
  }
}

TEST_F(NamedArgsTest, UnionMemberThatTheReceiverCannotCallDoesNotCount)
{
  // The union is written with ref or trn members, but the call is on box, so it
  // can't run I2's method.
  const std::string prelude =
    "interface I1\n  fun box f(a: U8, b: U8)\n  fun box one()\n"
    "interface I2\n  fun ref f(b: U8, a: U8)\n  fun box two()\n"
    "class D\n  fun box f(a: U8, b: U8) => None\n";
  const char* cases[] =
  {
    "class C[A: ((I1 ref & I2 ref) | D ref)]\n"
    "  var z: A\n"
    "  new create(z': A) => z = z'\n"
    "  fun g() => z.f(where a = 1, b = 2)\n",

    "class C[A: ((I1 ref & I2 ref) | D ref)]\n"
    "  var z: A\n"
    "  new create(z': A) => z = z'\n"
    "  fun g() => let p = z~f(); p(where a = 1, b = 2)\n",

    "primitive P\n"
    "  fun apply[X: Con #read](x: X->((I1 ref & I2 ref) | D ref)) =>\n"
    "    x.f(where a = 1, b = 2)\n",

    "primitive P\n"
    "  fun apply[X: Con box](x: X->((I1 ref & I2 ref) | D ref)) =>\n"
    "    x.f(where a = 1, b = 2)\n",

    "primitive P\n"
    "  fun apply[X: ((I1 trn & I2 trn) | D trn)](x: X) =>\n"
    "    let y = x\n"
    "    y.f(where a = 1, b = 2)\n"
  };

  for(std::string c : cases)
  {
    DO(check(prelude + c, NULL));

    c.replace(c.find("(I1"), 3, "(I2");
    c.replace(c.find("& I2"), 4, "& I1");
    DO(check(prelude + c, NULL));
  }

  // X^ alone could run I2's method as iso^, but box->X^ can't.
  DO(check("interface I1\n  fun tag f(a: U8, b: U8)\n  fun one()\n"
    "interface I2\n  fun ref f(b: U8, a: U8)\n  fun two()\n"
    "class D\n  fun tag f(a: U8, b: U8) => None\n"
    "primitive P\n"
    "  fun apply[X: ((I1 iso & I2 iso) | D iso)](x: box->X^) =>\n"
    "    x.f(where a = 1, b = 2)\n", NULL));

  // I2 isn't in the union before it, so D's capability doesn't let it run.
  DO(check(prelude + "primitive P\n"
    "  fun apply[X: ((I1 box | D ref) & I2 box)](x: X) =>\n"
    "    x.f(where a = 1, b = 2)\n", NULL));
}

TEST_F(NamedArgsTest, UnionWithAnIntersectionTheReceiverCanCallPartOf)
{
  // The ref receiver can't call the method of A, and that method has another
  // signature than D's.
  const char* types =
    "interface A\n  fun val f(x: U8)\n  fun one()\n"
    "interface B\n  fun ref f(x: String)\n  fun two()\n"
    "class D\n  fun box f(x: String) => None\n"
    "class E\n  fun box f(y: String) => None\n"
    "primitive P\n  fun apply(x: ";

  const char* unions[] =
  {
    "((A ref & B ref) | $D ref)",
    "((B ref & A ref) | $D ref)",
    "($D ref | (A ref & B ref))",
    "($D ref | (B ref & A ref))"
  };

  for(std::string type : unions)
  {
    size_t name = type.find("$D");
    std::string same = std::string(type).replace(name, 2, "D");
    std::string other = std::string(type).replace(name, 2, "E");
    DO(check(types + same + ") => x.f(where x = \"a\")\n", NULL));
    DO(check(types + same + ") => x~f(\"a\")()\n", NULL));
    DO(check(types + other + ") => x.f(\"a\")\n", NULL));
    // The parameter names of B and E differ.
    DO(check(types + other + ") => x~f(\"a\")()\n", NULL));
    DO(check(types + other + ") => x.f(where x = \"a\")\n", disagree));
  }
}

// An iftype branch makes the receiver an intersection.
TEST_F(NamedArgsTest, IftypeMembersMustAgree)
{
  const std::string prelude =
    "trait val Shape\n  fun scale(by: U8)\n"
    "class val Circle is Shape\n  fun scale(factor: U8) => None\n"
    "class val Square is Shape\n  fun scale(by: U8) => None\n"
    "primitive P\n  fun apply[A: Shape](x: A) =>\n    iftype A <: ";

  DO(check(prelude + "Circle then x.scale(where by = 2) end\n", disagree));
  DO(check(prelude + "Circle then x.scale(2) end\n", NULL));
  DO(check(prelude + "Square then x.scale(where by = 2) end\n", NULL));
}

// The parameters of a lambda type have names that a call can't use.
TEST_F(NamedArgsTest, LambdaTypeMemberHasNoNames)
{
  const std::string prelude =
    "interface I\n  fun apply(a: U8, b: U8)\n  fun one()\n"
    "primitive P\n  fun apply(x: ";

  DO(check(prelude + "(I val & {(U8, U8)} val)) => x(where a = 1, b = 2)\n",
    disagree));

  errormsg_t* note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_STREQ("parameter 1 has no name that a call can use here", note->msg);
  ASSERT_EQ((void*)NULL, note->frame);

  // The error still uses the name that tools show for the parameter.
  DO(check(prelude + "({(U8, U8)} val & I val)) =>\n"
    "    let p = x~apply()\n    p(where p1 = 1, p2 = 2)\n",
    "'p1' can't be passed by name to this method"));
}

// A call that passes an argument by name resolves to the same signature as one
// that passes it by position.
TEST_F(NamedArgsTest, NameDoesNotChangeTheSignature)
{
  const char* src =
    "class val A[T: Any val]\n"
    "  fun f(p: U8, b: U8): (U8 | None) => p\n"
    "  fun f(q: U8, b: U8): U8 iftype T <: U8 => q\n"
    "class val B\n"
    "  fun f(p: U8, b: U8): U8 => p\n"
    "primitive P\n"
    "  fun position(x: (A[U8] | B)): U8 => x.f(1, 2)\n"
    "  fun name(x: (A[U8] | B)): U8 => x.f(1 where b = 2)\n";

  DO(check(src, NULL));
}

TEST_F(NamedArgsTest, MethodWithFewerParameters)
{
  // The name is past the end of I2's parameters, or in another position there.
  const char* fun = "fun apply(x: ($A & $B)) => $C";
  const char* i1 = "fun f(a: U8, b: U8 = 0)";
  const named_arg_case_t cases[] =
  {
    {i1, "fun f(b: U8)", "x.f(1 where b = 2)", disagree},
    {i1, "fun f(b: U8)", "(let p = x~f(); p(1 where b = 2))", not_by_name},
    {i1, "fun f(a: U8)", "x.f(1 where b = 2)", NULL},
    {i1, "fun f(a: U8)", "(let p = x~f(); p(1 where b = 2))", NULL}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c, "", fun, "val"));
}

TEST_F(NamedArgsTest, CountsThatHaveToAgree)
{
  // A default type argument doesn't make up for a missing type parameter, and
  // a default argument doesn't make up for a missing parameter of a bare
  // function.
  const char* fun = "fun apply(x: ($A & $B)) => $C";
  const named_arg_case_t cases[] =
  {
    {"fun f(a: U8)", "fun f[T: Any val = U8](a: U8)", "x.f(1)", other_count},
    {"fun f[T: Any val](a: T)", "fun f[T: Any val, U: Any val = U8](a: T)",
      "x.f(None)", other_count},
    {"fun @f(a: U8, b: U8 = 0)", "fun @f(a: U8)", "x.f(1)", other_count},
    {"fun @f(a: U8, b: U8)", "fun @f(a: U8)", "x~f()", other_count}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c, "", fun, "val"));

  // The receiver can only call one of them.
  const named_arg_case_t callable = {"fun f(a: U8)",
    "fun ref f[T: Any val](a: U8)", "x.f(1)", NULL};
  DO(check_both(callable, "", fun, "val"));

  // There's one error when the intersection is in a union.
  const char* src = "interface I1\n  fun f(a: U8)\n"
    "interface I2\n  fun f[T: Any val](a: U8)\n"
    "interface I3\n  fun f(a: U8)\n  fun three()\n"
    "primitive P\n  fun apply(x: ((I1 val & I2 val) | I3 val)) => x.f(1)\n";
  const char* errs[] = {other_count, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(NamedArgsTest, EveryDisagreeingMemberIsShown)
{
  const char* src =
    "interface I1\n  fun f(a: U8, b: U8)\n"
    "interface I2\n  fun f(b: U8, a: U8)\n"
    "interface I3\n  fun f(c: U8, d: U8)\n"
    "interface I4\n  fun ref f(e: U8, g: U8)\n"
    "interface I5\n  fun f(h: U8, i: U8)\n"
    "primitive P\n"
    "  fun apply(x: (I1 val & I2 val & I3 val & I4 val & I5 val)) =>\n"
    "    x.f(1 where b = 2)\n";

  DO(check(src, disagree));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_STREQ("can't pass 'b' by name, the 'f' methods of "
    "(I1 val & I2 val & I3 val & I4 val & I5 val) don't agree on which "
    "parameter has that name", e->msg);
  ASSERT_EQ((size_t)13, e->line);
  ASSERT_EQ((size_t)17, e->pos);

  errormsg_t* note = e->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_EQ((size_t)4, note->line);
  ASSERT_STREQ("'b' is parameter 1 here, not parameter 2", note->msg);
  note = note->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_EQ((size_t)6, note->line);
  ASSERT_STREQ("parameter 2 is 'd' here", note->msg);

  // In the same column as the note before it.
  note = note->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_EQ((size_t)10, note->line);
  ASSERT_STREQ("parameter 2 is 'i' here", note->msg);
  ASSERT_EQ((void*)NULL, note->frame);
}

// The parameters are at the same line and column of different files.
TEST_F(NamedArgsTest, ParametersInDifferentFilesAreBothShown)
{
  add_module("q", "interface I\n  fun f(b: U8, a: U8)\n");
  add_module("r", "interface I\n  fun f(c: U8, d: U8)\n");

  const char* src =
    "use q = \"q\"\n"
    "use r = \"r\"\n"
    "interface I\n  fun f(a: U8, b: U8)\n"
    "primitive P\n"
    "  fun apply(x: (I val & q.I val & r.I val)) => x.f(where a = 1, b = 2)\n";

  DO(test_error(src, "expr"));

  errormsg_t* note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_STREQ("parameter 1 is 'b' here", note->msg);
  note = note->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_STREQ("parameter 1 is 'c' here", note->msg);
  ASSERT_EQ((void*)NULL, note->frame);
}

TEST_F(NamedArgsTest, InheritedParameterIsShownOnce)
{
  const char* src =
    "trait Base\n  fun f(b: U8, a: U8)\n"
    "trait T1 is Base\n"
    "trait T2 is Base\n"
    "trait T3\n  fun f(a: U8, b: U8)\n"
    "primitive P\n"
    "  fun apply(x: (T3 val & T1 val & T2 val)) => x.f(where a = 1, b = 2)\n";

  DO(check(src, disagree));

  errormsg_t* note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_EQ((size_t)2, note->line);
  ASSERT_EQ((void*)NULL, note->frame);
}

// The union uses A's default method, because no one signature fits A's
// specialization and B's method. The specialization's names don't count.
TEST_F(NamedArgsTest, UnionUsingADefaultMethodShowsOnlyItsNames)
{
  const char* src =
    "class val A[T: Any val]\n"
    "  fun f(a: U8, b: U8): (U8 | None) => a\n"
    "  fun f(c: U8, d: U8): U8 iftype T <: U8 => c\n"
    "class val B\n"
    "  fun f(b: U8, a: U8) => None\n"
    "primitive P\n"
    "  fun apply(x: (B | A[U8])) => x.f(1 where b = 2)\n";

  DO(check(src, disagree));

  errormsg_t* note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_EQ((void*)NULL, note->frame);
}
