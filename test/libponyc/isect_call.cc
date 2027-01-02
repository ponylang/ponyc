#include <gtest/gtest.h>
#include <platform.h>

#include <pkg/package.h>
#include <type/subtype.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


static const char* const wrong_receiver =
  "receiver type is not a subtype of target type";

struct receiver_t
{
  const char* cap;
  const char* value;
  // The capabilities of the methods without arguments that it can call.
  const char* calls;
};

static const receiver_t receivers[] =
{
  {"iso", "(consume x)", "iso trn ref val box tag"},
  {"trn", "(consume x)", "trn ref val box tag"},
  {"iso", "x", "ref box tag"},
  {"trn", "x", "ref box tag"},
  {"ref", "x", "ref box tag"},
  {"val", "x", "val box tag"},
  {"box", "x", "box tag"},
  {"tag", "x", "tag"}
};

static const char* const method_caps[] =
  {"iso", "trn", "ref", "val", "box", "tag"};

// Types T0 to T<depth>, one definition for each, where each one names the one
// below it more than once. `%` in `step` stands for the name of the type below.
// There are at least 2^depth paths from the top type to T0, so a search that
// follows each of them takes time exponential in `depth`.
static std::string repeated_types(const char* before, const char* after,
  const char* separator, const char* bottom, const char* step, int depth)
{
  std::string src;

  for(int i = 0; i <= depth; i++)
  {
    std::string body = (i == 0) ? bottom : step;
    std::string below = "T" + std::to_string(i - 1);

    for(size_t p = body.find('%'); p != std::string::npos; p = body.find('%'))
      body.replace(p, 1, below);

    src += std::string((i == 0) ? "" : separator) + before + "T" +
      std::to_string(i) + after + body;
  }

  return src;
}

// `members` in each order, with `op` between them. For three members, also with
// two of them in a group.
static std::vector<std::string> in_each_order(std::vector<std::string> members,
  const std::string& op)
{
  std::vector<std::string> types;
  std::sort(members.begin(), members.end());

  do
  {
    std::string type;

    for(const std::string& member : members)
      type += (type.empty() ? "" : op) + member;

    types.push_back("(" + type + ")");

    if(members.size() == 3)
    {
      types.push_back("((" + members[0] + op + members[1] + ")" + op +
        members[2] + ")");
      types.push_back("(" + members[0] + op + "(" + members[1] + op +
        members[2] + "))");
    }
  } while(std::next_permutation(members.begin(), members.end()));

  return types;
}

static const char* const repeated_members =
  "interface I1\n"
  "  fun box m()\n"
  "  fun ref r()\n"
  "  fun box a(x: U8, y: U8 = 1)\n"
  "  fun box t[X: Any #any]()\n"
  "  fun @b()\n"
  "interface I2\n"
  "  fun box m()\n"
  "  fun ref r()\n"
  "  fun box a(x: U8, y: U8 = 1)\n"
  "  fun box t[X: Any #any]()\n"
  "  fun @b()\n"
  "  fun two()\n"
  "class C\n"
  "  fun box m() => None\n"
  "  fun ref r() => None\n"
  "  fun box a(x: U8, y: U8 = 1) => None\n"
  "  fun box t[X: Any #any]() => None\n"
  "  fun @b() => None\n"
  "class D\n"
  "  fun box m() => None\n"
  "  fun ref r() => None\n"
  "  fun box a(x: U8, y: U8 = 1) => None\n"
  "  fun box t[X: Any #any]() => None\n"
  "  fun @b() => None\n"
  "class E\n"
  "  fun box m() => None\n"
  "  fun ref r() => None\n"
  "  fun box a(x: U8, y: U8 = 1) => None\n"
  "  fun box t[X: Any #any]() => None\n"
  "  fun @b() => None\n";

static const char* const repeated_calls[] =
  {"x.m()", "x.r()", "x.a(1)", "x.t[U8]()", "x.t[I1]()", "x.b()",
    "x.>m().>r()"};

// A program with a method `f`, whose type parameter X has T<depth> as its
// constraint. `use` is the body of `f`.
static std::string repeated_alias_program(const char* bottom, const char* step,
  int depth, const std::string& use)
{
  return std::string(repeated_members) +
    repeated_types("type ", " is ", "\n", bottom, step, depth) +
    "\nprimitive P\n  fun f[X: T" + std::to_string(depth) + "](x: X) => " +
    use + "\n";
}

static std::string repeated_typeparam_program(const char* bottom,
  const char* step, int depth, const std::string& use)
{
  return std::string(repeated_members) + "primitive P\n  fun f[" +
    repeated_types("", ": ", ", ", bottom, step, depth) + "](x: T" +
    std::to_string(depth) + ") => " + use + "\n";
}

class IsectCallTest : public PassTest
{
protected:
  static bool can_call(const receiver_t& r, const std::string& cap)
  {
    return std::string(r.calls).find(cap) != std::string::npos;
  }

  // Compile `f`, a method that calls m on an intersection of I1 and I2, for
  // every receiver and every pair of method capabilities. In `f`, $T is the
  // intersection and $X is the receiver. The call is valid when the receiver
  // can call the method of either member.
  void check_every_capability(const std::string& result1,
    const std::string& result2, const std::string& f)
  {
    std::string valid;
    std::string invalid;
    std::vector<const char*> errors;
    int id = 0;

    for(const receiver_t& r : receivers)
    {
      for(const std::string cap1 : method_caps)
      {
        for(const std::string cap2 : method_caps)
        {
          std::string n = std::to_string(id++);
          std::string i1 = "I" + n + "A";
          std::string i2 = "I" + n + "B";
          std::string m = f;
          std::string rcap(r.cap);
          m.replace(m.find("$T"), 2,
            "(" + i1 + " " + rcap + " & " + i2 + " " + rcap + ")");
          m.replace(m.find("$X"), 2, r.value);
          std::string src =
            "interface " + i1 + "\n  fun " + cap1 + " m()" + result1 +
            "\n  fun one()\n"
            "interface " + i2 + "\n  fun " + cap2 + " m()" + result2 +
            "\n  fun two()\n"
            "primitive P" + n + "\n  " + m + "\n";

          if(can_call(r, cap1) || can_call(r, cap2))
          {
            valid += src;
          } else {
            invalid += src;
            errors.push_back(wrong_receiver);
          }
        }
      }
    }

    TEST_COMPILE(valid.c_str());

    errors.push_back(NULL);
    DO(test_expected_errors(invalid.c_str(), "expr", errors.data()));
  }

  // The first error's notes are on these lines, in this order.
  void check_note_lines(const std::vector<size_t>& lines)
  {
    errormsg_t* note = errors_get_first(opt.check.errors)->frame;

    for(size_t line : lines)
    {
      ASSERT_NE((void*)NULL, note);
      ASSERT_EQ(line, note->line);
      note = note->frame;
    }

    ASSERT_EQ((void*)NULL, note);
  }
};


TEST_F(IsectCallTest, AnyMemberTheReceiverCanCall)
{
  DO(check_every_capability("", "", "fun f(x: $T) => $X.m()"));
}

TEST_F(IsectCallTest, AnyMemberTheReceiverCanCallWithOtherResults)
{
  // Neither method is a subtype of the other.
  DO(check_every_capability(": (U8 | None)", ": (U8 | String)",
    "fun f(x: $T): Any tag => $X.m()"));
}

TEST_F(IsectCallTest, AnyMemberATypeParameterCanCall)
{
  DO(check_every_capability("", "", "fun f[X: $T](x: X) => $X.m()"));
}

TEST_F(IsectCallTest, ArgumentOfAnyCallableMemberIsValid)
{
  // The receiver can call both methods, so its method takes a U8 and a String.
  const char* decls =
    "interface I1\n  fun box m(x: U8): U8\n  fun one()\n"
    "interface I2\n  fun ref m(x: String): (U8 | None)\n  fun two()\n"
    "primitive P\n";

  TEST_COMPILE((std::string(decls) +
    "  fun f(x: (I1 ref & I2 ref)): U8 => x.m(1)\n"
    "  fun g(x: (I1 ref & I2 ref)): U8 => x.m(\"\")\n"
    "  fun h(x: (I2 ref & I1 ref)): U8 => x.m(\"\")").c_str());

  // It can't call I2's on a box.
  TEST_COMPILE((std::string(decls) +
    "  fun f(x: (I2 box & I1 box)): U8 => x.m(1)").c_str());
  const char* errs[] = {"argument not assignable to parameter", NULL};
  DO(test_expected_errors((std::string(decls) +
    "  fun f(x: (I2 box & I1 box)): U8 => x.m(\"\")").c_str(), "expr", errs));
}

TEST_F(IsectCallTest, LaterSubtypeOfTheFirstMemberIsKept)
{
  // I3's method is a subtype of I1's and the receiver can call it, so I2's,
  // which it can call too, isn't used instead.
  const char* src =
    "interface I1\n  fun val m(): (U8 | U16 | None)\n  fun one()\n"
    "interface I2\n  fun ref m(): (U8 | String)\n  fun two()\n"
    "interface I3\n  fun box m(): (U8 | None)\n  fun three()\n"
    "primitive P\n"
    "  fun f(x: (I1 ref & I2 ref & I3 ref)): (U8 | None) => x.m()";

  TEST_COMPILE(src);
}

TEST_F(IsectCallTest, LaterSubtypeOfACallableMemberIsUsed)
{
  // The receiver can't call I1's method. I3's is a subtype of I2's.
  const char* src =
    "interface I1\n  fun val m(x: String): U8\n  fun one()\n"
    "interface I2\n  fun ref m(x: U8): (U8 | None)\n  fun two()\n"
    "interface I3\n  fun ref m(x: U8): U8\n  fun three()\n"
    "primitive P\n"
    "  fun f(x: (I1 ref & I2 ref & I3 ref)): U8 => x.m(1)";

  TEST_COMPILE(src);
}

TEST_F(IsectCallTest, ConstructorIgnoresTheReceiverCapability)
{
  // An iso constructor can be called through a ref type parameter, so the call
  // uses the first member's.
  const char* src =
    "interface I1\n  new iso create(x: U8)\n  fun one()\n"
    "interface I2\n  new ref create(x: String)\n  fun two()\n"
    "primitive P\n"
    "  fun f[X: (I1 ref & I2 ref)]() => let x = X.create(1)";

  TEST_COMPILE(src);
}

TEST_F(IsectCallTest, ArgumentsCanRuleOutRecovery)
{
  // `x` can only call I2's method, by recovering as a ref. `r` isn't sendable,
  // so the call can't recover `x`.
  const char* src =
    "class R\n"
    "interface I1\n  fun val m(r: R box)\n  fun one()\n"
    "interface I2\n  fun ref m(r: R box)\n  fun two()\n"
    "primitive P\n"
    "  fun f(x: (I1 iso & I2 iso), r: R ref) => x.m(r)";

  TEST_ERRORS_1(src, wrong_receiver);
}

TEST_F(IsectCallTest, MemberOfAUnion)
{
  // The call on the intersection uses I2's method.
  const char* src =
    "interface I1\n  fun ref m()\n  fun one()\n"
    "interface I2\n  fun val m()\n  fun two()\n"
    "class C\n  fun val m() => None\n"
    "primitive P\n"
    "  fun f(x: ((I1 val & I2 val) | C val)) => x.m()";

  TEST_COMPILE(src);
}

TEST_F(IsectCallTest, AliasUsesTheMemberTheReceiverCanCall)
{
  const char* src =
    "interface I1\n  fun val m(x: U8): String\n  fun one()\n"
    "interface I2\n  fun ref m(x: String): String\n  fun two()\n"
    "interface K\n  fun k()\n"
    "type Both is (I1 ref & I2 ref)\n"
    "type AliasOfBoth is Both\n"

    "primitive P\n"
    "  fun alias(x: Both): String => x.m(\"a\")\n"
    "  fun alias_of_alias(x: AliasOfBoth): String => x.m(\"a\")\n"
    "  fun first(x: (Both & K ref)): String => x.m(\"a\")\n"
    "  fun last(x: (K ref & Both)): String => x.m(\"a\")\n";

  TEST_COMPILE(src);
}

TEST_F(IsectCallTest, UnionInAConstraintKeepsTheFirstMember)
{
  // The constraint is iso, but the call is on iso^, so it can use I1's method.
  // I2's takes other arguments.
  const char* types =
    "interface I1\n  fun iso m(x: U8)\n  fun one()\n"
    "interface I2\n  fun tag m(x: String)\n  fun two()\n"
    "interface K\n  fun k()\n"
    "class C\n  fun tag m(x: U8) => None\n"
    "class D\n  fun tag m(x: U8) => None\n"
    "type Isect is (I1 iso & I2 iso)\n"
    "type Union is ((I1 iso & I2 iso) | C iso)\n";

  const char* constraints[] =
  {
    "((I1 iso & I2 iso) | C iso)",
    "(C iso | (I1 iso & I2 iso))",
    "(Isect | C iso)",
    "(Union | D iso)",
    "(((I1 iso & I2 iso) | C iso) | D iso)",
    "(Isect & K iso)",
    "Isect",
    "Union"
  };

  std::string src(types);
  int i = 0;

  for(const char* constraint : constraints)
  {
    src += "primitive P" + std::to_string(i++) + "\n  fun f[X: " + constraint +
      "](x: X) => (consume x).m(1)\n";
  }

  TEST_COMPILE(src.c_str());
}

TEST_F(IsectCallTest, CallOnRepeatedAliases)
{
  for(const char* call : repeated_calls)
  {
    TEST_COMPILE(repeated_alias_program("(C ref | D ref)",
      "(% & (% | E ref))", 40, call).c_str());
    TEST_COMPILE(repeated_alias_program("(I1 ref & I2 ref)",
      "(% & (I1 ref & %))", 40, call).c_str());
  }
}

TEST_F(IsectCallTest, CallOnManyMembersOfAnAliasThatIsDeclaredLater)
{
  // The use comes before the alias, so the intersection in it still has its
  // members in nested pairs. A lookup that starts again for each pair takes
  // almost two minutes here, and this one takes less than a second.
  std::string traits =
    "trait M1\n  fun q(a: U8): None\n"
    "trait M2\n  fun q(a: None): None\n"
    "trait M3\n  fun q(a: (U8 | None)): None\n"
    "type Inner is (M2 & M3)\n"
    "trait S1\ntrait S2\ntype Small is (S1 & S2)\n";
  std::string outer = "type Outer is (M1 & Inner";

  for(int i = 0; i < 100; i++)
  {
    std::string n = std::to_string(i);
    traits += "trait T" + n + "\ntype P" + n + " is (Small & T" + n + ")\n";
    outer += " & P" + n;
  }

  TEST_COMPILE((traits +
    "primitive F\n  fun f(x: box->Outer) => x~q()\n" + outer +
    ")\n").c_str());
}

TEST_F(IsectCallTest, TypeArgumentOnRepeatedTypesWithDifferentConstraints)
{
  // Each level has the level below twice, and the time goes up fast with the
  // depth if the call uses the methods of both.
  for(const char* step : {"((S ref & %) | %)", "((% & S ref) | %)",
    "(% | (S ref & %))", "((S ref | %) & %)", "((% | S ref) & %)",
    "(% & (% | S ref))"})
  {
    TEST_COMPILE(("interface val Other\n  fun other()\n"
      "interface A\n  fun f[Z: Any val]()\n"
      "interface S\n  fun f[Z: Other]()\n" +
      repeated_types("type ", " is ", "\n", "A ref", step, 16) +
      "\nprimitive P\n  fun f[X: T16](x: X) => x.f[U8]()\n").c_str());
  }
}

TEST_F(IsectCallTest, CallOnRepeatedTypeParameters)
{
  for(const char* call : repeated_calls)
  {
    TEST_COMPILE(repeated_typeparam_program("I1 ref", "(% & (I2 ref & %))",
      40, call).c_str());
  }
}

TEST_F(IsectCallTest, NamedArgumentOnRepeatedTypes)
{
  // Every method that the receiver can have has to agree on the name. The time
  // for the aliases that add a union with E goes up faster than for the others,
  // so there are fewer of them.
  const char* call = "x.a(where y = 2, x = 1)";

  TEST_COMPILE(repeated_alias_program("(C ref | D ref)", "(% & (% | C ref))",
    40, call).c_str());
  TEST_COMPILE(repeated_alias_program("(C ref | D ref)", "(% & (% | E ref))",
    8, call).c_str());
  TEST_COMPILE(repeated_alias_program("(I1 ref & I2 ref)",
    "(% & (I1 ref & %))", 40, call).c_str());
  TEST_COMPILE(repeated_typeparam_program("I1 ref", "(% & (I2 ref & %))", 40,
    call).c_str());
}

TEST_F(IsectCallTest, NamedArgumentOnRepeatedAliasesThroughAViewpoint)
{
  // A level without its aliases, which is how an arrow sees it, has twice the
  // members of the level below.
  for(const char* view : {"box->", "this->", "ref->"})
  {
    TEST_COMPILE(("interface A\n  fun a(x: U8)\n"
      "interface B\n  fun a(x: U8)\n"
      "interface C\n  fun a(x: U8)\n" +
      repeated_types("type ", " is ", "\n", "(A ref | B ref)",
        "(% & (% | C ref))", 20) +
      "\nprimitive P\n  fun f[X: T20](x: " + view +
      "X) => x.a(where x = 1)\n").c_str());
  }
}

TEST_F(IsectCallTest, NamedArgumentOnRepeatedAliasesWithAnImpossibleMember)
{
  // An X is always a box, so it can't be the `A iso`, whose parameters have
  // another order. Without that member, each level has to become one type
  // again, or the type doubles in size at each level.
  for(const char* step : {"(% & %)", "(% & (% | B box))"})
  {
    TEST_COMPILE(("trait A\n  fun tag a(x: U8, y: U8)\n"
      "trait B\n  fun tag a(y: U8, x: U8)\n" +
      repeated_types("type ", " is ", "\n",
        "(B val | B box | A iso)", step, 40) +
      "\nprimitive P\n  fun f[X: (T40 & Any box)](x: X) =>\n"
      "    x.a(where x = 1, y = 2)\n").c_str());
  }
}

// The type parameters A0 and B0 up to A<depth> and B<depth>. From A1 and B1 on,
// each is a union of both type parameters of the level below.
static std::string repeated_unions(const char* a, const char* b, int depth)
{
  std::string src = std::string("A0: ") + a + ", B0: " + b;

  for(int i = 1; i <= depth; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    std::string both = ": (A" + p + " | B" + p + ")";
    src += ", A" + n + both + ", B" + n + both;
  }

  return src;
}

TEST_F(IsectCallTest, CallOnRepeatedUnions)
{
  // I1 isn't a concrete type argument, so x.t[I1]() has to check every method.
  // x.a(1) omits an argument, so every method needs a default argument for it.
  for(const char* call : {"x.m()", "x.t[I1]()", "x.a(1)"})
  {
    TEST_COMPILE((std::string(repeated_members) + "primitive P\n  fun f[" +
      repeated_unions("C ref", "D ref", 40) + "](x: A40) => " + call +
      "\n").c_str());
  }
}

TEST_F(IsectCallTest, NamedArgumentOnRepeatedUnions)
{
  TEST_COMPILE((std::string(repeated_members) + "primitive P\n  fun f[" +
    repeated_unions("(C ref | D ref)", "(D ref | C ref)", 40) +
    "](x: A40) => x.a(where y = 2, x = 1)\n").c_str());
}

TEST_F(IsectCallTest, NamedArgumentOnTypeParametersThatNameTheTwoBefore)
{
  std::string src = std::string(repeated_members) +
    "primitive P\n  fun f[A0: (C ref | D ref), A1: (A0 | E ref)";

  for(int i = 2; i <= 20; i++)
  {
    src += ", A" + std::to_string(i) + ": (A" + std::to_string(i - 1) +
      " & (A" + std::to_string(i - 2) + " | E ref))";
  }

  TEST_COMPILE((src + "](x: A20) => x.a(where y = 2, x = 1)\n").c_str());
}

TEST_F(IsectCallTest, NamedArgumentOnTwoAliasesThatShareMembers)
{
  // A<n> and B<n> both have A<n - 1> and B<n - 1>. Each has a class of its own,
  // so neither is redundant. The time for this call goes up fast with `depth`.
  std::string src = "type A0 is C0 ref\ntype B0 is D0 ref\n";
  const int depth = 16;

  for(int i = 0; i <= depth; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);

    for(const char* c : {"C", "D"})
      src += "class " + (c + n) + "\n  fun box a(x: U8, y: U8) => None\n";

    if(i > 0)
    {
      std::string both = " is (A" + p + " | B" + p;
      src += "type A" + n + both + " | C" + n + " ref)\n"
        "type B" + n + both + " | D" + n + " ref)\n";
    }
  }

  TEST_COMPILE((src + "primitive P\n  fun f[X: A" + std::to_string(depth) +
    "](x: X) => x.a(where y = 2, x = 1)\n").c_str());
}

TEST_F(IsectCallTest, NameThatMembersOfRepeatedTypesDisagreeOn)
{
  // I2 and I3 are each in T40 many times. Each gets one note.
  const char* decls =
    "interface I1\n  fun box a(x: U8, y: U8)\n"
    "interface I2\n  fun box a(y: U8, x: U8)\n  fun two()\n"
    "interface I3\n  fun box a(z: U8, y: U8)\n  fun three()\n";
  std::string src = decls + repeated_types("type ", " is ", "\n",
    "(I1 ref & I2 ref & I3 ref)", "(% & (I1 ref & %))", 40) +
    "\nprimitive P\n  fun f[X: T40](x: X) => x.a(where x = 1, y = 2)\n";

  TEST_ERRORS_1(src.c_str(), "can't pass 'x' by name, the 'a' methods of X ref "
    "don't agree on which parameter has that name");

  errormsg_t* note = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_STREQ("parameter 1 is 'y' here", note->msg);
  note = note->frame;
  ASSERT_NE((void*)NULL, note);
  ASSERT_STREQ("parameter 1 is 'z' here", note->msg);
  ASSERT_EQ((void*)NULL, note->frame);
}

TEST_F(IsectCallTest, MethodOfAMemberAndOfAUnionMember)
{
  // T has I1 by itself and in a union. It gets one note.
  const char* src =
    "interface I1\n  fun box a(x: String, y: String)\n  fun one()\n"
    "interface J\n  fun box a(x: U8, y: U8)\n  fun j()\n"
    "interface K\n  fun box a(x: String, y: String)\n  fun k()\n"
    "interface I2\n  fun box a(y: U8, x: U8)\n  fun two()\n"
    "type T is (I1 ref & J ref & (I1 ref | K ref))\n"
    "primitive P\n"
    "  fun f[X: (I2 ref & T)](x: X, u: U8) => x.a(where x = u, y = u)\n";

  TEST_ERRORS_1(src, "can't pass 'x' by name, the 'a' methods of X ref don't "
    "agree on which parameter has that name");
  DO(check_note_lines({2, 5, 8}));
}

TEST_F(IsectCallTest, UnionMembersWithOneMethodAndTwoCapabilities)
{
  // C ref and C val have the same method, but the receiver can call it only as
  // a C val. That is after D val, so its note is too.
  const char* src =
    "interface I2\n  fun tag a(x: U8, y: U8)\n  fun two()\n"
    "class C\n  fun val a(y: U8, x: U8) => None\n"
    "class D\n  fun val a(z: U8, x: U8) => None\n"
    "class K\n  fun tag a(x: U8, y: U8) => None\n"
    "type T is (C ref | D val | C val | K ref)\n"
    "primitive P\n"
    "  fun f[X: (I2 #any & T)](x: X) => x.a(where x = 1, y = 2)\n";

  TEST_ERRORS_1(src, "can't pass 'x' by name, the 'a' methods of X #read don't "
    "agree on which parameter has that name");
  DO(check_note_lines({7, 5}));
}

TEST_F(IsectCallTest, RepeatedMemberInAUnionThatUsesDefaultMethods)
{
  // `f`'s W can be a U8 or not, so D[W]'s guard isn't decided. A union with
  // D[W] uses the methods without guards, also when an earlier lookup already
  // found the methods of its members.
  const char* decls =
    "class C[Q: Any val]\n"
    "  fun box m(): U8 iftype Q <: U8 => 1\n"
    "  fun box m(): (U8 | None) => None\n"
    "class D[Q: Any val]\n"
    "  fun box m(): U8 iftype Q <: U8 => 1\n"
    "  fun box m(): U8 => 1\n"
    "class E\n  fun box m(): (U8 | None | String) => None\n"
    "class F\n  fun box m(): (U8 | None | String) => None\n"
    "type C8[W: Any val] is C[U8] ref\n"
    "type DW[W: Any val] is D[W] ref\n";
  const char* types[] =
  {
    // The guard is undecided at every use of DW.
    "((DW[W] | E ref) & (DW[W] | F ref) & (DW[W] | C[U8] ref))",
    // C8's guard is true, but the union uses the method without a guard,
    // because DW's is undecided.
    "((C8[W] | F ref) & (C8[W] | DW[W]) & E ref)"
  };

  std::string src = decls;
  std::vector<const char*> errs;

  for(const char* type : types)
  {
    std::string n = std::to_string(errs.size());
    src += "type T" + n + "[W: Any val] is " + type + "\n"
      "class P" + n + "\n"
      "  fun box f[W: Any val, X: T" + n + "[W]](x: X) => let v: U8 = x.m()\n";
    errs.push_back("right side must be a subtype of left side");
  }

  errs.push_back(NULL);
  DO(test_expected_errors(src.c_str(), "expr", errs.data()));
}

TEST_F(IsectCallTest, SpecializedMethodOfARepeatedMember)
{
  // L's method doesn't take the type argument. A union with Y uses C's method
  // without a guard, but Y by itself gives the one that returns a U8.
  const char* src =
    "interface val Mk\n  new val create()\n"
    "interface L\n  fun box t[X: Mk val](): U8\n  fun l()\n"
    "trait C[Q: Any val, Z: Any val]\n"
    "  fun box t[X: Z](): U8 iftype Q <: U8 => 1\n"
    "  fun box t[X: Z](): (U8 | None) => None\n"
    "interface E[Z: Any val]\n  fun box t[X: Z](): (U8 | None)\n  fun e()\n"
    "interface F[Z: Any val]\n  fun box t[X: Z](): (U8 | None)\n  fun f()\n"
    "type Y is C[U8, Mk val] ref\n"
    "type T is (L ref & (Y | E[Mk val] ref) & (Y | F[Mk val] ref) & Y)\n"
    "primitive P\n"
    "  fun f[A: T](x: A): U8 => x.t[Mk val]()\n";

  TEST_COMPILE(src);
}

TEST_F(IsectCallTest, RepeatedAliasAtTheSamePlaceInTwoFiles)
{
  // The type argument of X40 is on the same line and column in both packages.
  std::string lib = "interface I1\n  fun box m()\nclass C\n"
    "type X0[W] is I1 ref\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string x = "X" + std::to_string(i - 1) + "[W]";
    lib += "type X" + std::to_string(i) + "[W] is (" + x + " & (I1 ref & " +
      x + "))\n";
  }

  module_add_magic_src("lib", lib.c_str(), &opt);
  module_add_magic_src("ya", "use \"lib\"\ntype Ya is X40[C]\n", &opt);
  module_add_magic_src("yb", "use \"lib\"\ntype Yb is X40[C]\n", &opt);
  TEST_COMPILE("use \"ya\"\nuse \"yb\"\n"
    "primitive P\n  fun f[A: (Ya & Yb)](x: A) => x.m()\n");
}

TEST_F(IsectCallTest, ChainOfAliasesThatIsUsedTwice)
{
  // Each alias has all the methods of the one below it, and only X<depth> has
  // two uses. Copying the methods of every one would take too long.
  std::string src =
    "interface val Mk\n  new val create()\n"
    "interface R\n  fun box t[X: Mk val](): U8\n  fun r()\n"
    "trait E\n  fun box t[X: Any val](): (U8 | None)\n  fun e()\n"
    "type X0 is E ref\n";
  const int depth = 150;

  for(int i = 1; i <= depth; i++)
  {
    std::string n = std::to_string(i);
    src += "interface S" + n + "\n  fun box t[X: Any val](): (U8 | None)\n"
      "  fun s" + n + "()\n"
      "type X" + n + " is (X" + std::to_string(i - 1) + " & S" + n + " ref)\n";
  }

  std::string top = "X" + std::to_string(depth);
  TEST_COMPILE((src + "type Z is (" + top + " & E ref)\n"
    "type Y is (R ref & " + top + " & Z)\n"
    "primitive P\n  fun f[A: Y](x: A) => x.t[Mk val]()\n").c_str());
}

TEST_F(IsectCallTest, MethodThatNeedsAConcreteTypeArgumentOnlyInAUnion)
{
  // K's method takes Mk for its type parameter, but as I1's method in the union
  // it needs a concrete type argument.
  TEST_COMPILE(
    "interface val Mk\n  new val create()\n"
    "interface I1\n  fun box t[X: Mk val](): U8\n  fun one()\n"
    "interface K[Z: Any val]\n  fun box t[X: Z](): U8\n  fun k()\n"
    "interface J\n  fun box t[X: Mk val](): U8\n  fun j()\n"
    "type Y is K[Mk val] ref\n"
    "type T is (J ref & (Y | I1 ref) & Y)\n"
    "primitive P\n"
    "  fun f[A: T](x: A): U8 => x.t[Mk val]()\n");
}

TEST_F(IsectCallTest, AliasInsideAndOutsideATypeParameter)
{
  // A is one of the members of X's constraint, and Y is used both inside A's
  // constraint and next to A.
  TEST_ERRORS_1(
    "class C\n  fun box a(x: U8, y: U8) => None\n"
    "class E\n  fun box a(x: U8, y: U8) => None\n"
    "class K\n  fun box a(y: U8, x: U8) => None\n"
    "interface G\n  fun box a(x: U8, y: U8)\n"
    "type Y is (C ref | K val)\n"
    "primitive P\n"
    "  fun f[A: (G ref & Y & (Y | E ref)), X: (A | (Y & G val))](x: X) =>\n"
    "    x.a(where x = 1, y = 2)\n",
    "can't pass 'x' by name");
}

TEST_F(IsectCallTest, AliasInAUnionWithMembersThatCannotBeTheReceiver)
{
  // The receiver is a ref, so it can't be V or W, and the methods in those
  // intersections don't count. Y's method counts where Y is a member of the
  // whole union, and its first parameter has another name.
  TEST_ERRORS_1(
    "interface Y0\n  fun box a(y: U8, z: U8)\n  fun yy()\n"
    "interface J\n  fun box a(x: U8, z: U8)\n  fun bb()\n"
    "interface V\n  fun box a(x: U8, z: U8)\n  fun vv()\n"
    "interface W\n  fun box a(x: U8, z: U8)\n  fun ww()\n"
    "interface K\n  fun box a(x: U8, z: U8)\n  fun kk()\n"
    "type Y is Y0 ref\n"
    "type T is\n"
    "  (J ref | ((Y | K ref) & V val) | ((Y | K ref) & W val) | Y)\n"
    "primitive P\n"
    "  fun f[X: T](x: X) => x.a(where x = 1, z = 2)\n",
    "can't pass 'x' by name");
}

TEST_F(IsectCallTest, AliasForTheReceiverAndForAMember)
{
  // The receiver is a ref, so it can't call I1's method. A lookup on Y that
  // doesn't check the receiver finds that method.
  const char* decls =
    "interface I1\n  fun val m(): U8\n  fun one()\n"
    "interface I2\n  fun box m(): (U8 | None)\n  fun two()\n"
    "interface J\n  fun box m(): (U8 | None | String)\n  fun j()\n"
    "class C\n  fun box m(): (U8 | None | String) => None\n"
    "type Y is (I1 ref & I2 ref)\n"
    "type T is ((Y | C ref) & Y & J ref)\n"
    "primitive P\n"
    "  fun f[X: T](x: X): ";

  TEST_COMPILE((std::string(decls) + "(U8 | None) => x.m()\n").c_str());
  TEST_ERRORS_1((std::string(decls) + "U8 => x.m()\n").c_str(),
    "function body isn't the result type");
}

TEST_F(IsectCallTest, NotesAboutARepeatedMemberKeepTheirOrder)
{
  // T1 is in X twice. Its note stays where it is first.
  const char* src =
    "trait M\n  fun box a(x: U8, q: U8)\n"
    "trait T1\n  fun box a(y: U8, q: U8)\n"
    "trait T2\n  fun box a(z: U8, q: U8)\n"
    "trait E\n  fun box a(w: U8, q: U8)\n"
    "type Y is (T1 ref & E ref)\n"
    "type X is (M ref & T1 ref & T2 ref & Y)\n"
    "primitive P\n"
    "  fun f[A: X](x: A) => x.a(where x = 1, q = 2)\n";

  TEST_ERRORS_1(src, "can't pass 'x' by name, the 'a' methods of A ref don't "
    "agree on which parameter has that name");

  DO(check_note_lines({4, 6, 8}));
}

TEST_F(IsectCallTest, NoteAboutATypeArgumentOfARepeatedAlias)
{
  // Every member of X1 has C, but the ones with S1 and S2 use their methods.
  // The result that isn't a U8 is from the last one, on line 12.
  const char* src =
    "trait C[Q: Any val]\n  fun box g(): Q\n"
    "trait S1\n  fun box g(): U8\n"
    "trait S2\n  fun box g(): U8\n"
    "trait V\n  fun box v()\n"
    "type X0[W: Any val] is C[W] ref\n"
    "type X1 is ((X0[(U8 | U16)] & S1 ref) |\n"
    "  (X0[(U8 | U16)] & S2 ref) |\n"
    "  (X0[(U8 | U16)] & V ref))\n"
    "primitive P\n"
    "  fun f(x: X1) => let s: U8 = x.g()\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");

  bool found = false;

  for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
    e = e->frame)
  {
    if(strstr(e->msg, "U16 val is not a subtype of U8 val") != NULL)
    {
      ASSERT_EQ((size_t)12, e->line);
      found = true;
    }
  }

  ASSERT_TRUE(found);
}

TEST_F(IsectCallTest, ConstructorOnRepeatedTypes)
{
  const char* decls =
    "interface I1\n  new create()?\n"
    "interface I2\n  new create()\n  fun two()\n";
  const char* step = "(% & (I1 ref & %))";

  DO(test_compile((decls + repeated_types("type ", " is ", "\n", "I1 ref",
    step, 40) + "\nprimitive P\n"
    "  fun f[X: T40]() ? => X.create()?; None\n").c_str(), "verify"));

  DO(test_compile((decls + ("primitive P\n  fun f[" + repeated_types("", ": ",
    ", ", "I1 ref", step, 40)) + "]() ? => T40.create()?; None\n").c_str(),
    "verify"));

  // I2's constructor can't raise an error, so the call can't raise one either.
  DO(test_compile((decls + repeated_types("type ", " is ", "\n",
    "(I1 ref & I2 ref)", step, 40) + "\nprimitive P\n"
    "  fun f[X: T40]() => X.create(); None\n").c_str(), "verify"));
}

TEST_F(IsectCallTest, ConstructorOfATypeParameterInALoop)
{
  // Where `A <: C` holds, the constraints go from A to C, to B, and back to A.
  // The search for a total constructor comes to C from A, before it gets to
  // I2, so it finds none for C there. C has one where X names it.
  DO(test_compile(
    "interface I1\n  new create()?\n  fun one()\n"
    "interface I2\n  new create()\n  fun two()\n"
    "interface J\n  fun j()\n"
    "interface K\n  fun k()\n"
    "primitive P\n"
    "  fun f[A: I1 ref, B: A, C: B,\n"
    "    X: (I1 ref & ((A & J ref) | (C & K ref)))]() =>\n"
    "    iftype A <: C then\n"
    "      iftype A <: I2 ref then X.create(); None end\n"
    "    end\n", "verify"));
}

TEST_F(IsectCallTest, ConstructorOnRepeatedTypesNextToALoop)
{
  // Where `X <: A` holds, the constraints go from A to B, to X, and back to A.
  // That says nothing about T40, which has only partial constructors.
  std::string src =
    "interface I1\n  new create()?\n  fun one()\n"
    "interface I2\n  new create()?\n  fun two()\n" +
    repeated_types("type ", " is ", "\n", "(I1 ref & I2 ref)",
      "(% & (I1 ref & %))", 40) +
    "\nprimitive P\n"
    "  fun f[X: I1 ref, B: X, A: (B & T40)]() ? =>\n"
    "    iftype X <: A then A.create()?; None end\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(IsectCallTest, ConstructorOnRepeatedTypesAboveALoop)
{
  // Where `X <: B` holds, X and B have each other as constraints. Every T
  // leads to that loop.
  std::string src =
    "interface I1\n  new create()?\n  fun one()\n"
    "interface I2\n  new create()?\n  fun two()\n"
    "primitive P\n"
    "  fun f[X: I1 ref, B: X, " +
    repeated_types("", ": ", ", ", "(B & I2 ref)", "(% & (I1 ref & %))", 40) +
    "]() ? =>\n"
    "    iftype X <: B then T40.create()?; None end\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(IsectCallTest, TypeArgumentThatRepeatedTypesReject)
{
  // The call uses K's method, which accepts the type argument. Those of I1 and
  // I2 need a concrete one.
  const char* decls =
    "interface val Mk\n  new val create()\n"
    "interface I1\n  fun box t[X: Mk val](): U8\n"
    "interface I2\n  fun box t[X: Mk val](): U8\n  fun two()\n"
    "interface K[Z: Any val]\n  fun box t[X: Z](): (U8 | None)\n"
    "  fun k()\n";

  TEST_ERRORS_1((decls + repeated_types("type ", " is ", "\n",
    "(I1 ref & I2 ref)", "(% & (I1 ref & %))", 40) +
    "\nprimitive P\n"
    "  fun f[X: (T40 | K[Mk val] ref)](x: X) => x.t[Mk val]()\n").c_str(),
    "a constructable constraint can only be fulfilled by a concrete type "
    "argument");
}

TEST_F(IsectCallTest, MissingMethodOnRepeatedAliases)
{
  std::string src = repeated_alias_program("(I1 ref & I2 ref)",
    "(% & (I1 ref & %))", 40, "x.none()");
  TEST_ERRORS_1(src.c_str(), "couldn't find 'none'");
}

TEST_F(IsectCallTest, MissingMethodOnRepeatedTypeParameters)
{
  std::string src = repeated_typeparam_program("I1 ref", "(% & (I2 ref & %))",
    40, "x.none()");
  TEST_ERRORS_1(src.c_str(), "couldn't find 'none'");
}

TEST_F(IsectCallTest, MissingMethodOnRepeatedUnions)
{
  const size_t depth = 40;

  DO(test_error(("class C\nclass D\nprimitive P\n  fun f[" +
    repeated_unions("(C ref | D ref)", "(C ref | D ref)", depth) + "](x: A" +
    std::to_string(depth) + ") => x.none()\n").c_str(), "expr"));

  // The call looks at every type parameter except the last B. Each one is a
  // union with one error for each of its two members, and in A0 and B0 there's
  // another one for each class.
  ASSERT_EQ((4 * depth) + 6, errors_get_count(opt.check.errors));
}

TEST_F(IsectCallTest, OnlyMethodsTheReceiverCanCallTakeTheArgument)
{
  // AsString's method takes a String, but only a mutable receiver can call it.
  const char* decls =
    "interface AsU8\n"
    "  fun box f(a: U8)\n"
    "  fun one()\n"
    "interface AsU8Too\n"
    "  fun box f(a: U8)\n"
    "  fun two()\n"
    "interface AsString\n"
    "  fun ref f(a: String)\n"
    "  fun three()\n"
    "interface BoxString\n"
    "  fun box f(a: String)\n"
    "  fun four()\n";

  const struct
  {
    const char* type;
    bool takes_u8;
    bool takes_string;
  } cases[] =
  {
    {"(AsU8 val & AsString val)", true, false},
    {"(AsString val & AsU8 val)", true, false},
    {"(AsU8 val & AsU8Too val & AsString val)", true, false},
    {"(AsU8 ref & AsString ref)", true, true},
    {"(AsString ref & AsU8 ref)", true, true},
    {"(BoxString val | (AsU8 val & AsString val))", false, false},
    {"((AsU8 val & AsString val) | BoxString val)", false, false},
    {"(BoxString val | (AsU8 val & AsU8Too val & AsString val))", false, false},
    {"((BoxString val & AsU8Too val) | (AsU8 val & AsString val))", true,
      false},
    {"(BoxString ref | (AsU8 ref & AsString ref))", false, true}
  };

  for(const auto& c : cases)
  {
    for(const char* arg : {"U8", "String"})
    {
      for(bool typeparam : {false, true})
      {
        std::string src = std::string(decls) + "primitive P\n  fun g" +
          (typeparam ? std::string("[X: ") + c.type + "](x: X" :
          std::string("(x: ") + c.type) + ", a: " + arg + ") => x.f(a)\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if((arg[0] == 'U') ? c.takes_u8 : c.takes_string)
        {
          TEST_COMPILE(src.c_str());
        } else {
          TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
        }
      }
    }
  }
}

// Get's type argument is a type parameter that the rest of the constraint
// narrows to a concrete type, and to another one in each branch.
static const char* const narrowed_typeparams =
  "class val A\n"
  "class val B\n"
  "interface val Get[X: Any val]\n"
  "  fun get(): X\n"
  "  fun both(): (X, Bool)\n"
  "  fun add(x: X): X\n"
  "primitive GetA is Get[A]\n"
  "  fun get(): A => A\n"
  "  fun both(): (A, Bool) => (A, true)\n"
  "  fun add(x: A): A => x\n"
  "primitive GetB is Get[B]\n"
  "  fun get(): B => B\n"
  "  fun both(): (B, Bool) => (B, true)\n"
  "  fun add(x: B): B => x\n"
  // This isn't a Get, whatever X is.
  "class val C\n"
  "  fun get(): A => A\n"
  "  fun both(): (B, Bool) => (B, true)\n"
  "  fun add(x: C): C => x\n";

TEST_F(IsectCallTest, TypeParameterNarrowedInEachBranch)
{
  // GetA and GetB each decide what U is. T can't be a C.
  const char* funs[] =
  {
    "g[T: ($G), U: Any val](x: T): U => x.get()",
    "g[T: ($G), U: Any val](x: T): (U, Bool) => x.both()",
    "g[T: ($G), U: Any val](x: T, y: U): U => x.add(y)",
    "g[U: Any val, T: ($G)](x: T): U => x.get()"
  };

  const char* constraints[] =
  {
    "Get[U] & (GetA | GetB)", "(GetA | GetB) & Get[U]",
    "Get[U] & (GetA | C | GetB)", "(C | GetB | GetA) & Get[U]"
  };

  for(std::string fun : funs)
  {
    for(const char* constraint : constraints)
    {
      std::string src = fun;
      src.replace(src.find("$G"), 2, constraint);
      src = std::string(narrowed_typeparams) + "primitive P\n  fun " + src +
        "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(IsectCallTest, TwoTypeParametersNarrowedToOneType)
{
  // U and V are the same type in each branch, but no type in the function's
  // signature says so. The result can't be both.
  for(const char* constraint : {"(Get[U] & (GetA | GetB) & Get[V])",
    "(Get[V] & Get[U] & (GetA | GetB))"})
  {
    std::string src = std::string(narrowed_typeparams) +
      "primitive P\n  fun g[T: " + constraint +
      ", U: Any val, V: Any val](x: T): U => x.get()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "return types that can't be combined");
  }
}

TEST_F(IsectCallTest, PointerBranchesAsAnArgumentWithNoCommonParameterType)
{
  // Only A.f takes a tag receiver, so the call on an iso uses that one, and an
  // `if` between two pointers is an argument like any other.
  for(const char* args : {"if c then k else j end, 1",
    "where t = if c then k else j end, u = 1"})
  {
    std::string src = std::string("interface A\n"
      "  fun tag f(t: Pointer[None] ref, u: U8): U8\n"
      "  fun one()\n"
      "interface B\n"
      "  fun ref f(t: Pointer[None] ref, w: U8): String\n"
      "  fun two()\n"
      "primitive P\n"
      "  fun g(x: (A iso & B iso), c: Bool, k: Pointer[None],\n"
      "    j: Pointer[None]): U8 =>\n"
      "    x.f(") + args + ")\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IsectCallTest, LiteralsAndValuesOfANarrowedTypeParameter)
{
  // T is one of the numeric types in each branch, so a literal has type T.
  std::string src = "primitive P\n";
  int count = 0;

  for(const char* constraint : {"(Integer[T] val & Int)",
    "(Int & Integer[T] val)"})
  {
    for(const char* body : {"x.addc(y)", "x.addc(1)", "(x + y, true)",
      "(x + 1, true)"})
      src += "  fun g" + std::to_string(count++) + "[T: " + constraint +
        "](x: T, y: T): (T, Bool) => " + body + "\n";
  }

  src += "  fun abs[T: (SignedInteger[T, U] val & (I8 | U8 | I16)),\n"
    "    U: UnsignedInteger[U] val](x: T): U => x.abs()\n";

  // The test builtin has no Integer or SignedInteger.
  set_builtin(NULL);
  TEST_COMPILE(src.c_str());
}

TEST_F(IsectCallTest, BranchWithoutAnAnswerIsAnError)
{
  // The result is a K if K is a Grow. To know that, the compiler has to compare
  // `next`. It can't if the type arguments keep growing.
  struct { const char* next; bool compiles; } cases[] =
  {
    {"X", true},
    {"Box[X]", false}
  };

  for(auto& c : cases)
  {
    for(const char* constraint : {"(GetsGrow & GetsK)", "(GetsK & GetsGrow)"})
    {
      std::string src = std::string("class val Box[A]\n"
        "interface val Grow[X]\n"
        "  fun next(): Grow[") + c.next + "]\n"
        "interface val Grow2[X]\n"
        "  fun next(): Grow2[" + c.next + "]\n"
        "class val K\n"
        "  fun next(): Grow2[U8] => this.next()\n"
        "interface val GetsGrow\n"
        "  fun get(): Grow[U8]\n"
        "interface val GetsK\n"
        "  fun get(): K\n"
        "primitive P\n"
        "  fun f[T: " + constraint + "](x: T): Any tag => x.get()\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.compiles)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), "return types, but ponyc can't tell whether "
          "those types can be combined into one type");
      }
    }
  }
}

TEST_F(IsectCallTest, ResultWithTheOnlyTypeInAConstraint)
{
  // T can only be a K, so Box[T] is Box[K]. The compiler can't tell whether K
  // is a Grow, but no type fits T if it isn't.
  for(const char* constraint : {"(Grow[U8, Box[T] val] & K)",
    "(K & Grow[U8, Box[T] val])"})
  {
    std::string src = std::string("class val Box[A]\n"
      "interface val Grow[X, R: Any val]\n"
      "  fun next(): Grow[Box[X], R]\n"
      "  fun get(): R\n"
      "interface val Grow2[X]\n"
      "  fun next(): Grow2[Box[X]]\n"
      "  fun get(): Box[K]\n"
      "class val K\n"
      "  fun next(): Grow2[U8] => this.next()\n"
      "  fun get(): Box[K] => Box[K]\n"
      "primitive P\n"
      "  fun f[T: ") + constraint + "](x: T): Box[K] => x.get()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IsectCallTest, TypeArgumentNeedsThisOfATypeParameter)
{
  // View's method takes the type argument only if `this` is X.
  const char* types =
    "class Pair[B: Any #read]\n"
    "interface NeedsNone\n"
    "  fun box g[A: None](): (U8 | String)\n"
    "  fun box h[A: None](a: A): (U8 | String)\n"
    "  fun box one() => None\n"
    "interface View[B: Any #read]\n"
    "  new tag create()\n"
    "  fun box g[A: (Pair[this->B] box | None)](): (U8 | None)\n"
    "  fun box h[A: (Pair[this->B] box | None)](a: A): (U8 | None)\n"
    "  fun box two() => None\n"
    "primitive P\n"
    "  fun f[";

  const char* first = "NeedsNone #read & View[String ref] #read";
  const char* second = "View[String ref] #read & NeedsNone #read";
  std::string params[] =
  {
    std::string("X: (") + first + ")",
    std::string("X: (") + second + ")",
    std::string("Y: (") + first + "), X: Y"
  };

  for(auto& p : params)
  {
    for(const char* call : {"x.g[Pair[X->String ref] box]()", "x.h(p)"})
    {
      std::string start = std::string(types) + p +
        "](x: X, p: Pair[X->String ref] box): ";
      SCOPED_TRACE(start + call);
      TearDown();
      SetUp();
      TEST_COMPILE((start + "(U8 | None) =>\n    " + call + "\n").c_str());

      // NeedsNone's result doesn't count.
      TearDown();
      SetUp();
      TEST_ERRORS_1((start + "U8 =>\n    " + call + "\n").c_str(),
        "function body isn't the result type");
    }
  }
}

TEST_F(IsectCallTest, MembersThatCannotGiveOneSignature)
{
  // Both orders of the members, for calls that used one member's method before.
  struct
  {
    const char* a;
    const char* b;
    const char* call;
    const char* error;
  } cases[] =
  {
    {"fun ref m(): U8", "fun ref m(): (U8, U8)", "x.m()",
      "return types that can't be combined into one type"},
    {"fun ref m(): (U8, U8)", "fun ref m(): (U8, U8, U8)", "x.m()",
      "return types that can't be combined into one type"},
    {"fun ref m(a: S val): U8", "fun ref m(a: U8): U8", "x.m(s)",
      "that can't be combined into one type"},
    {"fun ref m[X: Any val](): U8", "fun ref m[X: Any val, Y: Any val](): U8",
      "x.m[U8]()", "don't have the same number of type parameters"},
    {"fun ref m[X: Any val](): U8", "fun ref m(): U8", "x.m[U8]()",
      "don't have the same number of type parameters"},
    {"fun ref m[X: Any val](a: X): U8",
      "fun ref m[X: Any val = String](a: Any val): U8", "x.m(U8(1))",
      "need different type arguments"}
  };

  for(auto& c : cases)
  {
    for(const char* type : {"(A & B)", "(B & A)"})
    {
      std::string src = std::string("struct S\n"
        "interface A\n"
        "  ") + c.a + "\n"
        "  fun one() => None\n"
        "interface B\n"
        "  " + c.b + "\n"
        "  fun two() => None\n"
        "primitive P\n"
        "  fun f(x: " + type + ", s: S val) => " + c.call + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), c.error);
    }
  }
}

// Both members count when `[En]` is checked, and B's method accepts it. The
// result or an argument can then rule out B's method for an iso. The type
// argument has to meet the constraint of A's method too if that's the one left.
TEST_F(IsectCallTest, TypeArgumentOutsideTheConstraintOfTheMethodThatIsLeft)
{
  const char* outside = "type argument is outside its constraint";
  const struct { const char* constraint; const char* receiver; const char* call;
    const char* error; } cases[] =
  {
    {"String", "iso", "x.result[En](e)", outside},
    {"String", "iso", "x~result[En](e)()", outside},
    {"String", "iso", "x.arg[En](e, k)", outside},
    {"String", "ref", "recover x.result[En](e) end", outside},

    {"En", "iso", "x.result[En](e)", NULL},
    {"Any val", "iso", "x.result[En](e)", NULL},
    {"En", "iso", "x.arg[En](e, k)", NULL},

    // B's method is the one that's used.
    {"String", "iso", "x.result[En](e); 1", NULL},
    {"String", "iso", "x.>result[En](e); 1", NULL},
    {"String", "iso", "x.arg[En](e, K)", NULL},
    {"String", "ref", "x.arg[En](e, k)", NULL}
  };

  for(const auto& c : cases)
  {
    for(bool swap : {false, true})
    {
      std::string a = std::string("A ") + c.receiver;
      std::string b = std::string("B ") + c.receiver;
      std::string src = std::string(
        "primitive En\n"
        "class K\n"
        "  new iso create() => None\n"
        "interface A\n"
        "  fun tag result[X: ") + c.constraint + "](a: X): U8\n"
        "  fun tag arg[X: " + c.constraint + "](a: X, k: K tag): U8\n"
        "interface B\n"
        "  fun ref result[X: En](a: X): String ref\n"
        "  fun ref arg[X: En](a: X, k: K ref): U8\n"
        "primitive P\n"
        "  fun f(x: (" + (swap ? (b + " & " + a) : (a + " & " + b)) +
        "), e: En, k: K ref): U8 =>\n"
        "    " + c.call + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }
}

// The object can be a C, or an A and a B, and in some cases also a D. For an
// iso, B's method doesn't count. Each member of the union has to accept the
// type argument. In an intersection, it's enough that D's method does.
TEST_F(IsectCallTest, TypeArgumentOutsideTheConstraintOfOneMemberOfAUnion)
{
  const char* outside = "type argument is outside its constraint";
  const struct { const char* isect; const char* constraint; const char* error; }
    cases[] =
  {
    {"(A iso & B iso)", "String", outside},
    {"(B iso & A iso)", "String", outside},
    {"(A iso & B iso)", "En", NULL},
    {"(D iso & A iso & B iso)", "String", NULL},
    {"(B iso & A iso & D iso)", "String", NULL}
  };

  for(const auto& c : cases)
  {
    for(bool swap : {false, true})
    {
      std::string type = swap ? (std::string("(") + c.isect + " | C iso)") :
        (std::string("(C iso | ") + c.isect + ")");
      std::string src = std::string(
        "primitive En\n"
        "interface A\n"
        "  fun tag f[X: ") + c.constraint + "](a: X): U8\n"
        "interface B\n"
        "  fun ref f[X: En](a: X): String ref\n"
        "interface C\n"
        "  fun tag f[X: Any val](a: X): (U16 | None)\n"
        "  fun tag only_c()\n"
        "interface D\n"
        "  fun tag f[X: Any val](a: X): U8\n"
        "  fun tag only_d()\n"
        "primitive P\n"
        "  fun g(x: " + type + ", e: En): (U8 | U16 | None) =>\n"
        "    x.f[En](e)\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }
}

// A needs the receiver to recover. An argument that isn't sendable rules that
// out, so only B's method counts.
TEST_F(IsectCallTest, KindsOfArgumentsThatRuleOutRecovery)
{
  static const struct { const char* arg; bool rules_out; } cases[] =
  {
    {"r", true},
    {"(None; r)", true},
    {"if c then r else r end", true},
    {"if c then r else error end", true},
    {"ifdef linux then r else r end", true},
    {"iftype T <: K ref then r else r end", true},
    {"match c | true => r else r end", true},
    {"match c | true => K else v end", true},
    {"match c | true => error else r end", true},
    {"match c | true => (None; r) else (if c then v else r end) end", true},
    {"try if c then error end; r else v end", true},
    {"try if c then error end; v else r end", true},
    {"while c do r else r end", true},
    {"while c do if c then break r end; v else v end", true},
    {"repeat r until c end", true},
    {"with d = D do r end", true},
    {"u as K ref", true},
    {"(var q: K ref = r; q = r)", true},
    {"@get()", true},
    {"object ref fun ref m() => None end", true},
    {"(r, v)._1", true},
    {"[as K ref: r](0)?", true},
    {"{(): K ref => K}()", true},
    {"iftype T <: K ref then r else error end", true},

    {"v", false},
    {"(r; v)", false},
    {"match c | true => v else v end", false},

    // A K ref or a K tag is a K tag.
    {"match c | true => r else t end", false},
    {"try if c then error end; r else t end", false},

    {"while c do if c then break v end; v else v end", false},
    {"w as K val", false},
    {"object val fun m() => None end", false}
  };

  for(const auto& c : cases)
  {
    for(const char* type : {"(A iso & B iso)", "(B iso & A iso)"})
    {
      std::string src = std::string(
        "use @get[K ref]()\n"
        "class K\n"
        "  new ref create() => None\n"
        "class D\n"
        "  new ref create() => None\n"
        "  fun ref dispose() => None\n"
        "interface A\n"
        "  fun ref m[X](a: Any val)\n"
        "  fun one() => None\n"
        "interface B\n"
        "  fun tag m(a: Any tag)\n"
        "  fun two() => None\n"
        "primitive P\n"
        "  fun f[T: Any #any](x: ") + type + ", c: Bool, r: K ref, v: K val,\n"
        "    t: K tag, u: (K ref | None), w: (K val | None)) ?\n"
        "  =>\n"
        "    x.m(" + c.arg + ")\n"
        "    error\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.rules_out)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(),
          "don't have the same number of type parameters");
      }
    }
  }
}

TEST_F(IsectCallTest, QuestionMarkOfACallOnSeveralMembers)
{
  // A call on a union can raise an error if a member's method can. A call on an
  // intersection can't if a member's method can't.
  const char* yes = "fun f() ?";
  const char* no = "fun f()";
  const char* yes_group = "fun f() iftype X <: U8 ?\n  fun f() ?";
  const char* no_if_u8 = "fun f() iftype X <: U8\n  fun f() ?";

  struct
  {
    const char* a;
    const char* b;
    bool union_partial;
    bool isect_partial;
  } cases[] =
  {
    {yes, yes, true, true},
    {no, no, false, false},
    {yes, no, true, false},
    {yes_group, yes, true, true},
    {no_if_u8, yes, true, false},
    {no_if_u8, no, false, false}
  };

  for(auto& c : cases)
  {
    for(bool is_union : {true, false})
    {
      bool partial = is_union ? c.union_partial : c.isect_partial;
      std::string op = is_union ? " | " : " & ";
      std::string ab = "A[U8] box" + op + "B[U8] box";
      std::string ba = "B[U8] box" + op + "A[U8] box";
      std::string params[] =
      {
        "(x: (" + ab + "))", "(x: (" + ba + "))", "(x: Alias)",
        "[T: (" + ab + ")](x: T)", "[T: (" + ba + ")](x: T)"
      };

      for(auto& param : params)
      {
        for(bool mark : {true, false})
        {
          std::string src = std::string("interface A[X]\n"
            "  ") + c.a + "\n"
            "  fun one() => None\n"
            "interface B[X]\n"
            "  " + c.b + "\n"
            "  fun two() => None\n"
            "type Alias is (" + ab + ")\n"
            "primitive P\n"
            "  fun g" + param + (partial ? " ?" : "") + " => x.f()" +
            (mark ? "?\n" : "\n");
          SCOPED_TRACE(src);
          TearDown();
          SetUp();

          if(mark == partial)
          {
            DO(test_compile(src.c_str(), "verify"));
          } else {
            const char* errs[] = {mark ? "call is partial but the method is "
              "not" : "call is not partial but the method is", NULL};
            DO(test_expected_errors(src.c_str(), "verify", errs));
          }
        }
      }
    }
  }
}

TEST_F(IsectCallTest, TypesOfMembersThatDoNotCountDoNotHaveToCombine)
{
  // The types of B's method can't be combined with those of A's. It doesn't
  // count if x can't recover for the argument `n`, or if U8 is outside the
  // constraint.
  struct
  {
    const char* a;
    const char* b;
    const char* caps;
    const char* use;
  } cases[] =
  {
    {"fun box f(n: Note ref): (Note val | None)",
      "fun ref f(n: Note ref): (Note ref | None)", "trn", "x.f(n)"},
    {"fun box f(n: Note ref): (Note val | None)",
      "fun ref f(n: Note ref): (Note ref | None)", "trn", "x.f(where n = n)"},
    {"fun box f[T: Any val](n: Note ref): (Note val | None)",
      "fun ref f[T: Any val](n: Note ref): (Note ref | None)", "trn",
      "x.f[U8](n)"},
    {"fun box f[T: Any val](n: Note ref, t: T): (Note val | None)",
      "fun ref f[T: Any val](n: Note ref, t: T): (Note ref | None)", "trn",
      "x.f(n, U8(1))"},
    {"fun box f[T: Any val](t: T): (Note val | None)",
      "fun box f[T: String](t: T): (Note ref | None)", "box", "x.f(U8(1))"},
    {"fun box f[T: Any val](t: T): (Note val | None)",
      "fun box f[T: String](t: T): (Note ref | None)", "box", "x.f[U8](1)"},
    {"fun box f[T: Any val](t: T): (Note val | None)",
      "fun box f[T: String](t: T): (Note ref | None)", "box",
      "(x~f(U8(1)))()"},
    {"fun box f[T: Any val](t: T, a: U8): (Note val | None)",
      "fun box f[T: String](t: T, a: S val): (Note val | None)", "box",
      "x.f(U8(1), U8(2))"}
  };

  for(auto& c : cases)
  {
    std::string a = std::string("A ") + c.caps;
    std::string b = std::string("B ") + c.caps;

    for(const std::string& type : {a + " & " + b, b + " & " + a})
    {
      for(const char* result : {"(Note val | None)", "(Note ref | None)"})
      {
        std::string src = std::string("struct S\n"
          "class Note\n"
          "interface A\n"
          "  ") + c.a + "\n"
          "  fun one() => None\n"
          "interface B\n"
          "  " + c.b + "\n"
          "  fun two() => None\n"
          "primitive P\n"
          "  fun g(x: (" + type + "), n: Note ref): " + result + " =>\n"
          "    " + c.use + "\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(strstr(result, "val") != NULL)
        {
          TEST_COMPILE(src.c_str());
        } else {
          TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
        }
      }
    }
  }
}

TEST_F(IsectCallTest, MemberThatCannotRecoverDoesNotNarrowTheResult)
{
  for(const char* method : {"f(n: Note ref)", "f[T: Any val](n: Note ref)",
    "f[T: Any val](n: Note ref, t: T)"})
  {
    const char* use = (strchr(method, '[') == NULL) ? "x.f(n)" :
      ((strstr(method, "t: T") == NULL) ? "x.f[U8](n)" : "x.f(n, U8(1))");

    for(const char* type : {"(A trn & B trn)", "(B trn & A trn)"})
    {
      std::string src = std::string("class Note\n"
        "interface A\n"
        "  fun box ") + method + ": (U8 | String)\n"
        "  fun one() => None\n"
        "interface B\n"
        "  fun ref " + method + ": (U8 | None)\n"
        "  fun two() => None\n"
        "primitive P\n"
        "  fun g(x: " + type + ", n: Note ref): U8 => " + use + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

static const char* const no_one_result =
  "return types that can't be combined into one type";
static const char* const no_one_param =
  "that can't be combined into one type";
static const char* const other_result = "function body isn't the result type";

// `methods` are those of I0, I1 and so on. `use` is the rest of a method of P,
// where `$T` stands for the type with all of them as members. `error` is what
// each order gives, or NULL.
struct members_case_t
{
  std::vector<std::string> methods;
  const char* op;
  const char* use;
  const char* error;
};

TEST_F(IsectCallTest, OrderOfTheMembersDoesNotMatter)
{
  const members_case_t cases[] =
  {
    // Two of the results have no intersection, but the third one makes one of
    // them redundant.
    {{"f(): (C1 tag | None)", "f(): (C1 box | (U8, U8))", "f(): Any box"},
      " & ", "g(x: $T): C1 box => x.f()", NULL},
    {{"f(): C1 tag", "f(): T1 val", "f(): (C1 val | C1 trn^ | C2 val)"},
      " & ", "g(x: $T): C1 val => x.f()", NULL},
    {{"f(): (T2 val | C1 box | C1 iso^)", "f(): T2 val", "f(): T1 val"},
      " & ", "g(x: $T): (T1 val & T2 val) => x.f()", NULL},
    {{"f(): (C1 trn^ | C1 tag)", "f(): Any box", "f(): (C1 box | C2 val)"},
      " & ", "g(x: $T): C1 box => x.f()", NULL},
    {{"f(): C1 ref", "f(): (C1 ref | None)", "f(): (C1 val | None)"},
      " & ", "g(x: $T) => x.f()", no_one_result},
    // A union can't have a struct as one of several members.
    {{"f(): Any tag", "f(): S ref"}, " | ", "g(x: $T) => x.f()",
      no_one_result},
    {{"f(): (C1 val | Any tag)", "f(): (None | C1 val)", "f(): S box"},
      " | ", "g(x: $T) => x.f()", no_one_result},
    {{"f(x: (Any tag | None))", "f(x: S ref)", "f(x: (U8 | C1 val | T1 val))"},
      " & ", "g(x: $T) => x.f(U8(1))", no_one_param},
    {{"f(x: None)", "f(x: S tag)", "f(x: U8)"}, " & ",
      "g(x: $T, s: S) => x.f(s)", no_one_param},
    // The parameters and the results have a conflict.
    {{"f(x: None): S", "f(x: S tag): U8", "f(x: S ref): U8"}, " & ",
      "g(x: $T) => x.f(None)", no_one_result},
    // The class tells what T is.
    {{"f(): None", "f(): (T | None)"}, " & ",
      "g[T: Any val](x: $T): (T | None) => x.f()", NULL}
  };

  for(const members_case_t& c : cases)
  {
    std::string decls = "trait T1\ntrait T2\nclass C1 is T1\nclass C2\n"
      "struct S\n";
    std::vector<std::string> members;

    for(const std::string& method : c.methods)
    {
      std::string n = std::to_string(members.size());
      bool open = method.find("(T |") != std::string::npos;
      decls += "interface I" + n + (open ? "[T: Any val]" : "") +
        "\n  fun box " + method + "\n  fun box m" + n + "() => None\n";
      members.push_back("I" + n + (open ? "[T]" : "") + " box");
    }

    for(const std::string& type : in_each_order(members, c.op))
    {
      std::string use = c.use;
      use.replace(use.find("$T"), 2, type);
      std::string src = decls + "primitive P\n  fun " + use + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }
}

TEST_F(IsectCallTest, ResultThatMentionsThisCountsInEachOrder)
{
  // On a box receiver, `this->S ref` is an S box, which a val W must not give
  // as an S ref.
  const char* decls =
    "class S\n"
    "interface A\n  fun box f(): S ref\n  fun box a()\n"
    "  fun box p(x: S ref)\n  fun box q[Z: Any #any](x: S ref)\n"
    "interface B\n  fun box f(): this->S ref\n  fun box b()\n"
    "  fun box p(x: this->S ref)\n"
    "  fun box q[Z: Any #any](x: this->S ref)\n"
    "interface C\n  fun box f(): U8\n  fun box c()\n";
  struct { std::vector<std::string> members; const char* op; const char* fun;
    const char* error; } cases[] =
  {
    {{"A ref", "B ref"}, " | ", "g(): S ref => x.f()", other_result},
    {{"A ref", "B ref"}, " | ", "g(): S box => x.f()", NULL},
    {{"A ref", "B ref", "C ref"}, " | ", "g(): (S ref | U8) => x.f()",
      other_result},
    {{"A ref", "B ref", "C ref"}, " | ", "g(): (S box | U8) => x.f()", NULL}
  };

  for(auto& c : cases)
  {
    for(const std::string& type : in_each_order(c.members, c.op))
    {
      std::string src = std::string(decls) + "class W[X: " + type + "]\n"
        "  let x: X\n"
        "  new create(x': X) => x = consume x'\n"
        "  fun box " + c.fun + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }

  for(const char* call : {"x.p(s)", "x.q[U8](s)"})
  {
    for(const std::string& type : in_each_order({"A ref", "B ref"}, " | "))
    {
      std::string src = std::string(decls) + "primitive P\n"
        "  fun g[X: " + type + "](x: val->X, s: S ref) => " + call + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
    }
  }
}

TEST_F(IsectCallTest, TypeArgumentsDecideWhetherResultsCombine)
{
  // A result with the type parameter in it only fits the others for some type
  // arguments.
  const char* decls =
    "primitive P0\nprimitive P1\nprimitive P2\n"
    "interface A\n  fun f[Z: (P0 | P1 | P2)](x: P0): (Z | P0)\n"
    "  fun h[T: Any val](x: T): T\n  fun a()\n"
    "interface B\n  fun f[Z: (P0 | P1 | P2)](x: P0): (P0 | P1)\n"
    "  fun h[T: Any val](x: T): (U8 | String | None)\n  fun b()\n"
    "interface C\n  fun f[Z: (P1 | P2)](x: P0): (P0 | P1)\n  fun c()\n"
    "primitive P\n";
  const char* uses[] =
  {
    "g(x: $T): P0 => x.f[P0](P0)",
    "g(x: $T): (P0 | P1) => x.f[P1](P0)",
    "g(x: $T): (P0 | P1) => x.f[P2](P0)",
    "g(x: $T): (U8 | None) => x.h[U8](3)",
    "g(x: $T): (U8 | None) => x.h(U8(3))"
  };

  for(const char* use : uses)
  {
    for(const std::string& type : in_each_order({"A box", "B box"}, " & "))
    {
      std::string fun = use;
      fun.replace(fun.find("$T"), 2, type);
      std::string src = std::string(decls) + "  fun " + fun + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }

  // C's method can't take P0, but B's can.
  for(const std::string& type : in_each_order({"(C box | B box)", "B box"},
    " & "))
  {
    std::string src = std::string(decls) + "  fun g[X: " + type +
      "](x: X): (P0 | P1) => x.f[P0](P0)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IsectCallTest, ClassInAnIntersectionTellsTheTypeArguments)
{
  // A and B alone have no result in common, because T isn't None. The class
  // has no B, so no object has all three types, and any result is right.
  const char* decls =
    "trait A\n  fun box f(): None\n  fun box a() => None\n"
    "trait B[T: Any val]\n  fun box f(): this->T\n  fun box b() => None\n"
    "class C is A\n  fun box f(): None => None\n  fun box a() => None\n"
    "primitive P\n  fun g[T: Any val, X: ";
  const char* use = "](x: X): (T | None) => x.f()\n";

  for(const std::string& type : in_each_order({"A val", "B[T] val", "C val"},
    " & "))
  {
    std::string src = decls + type + use;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  for(const std::string& type : in_each_order({"A val", "B[T] val"}, " & "))
  {
    std::string src = decls + type + use;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), no_one_result);
  }
}

TEST_F(IsectCallTest, ArgumentThatOnlyOneMemberOfAUnionTakes)
{
  // T can be (C1 val | C2 val), and then `y` can be a C2 when `x` is a C1.
  const char* decls =
    "interface val Maker[A]\n  fun make(): A\n"
    "class val C1\n"
    "  new val create() => None\n"
    "  fun make(): C1 val => C1\n"
    "  fun same_with(y: C1 val): U8 => 1\n"
    "class val C2\n"
    "  new val create() => None\n"
    "  fun make(): C2 val => C2\n"
    "  fun same_with(y: C2 val): U8 => 2\n"
    "primitive P\n";

  for(const std::string& type : in_each_order({"Maker[T] val",
    "(C1 val | C2 val)"}, " & "))
  {
    std::string src = std::string(decls) + "  fun g[T: " + type +
      "](x: T, y: T): U8 => x.same_with(y)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "argument not assignable to parameter");
  }
}

TEST_F(IsectCallTest, OtherErrorsInACallOnSeveralMembers)
{
  // `a` and `b` are the methods of A and B.
  struct { const char* a; const char* b; const char* use;
    std::vector<const char*> errors; } cases[] =
  {
    // The argument gets its type from the parameter.
    {"f(a: {(U8): U8} val): U8", "f(a: {(U16): U16} val): U8",
      "g(x: $T): U8 => x.f({(y) => y})",
      {"a lambda parameter must specify a type or be inferable"}},
    {"f(a: Array[U8] ref): U8", "f(a: Array[U16] ref): U8",
      "g(x: $T): U8 => x.f([1; 2])",
      {"Multiple possible types for literal"}},
    {"eq(x: U8): U8", "eq(x: U8): String",
      "g(x: $T): Bool => match U8(1) | x => true else false end",
      {"the 'eq' methods of $T return types that can't be combined"}},
    // Only A's method can be called inside the recover.
    {"box f(n: C val): (Any val | None)", "ref f(n: C val): (C ref | None)",
      "g(x: $T, n: C val): (Any val | None) => recover x.f(n) end", {}},
    {"f(t: @{(Str val)}): (U8 | None)",
      "f(t: @{(Str val)}): (U8 | String)",
      "g(x: $T, c: Bool, k: @{(Str val)}, "
        "j: @{((Any val & Str val))}): U8 => "
        "x.f(if c then k else j end)", {}}
  };

  for(auto& c : cases)
  {
    for(const std::string& type : in_each_order({"A ref", "B ref"}, " & "))
    {
      auto with_type = [&](std::string text)
      {
        size_t p = text.find("$T");
        return (p == std::string::npos) ? text : text.replace(p, 2, type);
      };
      std::string src = std::string("class C\n"
        "interface Str\n  fun string(): String\n"
        "interface A\n  fun ") + c.a + "\n  fun one()\n"
        "interface B\n  fun " + c.b + "\n  fun two()\n"
        "primitive P\n  fun " + with_type(c.use) + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.errors.empty())
      {
        TEST_COMPILE(src.c_str());
        continue;
      }

      std::vector<std::string> texts;
      std::vector<const char*> errors;

      for(const char* error : c.errors)
        texts.push_back(with_type(error));

      for(const std::string& text : texts)
        errors.push_back(text.c_str());

      errors.push_back(NULL);
      DO(test_expected_errors(src.c_str(), "expr", errors.data()));
    }
  }
}

TEST_F(IsectCallTest, QuestionMarkWhenOnlyOneMethodIsPartial)
{
  // The method of the object can't raise an error, because B's can't.
  for(const std::string& type : in_each_order({"A box", "B box"}, " & "))
  {
    std::string src = "interface A\n  fun f(a: U8): U8 ?\n"
      "interface B\n  fun f(a: U16): U8\n  fun two()\n"
      "primitive P\n  fun g(x: " + type + "): U8 ? => x.f(U8(1))?\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"call is partial but the method is not",
      "function signature is marked as partial", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(IsectCallTest, PatternWhoseEqReturnsATypeThatHasToBeBool)
{
  std::string prelude = "class Box[A]\n"
    "interface val PA[R]\n  fun eq(that: U8): R\n"
    "interface val PB[R]\n  fun eq(that: U8): R\n"
    "primitive P\n"
    "  fun f[A, T, B: Box[A]](p: ";
  const char* match = "match U8(1) | p => None end";

  for(const std::string& type : in_each_order({"PA[A]", "PB[T]"}, " & "))
  {
    std::string head = prelude + type + ") =>\n    ";
    std::string src = head + "iftype B <: Box[Bool] then " + match + " end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());

    // Without the iftype, A can be any type.
    src = head + match + "\n";
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "can't match on this pattern: the 'eq' methods");
  }
}


TEST_F(IsectCallTest, PatternWhoseEqMayReturnABool)
{
  // ponyc can't tell whether A is a Bool, and PB's eq can return a None.
  const char* src =
    "class W[A]\n"
    "interface Grow1[A]\n  fun f(): Grow1[W[A]]\n"
    "interface Grow2[A]\n  fun f(): Grow2[W[A]]\n"
    "class Impl\n  fun f(): Grow1[W[U8]] => f()\n"
    "interface val PA[R]\n  fun eq(that: U8): R\n"
    "interface val PB\n  fun eq(that: U8): (Bool | None)\n"
    "primitive P\n"
    "  fun g[A: Impl val](p: (PA[A] & PB)) =>\n"
    "    iftype A <: Grow2[U8] val then\n"
    "      match U8(1) | p => None end\n"
    "    end\n";

  TEST_ERRORS_1(src, "can't match on this pattern: the 'eq' methods");
  DO(check_frame_contains(0, "ponyc can't tell whether"));
}


TEST_F(IsectCallTest, PatternWhoseEqReturnsBoolInOneMember)
{
  // Any object of an intersection follows EqBool's `eq`, so it returns a Bool.
  std::string prelude = "interface val EqBool\n  fun eq(x: U8): Bool\n"
    "interface val EqBoth\n  fun eq(x: U8): (Bool | Bool box)\n"
    "interface val EqBox\n  fun eq(x: U8): this->Bool box\n"
    "interface val EqA[A: Bool val]\n  fun eq(x: U8): A\n"
    "interface val EqUnion[A: Bool val]\n  fun eq(x: U8): (A | Bool)\n"
    "interface val EqT[T: Any val]\n  fun eq(x: U8): T\n"
    "interface val EqString\n  fun eq(x: U8): String\n"
    "interface val EqBig\n  fun eq(x: U16): Bool\n"
    "interface val EqBigT[T: Any val]\n  fun eq(x: U16): T\n"
    "primitive Good\n  fun eq(x: U8): Bool => x == 1\n"
    "actor Main\n"
    "  new create(env: Env) => g[Bool, Bool](Good)\n"
    "  fun g[T: Any val, A: Bool val](x: ";
  const char* match = "): Bool =>\n"
    "    match U8(1) | x => true else false end\n";

  std::vector<std::string> ok = in_each_order({"EqBool", "EqT[T]"}, " & ");

  // A value of `(Bool | Bool box)`, `this->Bool box`, `A: Bool val`, or
  // `(A | Bool)` is a Bool too.
  for(const char* eq_if : {"EqBoth", "EqBox", "EqA[A]", "EqUnion[A]"})
  {
    for(const std::string& type : in_each_order({eq_if, "EqT[T]"}, " & "))
      ok.push_back(type);
  }

  for(const std::string& type : in_each_order({"Good", "(EqBool & EqT[T])"},
    " | "))
    ok.push_back(type);

  for(const char* eq_if : {"EqBoth", "EqBox", "EqA[A]", "EqUnion[A]"})
  {
    for(const std::string& type : in_each_order({"Good",
      std::string("(") + eq_if + " & EqString)"}, " | "))
      ok.push_back(type);
  }

  for(const std::string& type : ok)
  {
    std::string src = prelude + type + match;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "ir"));
  }

  // No object has these types, but a member still returns a Bool.
  std::vector<std::string> no_object = in_each_order({"EqBool", "EqString"},
    " & ");

  for(const char* eq_if : {"EqBoth", "EqBox", "EqA[A]", "EqUnion[A]"})
  {
    for(const std::string& type : in_each_order({eq_if, "EqString"}, " & "))
      no_object.push_back(type);
  }

  for(const std::string& type : no_object)
  {
    std::string src = prelude + "Good, y: (" + type + ")): Bool =>\n"
      "    match U8(1) | y => true else false end\n";
    src.replace(src.find("g[Bool, Bool](Good)"), 19, "None");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  struct { std::vector<std::string> members; const char* op;
    const char* error; } bad[] =
  {
    {{"EqString", "EqT[T]"}, " & ", "return types that can't be combined"},
    {{"Good", "(EqString & EqT[T])"}, " | ",
      "return types that can't be combined"},
    {{"EqBool", "EqT[T]"}, " | ", "eq must return Bool when pattern matching"},
    {{"EqA[A]", "EqString"}, " | ",
      "eq must return Bool when pattern matching"},
    // The results are fine here, so the error is about the parameters.
    {{"EqBool", "(EqBig & EqBigT[T])"}, " | ",
      "take types that can't be combined"}
  };

  for(auto& b : bad)
  {
    for(const std::string& type : in_each_order(b.members, b.op))
    {
      std::string src = prelude + type + match;
      src.replace(src.find("g[Bool, Bool](Good)"), 19, "None");
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), b.error);
    }
  }
}

TEST_F(IsectCallTest, PatternWhoseEqMethodsHaveDifferentCounts)
{
  std::string prelude = "interface Bare0\n  fun @eq(): Bool\n"
    "interface Bare1\n  fun @eq(x: U8): Bool\n"
    "interface Bare2\n  fun @eq(x: U8, y: U8 = 1): Bool\n"
    "interface BareBig2\n  fun @eq(x: U16, y: U8 = 1): Bool\n"
    "interface BarePoly\n  fun @eq[T](x: U8): Bool\n"
    "interface Eq1\n  fun eq(x: U8): Bool\n"
    "interface Eq2\n  fun eq(x: U8, y: U8 = 1): Bool\n"
    "interface EqPoly\n  fun eq[T](x: U8): Bool\n"
    "interface EqRefPoly\n  fun ref eq[T](x: U8): Bool\n"
    "interface Other\n  fun other()\n";
  const char* counts = "don't have the same number of parameters";
  const char* poly = "polymorphic eq not supported in pattern matching";

  struct { std::vector<std::string> members; const char* error; } cases[] =
  {
    {{"Bare1", "Bare2"}, counts},
    {{"Bare0", "Bare1"}, counts},
    {{"Bare1", "Bare2", "Other"}, counts},
    {{"Bare1", "BarePoly"}, poly},
    {{"Eq1", "EqPoly"}, poly},
    {{"Eq1 iso^", "EqRefPoly iso^"}, poly},

    {{"Bare2", "BareBig2"}, NULL},
    {{"Bare2", "Other"}, NULL},
    // A default argument can make up for a missing parameter here.
    {{"Eq1", "Eq2"}, NULL},
    // The pattern can't call the eq that has a type parameter.
    {{"Eq1 val", "EqRefPoly val"}, NULL}
  };

  for(auto& c : cases)
  {
    for(std::string type : in_each_order(c.members, " & "))
    {
      bool ephemeral = type.find('^') != std::string::npos;

      if(ephemeral)
      {
        for(size_t i; (i = type.find('^')) != std::string::npos; )
          type.erase(i, 1);
      }

      for(bool typeparam : {false, true})
      {
        std::string src = prelude + "primitive P\n  fun f" +
          (typeparam ? "[A: (" + type + ")](x: A" : "(x: (" + type + ")") +
          "): Bool =>\n    match U8(1) | " + (ephemeral ? "(consume x)" : "x") +
          " => true else false end\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(c.error == NULL)
        {
          TEST_COMPILE(src.c_str());
        } else {
          TEST_ERRORS_1(src.c_str(), c.error);
        }
      }
    }
  }

  // Each member of a union is called with its own capability.
  for(const std::string& type : in_each_order(
    {"(Eq1 val & EqRefPoly val)", "Eq2 val"}, " | "))
  {
    std::string src = prelude + "primitive P\n  fun f(x: (" + type +
      ")): Bool =>\n    match U8(1) | x => true else false end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IsectCallTest, PatternThatAUnionMemberCompares)
{
  for(const std::string& type : in_each_order({"A box", "B box"}, " | "))
  {
    std::string src = "interface A\n  fun eq(x: (U8 | String)): Bool\n"
      "interface B\n  fun eq(x: (U8 | None)): Bool\n  fun two()\n"
      "primitive P\n"
      "  fun g(x: " + type + "): Bool =>\n"
      "    match U8(1) | x => true else false end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IsectCallTest, DefaultArgumentsOfUnionMembersWithOtherTypes)
{
  // Each default argument fits only its own method's parameter, and only that
  // method gets it.
  for(const char* type : {"(A | B)", "(B | A)"})
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    std::string src =
      "interface A\n  fun f(x: (U8 | None) = None): U8\n"
      "interface B\n  fun f(x: (U8 | String) = \"\"): U8\n"
      "primitive P\n"
      "  fun g(x: " + std::string(type) + "): U8 => x.f()";
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(IsectCallTest, ResultThatMentionsThisInAJoinedMethod)
{
  // The union of B's and C's result is already joined when E's is added. For a
  // val receiver, C's method gives an S val, and E's still an S ref.
  for(const std::string& type : in_each_order({"B ref", "C ref", "E ref"},
    " | "))
  {
    std::string src = "class S\n"
      "interface B\n  fun f(o: S ref): S val\n  fun b()\n"
      "interface C\n  fun f(o: S ref): this->S\n  fun c()\n"
      "interface E\n  fun f(o: S ref): S ref\n  fun e()\n"
      "class G[X: (" + type + ")]\n"
      "  fun apply(x: val->X, o: S ref): S val => x.f(o)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }

  // The members in the alias are joined before the other one.
  for(const std::string& type : in_each_order({"E ref", "U"}, " | "))
  {
    std::string src = "class S\n"
      "interface B\n  fun f(): S ref\n  fun b()\n"
      "interface C\n  fun f(): this->S\n"
      "interface E\n  fun f(): S ref\n  fun e()\n"
      "type U is (B ref | C ref)\n"
      "class G[X: (" + type + ")]\n"
      "  fun apply(x: box->X): S ref => x.f()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }

  // One interface with two type arguments gives two methods.
  for(const std::string& type : in_each_order(
    {"C[None] ref", "B ref", "C[S] ref"}, " | "))
  {
    std::string src = "class S\n"
      "interface B\n  fun f(): S ref\n  fun b()\n"
      "interface C[T]\n  fun f(): this->T\n  fun c()\n"
      "class G[X: (" + type + ")]\n"
      "  fun apply(x: box->X): (S ref | None) => x.f()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(IsectCallTest, UnionNeedsOneKindOfMethod)
{
  const char* methods[][2] = {
    {"fun @f(x: U8)", "fun box f(x: U8)"},
    {"new ref f(x: U8)", "fun box f(x: U8)"}};

  for(auto& m : methods)
  {
    for(const std::string& type : in_each_order({"A ref", "B ref"}, " | "))
    {
      std::string src = std::string("interface A\n  ") + m[0] +
        "\ninterface B\n  " + m[1] + "\n  fun b()\n"
        "primitive P\n  fun g(x: (" + type + ")) => x.f(1)\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(),
        "a member of the union type has an incompatible method signature");
    }
  }
}

TEST_F(IsectCallTest, UnionTakesTheWeakestCapabilityOfItsConstructors)
{
  // B's constructor can keep the ref that it gets for the new object.
  for(const std::string& type : in_each_order({"A iso", "B iso"}, " | "))
  {
    std::string src = "class H\n"
      "interface A\n  new iso create(h: H tag, y: U8)\n  fun a()\n"
      "interface B\n  new ref create(h: H ref, y: (U8 | U16))\n  fun b()\n"
      "interface I\n  new tag create(h: H ref, y: U8)\n"
      "primitive P[X: (" + type + " & I iso)]\n"
      "  fun g(h: H ref): X^ => X.create(h, 1)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(IsectCallTest, IntersectionTakesTheStrongestCapabilityOfItsConstructors)
{
  for(const std::string& type : in_each_order({"A iso", "B iso"}, " & "))
  {
    std::string src =
      "interface A\n  new iso create(y: U8)\n"
      "interface B\n  new ref create(y: U16)\n"
      "primitive P[X: " + type + "]\n"
      "  fun g(y: U16): X^ => X.create(y)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IsectCallTest, PatternUsesWhetherEachMemberIsPartial)
{
  const char* a = "interface A\n  fun eq(x: U8): Bool\n";
  const char* b = "interface B\n  fun eq(x: (U8 | U16)): Bool ?\n  fun b()\n";

  for(const char* op : {" | ", " & "})
  {
    for(const std::string& type : in_each_order({"A box", "B box"}, op))
    {
      std::string src = std::string(a) + b + "primitive P\n"
        "  fun g(p: " + type + ", x: U8): Bool =>\n"
        "    match x | p => true else false end\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(op[1] == '&')
        TEST_COMPILE(src.c_str());
      else
        TEST_ERRORS_1(src.c_str(),
          "eq cannot be partial when pattern matching");
    }
  }
}

TEST_F(IsectCallTest, PatternWhoseMembersTakeOtherCapabilities)
{
  // Either method can run, and B's can't take an O val.
  for(const std::string& type : in_each_order({"A box", "B box"}, " & "))
  {
    std::string src = "class C\nclass O\n"
      "interface A\n  fun eq(x: C ref): Bool\n"
      "interface B\n  fun eq(x: O ref): Bool\n  fun b()\n"
      "primitive P\n"
      "  fun g(p: " + type + ", x: (C ref | O val)): Bool =>\n"
      "    match x | p => true else false end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
  }
}

TEST_F(IsectCallTest, TupleResultsCombineElementByElement)
{
  struct test_case_t
  {
    const char* a;
    const char* b;
    const char* result;
  };

  test_case_t cases[] = {
    {"(U8, (String | None))", "((U8 | None), String)", "(U8, String)"},
    {"((U8, (String | None)) | (U8, U8, U8))", "((U8 | None), String)",
      "(U8, String)"},
    {"((U8, None), (U8 | None))", "((U8, (U16 | None)), U8)",
      "((U8, None), U8)"},
    {"(U8, Any val)", "((U8 | None), R ref)", NULL},
    {"(U8, R val)", "((U8 | None), R ref)", NULL},
    {"((R box, U8) | U8)", "((R val, U8) | U8)", "((R val, U8) | U8)"},
    {"((R ref, U8) | U8)", "((R val, U8) | U8)", NULL}};

  for(const test_case_t& c : cases)
  {
    for(const std::string& type : in_each_order({"A box", "B box"}, " & "))
    {
      std::string src = std::string("class R\n"
        "interface A\n  fun f(): ") + c.a + "\n"
        "interface B\n  fun f(): " + c.b + "\n  fun b()\n"
        "primitive P\n  fun g(x: " + type + "): " +
        ((c.result != NULL) ? c.result : "Any tag") + " => x.f()\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.result != NULL)
        TEST_COMPILE(src.c_str());
      else
        TEST_ERRORS_1(src.c_str(),
          "return types that can't be combined into one type");
    }
  }
}

TEST_F(IsectCallTest, DefaultArgumentCanCallItsOwnMethodOnAnIntersection)
{
  // The call has an argument, so it doesn't use the default that it's in.
  for(const char* args : {"1", "where x = 1"})
  {
    for(const std::string& type : in_each_order({"T1", "T2"}, " & "))
    {
      std::string src = std::string("trait T1\n"
        "  fun f[A: Any val](x: U8 = P.c().f[U8](") + args + ")): U8\n"
        "trait T2\n  fun f[A: Any val](x: U8 = 10): U8\n"
        "class C is (T1 & T2)\n  fun f[A: Any val](x: U8 = 20): U8 => x\n"
        "primitive P\n  fun c(): " + type + " => C\n"
        "  fun g(): U8 => c().f[U8]()\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(IsectCallTest, DisputedNameIsReportedInsteadOfAFailedInference)
{
  // With the names of the second interface, a literal would have to tell T.
  // With U32 in both, the members share one signature.
  for(const char* other : {"U32", "(U32 | None)"})
  {
    for(const char* op : {" | ", " & "})
    {
      for(const std::string& type : in_each_order({"A", "B"}, op))
      {
        for(const char* arg : {"1", "(s; 2)"})
        {
          std::string src = std::string(
            "interface val A\n  fun f[T: Any val](a: T, b: U32)\n"
            "  fun aa()\n"
            "interface val B\n  fun f[T: Any val](b: T, a: ") + other + ")\n"
            "  fun bb()\n"
            "primitive P\n  fun g(x: " + type + ", s: String) =>\n"
            "    x.f(where b = " + arg + ", a = s)\n";
          SCOPED_TRACE(src);
          TearDown();
          SetUp();
          TEST_ERRORS_1(src.c_str(),
            "don't agree on which parameter has that name");
        }
      }
    }
  }
}

TEST_F(IsectCallTest, NamedArgumentsThatCompleteThisRunInTheWrittenOrder)
{
  for(const char* op : {" | ", " & "})
  {
    for(const std::string& type : in_each_order({"A", "B"}, op))
    {
      for(const char* typeargs : {"", "[K box]"})
      {
        for(bool sets_first : {true, false})
        {
          std::string args = sets_first ? "b = (n = 5; 1), a = this" :
            "a = this, b = (n = 5; 1)";
          std::string src = std::string(
            "interface val A\n  fun f[T: Any #read](a: T, b: U32)\n"
            "  fun aa()\n"
            "interface val B\n  fun f[T: Any #read](a: T, b: U32)\n"
            "  fun bb()\n"
            "class K\n  var n: U32\n"
            "  new create(x: ") + type + ") =>\n"
            "    x.f" + typeargs + "(where " + args + ")\n";
          SCOPED_TRACE(src);
          TearDown();
          SetUp();

          if(sets_first)
            TEST_COMPILE(src.c_str());
          else
            TEST_ERRORS_1(src.c_str(), (typeargs[0] == '\0') ?
              "type argument is outside its constraint" :
              "argument not assignable to parameter");
        }
      }
    }
  }
}

// The value that the call returns is in both unions, and nothing has both types
// of the first element. So the call returns what else the unions have in
// common, and code generation has to agree with the type checker about that.
TEST_F(IsectCallTest, UnionResultsWhoseTuplesHaveNothingInCommon)
{
  const char* elements[][2] =
  {
    {"@{(): U32}", "@{(U8): U32}"},
    {"@{(): U32}", "Named"},
    {"@{(): U32}", "Pointer[None] tag"},
    {"@{(): U32}", "C"},
    {"Pointer[None] tag", "Named"},
    {"S", "Named"},
    {"C", "Named"},
    {"C val", "Tr"},
    {"C", "D"}
  };

  struct { const char* type; const char* value; } results[] =
  {
    {"None", "None"},
    {"U16", "5"},
    {"F64", "5"},
    {"Bool", "true"},
    {"(U8, U16)", "(1, 2)"},
    {"(U16 | None)", "None"}
  };

  for(auto& e : elements)
  {
    for(auto& r : results)
    {
      std::string src = std::string(
        "interface val Named\n  fun nm(): String\n"
        "trait val Tr\n  fun tr(): String\n"
        "class C\n"
        "class D\n"
        "struct S\n"
        "trait T1\n  fun f(): ((") + e[0] + ", U8) | " + r.type + ")\n"
        "trait T2\n  fun f(): ((" + e[1] + ", U8) | " + r.type + ")\n"
        "class K is (T1 & T2)\n"
        "  fun f(): " + r.type + " => " + r.value + "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let k: (T1 & T2) = K\n"
        "    let result: " + r.type + " = k.f()\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "ir"));
    }
  }
}

// The argument has to fit the parameters of both classes. No value has both
// types of the first element, so the literal can only be the U16.
TEST_F(IsectCallTest, LiteralArgumentWhereTuplesHaveNothingInCommon)
{
  const char* elements[][2] =
  {
    {"@{(): U32}", "@{(U8): U32}"},
    {"@{(): U32}", "Named"},
    {"C", "Named"}
  };

  for(auto& e : elements)
  {
    std::string src = std::string(
      "interface val Named\n  fun nm(): String\n"
      "class C\n"
      "class K1\n  fun f(x: ((") + e[0] + ", U8) | U16 | None)) => None\n"
      "class K2\n  fun f(x: ((" + e[1] + ", U8) | U16)) => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let k: (K1 | K2) = K1\n"
      "    k.f(5)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "ir"));
  }
}

// Whether a value of type V ref fits a `$M` decides whether an iso receiver can
// call the method of Need. It does for an Any tag and doesn't for a String tag.
// Ponyc can't tell for an NT[None] tag.
static const char* const undecided_types[] =
  {"Any tag", "String tag", "NT[None] tag"};

static const char* const undecided_decls =
  "use @sink[None](...)\n"
  "interface tag NT[T: Any #any]\n"
  "  fun tag go(y: U8): NT[NT[T]]\n"
  "class V\n"
  "  fun tag go(y: U8): V tag => this\n"
  "trait Other\n"
  "  fun tag m(): (U8 | None)\n"
  "  fun p()\n";

static const char* const wrong_right =
  "right side must be a subtype of left side";

// `need` and `take` are the methods of two traits. In `fun`, which is the rest
// of a method of P, `$R` stands for the intersection of these, and `$C` for
// `cap`. `errors` has what each of undecided_types gives, or NULL if it
// compiles. The type of Need's method is the more precise one. So a program
// that needs it doesn't compile if the call leaves it out.
struct undecided_case_t
{
  const char* title;
  const char* cap;
  const char* need;
  const char* take;
  const char* fun;
  const char* errors[3];
  const char* note;
};

static const char* const undecided_m =
  "ponyc can't tell whether this receiver can call 'm'";
static const char* const undecided_result = "can return";
static const char* const undecided_arg = "whether a value of type";

static std::string replace_all(std::string text, const std::string& from,
  const std::string& to)
{
  for(size_t i = text.find(from); i != std::string::npos;
    i = text.find(from, i + to.size()))
    text.replace(i, from.size(), to);

  return text;
}

class UndecidedMemberTest : public PassTest
{
protected:
  void check(const undecided_case_t& c)
  {
    for(size_t i = 0; i < 3; i++)
    {
      for(const char* members : {"(Need $C & Take $C)", "(Take $C & Need $C)"})
      {
        std::string src = std::string(undecided_decls) +
          "trait Need\n  " + c.need + "\n  fun q()\n"
          "trait Take\n  " + c.take + "\n  fun o()\n"
          "primitive P\n  fun " + c.fun + "\n";
        src = replace_all(src, "$R", members);
        src = replace_all(src, "$C", c.cap);
        src = replace_all(src, "$M", undecided_types[i]);
        SCOPED_TRACE(std::string(c.title) + "\n" + src);
        TearDown();
        SetUp();

        if(c.errors[i] == NULL)
        {
          TEST_COMPILE(src.c_str());
        } else {
          TEST_ERRORS_1(src.c_str(), c.errors[i]);
        }

        if((i == 2) && (c.note != NULL))
          DO(check_frame_contains(0, c.note));
      }
    }
  }
};

TEST_F(UndecidedMemberTest, Result)
{
  const undecided_case_t cases[] =
  {
    {"iso", "iso", "fun ref m(): (U8, ($M | V ref))",
      "fun box m(): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r.m()",
      {NULL, wrong_right, undecided_m}, undecided_result},
    {"trn", "trn", "fun ref m(): (U8, ($M | V ref))",
      "fun box m(): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r.m()",
      {NULL, wrong_right, undecided_m}, undecided_result},
    {"the other method takes a tag", "iso", "fun ref m(): (U8, ($M | V ref))",
      "fun tag m(): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r.m()",
      {NULL, wrong_right, undecided_m}, undecided_result},
    {"both answers give the same type", "iso",
      "fun ref m(): (U8 | $M | V ref)", "fun box m(): U8",
      "g(r: $R) => let z: U8 = r.m()",
      {NULL, NULL, undecided_m}, undecided_result},
    {"the result isn't used", "iso", "fun ref m(): (U8 | $M | V ref)",
      "fun box m(): U8", "g(r: $R) => r.m(); None",
      {NULL, NULL, NULL}, NULL},
    {"type parameter", "iso", "fun ref m(): (U8, ($M | V ref))",
      "fun box m(): ((U8 | None), Any tag)",
      "g[T: $R](r: T) => let z: (U8, Any tag) = r.m()",
      {NULL, wrong_right, undecided_m}, undecided_result},
    {"in a union", "iso", "fun ref m(): (U8 | $M | V ref)", "fun box m(): U8",
      "g(r: ($R | Other iso)) => let z: (U8 | None) = r.m()",
      {NULL, NULL, undecided_m}, undecided_result},
    {"from outside a recover", "ref", "fun ref m(): (U8, ($M | V ref))",
      "fun tag m(): ((U8 | None), Any tag)",
      "g(r: $R) =>\n"
      "    let z: U8 = recover val let x: (U8, Any tag) = r.m(); 1 end",
      {NULL, wrong_right, undecided_m}, "is sendable"},
    {"a sendable receiver from outside a recover", "val",
      "fun val m(): (U8, ($M | V ref))", "fun tag m(): ((U8 | None), Any tag)",
      "g(r: $R) =>\n"
      "    let z: U8 = recover val let x: (U8, Any tag) = r.m(); 1 end",
      {NULL, NULL, NULL}, NULL}
  };

  for(const undecided_case_t& c : cases)
    DO(check(c));
}

TEST_F(UndecidedMemberTest, TypeArguments)
{
  const undecided_case_t cases[] =
  {
    {"written", "iso", "fun ref m[A: Any #any](): (U8, ($M | V ref | A))",
      "fun box m[A: Any #any](): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r.m[U8]()",
      {NULL, wrong_right, undecided_m}, undecided_result},
    {"inferred", "iso", "fun ref m[A: Any #any](x: A): (U8, ($M | V ref | A))",
      "fun box m[A: Any #any](x: A): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r.m(U8(1))",
      {NULL, wrong_right, undecided_m}, undecided_result},
    {"default", "iso", "fun ref m[A: Any #any = U8](): (U8, ($M | V ref | A))",
      "fun box m[A: Any #any = U8](): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r.m()",
      {NULL, wrong_right, undecided_m}, undecided_result},
    {"Need can't take the type argument", "iso",
      "fun ref m[A: String val](): (U8, ($M | V ref))",
      "fun box m[A: Any val](): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r.m[U8]()",
      {wrong_right, wrong_right, undecided_m}, undecided_result},
    {"Need's result depends on a type argument that it can't take", "iso",
      "fun ref m[A: String val](): (U8, ($M | V ref | A))",
      "fun box m[A: Any val](): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r.m[U8]()",
      {wrong_right, wrong_right, wrong_right}, NULL}
  };

  for(const undecided_case_t& c : cases)
    DO(check(c));
}

TEST_F(UndecidedMemberTest, Arguments)
{
  const char* need = "fun ref m(x: Any tag): U8";
  const char* take = "fun tag m(x: Any tag): (U8 | None)";
  const char* need2 = "fun ref m(x: Any tag, y: Any tag): U8";
  const char* take2 = "fun tag m(x: Any tag, y: Any tag): (U8 | None)";
  const undecided_case_t cases[] =
  {
    {"one", "iso", need, take,
      "g(r: $R, a: ($M | V ref)) => let z: U8 = r.m(a)",
      {NULL, wrong_right, undecided_m}, undecided_arg},
    {"with a name", "iso", need, take,
      "g(r: $R, a: ($M | V ref)) => let z: U8 = r.m(where x = a)",
      {NULL, wrong_right, undecided_m}, undecided_arg},
    {"with the second name", "iso", need2, take2,
      "g(r: $R, a: ($M | V ref)) => let z: U8 = r.m(where x = U8(1), y = a)",
      {NULL, wrong_right, undecided_m}, undecided_arg},
    {"with a name after one without", "iso", need2, take2,
      "g(r: $R, a: ($M | V ref)) => let z: U8 = r.m(U8(1) where y = a)",
      {NULL, wrong_right, undecided_m}, undecided_arg},
    {"from outside a recover", "ref", need, take,
      "g(r: $R) =>\n"
      "    let z: U8 = recover val let a: ($M | V ref) = V; r.m(a) end",
      {NULL, wrong_right, undecided_m}, "is sendable"},

    // V ref is never safe to write into the receiver.
    {"then one that isn't safe", "iso", need2, take2,
      "g(r: $R, a: ($M | V ref), b: V ref) => let z: U8 = r.m(a, b)",
      {wrong_right, wrong_right, wrong_right}, NULL},
    {"after one that isn't safe", "iso", need2, take2,
      "g(r: $R, a: ($M | V ref), b: V ref) => let z: U8 = r.m(b, a)",
      {wrong_right, wrong_right, wrong_right}, NULL},
    {"then a tuple element that isn't safe", "iso", need, take,
      "g(r: $R, a: (($M | V ref), V ref)) => let z: U8 = r.m(a)",
      {wrong_right, wrong_right, wrong_right}, NULL},
    {"after a tuple element that isn't safe", "iso", need, take,
      "g(r: $R, a: (V ref, ($M | V ref))) => let z: U8 = r.m(a)",
      {wrong_right, wrong_right, wrong_right}, NULL},

    // Ponyc can't tell about the result, but V ref rules out Need's method.
    {"that isn't safe and a result", "iso",
      "fun ref m(x: Any tag): (U8, ($M | V ref))",
      "fun tag m(x: Any tag): ((U8 | None), Any tag)",
      "g(r: $R, b: V ref) => let z: ((U8 | None), Any tag) = r.m(b)",
      {NULL, NULL, NULL}, NULL},

    // Inside the recover, Need's result isn't sendable.
    {"and a result that isn't sendable", "ref",
      "fun ref m(x: Any tag): V ref", "fun tag m(x: Any tag): V tag",
      "g(r: $R) =>\n"
      "    let z: U8 = recover val\n"
      "      let a: ($M | V ref) = V\n"
      "      let y: V tag = r.m(a)\n"
      "      1\n"
      "    end",
      {NULL, NULL, NULL}, NULL},

    // A V trn^ is safe to store in a trn, but it isn't sendable.
    {"and one that isn't sendable", "trn", need2, take2,
      "mk(): V trn^ => V\n"
      "  fun g(r: $R) =>\n"
      "    let z: (U8 | None) = recover val\n"
      "      let a: ($M | V ref) = V\n"
      "      r.m(a, mk())\n"
      "    end",
      {NULL, NULL, NULL}, NULL},

    // Need's result is never safe to take out of the receiver.
    {"and a result that isn't safe", "iso", "fun ref m(x: Any tag): V ref",
      take, "g(r: $R, a: ($M | V ref)) => let z: V tag = r.m(a)",
      {wrong_right, wrong_right, wrong_right}, NULL},

    // A control structure is safe if its type is or if each branch is.
    {"branches", "iso", need, take,
      "g(r: $R, a: ($M | V ref), b: ($M | V ref), c: Bool) =>\n"
      "    let z: U8 = r.m(if c then a else b end)",
      {NULL, wrong_right, undecided_m}, undecided_arg},
    {"branches of an iftype", "iso", need, take,
      "g[A: Any #any](r: $R, a: ($M | V ref), b: ($M | V ref)) =>\n"
      "    let z: U8 = r.m(iftype A <: U8 then a else b end)",
      {NULL, wrong_right, undecided_m}, undecided_arg},
    {"only the type is safe", "iso", need, take,
      "g(r: $R, a: Any tag, b: V ref, c: Bool) =>\n"
      "    let z: U8 = r.m(if c then a else b end)",
      {NULL, NULL, NULL}, NULL}
  };

  for(const undecided_case_t& c : cases)
    DO(check(c));
}

TEST_F(UndecidedMemberTest, NamesTheFirstUndecidedArgument)
{
  for(const char* members : {"(Need iso & Take iso)", "(Take iso & Need iso)"})
  {
    std::string src = std::string(
      "trait Need\n"
      "  fun ref m(x: U8, y: Any tag, z: Any tag): U8\n"
      "trait Take\n"
      "  fun tag m(x: U8, y: Any tag, z: Any tag): U8\n"
      "  fun o()\n"
      "class W\n"
      "  fun tag go(y: U8): W tag => this\n"
      "primitive P\n"
      "  fun g(r: ") + members + ",\n"
      "    b: (NT[None] tag | W ref),\n"
      "    c: (NT[None] tag | V ref))\n"
      "  =>\n"
      "    r.m(U8(1),\n"
      "      b,\n"
      "      c)\n" + undecided_decls;

    // A `use` has to come first.
    std::string use = "use @sink[None](...)\n";
    src.erase(src.find(use), use.size());
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), undecided_m);
    DO(check_error_at(0, 13, 8));
    std::string arg = std::string("ponyc can't tell whether a value of type "
      "(NT[None val] tag | W ref) is safe to store in a receiver of type ") +
      members;
    DO(check_frame_at_line(0, 14, arg.c_str()));
    DO(check_frame_at_line(0, 2, "the method is here"));
  }
}

TEST_F(UndecidedMemberTest, ArgumentWithoutATypeOfItsOwn)
{
  // The literal gets its type from the parameter, so the tuple has no type of
  // its own.
  const char* need = "fun ref m(x: (U8, Any tag)): U8";
  const char* take = "fun tag m(x: (U8, Any tag)): (U8 | None)";

  for(const char* use : {"let z: U8 = r.m((1, a))",
    "let z: U8 = r.m(where x = (1, a))", "r.>m((1, a))"})
  {
    for(const char* members : {"(Need iso & Take iso)",
      "(Take iso & Need iso)"})
    {
      // TODO(#9558): with a String tag, the receiver can't call Need's method,
      // so the call has to get only Take's result.
      for(size_t i = 0; i < 3; i++)
      {
        std::string src = std::string(undecided_decls) +
          "trait Need\n  " + need + "\n  fun q()\n"
          "trait Take\n  " + take + "\n  fun o()\n"
          "primitive P\n  fun g(r: " + members +
          ", a: (" + undecided_types[i] + " | V ref)) => " + use + "\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(i < 2)
        {
          TEST_COMPILE(src.c_str());
        } else {
          TEST_ERRORS_1(src.c_str(), undecided_m);
          DO(check_frame_contains(0, undecided_arg));
        }
      }
    }
  }

  // The receiver is from outside the recover, so the tuple has to be sendable.
  for(const char* members : {"(Need ref & Take ref)", "(Take ref & Need ref)"})
  {
    std::string src = std::string(undecided_decls) +
      "trait Need\n  " + need + "\n  fun q()\n"
      "trait Take\n  " + take + "\n  fun o()\n"
      "primitive P\n  fun g(r: " + members + ") =>\n"
      "    let z: U8 = recover val\n"
      "      let a: (NT[None] tag | V ref) = V\n"
      "      r.m((1, a))\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), undecided_m);
    DO(check_frame_contains(0, "whether this argument, of type"));
  }
}

TEST_F(UndecidedMemberTest, PartialApplication)
{
  // If the receiver can't use Need's method, the lambda still gets Need's
  // result.
  // TODO(#9558): it should get Take's, as a call does.
  const undecided_case_t cases[] =
  {
    {"result", "iso", "fun ref m(): (U8, ($M | V ref))",
      "fun tag m(): ((U8 | None), Any tag)",
      "g(r: $R) => let z: {ref(): (U8, Any tag)} ref = (consume r)~m()",
      {NULL, other_result, undecided_m}, undecided_result},
    {"bound argument", "iso", "fun ref m(x: Any tag): U8",
      "fun tag m(x: Any tag): (U8 | None)",
      "g(r: $R, a: ($M | V ref)) =>\n"
      "    let z: {ref(): U8} ref = (consume r)~m(a)",
      {NULL, other_result, undecided_m}, undecided_arg},
    {"bound tuple with a literal", "iso", "fun ref m(x: (U8, Any tag)): U8",
      "fun tag m(x: (U8, Any tag)): U8",
      "g(r: $R, a: ($M | V ref)) =>\n"
      "    let z: Any ref = (consume r)~m((1, a))",
      {NULL, NULL, undecided_m}, undecided_arg},

    // In the iftype, `a` is stored as an Any tag.
    {"result in an iftype", "iso", "fun ref m(x: Any tag): (U8 | $M | V ref)",
      "fun tag m(x: Any tag): Any tag",
      "g[A: Any val](r: $R, a: (A | NT[None] tag | V ref)) =>\n"
      "    iftype A <: U8 then let z: Any ref = (consume r)~m(a) end",
      {NULL, other_result, undecided_m}, undecided_result},

    // TODO(#9558): this has to be an error if ponyc can't tell whether `x` is
    // safe to store in the receiver.
    {"parameter without an argument", "iso", "fun ref m(x: ($M | V ref)): U8",
      "fun tag m(x: ($M | V ref)): U8",
      "g(r: $R) => let z: Any ref = (consume r)~m()", {NULL, NULL, NULL}, NULL}
  };

  for(const undecided_case_t& c : cases)
    DO(check(c));
}

TEST_F(UndecidedMemberTest, Addressof)
{
  // Only Need's method has two parameters.
  static const char* const count =
    "can't take the address of 'm': it has more parameters in some members of "
    "the receiver's type than in others";
  const undecided_case_t cases[] =
  {
    {"result", "iso", "fun ref m(x: U8, y: U8): (U8 | $M | V ref)",
      "fun tag m(x: U8): Any tag", "g(r: $R) => @sink(addressof r.m)",
      {count, NULL, undecided_m}, undecided_result},
    {"parameter", "iso", "fun ref m(x: ($M | V ref), y: U8)",
      "fun tag m(x: Any tag)", "g(r: $R) => @sink(addressof r.m)",
      {count, NULL, undecided_m}, undecided_arg},
    {"parameter that isn't safe after it", "iso",
      "fun ref m(x: ($M | V ref), y: V ref)", "fun tag m(x: Any tag)",
      "g(r: $R) => @sink(addressof r.m)", {NULL, NULL, NULL}, NULL},
    {"written type argument", "iso",
      "fun ref m[A: Any #any](x: U8, y: U8): ($M | V ref | A)",
      "fun tag m[A: Any #any](x: U8): Any tag",
      "g(r: $R) => @sink(addressof r.m[U8])",
      {count, NULL, undecided_m}, undecided_result},
    {"default type argument", "iso",
      "fun ref m[A: Any #any = U8](x: U8, y: U8): ($M | V ref | A)",
      "fun tag m[A: Any #any = U8](x: U8): Any tag",
      "g(r: $R) => @sink(addressof r.m)",
      {count, NULL, undecided_m}, undecided_result},
    {"parameter with the written type argument", "iso",
      "fun ref m[A: Any #any](x: A, y: U8)",
      "fun tag m[A: Any #any](x: Any tag)",
      "g(r: $R) => @sink(addressof r.m[($M | V ref)])",
      {count, NULL, undecided_m},
      "whether a value of type (NT[None val] tag | V ref)"}
  };

  for(const undecided_case_t& c : cases)
    DO(check(c));
}

TEST_F(UndecidedMemberTest, ConsumedReceiver)
{
  const char* hint = "Perhaps you meant to consume this variable";

  for(const char* members : {"(Need iso & Take iso)", "(Take iso & Need iso)"})
  {
    std::string src = std::string(undecided_decls) +
      "trait Need\n  fun ref m(x: Any tag): U8\n"
      "trait Take\n  fun tag m(x: Any tag): (U8 | None)\n  fun o()\n"
      "class P\n"
      "  let f: " + members + "\n"
      "  new create(f': " + members + ") => f = consume f'\n"
      "  fun ref g(r: " + members + ", a: (NT[None] tag | V ref)) =>\n"
      "    let z: U8 = ";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    std::string alias = src + "r.m(a)\n";
    TEST_ERRORS_1(alias.c_str(), undecided_m);
    DO(check_frame_contains(0, hint));
    TearDown();
    SetUp();
    std::string consumed = src + "(consume r).m(a)\n";
    TEST_COMPILE(consumed.c_str());

    // A field can't be consumed.
    TearDown();
    SetUp();
    std::string field = src + "f.m(a)\n";
    TEST_ERRORS_1(field.c_str(), undecided_m);

    for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
      f = f->frame)
      EXPECT_EQ((const char*)NULL, strstr(f->msg, hint)) << f->msg;
  }
}

TEST_F(UndecidedMemberTest, TypeArgumentThatPonycCantTellAbout)
{
  // Ponyc can't tell whether an NT2[None] is an NT[None], so it can't tell
  // whether Need's method takes it either.
  const char* other_type = "interface tag NT2[T: Any #any]\n"
    "  fun tag go(y: U8): NT2[NT2[T]]\n";
  const char* need =
    "fun ref m[A: NT[None] tag](x: Any tag): (U8, (A | V ref))";
  const char* take =
    "fun tag m[A: Any tag](x: Any tag): ((U8 | None), Any tag)";

  for(const char* members : {"(Need iso & Take iso)", "(Take iso & Need iso)"})
  {
    for(const char* use : {
      "let z: ((U8 | None), Any tag) = r.m[NT2[None] tag](a)",
      "let z: ((U8 | None), Any tag) = r.m[NT2[None] tag](1)",
      "let z: Any ref = (consume r)~m[NT2[None] tag](a)"})
    {
      std::string src = std::string(undecided_decls) + other_type +
        "trait Need\n  " + need + "\ntrait Take\n  " + take + "\n  fun o()\n"
        "primitive P\n  fun g(r: " + members + ", a: String tag) =>\n    " +
        use + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), undecided_m);
    }
  }
}

TEST_F(UndecidedMemberTest, MembersThatDoNotHaveToRecover)
{
  // No receiver has to recover here, so it doesn't matter whether `a` is safe
  // to store in it. 30 checks of `a` would take a lot of work.
  const struct { const char* method; const char* receiver; const char* use; }
    cases[] =
  {
    {"tag", "iso", "r.m(a)"},
    {"box", "trn", "r.m(a)"},
    {"ref", "iso", "(consume r).m(a)"}
  };

  for(const auto& c : cases)
  {
    size_t work[2];

    for(size_t i = 0; i < 2; i++)
    {
      std::string src = undecided_decls;
      std::string members;

      for(int j = 0; j < 30; j++)
      {
        std::string n = std::to_string(j);
        src += "trait T" + n + "\n  fun " + c.method + " m(x: Any tag): U8\n"
          "  fun t" + n + "()\n";
        members += ((j == 0) ? "T" : " & T") + n + " " + c.receiver;
      }

      src += "primitive P\n  fun g(r: (" + members + "), a: (" +
        undecided_types[i * 2] + " | V ref)) => " + c.use + "\n";
      TearDown();
      SetUp();
      size_t before = subtype_work_count();
      subtype_count_work(true);
      TEST_COMPILE(src.c_str());
      subtype_count_work(false);
      work[i] = subtype_work_count() - before;
    }

    EXPECT_LT(work[1], work[0] * 2) << c.method;
  }
}

TEST_F(UndecidedMemberTest, NestedConstraintsInBoundedTime)
{
  // An iso can't call Need's method without recovering. Finding that out takes
  // a lot of work here, and `r.m(1)` doesn't need it. For `tag`, no receiver
  // has to recover.
  size_t work[2];
  const char* caps[] = {"tag", "ref"};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = std::string("trait Need\n  fun ") + caps[i] +
      " m(x: Any tag): U8\n  fun q()\n"
      "trait Take\n  fun tag m(x: Any tag): (U8 | None)\n  fun o()\n"
      "trait E\n  fun tag m(x: Any tag): Any tag\n  fun e()\n"
      "trait F\n  fun tag m(x: Any tag): Any tag\n  fun f()\n"
      "primitive P\n  fun g[B0: (Need iso & Take iso)";

    for(int j = 1; j <= 10; j++)
    {
      std::string b = "B" + std::to_string(j - 1);
      src += ", B" + std::to_string(j) + ": ((" + b + " & E iso) | (" + b +
        " & F iso))";
    }

    src += "](r: B10) =>\n";

    for(int j = 0; j < 10; j++)
      src += "    r.m(U8(1))\n";

    TearDown();
    SetUp();
    size_t before = subtype_work_count();
    subtype_count_work(true);
    TEST_COMPILE(src.c_str());
    subtype_count_work(false);
    work[i] = subtype_work_count() - before;
  }

  EXPECT_LT(work[1], work[0] * 3);
}

TEST_F(UndecidedMemberTest, NoConsumeHintForAnIterator)
{
  // The receiver of `next` is a variable that the user can't name.
  const struct { const char* item; const char* type; const char* error; }
    cases[] =
  {
    {"(NT[None] tag | V ref)", "(Need iso & Take iso)",
      "ponyc can't tell whether this receiver can call 'next'"},
    {"V ref", "Need iso", "receiver type is not a subtype of target type"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(undecided_decls) +
      "trait Need\n  fun ref has_next(): Bool\n"
      "  fun ref next(): " + c.item + "\n"
      "trait Take\n  fun tag has_next(): Bool\n"
      "  fun tag next(): Any tag\n  fun o()\n"
      "primitive P\n  fun g(r: " + c.type + ") =>\n"
      "    for x in consume r do None end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.error);

    for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
      f = f->frame)
      EXPECT_EQ((const char*)NULL, strstr(f->msg, "meant to consume")) <<
        f->msg;
  }
}

TEST_F(UndecidedMemberTest, PrivateMethodOfAnotherPackage)
{
  // P can't call the `_m` of a trait in `lib`, so that one doesn't count.
  const char* arg = "trait Mine\n  fun ref _m(x: Any tag): U8\n  fun o()\n";
  const char* tag = "trait Mine\n  fun tag _m(x: Any tag): U8\n  fun o()\n";

  for(const char* use : {"r._m(a)", "@sink(addressof r._m)"})
  {
    std::string src = std::string("use \"lib\"\n") + undecided_decls + tag +
      "primitive P\n"
      "  fun g(r: (Theirs iso & Mine iso), a: (NT[None] tag | V ref)) =>\n"
      "    " + use + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    module_add_magic_src("lib", "interface tag _NT[T: Any #any]\n"
      "  fun tag go(y: U8): _NT[_NT[T]]\n"
      "class _V\n  fun tag go(y: U8): _V tag => this\n"
      "trait Theirs\n  fun ref _m(x: (_NT[None] tag | _V ref)): U8\n"
      "  fun q()\n", &opt);
    TEST_COMPILE(src.c_str());
  }

  // And the error about Mine's method doesn't suggest to use it.
  std::string src = std::string("use \"lib\"\n") + undecided_decls + arg +
    "primitive P\n"
    "  fun g(r: (Theirs iso & Mine iso), a: (NT[None] tag | V ref)) =>\n"
    "    r._m(a)\n";
  TearDown();
  SetUp();
  module_add_magic_src("lib",
    "trait Theirs\n  fun tag _m(x: Any tag): U8\n  fun q()\n", &opt);
  TEST_ERRORS_1(src.c_str(),
    "ponyc can't tell whether this receiver can call '_m'");

  for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
    f = f->frame)
    EXPECT_EQ((const char*)NULL, strstr(f->msg, "another member")) << f->msg;
}

TEST_F(UndecidedMemberTest, ReceiverThatMayBeSendable)
{
  // The receiver is a (tag | val) if V is a Known, and then it's sendable. `a`
  // isn't, so a receiver from outside the recover can't take it otherwise.
  const struct { const char* go; const char* error; } cases[] =
  {
    {"fun tag go(y: U8): Any tag", NULL},
    {"fun tag go(y: U8): String tag", "can't call method on non-sendable "
      "object inside of a recover expression"},
    {"fun tag go(y: U8): Known[Known[T]]", undecided_m}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("interface tag Known[T: Any #any]\n  ") +
      c.go + "\n  fun tag m(x: Any tag): None\n"
      "class V\n  fun tag go(y: U8): V tag => this\n"
      "  fun tag m(x: Any tag): None => None\n"
      "class W\n  fun val m(x: Any tag): None => None\n"
      "primitive P\n  fun g(r: (Known[None] tag | V ref | W val)) =>\n"
      "    recover val\n      let a: V ref = V\n      r.m(a)\n    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), c.error);
    }

    if(c.error == undecided_m)
      DO(check_frame_contains(0, "ponyc can't tell whether this receiver, of"));

    // Any receiver can take a sendable argument.
    std::string sendable = replace_all(src, "r.m(a)", "r.m(U8(1))");
    TearDown();
    SetUp();
    TEST_COMPILE(sendable.c_str());
  }
}

TEST_F(UndecidedMemberTest, NoConsumeHintInsideARecover)
{
  // Inside the recover, a consumed `r` is a tag, so it can't call Need's `m`.
  const struct { const char* type; const char* arg; const char* error; }
    cases[] =
  {
    {"Need trn", "NT[None] tag", undecided_m},
    {"(Need trn & Take trn)", "NT[None] tag", undecided_m},
    {"Need trn", "String tag", "receiver type is not a subtype of target type"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(undecided_decls) +
      "trait Need\n  fun ref m(x: Any tag): None\n"
      "trait Take\n  fun tag m(x: Any tag): None\n  fun o()\n"
      "primitive P\n  fun g(r: " + c.type + ") =>\n"
      "    recover val\n"
      "      let a: (" + c.arg + " | V ref) = V\n"
      "      r.m(a)\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.error);

    for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
      f = f->frame)
      EXPECT_EQ((const char*)NULL, strstr(f->msg, "meant to consume")) <<
        f->msg;
  }
}

TEST_F(UndecidedMemberTest, CallWithoutAMethodName)
{
  const undecided_case_t cases[] =
  {
    {"apply", "iso", "fun ref apply(): (U8, ($M | V ref))",
      "fun tag apply(): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r()",
      {NULL, wrong_right,
        "ponyc can't tell whether this receiver can call 'apply'"},
      undecided_result},
    {"operator", "iso", "fun ref add(x: U8): (U8, ($M | V ref))",
      "fun tag add(x: U8): ((U8 | None), Any tag)",
      "g(r: $R) => let z: (U8, Any tag) = r + 1",
      {NULL, wrong_right,
        "ponyc can't tell whether this receiver can call 'add'"},
      undecided_result}
  };

  for(const undecided_case_t& c : cases)
    DO(check(c));
}

TEST_F(UndecidedMemberTest, MemberThatDoesNotNeedToRecover)
{
  // A receiver that is a ref can call the method of Need. One that is an iso is
  // an Other.
  const undecided_case_t c =
    {"member of a union", "ref", "fun ref m(): (U8 | $M | V ref)",
      "fun tag m(): (U8 | None)",
      "g[T: ($R | Other iso)](r: T) => let z: (U8 | None) = r.m()",
      {NULL, NULL, NULL}, NULL};

  DO(check(c));
}

TEST_F(UndecidedMemberTest, UnionInAConstraint)
{
  // TODO(#9558): with an iso Need, this has to be an error if ponyc can't tell
  // about its result. A receiver that is a Need ref can call the method.
  const char* decls =
    "trait Take\n  fun tag m(): Any tag\n  fun o()\n"
    "trait E\n  fun tag m(): Any tag\n  fun e()\n"
    "trait Lacks\n  fun l()\n"
    "type Both is (Need iso & Take iso)\n";
  const char* funs[] =
  {
    "g[T: (E iso & (Need iso | Take iso))](r: T)",
    "g[T: (E iso & (Lacks iso | Need iso))](r: T)",
    "g[T: ((Need iso & Take iso) | E iso)](r: T)",
    "g[T: (E iso | Both)](r: T)",
    "g[S: (Need iso & Take iso), T: (S | E iso)](r: T)",
    "g[T: ((Need ref & Take ref) | E iso)](r: T)",
    "g[T: (Any #any & ((Need ref & Take ref) | E iso))](r: T)",
    "g[T: (Take #any & (Need ref | E iso))](r: T)",
    "g[T: ((Need ref & Take ref) | E iso), S: (Any #any & T)](r: S)"
  };

  for(const char* fun : funs)
  {
    for(const char* type : undecided_types)
    {
      std::string src = std::string(undecided_decls) + decls +
        "trait Need\n  fun ref m(): (U8 | " + type + " | V ref)\n"
        "  fun q()\n"
        "primitive P\n  fun " + fun + " => let z: Any tag = r.m()\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(UndecidedMemberTest, MethodThatTheCallDoesNotUse)
{
  // Ponyc can't tell which of its methods G[N[None]] uses, so the call takes
  // the default one of each member. An iso can call B's default method. Ponyc
  // can't tell about the one that B[U8] uses, but the call doesn't use it.
  for(const char* members : {"(B[U8] iso & E iso)", "(E iso & B[U8] iso)"})
  {
    std::string src = std::string(undecided_decls) +
      "interface val N[T: Any #any]\n  fun add(y: U8): N[N[T]]\n"
      "interface val L[T: Any #any]\n  fun add(y: U8): L[L[T]]\n"
      "trait B[D: Any #any]\n"
      "  fun ref m(): (NT[None] tag | V ref) iftype D <: U8\n"
      "  fun ref m(): (V tag | NT[None] tag | String tag)\n"
      "trait E\n  fun tag m(): Any tag\n  fun o()\n"
      "trait G[D: Any #any]\n"
      "  fun tag m(): U8 iftype D <: L[None]\n"
      "  fun tag m(): (U8 | U16)\n"
      "primitive P\n  fun g(r: (" + members +
      " | G[N[None]] iso)) => let z: Any tag = r.m()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(UndecidedMemberTest, MethodThatOnlyOneMemberUses)
{
  // In the union, the call takes the default method of B. But it takes the one
  // that B[U8] uses for S as a member of the intersection.
  const char* types[] = {"(S | G[N[None]] iso) & S", "S & (S | G[N[None]] iso)",
    "((S & H iso) | (S & Other iso) | G[N[None]] iso) & S"};

  for(const char* members : types)
  {
    std::string src = std::string(undecided_decls) +
      "interface val N[T: Any #any]\n  fun add(y: U8): N[N[T]]\n"
      "interface val L[T: Any #any]\n  fun add(y: U8): L[L[T]]\n"
      "trait B[D: Any #any]\n"
      "  fun ref m(): (NT[None] tag | V ref) iftype D <: U8\n"
      "  fun ref m(): Any tag\n"
      "trait E\n  fun tag m(): Any tag\n  fun o()\n"
      "trait F\n  fun tag m(): Any tag\n  fun p()\n"
      "trait H\n  fun tag m(): Any tag\n  fun h()\n"
      "trait G[D: Any #any]\n"
      "  fun tag m(): U8 iftype D <: L[None]\n"
      "  fun tag m(): Any tag\n"
      "primitive P\n  fun g[S: (B[U8] iso & E iso), T: (" + members +
      " & F iso)](r: T) => let z: Any tag = r.m()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), undecided_m);
  }
}

TEST_F(UndecidedMemberTest, MethodOfAnotherMember)
{
  const char* hint = "to use the 'm' method of another member";
  const struct { const char* name; const char* type; const char* typearg;
    bool other; } cases[] =
  {
    {"m", "(Need iso & Take iso)", "", true},
    {"n", "(Need iso & Take iso)", "", false},

    // A `let t: Take tag = r` doesn't compile, because `r` can be a Third.
    {"m", "((Need iso & Take iso) | Third iso)", "", false},

    // Only Need's method takes a U8.
    {"m", "(Need iso & Take iso)", "[String]", true},
    {"m", "(Need iso & Take iso)", "[U8]", false}
  };

  for(const auto& c : cases)
  {
    bool generic = c.typearg[0] != '\0';
    std::string src = std::string(undecided_decls) +
      "trait Need\n  fun ref m" + (generic ? "[A: Any val]" : "") +
      "(x: Any tag)\n"
      "trait Take\n  fun tag " + c.name + (generic ? "[A: String val]" : "") +
      "(x: Any tag)\n  fun o()\n"
      "trait Third\n  fun tag m(x: Any tag)\n  fun t()\n"
      "primitive P\n"
      "  fun g(r: " + c.type + ", x: (NT[None] tag | V ref)) =>\n"
      "    r.m" + c.typearg + "(x)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), undecided_m);
    DO(check_frame_contains(0, "the method is here"));
    bool found = false;

    for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
      f = f->frame)
      found = found || (strstr(f->msg, hint) != NULL);

    EXPECT_EQ(c.other, found);

    if(c.other)
    {
      std::string call = "    r.m";
      std::string fixed = src;
      fixed.replace(fixed.rfind(call), call.size(),
        "    let t: Take tag = r\n    t.m");
      SCOPED_TRACE(fixed);
      TearDown();
      SetUp();
      TEST_COMPILE(fixed.c_str());
    }
  }
}

TEST_F(UndecidedMemberTest, ReceiverThatCanRecoverButNotSendable)
{
  // A V trn^ is safe to store in a trn. But if it isn't an NT[None], it isn't
  // sendable, and the receiver is from outside the recover.
  for(const char* type : {"C trn", "(Need trn & Take trn)",
    "(Take trn & Need trn)"})
  {
    std::string src = std::string(undecided_decls) +
      "class C\n  fun ref m(x: Any tag): None => None\n"
      "trait Need\n  fun ref m(x: Any tag): None\n"
      "trait Take\n  fun tag m(x: Any tag): None\n  fun o()\n"
      "primitive P\n"
      "  fun make(): (NT[None] tag | V trn^) => V\n"
      "  fun g(r: " + type + ") => recover val r.m(make()) end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), undecided_m);
    DO(check_frame_contains(0, "whether this argument, of type"));
  }

  // A trn doesn't have to recover to call a box method, so it doesn't matter
  // whether `a` is safe to store in it.
  for(const char* type : {"Need trn", "(Need trn & Take trn)",
    "(Take trn & Need trn)"})
  {
    std::string src = std::string(undecided_decls) +
      "trait Need\n  fun box m(x: Any tag): None\n"
      "trait Take\n  fun tag m(x: Any tag): None\n  fun o()\n"
      "primitive P\n  fun g(r: " + type + ") =>\n"
      "    recover val\n"
      "      let a: (NT[None] tag | V ref) = V\n"
      "      r.m(a)\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), undecided_m);
    DO(check_frame_contains(0, "whether this argument, of type"));

    // Inside the recover, `r` is a tag. So the variable has to be outside it.
    if(type[0] == '(')
      DO(check_frame_contains(0,
        "of that member. Do that before the recover expression"));
  }
}

TEST_F(UndecidedMemberTest, ReceiverOfOneType)
{
  const char* no = "receiver type is not a subtype of target type";
  const char* not_sendable =
    "can't call method on non-sendable object inside of a recover expression";
  const struct { const char* need; const char* fun; const char* error;
    const char* note; } cases[] =
  {
    {"fun ref m(): (U8 | $M | V ref)",
      "g(r: Need iso) => let z: Any tag = r.m()", no, undecided_result},
    {"fun ref m(x: Any tag): U8",
      "g(r: Need iso, a: ($M | V ref)) => let z: U8 = r.m(a)", no,
      undecided_arg},
    {"fun ref m(): (U8 | $M | V ref)",
      "g(r: Need ref) => let z: U8 = recover val r.m(); 1 end", not_sendable,
      "is sendable"},
    {"fun ref m(x: Any tag): U8",
      "g(r: Need ref) =>\n"
      "    let z: U8 = recover val let a: ($M | V ref) = V; r.m(a) end",
      not_sendable, "whether this argument, of type"},
    {"fun ref m(): (U8 | $M | V ref)",
      "g(r: Need iso) => let z: Any ref = (consume r)~m()", no,
      undecided_result},
    {"fun ref m(x: ($M | V ref)): U8",
      "g(r: Need iso) => let z: Any ref = (consume r)~m()", no,
      undecided_arg},
    {"fun ref m(x: ($M | V ref)): U8",
      "g(r: Need iso) => @sink(addressof r.m)", no, undecided_arg}
  };

  for(const auto& c : cases)
  {
    for(size_t i = 0; i < 3; i++)
    {
      std::string src = std::string(undecided_decls) + "trait Need\n  " +
        c.need + "\nprimitive P\n  fun " + c.fun + "\n";
      src = replace_all(src, "$M", undecided_types[i]);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(i == 0)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), (i == 1) ? c.error : undecided_m);
      }

      if(i == 2)
        DO(check_frame_contains(0, c.note));
    }
  }

  // If `r` is consumed, it can be used as a ref and doesn't have to recover.
  std::string src = std::string(undecided_decls) +
    "trait Need\n  fun ref m(x: Any tag)\n"
    "primitive P\n"
    "  fun g(r: Need iso, x: (NT[None] tag | V ref)) => r.m(x)\n";
  TearDown();
  SetUp();
  TEST_ERRORS_1(src.c_str(), undecided_m);
  DO(check_frame_contains(0, undecided_arg));
  DO(check_frame_contains(0, "Perhaps you meant to consume this variable"));
}
