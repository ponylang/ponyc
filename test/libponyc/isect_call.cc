#include <gtest/gtest.h>
#include <platform.h>

#include <pkg/package.h>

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
  // T has I1 by itself and in a union. The String parameters rule out I1's
  // method only where I1 is by itself. It still counts because of the union, so
  // its note is after the one for J.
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
  DO(check_note_lines({5, 2, 8}));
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
    "  fun f[X: (I2 tag & T)](x: X) => x.a(where x = 1, y = 2)\n";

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
