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
}

TEST_F(NamedArgsTest, InferredTypeArgumentRulesOutAMember)
{
  const std::string decls =
    "interface val IA\n  fun ia()\n"
    "interface val IB\n  fun ib()\n"
    "primitive CA is IA\n  fun ia() => None\n"
    "primitive CB is IB\n  fun ib() => None\n"
    "primitive CAB is (IA & IB)\n  fun ia() => None\n  fun ib() => None\n";
  const std::string generic = decls +
    "interface I1\n  fun f[T: IA](t: T, a: U8, b: U8)\n"
    "interface I2\n  fun f[T: IB](t: T, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val)) =>\n    ";

  // TODO(#8246): check both orders. A call takes the first member's method even
  // when that rejects the type arguments.
  DO(check(generic + "x.f(CA where a = 1, b = 2)\n", NULL));
  DO(check(generic + "x.f(CA where b = 1, a = 2)\n", NULL));
  DO(check(generic + "x.f(where t = CA, a = 1, b = 2)\n", NULL));
  DO(check(generic + "x.>f(CA where a = 1, b = 2)\n", NULL));
  DO(check(generic + "x~f(CA where a = 1)\n", NULL));
  DO(check(generic + "let p = x~f(CA); p(where a = 1, b = 2)\n", NULL));

  // The type argument fits both.
  const char* m1 = "fun f[T: IA](t: T, a: U8, b: U8)";
  const char* m2 = "fun f[T: IB](t: T, b: U8, a: U8)";
  const named_arg_case_t both[] =
  {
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

  // Nothing gives T a type argument, so I2's method can't run. In the other
  // order, the call resolves to it, and that's an error.
  DO(check("interface I1\n  fun f(a: U8, b: U8)\n"
    "interface I2\n  fun f[T: Any val](b: U8, a: U8)\n"
    "primitive P\n"
    "  fun apply(x: (I1 val & I2 val)) => x.f(where a = 1, b = 2)\n", NULL));

  // The same for U.
  DO(check(
    "interface I1\n  fun one()\n  fun f[T: Any val](t: T, a: U8, b: U8)\n"
    "interface I2\n  fun two()\n"
    "  fun f[T: Any val, U: Any val](t: T, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 & I2)) =>\n"
    "    x.f(None where a = 1, b = 2)\n", NULL));

  // Inference uses only `t`. The receiver can't call I3's method.
  DO(check(decls +
    "interface I1\n  fun f[T: IA](t: T, a: U8, b: U8)\n"
    "interface I2\n"
    "  fun f[T: IB](t: T, b: U8, a: U8, o: (T | None) = None)\n"
    "interface I3\n  fun ref f[T: Any val](a: U8, b: U8, t: T)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val & I3 val)) =>\n"
    "    x.f(CA where a = 1, b = 2)\n", NULL));
}

// TODO(#8246): this can compile. The iftype rules I3 out, so the receiver is
// only an (I1 & I2), and I2's method rejects V. We don't use the arguments to
// rule out the method of any union member.
TEST_F(NamedArgsTest, ArgumentsDoNotRuleOutAMemberOfANarrowedUnion)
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
    "    iftype A <: Any ref then x.f(V where a = 1, b = 2) end\n", disagree));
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
      "x.f(c where a = 1, b = 2)", disagree},
    {"fun f[T: C box](t: T, a: U8, b: U8)",
      "fun f[T: C ref](t: T, b: U8, a: U8)",
      "(let p = x~f(c); p(where a = 1, b = 2))", not_by_name},
    {"fun f[T: C iso](t: T, a: U8, b: U8)",
      "fun f[T: C val](t: T, b: U8, a: U8)",
      "x.f(recover C end where a = 1, b = 2)", disagree},
    {"fun f[T: C #read](t: T, a: U8, b: U8)",
      "fun f[T: C box](t: T, b: U8, a: U8)",
      "x.f(c where a = 1, b = 2)", disagree},
    // T is Holder[CA] for one and CA for the other.
    {"fun f[T: Holds val](t: T, a: U8, b: U8)",
      "fun f[T: IA](t: Holder[T] val, b: U8, a: U8)",
      "x.f(h where a = 1, b = 2)", disagree},
    {"fun f[T: Holds val](t: T, a: U8, b: U8)",
      "fun f[T: IA](t: Holder[T] val, b: U8, a: U8)",
      "(let p = x~f(h); p(where a = 1, b = 2))", not_by_name},
    // T gets the argument of another parameter.
    {"fun f[T: IA](t: T, u: Any val)", "fun f[T: IB](u: T, t: Any val)",
      "x.f(where t = CA, u = CB)", disagree},
    {"fun f[T: IA, U: IB](t: T, u: U)", "fun f[T: IB, U: IA](u: T, t: U)",
      "x.f(where t = CA, u = CB)", disagree},
    // Each default fits only its own member.
    {"fun f[S: Any val, T: IA = CA](s: S, a: U8, b: U8)",
      "fun f[S: Any val, T: IB = CB](s: S, b: U8, a: U8)",
      "x.f(CA where a = 1, b = 2)", disagree},
    // Only one method takes a second argument for T.
    {"fun f[T: IA](t: T, a: U8, b: U8)",
      "fun f[T: IA](t: T, b: U8, a: U8, h: Holder[T] val = Holder[T])",
      "x.f(CA where a = 1, b = 2)", disagree},
    // The methods don't have the same number of type parameters.
    {"fun f[S: Any val](s: S, a: U8, b: U8)",
      "fun f[S: Any val, T: IB = CB](s: S, b: U8, a: U8)",
      "x.f(CA where a = 1, b = 2)", disagree},
    {"fun f[S: Any val](s: S, a: U8, b: U8)",
      "fun f(s: Any val, b: U8, a: U8)", "x.f(CA where a = 1, b = 2)",
      disagree}
  };

  for(const named_arg_case_t& c : cases)
    DO(check_both(c, decls,
      "fun apply(x: ($A & $B), h: Holder[CA] val, c: C ref) => $C", "val"));

  // Both constraints accept more than one capability. Inference gives each
  // method one that fits its own constraint.
  const named_arg_case_t sets = {
    "fun f[T: (C ref | CA val)](t: T, a: U8, b: U8)",
    "fun f[T: (C val | CA ref)](t: T, b: U8, a: U8)",
    "x.f(recover C end where a = 1, b = 2)", disagree};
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
      // These arguments don't rule it out.
      {m1.c_str(), by_ref, "x.f(where a = 1, b = 2, n = v)", disagree},
      {m1.c_str(), by_ref, "x.f(where a = 1, b = 2, n = recover Note end)",
        disagree}
    };

    for(const named_arg_case_t& c : cases)
    {
      DO(check_both(c, decls,
        "fun apply(x: ($A & $B), n: Note ref, v: Note val) => $C", r.cap));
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

  // The result isn't sendable. The other order takes I2's method.
  // TODO(#8246): check both orders.
  DO(check(std::string("class Note\n") +
    "interface I1\n  fun one()\n  " + m1 + "\n"
    "interface I2\n  fun two()\n  " + m2_ref + "\n"
    "primitive P\n  fun apply(x: (I1 ref & I2 ref), v: Note val) =>\n"
    "    recover x.f(where a = 1, b = 2, n = v); None end\n", NULL));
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

// A method doesn't count when the arguments don't fit its parameters.
TEST_F(NamedArgsTest, ArgumentThatDoesNotFitRulesOutAMember)
{
  const std::string decls = "class C\nclass D\n";
  const char* fun = "fun apply(x: ($A & $B), c: C ref, v: C val) => $C";
  struct { const char* cap; const char* m1; const char* m2; const char* call;
    const char* both; } cases[] =
  {
    {"val", "fun f(t: C box, a: U8, b: U8)", "fun f(t: C val, b: U8, a: U8)",
      "x.f(c where a = 1, b = 2)", "x.f(v where a = 1, b = 2)"},
    {"val", "fun f(t: C box, a: U8, b: U8)", "fun f(t: C val, b: U8, a: U8)",
      "x.>f(c where a = 1, b = 2)", "x.>f(v where a = 1, b = 2)"},
    {"val", "fun f(t: C box, a: U8, b: U8)", "fun f(t: C val, b: U8, a: U8)",
      "x~f(c where a = 1)", "x~f(v where a = 1)"},
    // The parameters are in other places.
    {"val", "fun f(t: C box, a: U8)", "fun f(a: U8, t: C val)",
      "x.f(where t = c, a = 1)", "x.f(where t = v, a = 1)"},
    {"val", "fun f(a: C box, b: D box)", "fun f(b: D box, a: C val)",
      "x.f(where a = c, b = D)", "x.f(where a = v, b = D)"},
    {"tag", "be f(t: C tag, a: U8, b: U8)", "be f(t: C val, b: U8, a: U8)",
      "x.f(c where a = 1, b = 2)", "x.f(v where a = 1, b = 2)"},
    {"val", "fun update(t: C box, i: U8, value: U8)",
      "fun update(t: C val, value: U8, i: U8)", "x(c, 1) = 2", NULL},
    {"val", "fun apply(t: C box, a: U8, b: U8)",
      "fun apply(t: C val, b: U8, a: U8)", "x(c where a = 1, b = 2)",
      "x(v where a = 1, b = 2)"},
    // `D` can be recovered to an iso, but it isn't a C.
    {"val", "fun f(t: D box, a: U8, b: U8)", "fun f(t: C iso, b: U8, a: U8)",
      "x.f(D where a = 1, b = 2)", NULL},
    // The method is generic, but the type of `t` doesn't use T.
    {"val", "fun f[T: Any val](t: C box, u: T, a: U8, b: U8)",
      "fun f[T: Any val](t: C val, u: T, b: U8, a: U8)",
      "x.f(c, None where a = 1, b = 2)", "x.f(v, None where a = 1, b = 2)"},
    {"val", "fun f[T: Any #any](t: C box, a: U8, b: U8)",
      "fun f[T: Any #any](t: C val, b: U8, a: U8)",
      "x.f[None](c where a = 1, b = 2)", "x.f[None](v where a = 1, b = 2)"},
    // The parameter's type comes from a type argument.
    {"val", "fun f[T: Any #any](t: Any box, a: U8, b: U8)",
      "fun f[T: Any #any](t: T, b: U8, a: U8)",
      "x.f[C val](c where a = 1, b = 2)", "x.f[C val](v where a = 1, b = 2)"}
  };

  for(auto& c : cases)
  {
    // TODO(#8246): check both orders. A call takes the first member's method
    // even when the arguments don't fit it.
    std::string f = fun;
    f.replace(f.find("$A"), 2, std::string("I1 ") + c.cap);
    f.replace(f.find("$B"), 2, std::string("I2 ") + c.cap);
    f.replace(f.find("$C"), 2, c.call);
    DO(check(decls + "interface I1\n  fun one()\n  " + c.m1 +
      "\ninterface I2\n  fun two()\n  " + c.m2 + "\nprimitive P\n  " + f +
      "\n", NULL));

    if(c.both != NULL)
    {
      named_arg_case_t fits = {c.m1, c.m2, c.both, disagree};
      DO(check_both(fits, decls, fun, c.cap));
    }
  }

  // Each kind of argument that has a type of its own.
  const char* own[] = {"c", "l", "v", "this", "true", "false", "\"\"", "C",
    "(c)", "c.m()", "c.>m()", "c.g[U8]()", "c.d", "consume i", "recover C end",
    "recover consume i end", "if true then c else v end", "if true then c end",
    "if true then c elseif false then l else this end"};

  for(const char* arg : own)
  {
    DO(check(std::string("class D\nclass C\n  let d: D = D\n") +
      "  fun m(): D => D\n  fun g[T: Any val](): D => D\n"
      "interface I1\n  fun f(t: Any tag, a: U8, b: U8)\n"
      "interface I2\n  fun f(t: None, b: U8, a: U8)\n"
      "primitive P\n"
      "  fun apply(x: (I1 val & I2 val), c: C ref, i: C iso) =>\n"
      "    let l = c\n    var v = c\n"
      "    x.f(" + arg + " where a = 1, b = 2)\n", NULL));
  }

  const std::string both = "primitive P\n"
    "  fun apply(x: (I1 val & I2 val), c: C ref, p: Pointer[U8] tag) => ";

  // `a` fits the parameter at its position in I2's method, but not the one with
  // its name.
  const std::string swapped = decls +
    "interface I1\n  fun f(a: C box, b: C box)\n"
    "interface I2\n  fun f(b: C box, a: C val)\n" + both;
  DO(check(swapped + "x.f(where a = c, b = c)\n", NULL));
  DO(check(swapped + "let p' = x~f(where a = c); p'(where b = c)\n", NULL));

  // I2's method has no parameter with the name, so nothing shows that `c`
  // doesn't fit it. The other order is another error.
  DO(check(decls + "interface I1\n  fun f(a: C box, b: U8)\n"
    "interface I2\n  fun f(d: C val, b: U8)\n" + both +
    "x.f(where a = c, b = 1)\n", disagree));

  // A method that needs another argument counts too. The other order is another
  // error.
  DO(check(decls + "interface I1\n  fun f(a: U8, b: U8)\n"
    "interface I2\n  fun f(b: U8, a: U8, z: U8)\n" + both +
    "x.f(where a = 1, b = 2)\n", disagree));

  // The parameter's type is a type argument of the interface.
  const std::string generic = decls +
    "interface I1\n  fun f(t: C box, a: U8, b: U8)\n"
    "interface I2[T: Any #any]\n  fun f(t: T, b: U8, a: U8)\n"
    "primitive P\n  fun apply(";
  const char* params = ", c: C ref, v: C val) => ";
  DO(check(generic + "x: (I1 val & I2[C val] val)" + params +
    "x.f(v where a = 1, b = 2)\n", disagree));
  DO(check(generic + "x: (I2[C val] val & I1 val)" + params +
    "x.f(v where a = 1, b = 2)\n", disagree));
  DO(check(generic + "x: (I1 val & I2[C val] val)" + params +
    "x.f(c where a = 1, b = 2)\n", NULL));

  // Each object of the type has I3's method, so an argument can rule it out.
  DO(check("interface I1\n  fun f(t: String, a: U8, b: U8)\n  fun one()\n"
    "interface I2\n  fun f(t: String, a: U8, b: U8)\n  fun two()\n"
    "interface I3\n  fun f(t: None, b: U8, a: U8)\n"
    "primitive P\n  fun apply[X: ((I1 val | I2 val) & I3 val)](x: X) =>\n"
    "    x.f(\"\" where a = 1, b = 2)\n", NULL));

  // Only `consume i` is an iso. `i` is an alias of it, which is a tag.
  const named_arg_case_t consumed = {"fun f(t: C tag, a: U8, b: U8)",
    "fun f(t: C iso, b: U8, a: U8)", "x.f(consume i where a = 1, b = 2)",
    disagree};
  DO(check_both(consumed, decls, "fun apply(x: ($A & $B), i: C iso) => $C",
    "val"));
  DO(check(decls + "interface I1\n  fun f(t: C tag, a: U8, b: U8)\n"
    "interface I2\n  fun f(t: C iso, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val), i: C iso) =>\n"
    "    x.f(i where a = 1, b = 2)\n", NULL));

  // Only a bare function takes any pointer as a Pointer[None].
  DO(check(decls + "interface I1\n  fun f(t: Pointer[U8] tag, a: U8, b: U8)\n"
    "interface I2\n  fun f(t: Pointer[None] tag, b: U8, a: U8)\n" + both +
    "x.f(p where a = 1, b = 2)\n", NULL));

  // `C` is a ref that can be recovered to an iso. A class without a constructor
  // gets one that returns an iso.
  const named_arg_case_t recovers = {"fun f(t: C ref, a: U8, b: U8)",
    "fun f(t: C iso, b: U8, a: U8)", "x.f(C where a = 1, b = 2)", disagree};
  DO(check_both(recovers, "class C\n  new ref create() => None\nclass D\n", fun,
    "val"));

  // A bare function takes any pointer as a Pointer[None].
  const named_arg_case_t bare = {"fun @f(t: Pointer[U8] tag, a: U8, b: U8)",
    "fun @f(t: Pointer[None] tag, b: U8, a: U8)",
    "x.f(p where a = 1, b = 2)", disagree};
  DO(check_both(bare, "",
    "fun apply(x: ($A & $B), p: Pointer[U8] tag) => $C", "val"));
}

// A literal gets its type from the parameter of the method that the call
// resolves to. A method that can't give it a type doesn't count.
TEST_F(NamedArgsTest, LiteralThatDoesNotFitRulesOutAMember)
{
  struct { const char* t1; const char* t2; const char* arg; } cases[] =
  {
    {"U8", "String", "1"},
    {"U8", "(String | None)", "1"},
    {"F64", "U8", "1.5"},
    {"U8", "String", "(1)"},
    {"I8", "String", "-1"},
    {"U8", "String", "1 + (2 * 3)"},
    {"U8", "String", "if c then 1 else 2 end"},
    {"U8", "String", "match c | true => 1 else 2 end"},
    {"U8", "String", "try error else 1 end"},
    {"(String, U8)", "U8", "(s, 1)"},
    {"(String, U8)", "(String, String)", "(s, 1)"},
    {"(U8, U8)", "(U8, U8, U8)", "(1, 2)"},
    {"((U8, U8), U8)", "(String, U8)", "((1, 2), 3)"},
    {"(U8, U8)", "((String, U8) | (U8, String))", "(1, 2)"},
    {"U8", "(String | Bool)", "recover 1 end"},
    {"F64", "U8", "1 + 1.5"},
    {"F64", "U8", "if c then 1 else 1.5 end"},
    {"(String, U8)", "(Any val & M)", "(s, 1)"},
    {"(String, U8)", "T", "(s, 1)"}
  };

  for(auto& c : cases)
  {
    std::string prelude = std::string("interface val M\n  fun m()\n"
      "type T is (U8, U8, U8)\n"
      "interface I1\n  fun one()\n") +
      "  fun f(t: " + c.t1 + ", a: U8, b: U8)\n"
      "interface I2\n  fun two()\n"
      "  fun f(t: " + c.t2 + ", b: U8, a: U8)\n"
      "primitive P\n"
      "  fun apply(x: (I1 val & I2 val), c: Bool, s: String) =>\n    ";

    // TODO(#8246): check both orders.
    for(const std::string& call : {
      std::string("x.f(") + c.arg + " where a = 1, b = 2)",
      std::string("x.f(where a = 1, b = 2, t = ") + c.arg + ")",
      std::string("x.>f(") + c.arg + " where a = 1, b = 2)",
      std::string("let p = x~f(") + c.arg + "); p(where a = 1, b = 2)",
      std::string("x~f(") + c.arg + " where a = 1)"})
      DO(check(prelude + call + "\n", NULL));
  }

  // A method still counts if there's a type for the literal with which its
  // parameter can take the argument.
  struct { const char* t1; const char* t2; const char* arg; } fits[] =
  {
    {"U8", "U16", "1"},
    {"U8", "(U8 | U16)", "1"},
    {"U8", "(U16 | U32)", "1"},
    {"(String, U8)", "(String, (U16 | U32))", "(s, 1)"},
    {"I8", "(I16 | I32)", "-1"},
    {"U8", "(U16 | U32)", "1 + 2"},
    {"U8", "(U16 | U32)", "recover 1 end"},
    {"U8", "Any val", "1"},
    {"U8", "Number", "if c then 1 else 2 end"},
    {"F64", "(U8 | F32)", "1.5"},
    {"(String, U8)", "Any val", "(s, 1)"},
    {"(String, U8)", "(Any val & E)", "(s, 1)"},
    {"(String, U8)", "(String, Any val)", "(s, 1)"},
    {"(String, U8)", "((String, (U8 | U16)) | None)", "(s, 1)"},
    {"((U8, U8), U16)", "(Any val, U8)", "((1, 2), 3)"},
    {"((U8, U8), U16)", "((None | Any val), U8)", "((1, 2), 3)"},
    {"(U16, (U8, U8))", "(U8, E)", "(3, (1, 2))"},
    {"(U16, (U8 | (U8, U8)))", "(U8, Any val)",
      "(3, if c then 1 else (1, 2) end)"}
  };

  for(auto& c : fits)
  {
    std::string prelude = std::string("interface val E\n"
      "interface I1\n  fun one()\n") +
      "  fun f(t: " + c.t1 + ", a: U8, b: U8): (U8 | None)\n"
      "interface I2\n  fun two()\n"
      "  fun f(t: " + c.t2 + ", b: U8, a: U8): (U8 | String)\n"
      "primitive P\n"
      "  fun apply(x: (I1 val & I2 val), c: Bool, s: String) =>\n    ";

    // TODO(#8246): check both orders.
    DO(check(prelude + "x.f(" + c.arg + " where a = 1, b = 2)\n", disagree));
    DO(check(prelude + "let p = x~f(" + c.arg + "); p(where a = 1, b = 2)\n",
      not_by_name));
  }

  // The call resolves to I2's method, which can't give the literal a type.
  const char* no_type = "could not infer literal type, no valid types found";
  const std::string reversed = "interface I1\n  fun f(t: U8, a: U8, b: U8)\n"
    "interface I2\n  fun f(t: String, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I2 val & I1 val), s: String) =>\n    ";
  DO(check(reversed + "x.f(1 where a = 1, b = 2)\n", no_type));
  DO(check(reversed + "x.f((s, 1) where a = 1, b = 2)\n", no_type));
  DO(check(reversed + "let p = x~f(1); p(1, 2)\n", no_type));

  // It's out of range for the method that the call resolves to.
  DO(check("interface I1\n  fun f(t: U8, a: U8, b: U8)\n"
    "interface I2\n  fun f(t: String, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val)) =>\n"
    "    x.f(300 where a = 1, b = 2)\n",
    "Literal value is out of range for type (U8)"));

  // An argument before the literal doesn't fit, so the literal gets no type.
  DO(check("interface I1\n  fun f(t: U8, u: U8, a: U8, b: U8)\n"
    "interface I2\n  fun f(t: U8, u: String, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val), s: String) =>\n"
    "    x.f(s, 1 where a = 1, b = 2)\n",
    "argument not assignable to parameter"));

  // The literal is the argument of the parameter with its name in each method.
  DO(check("interface I1\n  fun f(a: U8, b: F64)\n"
    "interface I2\n  fun f(b: U8, a: F64)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val)) =>\n"
    "    x.f(where a = 1, b = 1.5)\n", NULL));

  // The type of the parameter comes from a type argument.
  const std::string generic =
    "interface I1\n  fun f(t: U8, a: U8, b: U8)\n"
    "interface I2[T: Any val]\n  fun f(t: T, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2[";
  DO(check(generic + "String] val)) => x.f(1 where a = 1, b = 2)\n", NULL));
  DO(check(generic + "U16] val)) => x.f(1 where a = 1, b = 2)\n", disagree));

  // I2's method has no parameter for the literal `t`.
  const named_arg_case_t no_param = {"fun f(a: U8, b: U8, t: U8)",
    "fun f(b: U8, a: U8)", "x.f(where a = 1, b = 2, t = 3)", disagree};
  DO(check_both(no_param, "", "fun apply(x: ($A & $B)) => $C", "val"));

  // The method's own type parameter could be a U8.
  DO(check("interface I1\n  fun f[T: Any val](t: U8, a: U8, b: U8)\n"
    "interface I2\n  fun f[T: Any val](t: T, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val)) =>\n"
    "    x.f[U8](1 where a = 1, b = 2)\n", disagree));

  // Each object has the method of I1 or the one of I2, so the literal can't
  // rule them out.
  DO(check("interface I1\n  fun one()\n  fun f(t: String, b: U8, a: U8)\n"
    "interface I2\n  fun two()\n  fun f(t: String, b: U8, a: U8)\n"
    "interface I3\n  fun three()\n  fun f(t: U8, a: U8, b: U8)\n"
    "primitive P\n"
    "  fun apply[X: (I3 val & (I1 val | I2 val))](x: X) =>\n"
    "    x.f(1 where a = 1, b = 2)\n", disagree));

  // The literal rules out I2's method. I3's only counts if it takes a number.
  const std::string three = "interface I1\n  fun one()\n"
    "  fun f(t: U8, a: U8, b: U8)\n"
    "interface I2\n  fun two()\n  fun f(t: String, b: U8, a: U8)\n"
    "interface I3\n  fun three()\n  fun f(t: ";
  const std::string three_call = ", b: U8, a: U8)\nprimitive P\n"
    "  fun apply(x: (I1 val & I2 val & I3 val)) =>\n"
    "    x.f(1 where a = 1, b = 2)\n";
  DO(check(three + "None" + three_call, NULL));
  DO(check(three + "U16" + three_call, disagree));

  // The literal that doesn't fit isn't the first argument.
  DO(check("interface I1\n  fun f(s: String, t: U8, a: U8, b: U8)\n"
    "interface I2\n  fun f(s: String, t: String, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val), s: String) =>\n"
    "    x.f(s, 1 where a = 1, b = 2)\n", NULL));

  // The tuple fits I2's method, but the other literal doesn't.
  DO(check("interface I1\n  fun f(t: U8, u: (String, U8), a: U8, b: U8)\n"
    "interface I2\n  fun f(t: String, u: Any val, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val), s: String) =>\n"
    "    x.f(1, (s, 2) where a = 1, b = 2)\n", NULL));

  // The value of an assignment.
  DO(check("interface I1\n  fun update(i: String, value: U8)\n"
    "interface I2\n  fun update(value: String, i: String)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val), s: String) =>\n"
    "    x(s) = 1\n", NULL));

  // The type of the parameter has a viewpoint.
  const std::string viewed = "interface I1[S: Any #read]\n"
    "  fun f(t: (String, U8), a: U8, b: U8)\n"
    "interface I2[S: Any #read]\n  fun f(t: S->";
  const std::string viewed_call = " ref, b: U8, a: U8)\n"
    "class Q[S: Any #read]\n"
    "  fun q(x: (I1[S] ref & I2[S] ref), s: String) =>\n"
    "    x.f((s, 1) where a = 1, b = 2)\n";
  DO(check(viewed + "Array[U8]" + viewed_call, NULL));
  DO(check(viewed + "Any" + viewed_call, disagree));

  // `Any ref` doesn't take a number, but here it's seen as a val.
  DO(check("interface I1\n"
    "  fun f(t: U8, a: U8, b: U8): (U8 | None)\n"
    "interface I2\n"
    "  fun f(t: box->Any ref, b: U8, a: U8): (U8 | String)\n"
    "primitive P\n"
    "  fun q(x: (I1 val & I2 val)) => x.f(1 where a = 1, b = 2)\n",
    disagree));

  for(const char* type : {"this->S->Any ref", "(this->S->Any ref | None)"})
    DO(check(std::string("interface I1\n"
      "  fun f(t: U8, a: U8, b: U8): (U8 | None)\n"
      "interface I2[S: Any #read]\n  fun f(t: ") + type +
      ", b: U8, a: U8): (U8 | String)\n"
      "class Q[S: Any #read]\n"
      "  fun q(x: (I1 val & I2[S] val)) => x.f(1 where a = 1, b = 2)\n",
      disagree));

  DO(check("interface I1\n"
    "  fun f(t: (String, U8), a: U8, b: U8): (U8 | None)\n"
    "interface I2[S: Any #read]\n"
    "  fun f(t: (String, this->S->Any ref), b: U8, a: U8): (U8 | String)\n"
    "class Q[S: Any #read]\n"
    "  fun q(x: (I1 val & I2[S] val), s: String) =>\n"
    "    x.f((s, 1) where a = 1, b = 2)\n", disagree));

  // The number could be an N.
  DO(check("interface I1\n"
    "  fun f(t: U8, a: U8, b: U8): (U8 | None)\n"
    "interface I2[N: (Real[N] val & Number)]\n"
    "  fun f(t: Real[N] val, b: U8, a: U8): (U8 | String)\n"
    "class Q[N: (Real[N] val & Number)]\n"
    "  fun q(x: (I1 val & I2[N] val)) => x.f(1 where a = 1, b = 2)\n",
    disagree));

  // A union that's ambiguous for a literal isn't an error in a method that the
  // call doesn't resolve to.
  DO(check("interface I1\n  fun one()\n"
    "  fun f(t: U8, a: U8, b: U8): (U8 | None)\n"
    "interface I2[T: Any val]\n  fun two()\n"
    "  fun f(t: (T | U8), b: U8, a: U8): (U8 | String)\n"
    "class Q[A: (Real[A] val & Number)]\n"
    "  fun q(x: (I1 val & I2[A] val)) =>\n"
    "    x.f(1 where a = 1, b = 2)\n", disagree));
}

// A method without a `?` can implement an interface's method that has one. So a
// call without a `?` can run both methods here.
TEST_F(NamedArgsTest, MissingQuestionMarkDoesNotRuleOutAMember)
{
  const named_arg_case_t one_partial = {"fun f(a: U8, b: U8)",
    "fun f(b: U8, a: U8) ?", "x.f(where a = 1, b = 2)", disagree};
  DO(check_both(one_partial, "", "fun apply(x: ($A & $B)) => $C", "val"));
}

// These arguments get their types from the parameter of the method that the
// call resolves to. Another method can give them other types that it accepts,
// so it still counts.
TEST_F(NamedArgsTest, ArgumentTypedByItsParameterDoesNotRuleOutAMember)
{
  struct { const char* t1; const char* t2; const char* arg;
    bool partial = true; } cases[] =
  {
    {"U8", "U32", "1"},
    {"U8", "F32", "1"},
    {"F64", "F32", "1.5"},
    {"U8", "U32", "(1)"},
    {"I8", "I32", "-1"},
    {"U8", "U64", "1 + 2"},
    {"U8", "U32", "if c then 1 else 2 end"},
    {"U8", "U32", "match c | true => 1 else 2 end"},
    {"U8", "U32", "try error else 1 end"},
    {"U8", "U32", "(let y = c; 1)"},
    {"U8", "U32", "(h.g(1); 1)"},
    {"U8", "U32", "ifdef debug then 1 else 2 end"},
    {"(U8, U8)", "(U32, U8)", "(1, 2)"},
    {"Array[U8] box", "Array[U32] box", "[1; 2]"},
    // TODO(#8473): check these with a partial application too.
    {"Array[U8] ref", "Array[U8] val", "[1; 2]", false},
    {"Array[U8] ref", "Array[U8] val", "if c then [1] else [2] end", false},
    {"Array[U8] ref", "Array[U8] val",
      "if c then [1] else recover Array[U8] end end", false},
    {"Array[U8] ref", "Array[U8] val",
      "if c then recover Array[U8] end else [1] end", false},
    {"Array[U8] val", "Array[U32] val", "recover [1] end", false},
    {"{(U8): U8} box", "{(U32): U32} box", "{(y) => y}"},
    {"{(U8): U8} ref", "{(U8): U8} val", "{(y) => y}"},
    {"{ref (U8)} ref", "{(U8)} val", "{(y) => None}"},
    {"@{(U8): U8}", "@{(U32): U32}", "@{(y) => y}"},
    {"{(U8)} val", "{(U8)} ref", "h~g()"},
    {"(((String | None), U8) | None)", "((String, U8) | None)", "(s, n)"},
    {"Pointer[None] tag", "Pointer[None] ref", "if c then k else j end"},
    {"Pointer[None] tag", "Pointer[None] ref",
      "recover if c then k else j end end"}
  };
  const char* decls = "class val H\n  fun box g(y: U8) => None\n";
  const char* fun = "fun apply(x: ($A & $B), c: Bool, h: H, s: String, n: U8, "
    "k: @{(U8)}, j: @{(U32)}) =>\n    $C";

  for(auto& c : cases)
  {
    std::string m1 = std::string("fun f(t: ") + c.t1 + ", a: U8, b: U8)";
    std::string m2 = std::string("fun f(t: ") + c.t2 + ", b: U8, a: U8)";

    for(const std::string& call : {
      std::string("x.f(") + c.arg + " where a = 1, b = 2)",
      std::string("x.f(where a = 1, b = 2, t = ") + c.arg + ")"})
    {
      named_arg_case_t n = {m1.c_str(), m2.c_str(), call.c_str(), disagree};
      DO(check_both(n, decls, fun, "val"));
    }

    // A call on a value finds its method later.
    std::string a1 = std::string("fun apply(t: ") + c.t1 + ", a: U8, b: U8)";
    std::string a2 = std::string("fun apply(t: ") + c.t2 + ", b: U8, a: U8)";
    std::string call = std::string("x(") + c.arg + " where a = 1, b = 2)";
    named_arg_case_t applied = {a1.c_str(), a2.c_str(), call.c_str(), disagree};
    DO(check_both(applied, decls, fun, "val"));

    if(!c.partial)
      continue;

    std::string partial =
      std::string("(let p = x~f(") + c.arg + "); p(where a = 1, b = 2))";
    named_arg_case_t p = {m1.c_str(), m2.c_str(), partial.c_str(),
      not_by_name};
    DO(check_both(p, decls, fun, "val"));
  }

  // The type that the branches take has a viewpoint.
  const named_arg_case_t viewed = {
    "fun f(t: S->Pointer[None] ref, a: U8, b: U8)",
    "fun f(t: Pointer[None] val, b: U8, a: U8)",
    "x.f(if c then k else j end where a = 1, b = 2)", disagree};

  for(const char* type : {"(I1[S] ref & I2[S] ref)", "(I2[S] ref & I1[S] ref)"})
    DO(check(std::string("interface I1[S: Any #read]\n  fun one()\n  ") +
      viewed.m1 + "\ninterface I2[S: Any #read]\n  fun two()\n  " + viewed.m2 +
      "\nclass Q[S: Any #read]\n  fun q(x: " + type +
      ", c: Bool, k: @{(U8)}, j: @{(U32)}) =>\n    " + viewed.call + "\n",
      viewed.error));

  // I2's T can only come from an argument that has no type of its own.
  const named_arg_case_t evidence = {"fun f(t: String, a: U8, b: U8)",
    "fun f[T: Any val](t: T, b: U8, a: U8)",
    "x.f(match c | true => s else s end where a = 1, b = 2)", disagree};
  DO(check_both(evidence, decls, fun, "val"));

  // T doesn't matter for the other parameters and the result.
  DO(check(
    "interface I1\n  fun f[T: Any val](t: T, s: String, a: U8, b: U8)\n"
    "interface I2\n  fun f[T: Any val](t: T, s: None, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val), c: Bool) =>\n"
    "    x.f(match c | true => \"\" else \"\" end, \"\" where a = 1, b = 2)\n",
    NULL));
  DO(check(
    "interface I1\n  fun box f[T: Any val](t: T, a: U8, b: U8): Any tag\n"
    "interface I2\n  fun ref f[T: Any val](t: T, b: U8, a: U8): Any ref\n"
    "primitive P\n  fun apply(x: (I1 trn & I2 trn), c: Bool) =>\n"
    "    let r =\n"
    "      x.f(match c | true => \"\" else \"\" end where a = 1, b = 2)\n",
    NULL));

  // An argument without a type of its own can also reject a default. T is U8
  // when I2's method is the only one, and a U8 is safe to take out of the
  // receiver.
  const named_arg_case_t rejects_default = {
    "fun box f(p: U8, q: Array[U8] val, a: U8, b: U8): Any tag",
    "fun ref f[T: Any #any = (U8 | R ref)](p: T, q: (Array[T] val | None), "
    "b: U8, a: U8): T",
    "(let r = x.f(n, match n | n => q else q end where a = 1, b = 2))",
    disagree};
  DO(check_both(rejects_default, "class R\n",
    "fun apply(x: ($A & $B), n: U8, q: Array[U8] val) => $C", "trn"));

  // The literal can't show whether T's default fits I2's method.
  const named_arg_case_t with_default = {
    "fun f[T: Any val = String](p: String, q: U32, r: U8, a: U8, b: U8)",
    "fun f[T: Any val = (String | U8)](p: T, q: (T | None), r: (T | None), "
    "b: U8, a: U8)", "x.f(\"\", 1, n where a = 1, b = 2)", disagree};
  DO(check_both(with_default, "", "fun apply(x: ($A & $B), n: U8) => $C",
    "val"));

  // Another argument rules I2's method out.
  DO(check(
    "interface I1\n  fun f(t: Array[U8] ref, s: String, a: U8, b: U8)\n"
    "interface I2\n  fun f(t: Array[U8] val, s: None, b: U8, a: U8)\n"
    "primitive P\n  fun apply(x: (I1 val & I2 val)) =>\n"
    "    x.f([1; 2], \"\" where a = 1, b = 2)\n", NULL));

  // The receiver can recover for I2's method if the literal is a val.
  const named_arg_case_t recovers = {
    "fun box f(a: U8, b: U8, t: Array[U8] ref)",
    "fun ref f(b: U8, a: U8, t: Array[U8] val)",
    "x.f(where a = 1, b = 2, t = [1; 2])", disagree};
  DO(check_both(recovers, "", "fun apply(x: ($A & $B)) => $C", "trn"));

  // It can recover for I2's method if the value of the `if` is a tag.
  const named_arg_case_t recovers_if = {
    "fun box f(a: U8, b: U8, t: Pointer[None] ref)",
    "fun ref f(b: U8, a: U8, t: Pointer[None] tag)",
    "x.f(where a = 1, b = 2, t = if c then k else j end)", disagree};
  DO(check_both(recovers_if, decls, fun, "trn"));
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
      "fun apply[A: ($A & $B)](x: A, c: A->C, r: Array[A->C] box) => $C",
      "#read"));
}

// On a union, the call uses the types of A's method, but the object can be a B
// and run its method. That counts even when it would reject the call if it were
// the only one.
TEST_F(NamedArgsTest, ArgumentsDoNotRuleOutAUnionMember)
{
  struct { const char* m1; const char* m2; const char* call; } cases[] =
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
      "x.f(\"\" where a = 1, b = 2)"},
    {"fun f[T: Any val = None](a: U8, b: U8)",
      "fun f[T: Any val](b: U8, a: U8)", "x.f(where a = 1, b = 2)"}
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
        c.call + "\n", disagree));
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

  set_builtin(NULL);
  DO(test_error(src, "expr"));
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_NE((void*)NULL, strstr(e->msg, disagree)) << e->msg;
}

// TODO(#6992): the order of the members decides which error this is.
TEST_F(NamedArgsTest, DefaultLocationForMemberWithAnotherType)
{
  const char* src =
    "interface I1\n  fun one()\n"
    "  fun f(a: U8, b: U8, l: SourceLoc = __loc)\n"
    "interface I2\n  fun two()\n"
    "  fun f(b: U8, a: U8, l: String)\n"
    "primitive P\n  fun apply(x: (I2 & I1)) => x.f(where a = 1, b = 2)\n";

  set_builtin(NULL);
  DO(test_error(src, "expr"));
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  ASSERT_STREQ("argument not assignable to parameter", e->msg);
}

// An iso or trn receiver can't recover when the result isn't safe to take out
// of it, unless the call drops the result.
TEST_F(NamedArgsTest, ResultThatRulesOutRecovery)
{
  // TODO(#8246): check both orders. A call takes the first member's method even
  // when the receiver can't recover for it.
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
    DO(check(std::string(
      "interface I1\n  fun one()\n  fun box f(a: U8, b: U8): Any tag\n"
      "interface I2\n  fun two()\n  fun ref f(b: U8, a: U8): ") + c.result +
      "\nprimitive P\n  fun apply(x: (I1 trn & I2 trn)) =>\n    " + c.call +
      "\n", c.error));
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
TEST_F(NamedArgsTest, LaterNameThatFailsReportsTheDisputedOne)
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
    "fun f(b: U8, a: U8)", "x.f(where a = 1, d = 2)", "not a parameter name"};
  DO(check_both(unknown, "", "fun apply(x: ($A & $B)) => $C", "val"));
}

// The methods don't agree on the names, but only the other error in the call is
// reported.
TEST_F(NamedArgsTest, OtherErrorsComeBeforeDisputedNames)
{
  const named_arg_case_t cases[] =
  {
    {"fun f(a: U8, b: U8)", "fun f(b: U8, a: U8)",
      "x.f(where a = None, b = 2)", "argument not assignable to parameter"},
    {"fun f(a: U8, b: U8, c: U8)", "fun f(b: U8, a: U8, c: U8)",
      "x.f(where a = 1, b = 2)", "not enough arguments"},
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
