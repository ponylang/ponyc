#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/codegen.h>

#include <llvm-c/Core.h>

#include <string>

#include "util.h"


// `this` has one capability in the methods that a call on a union can run,
// whichever member the object is.

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define SIGNATURE "a member of the union type has an incompatible method " \
  "signature"
#define CONSTRAINT "type argument is outside its constraint"
#define RESULT "function body isn't the result type"

// Classes C and D with the same methods. `Holder[A]` and `Holder[B]` are the
// same type only when A and B are, so it shows the exact type behind `this->`.
static std::string with_classes(const std::string& rest)
{
  std::string methods =
    "  new create() => None\n"
    "  fun st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "  fun echo(a: this->String ref): U32 => 1\n"
    "  fun con[A: Holder[this->String ref] val](a: A): U32 => 1\n"
    "  fun def[A: Any #any = this->String ref](): Holder[A] => Holder[A]\n";

  return
    "class val Holder[A]\n"
    "  new val create() => None\n"
    "interface HasSt\n"
    "  fun st(): Holder[this->String ref]\n"
    "interface HasEcho\n"
    "  fun echo(a: this->String ref): U32\n"
    "class C\n" + methods +
    "class D\n" + methods +
    "actor Main\n"
    "  new create(env: Env) => None\n" + rest;
}


class UnionReceiverTest : public PassTest
{
protected:
  // Each one starts over, so a test can compile more than one program.
  void compiles(const std::string& src)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  void fails(const std::string& src, const char* error)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), error);
  }
};


// The capability of `this` for a member with the capability `cap`.
static std::string this_cap(const std::string& cap)
{
  return ((cap == "iso") || (cap == "trn")) ? "ref" : cap;
}


TEST_F(UnionReceiverTest, CapabilityOfThisForEachPair)
{
  const char* caps[] = {"iso", "trn", "ref", "val", "box"};

  // C and D stand for the two members, with the capabilities %1 and %2. %3 is
  // the capability in the result, and %4 is the receiver.
  const char* receivers[] =
  {
    "primitive P\n"
    "  fun f(x: (C %1 | D %2)): Holder[String %3] => %4.st()\n",

    // An alias for the union, and one for each member.
    "type CA is C %1\n"
    "type DA is D %2\n"
    "type U is (CA | DA)\n"
    "primitive P\n"
    "  fun f(x: U): Holder[String %3] => %4.st()\n",

    // A union in a union.
    "type U is (D %2 | C %2)\n"
    "primitive P\n"
    "  fun f(x: (C %1 | U)): Holder[String %3] => %4.st()\n",

    // An intersection as a member, with the method in one of its types.
    "primitive P\n"
    "  fun f(x: ((HasSt %1 & HasEcho %1) | D %2)): Holder[String %3] =>\n"
    "    %4.st()\n",

    // A type parameter with one capability.
    "primitive P[A: HasSt %1]\n"
    "  fun f(x: (A | D %2)): Holder[String %3] => %4.st()\n"
  };

  for(const char* receiver : receivers)
  {
    for(const char* first : caps)
    {
      for(const char* second : caps)
      {
        std::string a = this_cap(first);
        std::string b = this_cap(second);
        std::string expected = (a == b) ? a : "box";

        // A call without a consume can't use an iso in a union with a box.
        bool consumed = ((a == "box") && (std::string(second) == "iso")) ||
          ((b == "box") && (std::string(first) == "iso"));

        for(const char* result : {"ref", "val", "box"})
        {
          std::string src = receiver;
          const std::string values[] = {first, second, result,
            consumed ? "(consume x)" : "x"};

          for(size_t i = 0; i < 4; i++)
          {
            std::string name = "%" + std::to_string(i + 1);

            for(size_t p = src.find(name); p != std::string::npos;
              p = src.find(name))
              src.replace(p, name.size(), values[i]);
          }

          src = with_classes(src);

          if(expected == result)
          {
            DO(compiles(src));
          } else {
            DO(fails(src, RESULT));
          }
        }
      }
    }
  }
}


TEST_F(UnionReceiverTest, MemberWithAnUnknownCapability)
{
  // The capability of a member isn't known when it depends on a type argument,
  // or on `this` in the method around the call. `this` is `box` anyway if
  // another member is a `box`, or if two others give different capabilities.
  // Otherwise each member keeps its own capability.
  const std::string types =
    "interface HasMay\n"
    "  new tag create()\n"
    "  fun may(): (Holder[this->String ref] | None)\n"
    "class M\n"
    "  new create() => None\n"
    "  fun may(): (Holder[this->String ref] | None) => None\n"
    "class N\n"
    "  new create() => None\n"
    "  fun may(): None => None\n"
    "type U[X: HasMay #read] is (X | N ref)\n"
    "type V[X: HasMay #read] is (U[X] | N ref)\n";

  auto typeparam = [&](const char* type, const char* result)
  {
    return with_classes(types + "primitive P[A: HasMay #read]\n"
      "  fun f(x: " + type + "): (Holder[" + result + "] | None) =>\n"
      "    x.may()\n");
  };

  DO(compiles(typeparam("(A | N box)", "String box")));
  DO(compiles(typeparam("(N box | A)", "String box")));
  DO(compiles(typeparam("(N ref | A | M val)", "String box")));
  DO(fails(typeparam("(A | N box)", "A->String ref"), RESULT));
  DO(compiles(typeparam("(A | N ref)", "A->String ref")));
  DO(compiles(typeparam("(N ref | A)", "A->String ref")));
  DO(fails(typeparam("(A | N ref)", "String box"), RESULT));

  // The alias has a member that isn't known, and a `ref`. Together with a `val`
  // outside it, that makes `box`.
  DO(compiles(typeparam("(U[A] | M val)", "String box")));
  DO(compiles(typeparam("(M val | U[A])", "String box")));
  DO(compiles(typeparam("(M val | V[A])", "String box")));
  DO(fails(typeparam("(U[A] | N val)", "A->String ref"), RESULT));
  DO(compiles(typeparam("(U[A] | N ref)", "A->String ref")));

  auto view = [&](const char* type, const char* result)
  {
    return with_classes(types + "class W\n"
      "  new create() => None\n"
      "  fun box f(x: " + type + "): (Holder[" + result + "] | None) =>\n"
      "    x.may()\n");
  };

  DO(compiles(view("(this->M ref | N box)", "String box")));
  DO(compiles(view("(N box | this->M ref)", "String box")));
  DO(fails(view("(this->M ref | N box)", "this->String ref"), RESULT));
  DO(compiles(view("(this->M ref | N val)", "this->String ref")));
  DO(compiles(view("(U[this->M ref] | M val)", "String box")));
}


TEST_F(UnionReceiverTest, ParameterWithViewpoint)
{
  auto call = [](const char* caps, const char* arg)
  {
    return with_classes("primitive P\n"
      "  fun f(x: " + std::string(caps) + ", s: String " + arg +
      "): U32 => x.echo(s)\n");
  };

  DO(compiles(call("(C ref | D val)", "box")));
  DO(compiles(call("(D trn | C ref)", "ref")));
  DO(fails(call("(D trn | C ref)", "box"),
    "argument not assignable to parameter"));
}


TEST_F(UnionReceiverTest, MethodConstraintWithViewpoint)
{
  auto call = [](const char* caps, const char* arg, const char* typeargs)
  {
    return with_classes("primitive P\n"
      "  fun f(x: " + std::string(caps) + ", h: Holder[String " + arg +
      "]) =>\n"
      "    x.con" + typeargs + "(h)\n");
  };

  for(const char* caps : {"(C ref | D val)", "(D val | C ref)"})
  {
    DO(compiles(call(caps, "box", "[Holder[String box]]")));
    DO(compiles(call(caps, "box", "")));
    DO(fails(call(caps, "val", "[Holder[String val]]"),
      CONSTRAINT));
    DO(fails(call(caps, "ref", "[Holder[String ref]]"),
      CONSTRAINT));
  }

  DO(compiles(call("(C val | D val)", "val", "[Holder[String val]]")));
  DO(compiles(call("(C ref | D trn)", "ref", "[Holder[String ref]]")));
}


TEST_F(UnionReceiverTest, ConstraintMetOnlyWithTheCapabilityOfOneMember)
{
  // With `I1 val`, `this->String ref` is `String val`, as in the method of I2.
  // The call on the union uses `String box`.
  const char* members[] = {"(I1 val | I2 ref)", "(I2 ref | I1 val)"};

  for(const char* type : members)
  {
    std::string src =
      "class Holder[A]\n"
      "  new create() => None\n"
      "interface I1\n"
      "  fun m[A: Holder[this->String ref] ref](a: A): U32\n"
      "interface I2\n"
      "  fun m[A: Holder[String val] ref](a: A): U32\n"
      "primitive P\n"
      "  fun apply(x: " + std::string(type) + "): U32 =>\n"
      "    x.m[Holder[String val] ref](Holder[String val])\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    DO(fails(src, CONSTRAINT));
  }
}


TEST_F(UnionReceiverTest, DefaultTypeArgumentWithViewpoint)
{
  std::string before = "primitive P\n"
    "  fun f(x: (C ref | D val)): Holder[String ";

  DO(compiles(with_classes(before + "box] => x.def()\n")));
  DO(fails(with_classes(before + "ref] => x.def()\n"), RESULT));
}


TEST_F(UnionReceiverTest, PartialApplication)
{
  std::string before = "primitive P\n"
    "  fun f(x: (C ref | D val)): Holder[String ";
  std::string after = "] =>\n    let g = x~st()\n    g()\n";

  DO(compiles(with_classes(before + "box" + after)));
  DO(fails(with_classes(before + "ref" + after), RESULT));
}


TEST_F(UnionReceiverTest, ChainCountsTheMethodThatAcceptsTheTypeArguments)
{
  // The method of I1 accepts the type argument. It's a `fun box`, and its
  // `String ref` argument isn't sendable, so the result isn't `iso`. With only
  // the method of I2, it would be.
  auto chain = [](const char* cap)
  {
    std::string c = cap;
    return with_classes(
      "interface I1\n"
      "  fun box m[A: Holder[this->String ref] val](a: A, s: String ref)\n"
      "interface I2\n"
      "  fun tag m[A: Any val](a: A, s: String tag)\n"
      "class E\n"
      "  new create() => None\n"
      "  fun box m[A: Holder[this->String ref] val](a: A, s: String ref) =>\n"
      "    None\n"
      "primitive P\n"
      "  fun f(x: ((I1 iso & I2 iso) | E val), h: Holder[String box],\n"
      "    s: String ref): ((I1 " + c + " & I2 " + c + ") | E val)\n"
      "  =>\n"
      "    (consume x).>m[Holder[String box]](h, s)\n");
  };

  DO(compiles(chain("box")));
  DO(fails(chain("iso"), RESULT));
}


TEST_F(UnionReceiverTest, IntersectionMemberThatTakesAnInterfaceAsTypeArgument)
{
  // The method of J2 needs a concrete type for A, and the method of J1 doesn't.
  auto call = [](const char* cap)
  {
    std::string holder = "Holder[String " + std::string(cap) + "]";
    return with_classes(
      "interface Mk\n"
      "  new ref create()\n"
      "interface J1\n"
      "  fun box m[A: Any #any, B: Holder[this->String ref] val](b: B)\n"
      "interface J2\n"
      "  fun box m[A: Mk ref, B: Any val](b: B)\n"
      "class E\n"
      "  new create() => None\n"
      "  fun box m[A: Any #any, B: Any val](b: B) => None\n"
      "primitive P\n"
      "  fun f(x: ((J1 val & J2 val) | E ref), h: " + holder + ") =>\n"
      "    x.m[Mk ref, " + holder + "](h)\n");
  };

  DO(compiles(call("box")));

  TearDown();
  SetUp();
  std::string bad = call("val");
  const char* errs[] = {CONSTRAINT, "a constructable constraint can only be "
    "fulfilled by a concrete type argument", NULL};
  DO(test_expected_errors(bad.c_str(), "expr", errs));
}


TEST_F(UnionReceiverTest, IntersectionMethodThatTheReceiverCantCall)
{
  // A val can't call the method of I1. The method of I2 takes only
  // `Holder[String box]`, because `this` is `box`. The method of I3 takes only
  // `holder`.
  auto call = [](const char* cap)
  {
    std::string holder = "Holder[String " + std::string(cap) + "]";
    return with_classes(
      "interface I1\n"
      "  fun ref m[A: " + holder + " val](a: A)\n"
      "interface I2\n"
      "  fun box m[A: Holder[this->String ref] val](a: A)\n"
      "interface I3\n"
      "  fun box m[A: " + holder + " val](a: A)\n"
      "  fun box other()\n"
      "primitive P\n"
      "  fun f(x: ((I1 val & I2 val) | I3 ref), h: " + holder + ") =>\n"
      "    x.m[" + holder + "](h)\n");
  };

  DO(compiles(call("box")));
  DO(fails(call("val"), CONSTRAINT));
}


TEST_F(UnionReceiverTest, CallUsesTheIntersectionMethodThatFits)
{
  // In the intersection, only the method of I2 returns None. It accepts the
  // type argument only if `this` is `box`.
  auto call = [](const char* typeparams, const char* member)
  {
    return with_classes(
      "interface I1\n"
      "  fun box m[A: Any val](a: A): Any val\n"
      "interface I2\n"
      "  fun box m[A: Holder[this->String ref] val](a: A): None\n"
      "interface I3\n"
      "  fun box m[A: Holder[String box] val](a: A): None\n"
      "  fun box other()\n"
      "primitive P\n"
      "  fun f" + std::string(typeparams) + "(x: (" + member + " | I3 ref),\n"
      "    h: Holder[String box]): None\n"
      "  =>\n"
      "    x.m[Holder[String box]](h)\n");
  };

  DO(compiles(call("", "(I1 val & I2 val)")));
  DO(compiles(call("[Z: (I1 val & I2 val)]", "Z")));
}


TEST_F(UnionReceiverTest, NamedArgumentIgnoresMethodThatRejectsTheTypeArgument)
{
  // The method of I1 has no parameter `t`. `this` is `box`, so the method of I1
  // rejects `Holder[String val]` and accepts `Holder[String box]`.
  auto call = [](const char* typeparams, const char* member, const char* cap)
  {
    std::string holder = "Holder[String " + std::string(cap) + "]";
    return with_classes(
      "interface I1\n"
      "  fun box m[A: Holder[this->String ref] val](a: A, s: U8)\n"
      "interface I2\n"
      "  fun box m[A: Any val](a: A, t: U8)\n"
      "interface I3\n"
      "  fun box m[A: Any val](a: A, t: U8)\n"
      "  fun box other()\n"
      "primitive P\n"
      "  fun f" + std::string(typeparams) + "(x: (" + member +
      " | I3 ref), h: " + holder + ") =>\n"
      "    x.m[" + holder + "](h where t = 1)\n");
  };

  DO(compiles(call("", "(I1 val & I2 val)", "val")));
  DO(compiles(call("[Z: (I1 val & I2 val)]", "Z", "val")));
  DO(fails(call("", "(I1 val & I2 val)", "box"),
    "can't pass 't' by name, the 'm' methods of ((I1 val & I2 val) | I3 ref) "
    "don't agree on which parameter has that name"));
}


TEST_F(UnionReceiverTest, NamedArgumentWithMembersThatAreArrows)
{
  // The method of I1 has no parameter `t`. `this` is `box`, so the method of I1
  // rejects `Holder[this->String ref]` and accepts `Holder[String box]`.
  auto call = [](const char* type)
  {
    std::string holder = "Holder[" + std::string(type) + "]";
    return with_classes(
      "interface I1\n"
      "  fun box m[A: Holder[this->String ref] val](a: A, s: U8)\n"
      "interface I2\n"
      "  fun box m[A: Any val](a: A, t: U8)\n"
      "interface I3\n"
      "  fun box m[A: Any val](a: A, t: U8)\n"
      "  fun box other()\n"
      "class W\n"
      "  new create() => None\n"
      "  fun box f(x: ((this->I1 ref & this->I2 ref) | I3 box), h: " + holder +
      ") =>\n"
      "    x.m[" + holder + "](h where t = 1)\n");
  };

  DO(compiles(call("this->String ref")));
  DO(fails(call("String box"),
    "can't pass 't' by name, the 'm' methods of ((this->I1 ref & this->I2 ref) "
    "| I3 box) don't agree on which parameter has that name"));
}


TEST_F(UnionReceiverTest, AddressofGivesTheSignatureWithOneCapability)
{
  // With `this` as `box`, the result type `(this->C ref, U64)` includes
  // `(C val, U64)`. So the function that the pointer has for C1 returns the
  // tuple. With the capability of each member, it would return an object for a
  // union of two tuple types.
  for(const char* second : {"val", "box"})
  {
    std::string src =
      "use @sink[None](self: Any tag, fn: Pointer[None] tag)\n"
      "class C\n"
      "  new create() => None\n"
      "class C1\n"
      "  let c: C ref = C\n"
      "  new create() => None\n"
      "  fun box get(): (this->C ref, U64) => (c, 1)\n"
      "class C2\n"
      "  let c: C val = recover C end\n"
      "  new create() => None\n"
      "  fun box get(): (C val, U64) => (c, 2)\n"
      "primitive P\n"
      "  fun f(x: (C1 ref | C2 " + std::string(second) + ")) =>\n"
      "    @sink(x, addressof x.get)\n"
      "actor Main\n"
      "  new create(env: Env) => P.f(C1)\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "ir"));

    size_t count = 0;

    for(LLVMValueRef f = LLVMGetFirstFunction(compile->module); f != NULL;
      f = LLVMGetNextFunction(f))
    {
      size_t len = 0;
      std::string name = LLVMGetValueName2(f, &len);

      if(name.compare(0, 11, "C1$box_get_") != 0)
        continue;

      LLVMTypeRef type = LLVMGetReturnType(LLVMGlobalGetValueType(f));
      EXPECT_EQ(LLVMStructTypeKind, LLVMGetTypeKind(type)) << name;
      count++;
    }

    EXPECT_LT((size_t)0, count);
  }
}
