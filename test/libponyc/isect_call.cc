#include <gtest/gtest.h>
#include <platform.h>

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

TEST_F(IsectCallTest, FirstCallableMemberDecidesTheParameters)
{
  // The receiver can call both methods, so the call uses I1's, which takes a
  // U8.
  const char* decls =
    "interface I1\n  fun box m(x: U8): U8\n  fun one()\n"
    "interface I2\n  fun ref m(x: String): (U8 | None)\n  fun two()\n"
    "primitive P\n";

  TEST_COMPILE((std::string(decls) +
    "  fun f(x: (I1 ref & I2 ref)): U8 => x.m(1)").c_str());

  // It can't call I2's on a box.
  TEST_COMPILE((std::string(decls) +
    "  fun f(x: (I2 box & I1 box)): U8 => x.m(1)").c_str());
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
