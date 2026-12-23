#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

#include "util.h"


static const char* const disagree = "don't agree on which parameter has that "
  "name";
static const char* const not_by_name = "can't be passed by name to this "
  "method";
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
  // TODO(#8246): expect one error for both orders. A call takes its names from
  // one member, and which one depends on their order, so the error can also be
  // that there is no such parameter.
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
      bool first_has_it = (order == 0) == (name[0] == 'b');
      DO(check(src, first_has_it ? disagree : "not a parameter name"));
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

TEST_F(NamedArgsTest, AliasWithAliasedTypeArgumentReplacesATypeLikeItsMember)
{
  // Al[A] counts as one type, because its members can't be compared without
  // losing the capability of A. I2 is a strict subtype of it. The members of
  // Al[U8] can be compared.
  const char* prelude =
    "interface val I1\n  fun f(a: U8, b: U8): U8\n"
    "interface val I2\n  fun f(b: U8, a: U8): U8\n"
    "class val Box[X: Any #any]\n  fun f(a: U8, b: U8): (U8 | None) => a\n"
    "type Al[X: Any #any] is (I1 | Box[X!])\n"
    "primitive P\n";
  const char* call = " =>\n    x.f(where a = 7, b = 9)\n";
  std::string generic = std::string(prelude) + "  fun apply[A: Any #any](x: ";
  std::string plain = std::string(prelude) + "  fun apply(x: ";

  DO(check(generic + "(Al[A] | I2))" + call, NULL));
  DO(check(generic + "(I2 | Al[A]))" + call, NULL));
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

  // TODO(#8246): check both orders. A call takes the first member's method even
  // when that rejects the type arguments.
  const char* src =
    "interface I1\n  fun f[T: Any val](a: U8, b: U8)\n"
    "interface I2\n  fun f[T: Any iso](b: U8, a: U8)\n"
    "primitive P\n"
    "  fun apply(x: (I1 val & I2 val)) => x.f[None](where a = 1, b = 2)\n";

  DO(check(src, NULL));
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

// A member that rejects a type argument still counts when the program doesn't
// write that type argument.
TEST_F(NamedArgsTest, OnlyWrittenTypeArgumentsRuleOutAMember)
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
      "x.f(where a = 1, b = 2)", disagree},
    {"fun f[T: IA = CA](a: U8, b: U8)", "fun f[T: IB = CB](a: U8, b: U8)",
      "x.f(where a = 1, b = 2)", NULL},
    {"fun f[T: IA = CA](a: U8, b: U8)", "fun f[T: IB = CB](b: U8, a: U8)",
      "(let p = x~f(); p(where a = 1, b = 2))", not_by_name},
    {"new val create[T: IA = CA](a: U8, b: U8)",
      "new val create[T: IB = CB](b: U8, a: U8)", NULL, disagree},
    // The written type argument fits both members.
    {"fun f[S: Any val, T: IA = CA](a: U8, b: U8)",
      "fun f[S: Any val, T: IB = CB](b: U8, a: U8)",
      "x.f[U8](where a = 1, b = 2)", disagree},
    // A member can have more defaults to fill than the other.
    {"fun f[S: Any val](a: U8, b: U8)",
      "fun f[S: Any val, T: IB = CB](b: U8, a: U8)",
      "x.f[U8](where a = 1, b = 2)", disagree}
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

  // The partial application infers a type argument that fits only I1.
  DO(check(std::string(decls) +
    "interface I1\n  fun f[T: IA](t: T, a: U8, b: U8)\n"
    "interface I2\n  fun f[T: IB](t: T, b: U8, a: U8)\n"
    "primitive P\n"
    "  fun apply(x: (I1 val & I2 val)) =>\n"
    "    let p = x~f(CA)\n"
    "    p(where a = 1, b = 2)\n", not_by_name));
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

  // One signature fits both members of the union, but only with A's default.
  DO(check(
    "class val A[T: Any val]\n"
    "  fun f(a: U8, b: U8): (U8 | None) => a\n"
    "  fun f(b: U8, a: U8): U8 iftype T <: U8 => b\n"
    "class val B\n  fun f(a: U8, b: U8) => None\n"
    "interface I\n  fun f(a: U8, b: U8): (U8 | None)\n"
    "primitive P\n"
    "  fun apply[X: ((A[U8] | B) & I val)](x: X) =>\n"
    "    x.f(where a = 1, b = 2)\n", NULL));

  // No signature does, so A's specialization counts instead.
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

TEST_F(NamedArgsTest, MembersCountBeforeTypeArgumentsAreInferred)
{
  // I3's method isn't generic, so it accepts a call without type arguments. The
  // others still count.
  const named_arg_case_t c = {"fun f[T: Any val](a: T, b: T)",
    "fun f[T: Any val](b: T, a: T)", "x.f(where a = U8(1), b = U8(2))",
    disagree};

  DO(check_both(c, "interface I3\n  fun f(a: U8, b: U8)\n",
    "fun apply(x: ($A & $B & I3 val)) => $C", "val"));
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
    "fun apply[X: Any val](x: X->(($A & $B) | E ref)) => $C", "ref"));

  // The arrow on I3 doesn't apply to the members next to it.
  DO(check_both(val_methods, std::string(decls) +
    "interface I3\n  fun val f(a: U8, b: U8)\n  fun three()\n",
    "fun apply[X: Any box](x: ((X->I3 val & $A & $B) | E val)) => $C",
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

  // The union's members are box, but I3 makes the intersection around them val,
  // because an I3 is an I1. D stops the whole receiver from being val.
  const std::string i3 =
    "interface I3\n  fun one()\n  fun val f(a: U8, b: U8)\n";
  const char* box_d = "class D\n  fun box f(a: U8, b: U8) => None\n";
  DO(check_both(val_methods, i3,
    "fun apply[X: (I3 val & ($A | $B))](x: X) => $C", "box"));
  const named_arg_case_t one_val_method = {"fun box f(a: U8, b: U8)",
    "fun val f(b: U8, a: U8)", call, disagree};
  const std::string box_i3 =
    "interface I3\n  fun one()\n  fun box f(a: U8, b: U8)\n";
  DO(check_both(one_val_method, box_i3 + box_d,
    "fun apply[X: ((I3 val & ($A | $B)) | D box)](x: X) => $C", "box"));
  DO(check_both(one_val_method, box_i3 + box_d,
    "fun apply[X: (I3 val & ($A | $B))](x: (X | D box)) => $C", "box"));
}

// D's result is only a Foo ref when `this` is ref, as it is in the constraint
// but not at the call.
TEST_F(NamedArgsTest, UnionWithAResultThatDependsOnThis)
{
  const std::string prelude =
    "class Foo\n"
    "interface I1\n  fun f(a: U8, b: U8): Foo ref\n  fun one()\n"
    "interface I3\n  fun f(a: U8, b: U8): Foo ref\n  fun three()\n"
    "class D\n  let foo: Foo = Foo\n"
    "  fun f(b: U8, a: (U8 | None)): this->Foo => foo\n";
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
    "  fun apply[X: Any #read](x: X->((I1 ref & I2 ref) | D ref)) =>\n"
    "    x.f(where a = 1, b = 2)\n",

    "primitive P\n"
    "  fun apply[X: Any box](x: X->((I1 ref & I2 ref) | D ref)) =>\n"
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
  const char* prelude = "interface I1\n  fun f(a: U8, b: U8 = 0)\n";
  const char* apply = "primitive P\n"
    "  fun apply(x: (I1 val & I2 val)) => x.f(1 where b = 2)\n";

  DO(check(std::string(prelude) + "interface I2\n  fun f(a: U8)\n" + apply,
    NULL));
  DO(check(std::string(prelude) + "interface I2\n  fun f(b: U8)\n" + apply,
    disagree));

  const char* partial = "primitive P\n"
    "  fun apply(x: (I1 val & I2 val)) =>\n"
    "    let p = x~f()\n    p(1 where b = 2)\n";
  DO(check(std::string(prelude) + "interface I2\n  fun f(a: U8)\n" + partial,
    NULL));
  DO(check(std::string(prelude) + "interface I2\n  fun f(b: U8)\n" + partial,
    not_by_name));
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
