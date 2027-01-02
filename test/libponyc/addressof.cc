#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

#include <string>

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define OTHER_COUNT(name) \
  "can't take the address of '" name "': it has more parameters in some " \
  "members of the receiver's type than in others"


// The method that runs can have another signature than the function pointer.
// C calls a function that converts the arguments and the result.
class AddressofTest : public PassTest
{
protected:
  // C and D have the same signatures. E's methods take an Any val instead of a
  // U8, and those of R return another type.
  std::string program(const std::string& code)
  {
    return "use @sink[None](...)\n"
      "class C\n"
      "  fun @f(x: U8): U64 => 1\n"
      "  fun box m(x: U8): U64 => 1\n"
      "  fun box v(): this->C => this\n"
      "class D\n"
      "  fun @f(x: U8): U64 => 2\n"
      "  fun box m(x: U8): U64 => 2\n"
      "  fun box v(): this->C => C\n"
      "class E\n"
      "  fun @f(x: Any val): U64 => 3\n"
      "  fun box m(x: Any val): U64 => 3\n"
      "class R\n"
      "  fun @f(x: U8): (U64 | None) => 3\n"
      "  fun box m(x: U8): (U64 | None) => 3\n"
      "trait T\n"
      "  fun @f(x: U8): U64 => 4\n"
      "  fun box m(x: U8): U64 => 4\n"
      "trait val Sum[A: Sum[A] val]\n"
      "  fun box add(x: A): A\n"
      "class val Num is Sum[Num]\n"
      "  fun box add(x: Num): Num => x\n"
      "class val Num2 is Sum[Num2]\n"
      "  fun box add(x: Num2): Num2 => x\n"
      "interface val Same[X: Any val]\n"
      "  fun box same(): X\n"
      "class val S1\n"
      "  fun box same(): S1 => S1\n"
      "  fun box m(x: U8): U64 => 1\n"
      "class val S2\n"
      "  fun box same(): S2 => S2\n"
      "class TC is T\n"
      "class TE is T\n"
      "  fun @f(x: Any val): U64 => 5\n"
      "  fun box m(x: Any val): U64 => 5\n" + code;
  }

  // A function with the type parameters `params` that takes `a: receiver`, and
  // a call of it with the type arguments `args` and the value `value`.
  std::string generic(const char* params, const char* receiver,
    const char* body, const char* args, const char* value)
  {
    return program(std::string("primitive G\n"
      "  fun g[") + params + "](a: " + receiver + ") => " + body + "\n"
      "actor Main\n"
      "  new create(env: Env) => G.g[" + args + "](" + value + ")\n");
  }

  void compiles(const std::string& src)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // Each `addressof` in `src`, one in each of two methods, has a receiver that
  // can't call the method.
  void does_not_recover(const std::string& src)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* error = "receiver type is not a subtype of target type";
    TEST_ERRORS_2(src.c_str(), error, error);
  }

  void fails(const std::string& src, const char* error)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), error);
  }
};


TEST_F(AddressofTest, TypeParameterWithKnownTypes)
{
  const char* both = "@sink(addressof a.f, addressof a.m)";

  DO(compiles(generic("A: C #read", "A", both, "C val", "C")));
  DO(compiles(generic("A: C ref", "A", both, "C ref", "C")));
  DO(compiles(generic("A: (C val | D val)", "A", both, "D val", "D")));
  DO(compiles(generic("A: (T val & TC val)", "A", both, "TC val", "TC")));
  DO(compiles(generic("B: C val, A: B", "A", both, "C val, C val", "C")));
  DO(compiles(generic("A: D val", "(A | C val)", both, "D val", "D")));

  // The function pointer for (T & TE) has the signature of TE's method.
  DO(compiles(generic("A: (T val & TE val)", "A", both, "TE val", "TE")));

  DO(compiles(generic("A: T val", "A",
    "iftype A <: TC val then @sink(addressof a.f, addressof a.m) end",
    "TC val", "TC")));

  DO(compiles(generic("A: C #read", "A",
    "@sink(addressof A.f)", "C val", "C")));
}


TEST_F(AddressofTest, TypeParameterThatATraitSatisfies)
{
  const char* params[] = {"A: T val", "A: T #read", "A: (T val | C val)"};

  for(const char* p : params)
  {
    DO(compiles(generic(p, "A", "@sink(addressof a.f)", "TC val", "TC")));
    DO(compiles(generic(p, "A", "@sink(addressof a.m)", "TC val", "TC")));
  }

  DO(compiles(generic("B: T val, A: B", "A", "@sink(addressof a.m)",
    "TC val, TC val", "TC")));
  DO(compiles(generic("A: T val", "(A | C val)", "@sink(addressof a.m)",
    "TC val", "TC")));

  // The constructor makes A a type that addressof can name.
  DO(compiles(program(
    "trait val Make\n"
    "  new val create()\n"
    "  fun @f(x: U8): U64 => 1\n"
    "class val M is Make\n"
    "  new val create() => None\n"
    "primitive G\n"
    "  fun g[A: Make]() => @sink(addressof A.f)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[M]()\n")));

  DO(compiles(generic("A: Sum[A] val", "A", "@sink(addressof a.add)", "Num",
    "Num")));

  // Through an alias, and a field seen through `this`.
  DO(compiles(program(
    "type Al[X: T val] is (X | C val)\n"
    "primitive G\n"
    "  fun g[A: T val](a: Al[A]) => @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[TC val](TC)\n")));
  DO(compiles(program(
    "class Holder[A: T #read]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun box go() => @sink(addressof _a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => Holder[TC val](TC).go()\n")));
}


TEST_F(AddressofTest, TraitValueThatIsNotATypeParameter)
{
  DO(compiles(program(
    "primitive G\n"
    "  fun g[A: T val](a: A) =>\n"
    "    let t: T val = a\n"
    "    @sink(addressof t.f, addressof t.m)\n"
    "  fun u(a: (C val | D val)) => @sink(addressof a.f, addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => G .> g[TC val](TC) .> u(C)\n")));
}


TEST_F(AddressofTest, TypeParameterWithDifferentSignatures)
{
  const char* names[] = {"f", "m"};

  for(const char* name : names)
  {
    std::string body = std::string("@sink(addressof a.") + name + ")";
    DO(compiles(generic("A: (C val | E val)", "A", body.c_str(), "C val",
      "C")));
    DO(compiles(generic("A: (C val | R val)", "A", body.c_str(), "C val",
      "C")));
    DO(compiles(generic("A: (R val | C val)", "A", body.c_str(), "C val",
      "C")));
  }

  // The first parameters are the same.
  DO(compiles(program(
    "class C2\n"
    "  fun box m(x: U8, y: U8): U64 => 1\n"
    "class E2\n"
    "  fun box m(x: U8, y: Any val): U64 => 1\n"
    "primitive G\n"
    "  fun g[A: (C2 val | E2 val)](a: A) => @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[C2 val](C2)\n")));

  // The receiver is a field, seen through `this`.
  DO(compiles(program(
    "class Holder[A: (C #read | E #read)]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun box go() => @sink(addressof _a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => Holder[C val](C).go()\n")));

  DO(compiles(program(
    "type CE is (C val | E val)\n"
    "primitive G\n"
    "  fun g[A: CE](a: A) => @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[C val](C)\n")));
}


TEST_F(AddressofTest, IntersectionOfTraitsAsTheConstraint)
{
  DO(compiles(program(
    "trait T2\n"
    "  fun box m(x: U8): U64 => 4\n"
    "primitive G\n"
    "  fun g[A: (T val & T2 val)](a: A) => @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n")));
}


TEST_F(AddressofTest, Viewpoint)
{
  const char* main =
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(compiles(program(std::string(main) +
    "class H[A: C #read]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun box go() => @sink(addressof _a.v)\n")));

  DO(compiles(program(std::string(main) +
    "class H[A: (C #read | E #read), B: Con #read]\n"
    "  let _a: B->A\n"
    "  new create(a: B->A) => _a = consume a\n"
    "  fun box go() => @sink(addressof _a.m)\n")));

  DO(compiles(program(std::string(main) +
    "class B[A: Any val]\n"
    "  fun box g(): U8 iftype A <: U8 => 1\n"
    "  fun box g(): (U8 | None) => None\n"
    "class H[A: Any val]\n"
    "  let _b: B[A] = B[A]\n"
    "  fun box go() => @sink(addressof _b.g)\n")));
}


TEST_F(AddressofTest, IntersectionMembersThatCanUseAnIsoOrTrnReceiver)
{
  // Calling a ref or box method on an iso, or a ref method on a trn, needs
  // parameters and a result that are safe to move into and out of the object.
  // A member with other ones gives the function pointer no types.
  static const struct
  {
    const char* typeparams;
    const char* receiver;
    const char* error;
  } cases[] =
  {
    // Wide is a Val, but it takes a box.
    {"[A: (Val iso & Wide iso)]", "A", NULL},
    {"[A: (Wide iso & Val iso)]", "A", NULL},
    {"[A: (Val trn & Wide trn)]", "A", NULL},
    {"[A: (Val ref & Wide ref)]", "A", NULL},
    {"", "(BoxArg iso & TagVal iso)", NULL},
    {"", "(RefResult iso & TagVal iso)", NULL},
    {"", "(RefResult trn & TagVal trn)", NULL},
    {"", "Wide iso", "receiver type is not a subtype of target type"},
    {"", "RefResult iso", "receiver type is not a subtype of target type"},

    // Each member that has types in the function pointer needs the same number
    // of parameters.
    {"", "(Val iso & TagTwo iso)", OTHER_COUNT("m")},
    {"", "(BoxVal iso & TagTwo iso)", OTHER_COUNT("m")},
    {"", "(Val trn & TagTwo trn)", OTHER_COUNT("m")},
    {"", "(Val ref & TagTwo ref)", OTHER_COUNT("m")},
    {"", "(Val box & TagTwo box)", NULL},
    {"", "(Val val & TagTwo val)", NULL},
    {"", "(BoxArgTwo iso & TagVal iso)", NULL},
    {"", "(BoxArgTwo ref & TagVal ref)", OTHER_COUNT("m")},
    {"", "((BoxArgTwo iso & TagVal iso) | TagVal ref)", NULL},

    // A class that gives no types doesn't decide for the traits.
    {"[A: (Val iso & WideTwo iso)]", "A", NULL},
    {"[A: (Val iso & RefTwo iso & WideTwo iso)]", "A", OTHER_COUNT("m")},

    // Long is always the one that decides for Val. WideTwo is in another member
    // of the union, where there is no Val.
    {"[A: ((Val iso & Long iso) | (RefTwo iso & WideTwo iso))]", "A", NULL},
    {"[A: ((RefTwo iso & WideTwo iso) | (Val iso & Long iso))]", "A", NULL},
    {"[A: ((Val trn & Long trn) | WideTwo trn)]", "A", NULL},
    {"[A: (Val iso & Long iso), B: (A | (RefTwo iso & WideTwo iso))]", "B",
      NULL},
    {"[A: (TagTwo iso & ((Val iso & Long iso) | (RefTwo iso & WideTwo iso)))]",
      "A", NULL},
    {"[A: ((Val iso & WideTwo iso) | (RefTwo iso & Long iso))]", "A",
      OTHER_COUNT("m")},

    // The default for X counts if the addressof has no type arguments.
    {"", "(GenBoxTwo iso & GenTag iso)", NULL},

    // An alias of a union has the union's members.
    {"", "Either", NULL},

    // A viewpoint can change what the receiver can call.
    {"[V: C val, A: (BoxVal ref & RefTwo ref)]", "V->A", NULL},
    {"[V: C ref, A: (BoxVal ref & RefTwo ref)]", "V->A", OTHER_COUNT("m")},
    {"[V: C iso]", "V->(Val iso & TagTwo iso)", OTHER_COUNT("m")}
  };

  for(const auto& c : cases)
  {
    std::string src = program(std::string(
      "class S\n"
      "interface Val\n"
      "  fun ref m(x: S val): U64\n"
      "interface BoxVal\n"
      "  fun box m(x: S val): U64\n"
      "interface BoxArg\n"
      "  fun ref m(x: S box): U64\n"
      "interface BoxArgTwo\n"
      "  fun ref m(x: S box, y: U8 = 0): U64\n"
      "interface RefResult\n"
      "  fun ref m(x: S val): S ref\n"
      "interface RefTwo\n"
      "  fun ref m(x: S val, y: U8 = 0): U64\n"
      "interface TagVal\n"
      "  fun tag m(x: S val): U64\n"
      "interface TagTwo\n"
      "  fun tag m(x: S val, y: U8 = 0): U64\n"
      "class Wide is Val\n"
      "  fun ref m(x: S box): U64 => 1\n"
      "class WideTwo is Val\n"
      "  fun ref m(x: S box, y: U8 = 0): U64 => 1\n"
      "class Long is Val\n"
      "  fun ref m(x: S val, y: U8 = 0): U64 => 1\n"
      "interface GenBoxTwo\n"
      "  fun ref m[X: Any #any = S box](x: X, y: U8 = 0): U64\n"
      "interface GenTag\n"
      "  fun tag m[X: Any #any = S box](x: S val): U64\n"
      "type Either is ((BoxArgTwo iso & TagVal iso) | TagVal ref)\n"
      "primitive G\n"
      "  fun g") + c.typeparams + "(a: " + c.receiver + ") =>\n"
      "    @sink(addressof a.m)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n");

    if(c.error == NULL)
    {
      DO(compiles(src));
    } else {
      DO(fails(src, c.error));
    }
  }
}

TEST_F(AddressofTest, ParameterCount)
{
  // C passes an argument for each parameter of the function pointer.
  const char* types =
    "type Alias is Short\n"
    "class val One is Short\n"
    "  fun box same(): One => One\n"
    "  fun box m(x: U8): U64 => 1\n"
    "class val OwnsOne\n"
    "  fun box same(): One => One\n"
    "  fun box m(x: U8, y: U8): U64 => 1\n"
    "class val Two is Short\n"
    "  fun box m(x: U8, y: U8 = 5): U64 => 1\n"
    "trait val Short\n"
    "  fun box m(x: U8): U64\n"
    "interface val Long\n"
    "  fun box m(x: U8, y: U8 = 5): U64\n"
    "class val Own[X: Any val]\n"
    "  fun box m(x: U8): U64 => 1\n"
    "class val Needs\n"
    "  fun box m(x: U8, y: U8): U64 => 1\n"
    "interface Ref1\n"
    "  fun ref m(x: U8): U64\n"
    "interface Ref2\n"
    "  fun ref m(x: U8, y: U8): U64\n";

  auto src = [this, types](const char* params, const char* receiver,
    const char* body)
  {
    return program(std::string(types) + "primitive G\n"
      "  fun g[" + params + "](a: " + receiver + ") => " + body + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n");
  };

  const char* use = "@sink(addressof a.m)";

  DO(fails(src("A: Any val", "(One | Two)", use), OTHER_COUNT("m")));
  DO(fails(src("A: (One | Two)", "A", use), OTHER_COUNT("m")));
  DO(fails(src("B: (One | Two), A: B", "A", use), OTHER_COUNT("m")));
  DO(fails(src("A: (Short & (One | Two))", "A", use), OTHER_COUNT("m")));
  DO(fails(src("A: Two", "(A | One)", use), OTHER_COUNT("m")));
  DO(fails(src("A: (One | Needs)", "A", use), OTHER_COUNT("m")));
  DO(fails(src("B: Any val, A: (Any val & (One | Needs | Own[B]))", "A", use),
    OTHER_COUNT("m")));

  // Needs isn't a Short.
  DO(compiles(src("A: (Short & (One | Needs))", "A", use)));
  DO(compiles(src("B: Any val, A: (Short & (One | Needs | Own[B]))", "A",
    use)));

  // The iftype excludes one of them.
  DO(compiles(src("A: (One | Two)", "A",
    "iftype A <: One then @sink(addressof a.m) end")));
  DO(compiles(src("A: (One | Two)", "A",
    "iftype A <: Two then @sink(addressof a.m) end")));
  DO(compiles(src("A: (Short & Two)", "A", use)));

  // The other parameters of the type argument's method have defaults.
  DO(compiles(src("A: Short", "A", use)));

  // An object can have both types of an intersection, unless they are two
  // classes or one is a class that isn't a subtype of the other.
  DO(fails(src("A: (Short & Long)", "A", use), OTHER_COUNT("m")));
  DO(fails(src("A: (One | (Short & Long))", "A", use), OTHER_COUNT("m")));
  DO(fails(src("A: Long", "A",
    "iftype A <: Short then @sink(addressof a.m) end"), OTHER_COUNT("m")));
  DO(compiles(src("A: (Long & One)", "A", use)));
  DO(compiles(src("A: (Long & Two)", "A", use)));
  DO(compiles(src("X: Any val, A: (One | Two | Own[X])", "A",
    "iftype A <: One then @sink(addressof a.m) end")));
  DO(compiles(src("X: Any val, A: (Two | Own[X])", "A",
    "iftype A <: Own[X] then @sink(addressof a.m) end")));

  // The constraint names the type through an alias or a type parameter.
  DO(compiles(src("B: Any val, A: (Alias & (One | Needs | Own[B]))", "A",
    use)));
  DO(compiles(src("S: Short, B: Any val, A: (S & (One | Needs | Own[B]))", "A",
    use)));
  DO(compiles(src("X: Short, A: (One | Needs)", "A",
    "iftype A <: X then @sink(addressof a.m) end")));
  DO(compiles(src("B: (One | Two), A: B", "A",
    "iftype A <: One then @sink(addressof a.m) end")));

  // With an Any val for X, A can be a Needs.
  DO(fails(src("X: Any val, A: (One | Needs)", "A",
    "iftype A <: X then @sink(addressof a.m) end"), OTHER_COUNT("m")));

  // An OwnsOne isn't a Same[OwnsOne], but with (One | OwnsOne) for A it is a
  // Same[A].
  DO(fails(src("A: (Same[A] & (One | OwnsOne))", "A", use), OTHER_COUNT("m")));

  // Needs has no method `same`.
  DO(compiles(src("A: (Same[A] & (One | Needs))", "A", use)));

  // A Needs val fits both types.
  DO(fails(src("A: (One #any | Needs #any)", "A",
    "iftype A <: Any val then @sink(addressof a.m) end"), OTHER_COUNT("m")));
  DO(fails(src("A: (Any val & (One #send | Needs #send))", "A", use),
    OTHER_COUNT("m")));

  // A Needs box fits #read and the box that B! is for a trn.
  DO(fails(src("B: Any trn, A: (One box | Needs #read)", "A",
    "iftype A <: B! then @sink(addressof a.m) end"), OTHER_COUNT("m")));
  DO(fails(src("B: (One trn | Needs trn), A: B!", "A",
    "iftype A <: Any #read then @sink(addressof a.m) end"), OTHER_COUNT("m")));

  // Recovery lets an iso call a `ref` method.
  DO(fails(src("A: (Any iso & (Ref1 iso | Ref2 iso))", "A", use),
    OTHER_COUNT("m")));
  DO(fails(src("A: Any val", "(Ref1 iso | (Ref2 iso & Any iso))", use),
    OTHER_COUNT("m")));

  // Each object is a Short, and a val can't call the method of Ref2.
  DO(compiles(src("A: Any val", "(Short & Ref2 val)", use)));
}


TEST_F(AddressofTest, BareLambdasWithDifferentSignatures)
{
  // C gets the lambda itself, so nothing converts the arguments or the result.
  auto src = [this](const char* first, const char* second, const char* name,
    const char* constraint = "")
  {
    std::string params = std::string("[P") + constraint + ", Q: U8](b: P)";

    return program(std::string("primitive B\n"
      "  fun @f(x: U8): U8 => x\n"
      "primitive B2\n"
      "  fun @f(x: U8): (U8 | None) => x\n"
      "primitive G\n"
      "  fun g") + params + " => None\n"
      "  fun g" + params + " iftype P <: " + first + " or P <: " + second +
      " => @sink(addressof b." + name + ")\n"
      "actor Main\n"
      "  new create(env: Env) => None\n");
  };

  const char* different[][3] =
  {
    {"@{f(U8): U8}", "@{f(U8): Any val}", "f"},
    {"@{f(U8): Any val}", "@{f(U8): U8}", "f"},
    {"@{(U8): U8}", "@{(U8): (U8 | None)}", "apply"},
    {"@{(U8)}", "@{(U8): U8}", "apply"},
    {"@{(C ref)}", "@{(C box)}", "apply"},
    {"@{(C box)}", "@{((C val | C box))}", "apply"},
    {"@{((C val | C box))}", "@{(C box)}", "apply"},
    {"@{(U8, C ref)}", "@{(U8, C box)}", "apply"},
    {"B2", "@{f(U8): U8}", "f"},
    {"@{f(U8): U8}", "B2", "f"},
  };

  for(auto& t : different)
  {
    std::string err = std::string("can't take the address of '") + t[2] +
      "': the receiver can be a bare lambda with other parameter types or "
      "another result type than the function pointer";
    DO(fails(src(t[0], t[1], t[2]), err.c_str()));
  }

  const char* same[][3] =
  {
    {"@{f(U8): U8}", "@{f(U8): U8}", "f"},
    {"@{(C iso): C iso^}", "@{(C iso): C iso^}", "apply"},
    {"@{((C val | U8))}", "@{((U8 | C val))}", "apply"},
    {"@{(Q): Q}", "@{(Q): Q}", "apply"},

    // Only U8 satisfies the constraint of Q.
    {"@{(Q): U8}", "@{(U8): U8}", "apply"},
    {"@{(U8)}", "@{(U8): None}", "apply"},

    // The function pointer for a bare function can convert.
    {"B", "@{f(U8): U8}", "f"},
    {"B", "B2", "f"},
  };

  for(auto& t : same)
    DO(compiles(src(t[0], t[1], t[2])));

  // The constraint rules out one of the types.
  const char* only = ": @{(U8): U8}";
  DO(compiles(src("@{(U8): U8}", "@{(U8): Any val}", "apply", only)));
  DO(compiles(src("@{(U8): Any val}", "@{(U8): U8}", "apply", only)));
  DO(compiles(src("@{(U8, U8): U8}", "@{(U8): U8}", "apply", only)));

  // Each bare lambda satisfies this one, also if its type names Q.
  for(const char* param : {"U8", "Q"})
  {
    std::string first = std::string("@{(") + param + "): U8}";
    std::string second = std::string("@{(") + param + "): Any val}";
    DO(fails(src(first.c_str(), second.c_str(), "apply", ": #share"),
      "can't take the address of 'apply': the receiver can be a bare lambda "
      "with other parameter types or another result type than the function "
      "pointer"));
  }

  // An iftype rules one out, whatever the type argument for Q is.
  auto nested = [this](const char* first, const char* other)
  {
    return program(std::string("primitive G\n"
      "  fun g[Q: Any val, P](b: P) => None\n"
      "  fun g[Q: Any val, P](b: P)\n"
      "    iftype P <: ") + first + " or P <: " + other + "\n"
      "  =>\n"
      "    iftype P <: " + first + " then @sink(addressof b.apply) end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n");
  };

  DO(compiles(nested("@{(Q): U8}", "@{(Q): Any val}")));
  DO(compiles(nested("@{(Q): U8}", "@{(Q, Q): U8}")));
  DO(compiles(nested("@{(Q, C box): U8}", "@{(Q, (C val | C box)): U8}")));
}


TEST_F(AddressofTest, BareLambdaIsNoOtherTypeForAnyTypeArgument)
{
  // An X is a bare lambda, so it isn't a Has[U], and A can only be a Has[U].
  DO(compiles(program("interface val Has[U: Any val]\n"
    "  fun apply(x: U): U8\n"
    "primitive P\n"
    "  fun f[U: Any val, X: @{(U): U16} val, A: ((X | Has[U]) & Has[U])](\n"
    "    a: A)\n"
    "  =>\n"
    "    @sink(addressof a.apply)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n")));
}


// With `P: first` and a guard for `first or second`, P is never a `second` if
// the two are different types for each type argument.
TEST_F(AddressofTest, BareLambdaThatNoTypeArgumentGives)
{
  auto src = [this](const char* typeparam, const char* first,
    const char* second)
  {
    std::string params = std::string("[") + typeparam + ", P: " + first +
      "](b: P)";
    return program(std::string("interface I\n"
      "  fun i()\n"
      "class W[X: Any #any]\n"
      "type Opt[X: Any #any] is (X | None)\n"
      "primitive G\n"
      "  fun g") + params + " => None\n"
      "  fun g" + params + "\n"
      "    iftype P <: " + first + " or P <: " + second + "\n"
      "  =>\n"
      "    @sink(addressof b.apply)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n");
  };

  const char* q = "Q: (U8 | U16)";
  const char* never[][3] =
  {
    {q, "@{(Q): U8}", "@{(String): U8}"},
    {q, "@{(U8): Q}", "@{(U8): String}"},
    {q, "@{(Q, U8): U8}", "@{(U8, U32): U8}"},
    {"Q: I val", "@{(Q): U8}", "@{(U8): U8}"},
    {"Q: (U8 | U16), V: (U32 | U64)", "@{(Q): U8}", "@{(V): U8}"},

    // A None is a value of both types.
    {q, "@{(Opt[Q]): U8}", "@{(Opt[String]): U8}"},
    {q, "@{(): Opt[Q]}", "@{(): Opt[String]}"},

    // Q can be each of the types, but not both at once.
    {q, "@{(Q): Q}", "@{(U8): U16}"},
    {q, "@{(Q, Q)}", "@{(U8, U16)}"},
    {q, "@{(W[Q]): W[Q]}", "@{(W[U8]): W[U16]}"},

    {q, "@{((Q, U8)): U8}", "@{((String, U8)): U8}"},
    {q, "@{(W[Q]): U8}", "@{(W[String]): U8}"},
    {q, "@{(@{(Q)}): U8}", "@{(@{(String)}): U8}"},
  };

  for(auto& t : never)
    DO(compiles(src(t[0], t[1], t[2])));

  const char* possible[][3] =
  {
    {q, "@{(Q): U8}", "@{(U8): U8}"},
    {q, "@{(U8): Q}", "@{(U8): U16}"},
    {q, "@{(Q): Q}", "@{(U8): U8}"},
    {"Q: (U8 | U16), V: (U8 | U16)", "@{(Q): V}", "@{(U8): U16}"},
    {q, "@{(): Q}", "@{(): U8}"},
    {"Q: Any #any", "@{(Q): U8}", "@{(String): U8}"},
    {"Q: (U8 | U16), V: (U16 | U32)", "@{(Q): U8}", "@{(V): U8}"},
    {q, "@{(Opt[Q]): U8}", "@{(Opt[U8]): U8}"},
    {q, "@{((Q, U8)): U8}", "@{((U8, U8)): U8}"},
    {q, "@{(W[Q]): U8}", "@{(W[U8]): U8}"},
    {q, "@{(@{(Q)}): U8}", "@{(@{(U8)}): U8}"},
  };

  for(auto& t : possible)
    DO(fails(src(t[0], t[1], t[2]),
      "can't take the address of 'apply': the receiver can be a bare lambda "
      "with other parameter types or another result type than the function "
      "pointer"));
}


// An iso or a trn can recover to call a `ref` method if each argument is safe
// to store in it. C passes what the parameter's type says. It isn't aliased
// again, which would make a trn a box.
TEST_F(AddressofTest, ReceiverThatRecoversForTheParameter)
{
  auto src = [this](const std::string& receiver, const std::string& param)
  {
    return program("class Store\n"
      "  fun ref set(x: " + param + ") => None\n"
      "primitive G\n"
      "  fun g(s: Store " + receiver + ") => @sink(addressof s.set)\n"
      "  fun h[A: Store " + receiver + "](a: A) => @sink(addressof a.set)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n");
  };

  for(const char* param : {"C iso", "C val", "C tag", "(C val | None)"})
  {
    DO(compiles(src("iso", param)));
    DO(compiles(src("trn", param)));
  }

  for(const char* param : {"C trn", "(C trn | None)", "(C trn, U8)"})
  {
    DO(compiles(src("trn", param)));
    DO(does_not_recover(src("iso", param)));
  }

  for(const char* param : {"C ref", "C box"})
  {
    DO(does_not_recover(src("iso", param)));
    DO(does_not_recover(src("trn", param)));
  }
}


TEST_F(AddressofTest, UnionOfMethodsThatCDoesNotCallTheSameWay)
{
  auto src = [this](const char* method, const char* use)
  {
    return program(std::string(
      "class val Plain\n"
      "  fun box m(x: U8): U64 => 1\n"
      "class val Other\n") + method +
      "primitive G\n"
      "  fun g[A: (Plain | Other)](a: A) => " + use + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n");
  };

  const char* use = "@sink(addressof a.m)";
  const char* narrowed = "iftype A <: Plain then @sink(addressof a.m) end";
  const char* partial = "  fun box m(x: U8): U64 ? => error\n";

  DO(fails(src(partial, use), "can't take the address of a partial method"));
  DO(compiles(src(partial, narrowed)));

  const char* others[] =
  {
    "  fun @m(x: U8): U64 => 1\n",
    "  fun box m[X: Any val](x: U8): U64 => 1\n",
  };

  for(const char* other : others)
  {
    std::string program = src(other, use);
    SCOPED_TRACE(program);
    TearDown();
    SetUp();
    TEST_ERRORS_2(program.c_str(),
      "a member of the union type has an incompatible method signature",
      "can only take the address of a local, field or method");
    DO(compiles(src(other, narrowed)));
  }
}


TEST_F(AddressofTest, Behavior)
{
  const char* types =
    "actor X1\n"
    "  be b(x: U8) => None\n"
    "actor X2\n"
    "  be b(x: U8) => None\n"
    "actor X3\n"
    "  be b(x: Any val) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n";

  DO(compiles(program(std::string(types) +
    "  fun g[A: (X1 | X2)](a: A) => @sink(addressof a.b)\n")));
  DO(compiles(program(std::string(types) +
    "  fun g[A: (X1 | X3)](a: A) => @sink(addressof a.b)\n")));
}


TEST_F(AddressofTest, TypeThatTheConstraintExcludes)
{
  const char* both = "@sink(addressof a.f, addressof a.m)";
  std::string narrowed =
    std::string("iftype A <: C val then ") + both + " end";

  DO(compiles(generic("A: (C val | E val)", "A", narrowed.c_str(), "C val",
    "C")));
  DO(compiles(generic("A: (E val | C val)", "A", narrowed.c_str(), "C val",
    "C")));
  DO(compiles(generic("A: ((C val | E val) & (C val | D val))", "A", both,
    "C val", "C")));
  DO(compiles(generic("A: ((C val | D val) & (C val | E val))", "A", both,
    "C val", "C")));
  DO(compiles(generic("A: ((TC val | E val) & T val)", "A", both, "TC val",
    "TC")));
  DO(compiles(generic("A: (T val & (TC val | E val))", "A", both, "TC val",
    "TC")));

  DO(compiles(program(
    "class H[A: (C val | E val)]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun box go() => None\n"
    "  fun box go() iftype A <: C val =>\n"
    "    @sink(addressof _a.f, addressof _a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => H[C val](C).go()\n")));

  DO(compiles(generic("A: ((C val | E val) & (D val | E val | C val))", "A",
    "@sink(addressof a.m)", "C val", "C")));
  DO(compiles(generic("A: (C val | D val | E val)", "A",
    "iftype A <: (D val | E val) then @sink(addressof a.m) end", "C val",
    "C")));

  // Z has no m, Z2's m needs an argument that M's doesn't take, and Z3's has a
  // type parameter. So none of them can be an M[B].
  DO(compiles(program(
    "interface val M[X: Any val]\n"
    "  fun box m(x: U8): U64\n"
    "class val Z\n"
    "class val Z2\n"
    "  fun box m(x: U8, y: U8): U64 => 1\n"
    "class val Z3\n"
    "  fun box m[X: Any val](x: U8): U64 => 1\n"
    "primitive G\n"
    "  fun g[B: Any val, A: (M[B] & (S1 | Z | Z2 | Z3))](a: A) =>\n"
    "    @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n")));

  // Z2 can be an M[B], and C doesn't have an argument for y.
  DO(fails(program(
    "interface val M[X: Any val]\n"
    "  fun box m(x: U8): U64\n"
    "class val Z\n"
    "class val Z2\n"
    "  fun box m(x: U8, y: U8 = 0): U64 => 1\n"
    "primitive G\n"
    "  fun g[B: Any val, A: (M[B] & (S1 | Z | Z2))](a: A) =>\n"
    "    @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"), OTHER_COUNT("m")));

  DO(compiles(generic("A: (C val | E val)", "A",
    "iftype A <: Any val then @sink(addressof a.m) end", "C val", "C")));
}


// V2's method has a parameter more than the function pointer.
TEST_F(AddressofTest, TypeThatOnlyItsCapabilityExcludes)
{
  auto src = [this](const char* params, const char* body)
  {
    return program(std::string(
      "class V1\n"
      "  fun box m(x: U8): U64 => 0\n"
      "class V2\n"
      "  fun box m(x: U8, y: U8): U64 => 0\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive G\n"
      "  fun g[") + params + "](a: A) => " + body + "\n");
  };

  const char* when_val = "iftype A <: Any val then @sink(addressof a.m) end";
  const char* when_read =
    "iftype A <: Any #read then @sink(addressof a.m) end";

  DO(compiles(src("A: (V1 val | V2 ref)", when_val)));
  DO(compiles(src("A: (V2 ref | V1 val)", when_val)));
  DO(compiles(src("A: (V1 #share | V2 trn)", when_val)));
  DO(compiles(src("A: ((V1 val | V2 ref) & Any val)",
    "@sink(addressof a.m)")));
  DO(compiles(src("B: (V1 val | V2 ref), A: B", when_val)));

  DO(fails(src("A: (V1 val | V2 ref)", when_read), OTHER_COUNT("m")));
  DO(fails(src("A: (V1 val | V2 #share)", when_val), OTHER_COUNT("m")));
  DO(fails(src("B: (V1 val | V2 val), A: B", when_val), OTHER_COUNT("m")));

  // The `!` makes a V2 trn a V2 box.
  DO(fails(src("B: (V1 trn | V2 trn), A: B!", when_read), OTHER_COUNT("m")));
}


// The constraint of A has a trait or an interface that names A.
TEST_F(AddressofTest, TypeThatAConstraintWithItsOwnTypeParameterExcludes)
{
  auto src = [this](const char* kind, const char* provides,
    const char* constraint)
  {
    return program(
      std::string(kind) + " val K[X: Any val]\n"
      "  fun box k(x: X): Bool\n"
      "trait val Mark[X: Any val]\n"
      "class val V1 is (K[V1] & Mark[V1])\n"
      "  fun box k(x: V1): Bool => true\n"
      "  fun box m(x: U8): U64 => 0\n"
      "class val V2" + provides + "\n"
      "  fun box k(x: String): Bool => true\n"
      "  fun box m(x: U8, y: U8 = 5): U64 => 0\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive G\n"
      "  fun g[A: " + constraint + "](a: A) => @sink(addressof a.m)\n");
  };

  // V2 isn't a Mark, or a K of anything but a String.
  DO(compiles(src("trait", "", "(Mark[A] & (V1 | V2))")));
  DO(compiles(src("trait", "", "((V1 | V2) & Mark[A])")));
  DO(compiles(src("trait", " is K[String]", "(K[A] & (V1 | V2))")));

  DO(fails(src("trait", " is (K[String] & Mark[V2])", "(Mark[A] & (V1 | V2))"),
    OTHER_COUNT("m")));

  // V2 isn't a K[A] here either, but the check doesn't see that for an
  // interface.
  DO(fails(src("interface", "", "(K[A] & (V1 | V2))"), OTHER_COUNT("m")));
}


// A type parameter that is written without a constraint has itself as its
// constraint.
TEST_F(AddressofTest, TypeParameterWithAnUnconstrainedOneAsItsConstraint)
{
  auto src = [this](const char* params, const char* condition)
  {
    return program(std::string(
      "class V1\n"
      "  fun tag m(x: U8): U64 => 0\n"
      "class V2\n"
      "  fun tag m(x: U8, y: U8): U64 => 0\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive G\n"
      "  fun g[") + params + "](a: A) =>\n"
      "    iftype A <: " + condition + " then @sink(addressof a.m) end\n");
  };

  const char* params[] = {"B, A: B", "B: #any, A: B", "B, A: B!",
    "B, A: (B | V1 ref)", "A: B, B: A"};

  for(const char* p : params)
  {
    DO(compiles(src(p, "V1 ref")));
    DO(fails(src(p, "(V1 ref | V2 ref)"), OTHER_COUNT("m")));
  }
}

TEST_F(AddressofTest, UnionAsTheTypeArgument)
{
  // S3 isn't a Same[S3], but (S1 | S3) is a Same of the union. Then the
  // function pointer for `same` returns the union, and the union's method
  // returns S1.
  const char* types =
    "class val S3\n"
    "  fun box same(): S1 => S1\n"
    "  fun box m(x: Any val): U64 => 1\n"
    "  fun box get(): (S3 | None) => None\n"
    "  fun box tuple(): ((S3, U8) | None) => None\n"
    "class val S4\n"
    "  fun box same(): S1 => S1\n"
    "  fun box m(x: U8): U64 => 1\n"
    "  fun box take(x: S4) => None\n"
    "  fun box get(): (S4 | None) => None\n"
    "  fun box tuple(): ((S4, U8) | None) => None\n"
    "class val S5\n"
    "  fun box take(x: S5) => None\n"
    "class val S6\n"
    "  fun box same(): (S6 | S7) => S6\n"
    "class val S7\n"
    "  fun box same(): (S6 | S7) => S6\n"
    "interface val Take[X: Any val]\n"
    "  fun box take(x: X)\n"
    "interface val Get[X: Any val]\n"
    "  fun box get(): (X | None)\n"
    "interface val GetTuple[X: Any val]\n"
    "  fun box tuple(): ((X, U8) | None)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n";

  DO(compiles(program(std::string(types) +
    "  fun g[A: (Same[A] & (S1 | S3))](a: A) => @sink(addressof a.same)\n")));

  // The method of the union returns ((S3, U8) | (S4, U8) | None), and the
  // function pointer returns (((S3 | S4), U8) | None).
  DO(compiles(program(std::string(types) +
    "  fun g[A: (GetTuple[A] & (S3 | S4))](a: A) =>\n"
    "    @sink(addressof a.tuple)\n")));

  DO(compiles(program(std::string(types) +
    "  fun g[A: (Get[A] & (S3 | S4))](a: A) => @sink(addressof a.get)\n")));

  DO(compiles(program(std::string(types) +
    "  fun g[A: (Same[A] & (S1 | S3))](a: A) => @sink(addressof a.m)\n")));

  DO(compiles(program(std::string(types) +
    "  fun g[A: (Same[A] & (S6 | S7))](a: A) => @sink(addressof a.same)\n")));

  DO(compiles(program(std::string(types) +
    "  fun g[A: (Take[A] & (S4 | S5))](a: A) => @sink(addressof a.take)\n")));
}


// `Box[X]` is a different type for each capability of X.
static const char* const boxes =
  "class val Box[X: Any #any]\n"
  "actor Main\n"
  "  new create(env: Env) => None\n";


TEST_F(AddressofTest, ThisInATypeArgument)
{
  // The interface gives the pointer the result `Box[A->C]`. With P ref and Q
  // val in one type argument, the methods return different types.
  auto src = [this](const char* constraint)
  {
    return program(std::string(boxes) +
      "interface Getter\n"
      "  fun box get(): Box[this->C]\n"
      "class P\n"
      "  fun box get(): Box[this->C] => Box[this->C]\n"
      "class Q\n"
      "  fun box get(): Box[this->C] => Box[this->C]\n"
      "primitive G\n"
      "  fun g[A: (Getter #read & " + constraint + ")](a: A) =>\n"
      "    @sink(addressof a.get)\n");
  };

  DO(compiles(src("(P val | Q val)")));
  DO(compiles(src("(P ref | Q val)")));
  DO(compiles(src("(P #read | Q #read)")));
}


TEST_F(AddressofTest, CapabilityThatChangesAUnionInTheSignature)
{
  // With S val and P ref in the type argument, `this->C` is `(C val | C ref)`
  // in the pointer and `C box` in the method of S, because `this` is `box` for
  // both. So the results are different types.
  auto tuple = [this](const char* constraint)
  {
    return program(
      "type K is ((C ref, U8) | (C val, U8))\n"
      "class P\n"
      "  fun box get(): (U8, K) => (1, (C, 1))\n"
      "class val S\n"
      "  fun box get(): ((U8, K) | (U8, (this->C, U8))) => (1, (C, 1))\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive G\n"
      "  fun g[A: (S | " + std::string(constraint) + ")](a: A) =>\n"
      "    @sink(addressof a.get)\n");
  };

  DO(compiles(tuple("P val")));
  DO(compiles(tuple("P ref | P val")));

  auto view = [this](const char* constraint)
  {
    return program(
      "interface Putter[X: Any #any]\n"
      "  fun box put(x: this->X): None\n"
      "class P[X: Any #any]\n"
      "  fun box put(x: this->X): None => None\n"
      "class Q[X: Any #any]\n"
      "  fun box put(x: this->X): None => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive G\n"
      "  fun g[Y: Any #any, A: (Putter[Y] #read & (" + std::string(constraint) +
      "))](a: A) =>\n"
      "    @sink(addressof a.put)\n");
  };

  DO(compiles(view("P[Y] ref | Q[Y] box")));
  DO(compiles(view("P[Y] ref | Q[Y] val")));
  DO(compiles(view("P[Y] #read | Q[Y] #read")));
}


TEST_F(AddressofTest, CapabilityThatChangesATypeArgumentInTheSignature)
{
  const char* classes =
    "class val Box[X: Any #any]\n"
    "class P\n"
    "  fun box get(): Box[this->C] => Box[this->C]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  for(const char* constraint : {"P #read", "(Any #read & P #read)"})
  {
    DO(compiles(program(std::string(classes) +
      "primitive G\n"
      "  fun g[A: " + constraint + "](a: A) =>\n"
      "    @sink(addressof a.get)\n")));
  }

  DO(compiles(program(std::string(classes) +
    "interface Getter\n"
    "  fun box get(): Box[this->C]\n"
    "primitive G\n"
    "  fun g[A: Getter #read](a: A) =>\n"
    "    iftype A <: P #read then\n"
    "      @sink(addressof a.get)\n"
    "    end\n")));
}


TEST_F(AddressofTest, SpecializationInAUnion)
{
  // `p` and `q` are the methods of P and Q. Lookup on `(P | Q[U8])` uses the
  // default method of both if a guard isn't decided.
  auto src = [this](const std::string& p, const std::string& q,
    const char* constraint)
  {
    return program(
      "class val Box[X: Any #any]\n"
      "type PQ is (P val | Q[U8] val)\n"
      "interface I[X: Any #any]\n"
      "  fun box take(x: Box[X]): None\n"
      "  fun box get[B: Any val](): (U8 | None)\n"
      "interface Narrow\n"
      "  fun box get[B: Any val](): U8\n"
      "class P\n"
      "  fun box take(x: Box[PQ]): None => None\n" + p +
      "class Q[X: Any val]\n"
      "  fun box take(x: Box[PQ]): None => None\n" + q +
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive G\n"
      "  fun g[A: " + constraint + "](a: A) =>\n"
      "    @sink(addressof a.get[U8])\n");
  };

  const std::string wide = "  fun box get[B: Any val](): (U8 | None) => None\n";
  const std::string narrow = "  fun box get[B: Any val](): U8 => 1\n";
  const char* only_union = "(I[A] val & (P val | Q[U8] val))";
  const char* each = "(Narrow val & (P val | Q[U8] val))";

  // The guard is always true, so the default method never runs.
  const std::string always =
    "  fun box get[B: Any val](): U8 iftype B <: U8 => 1\n" + wide;

  DO(compiles(src(always, wide, only_union)));
  DO(compiles(src(wide, wide, only_union)));

  // P's guard is false for U8, and Q's guard holds. So `addressof` on the
  // union uses the types of P's default method and Q's specialization.
  const std::string never =
    "  fun box get[B: Any val](): U8 iftype B <: String => 1\n" + narrow;
  const std::string by_class =
    "  fun box get[B: Any val](): U8 iftype X <: U8 => 1\n" + wide;

  DO(compiles(src(never, by_class, each)));
}


TEST_F(AddressofTest, UnionOfOneClassWithDifferentTypeArguments)
{
  const char* types =
    "class val K[X: Any #any]\n"
    "  fun box get(): ((K[X], U8) | None) => None\n"
    "interface val Get[X: Any val]\n"
    "  fun box get(): ((X, U8) | None)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n";

  DO(compiles(program(std::string(types) +
    "  fun g[A: (Get[A] & (K[C ref] | K[C val]))](a: A) =>\n"
    "    @sink(addressof a.get)\n")));

  // The two differ only in their own capability.
  DO(compiles(program(std::string(types) +
    "  fun g[A: (K[C val] val | K[C val] box)](a: A) =>\n"
    "    @sink(addressof a.get)\n")));
}


TEST_F(AddressofTest, TypeThatTheConstraintMayAllow)
{
  // G2[B] isn't a K[String], but it is one when B is String.
  const char* types =
    "trait val K[X: Any val]\n"
    "  fun box k(x: U8): Any val\n"
    "class val C2 is K[String]\n"
    "  fun box k(x: U8): Any val => None\n"
    "class val G2[X: Any val] is K[X]\n"
    "  fun box k(x: Any val): Any val => None\n"
    "class val G3 is K[String]\n"
    "  fun box k(x: Any val): Any val => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n";

  DO(compiles(program(std::string(types) +
    "  fun g[B: Any val, A: (K[String] & (C2 | G2[B]))](a: A) =>\n"
    "    @sink(addressof a.k)\n")));
  DO(compiles(program(std::string(types) +
    "  fun g[B: Any val, A: (C2 | G2[B])](a: A) =>\n"
    "    iftype A <: K[String] then @sink(addressof a.k) end\n")));

  // The type parameter is only in the constraint.
  DO(compiles(program(std::string(types) +
    "  fun g[B: Any val, A: (K[B] & (C2 | G3))](a: A) =>\n"
    "    @sink(addressof a.k)\n")));

  // A G2 is never a C2, whatever its type argument is.
  DO(compiles(program(std::string(types) +
    "  fun g[B: Any val, A: (C2 | G2[B])](a: A) =>\n"
    "    iftype A <: C2 then @sink(addressof a.k) end\n")));
}


TEST_F(AddressofTest, TypeParameterInTheSignature)
{
  // Num.add takes and returns a Num, and Sum's takes and returns an A.
  DO(compiles(generic("A: ((Num | Num2) & Sum[A] val)", "A",
    "@sink(addressof a.add)", "Num", "Num")));

  // B can be the union when A is a S1. With numbers in place of S1 and S2, the
  // function pointer then returns an object and the method returns a number.
  DO(compiles(generic("B: ((S1 | S2) & Same[B]), A: B", "A",
    "@sink(addressof a.same)", "S1, S1", "S1")));

  // C.v returns a C ref, a C val or a C box, by what A's capability is.
  DO(compiles(generic("A: C #read", "A", "@sink(addressof a.v)", "C val",
    "C")));
  DO(compiles(generic("A: (C val | D val)", "A", "@sink(addressof a.v)",
    "C val", "C")));
  DO(compiles(generic("A: C trn", "A", "@sink(addressof a.v)", "C trn",
    "recover C end")));

  // The receiver is a field, seen through `this`.
  DO(compiles(program(
    "class Holder[A: C #read]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun box go() => @sink(addressof _a.f, addressof _a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => Holder[C val](C).go()\n")));
}


TEST_F(AddressofTest, MethodTypeArguments)
{
  DO(compiles(program(
    "class H\n"
    "  fun box m[Z: Any val](z: Z): Z => z\n"
    "class I\n"
    "  fun box m[Y: Any val](z: Y): Y => z\n"
    "primitive G\n"
    "  fun g[B: Any val, A: (H val | I val)](a: A) =>\n"
    "    @sink(addressof a.m[B], addressof a.m[U8])\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[U8, H val](H)\n")));
}


TEST_F(AddressofTest, SpecializationWithAnotherResultForOwnTypeParameter)
{
  // In `addressof P[M].g[U8]`, A is the caller's M. That can be a U16, so the
  // function can be the specialization.
  DO(compiles(program(
    "primitive P[A: Any val]\n"
    "  fun g[M: Any val](): U8 iftype A <: U16 =>\n"
    "    @sink(addressof P[M].g[U8])\n"
    "    1\n"
    "  fun g[M: Any val](): (U8 | None) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n")));
}


TEST_F(AddressofTest, SpecializationWithAnotherResult)
{
  const char* types =
    "class B[A: Any val]\n"
    "  fun box g(): U8 iftype A <: U8 => 1\n"
    "  fun box g(): (U8 | None) => None\n"
    "class B2\n"
    "  fun box g(): (U8 | None) => None\n"
    "primitive P\n"
    "  fun @m[M: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun @m[M: Any val](): (U8 | None) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* uses[] =
  {
    "  fun g[A: Any val](b: B[A] val) => @sink(addressof b.g)\n",
    "  fun g[A: Any val](b: (B2 val | B[A] val)) => @sink(addressof b.g)\n",
    "  fun g[A: Any val, X: B[A] #read](b: X) => @sink(addressof b.g)\n",
  };

  for(const char* use : uses)
  {
    DO(compiles(program(std::string(types) + "primitive G\n" + use)));
  }

  DO(compiles(program(std::string(types) +
    "primitive G\n"
    "  fun g[A: Any val]() => @sink(addressof P.m[A])\n")));

  // The guard is always true for A.
  DO(compiles(program(std::string(types) +
    "primitive G\n"
    "  fun g[A: U8](b: B[A] val) => @sink(addressof b.g)\n")));

  // With U8 itself, the pointer to B's method has the result of the
  // specialization, and the one to P's method has that of the default method.
  DO(compiles(program(std::string(types) +
    "primitive G\n"
    "  fun g(b: B[U8] val) => @sink(addressof b.g)\n")));
  DO(compiles(program(std::string(types) +
    "primitive G\n"
    "  fun g() => @sink(addressof P.m[U8])\n")));

  // The specialization can't run.
  DO(compiles(program(std::string(types) +
    "primitive G\n"
    "  fun g[A: String](b: B[A] val) =>\n"
    "    @sink(addressof b.g, addressof P.m[A])\n")));
}


TEST_F(AddressofTest, SpecializationWhoseGuardMakesTheResultsTheSame)
{
  DO(compiles(program(
    "class B[A: Any val]\n"
    "  let _a: A\n"
    "  new val create(a: A) => _a = a\n"
    "  fun box g(): U8 iftype A <: U8 => 1\n"
    "  fun box g(): A => _a\n"
    "primitive G\n"
    "  fun g[A: Any val](b: B[A] val) => @sink(addressof b.g)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[U8](B[U8](1))\n")));

  DO(compiles(program(
    "class B[A: Any val]\n"
    "  let _a: A\n"
    "  new val create(a: A) => _a = a\n"
    "  fun box g(): A iftype A <: U8 or A <: U16 => _a\n"
    "  fun box g(): (A | None) => None\n"
    "primitive G\n"
    "  fun g[A: Any val](b: B[A] val) => @sink(addressof b.g)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n")));

  const char* rest =
    "  new val create(a: A) => _a = a\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n";
  const char* any =
    "  fun g[A: Any val](b: B[A] val) => @sink(addressof b.g)\n";
  const char* start = "class B[A: Any val]\n  let _a: A\n";

  DO(compiles(program(std::string(start) +
    "  fun box g(): U16 iftype A <: U8 or A <: U16 => 1\n"
    "  fun box g(): (A | U16) => _a\n" + rest +
    "  fun g[A: (U16 | String)](b: B[A] val) => @sink(addressof b.g)\n")));

  DO(compiles(program(std::string(start) +
    "  fun box g(): A iftype A <: U8 => _a\n"
    "  fun box g(): U8 => 1\n" + rest + any)));
}


TEST_F(AddressofTest, SpecializationThatNeverHolds)
{
  // Y is a Q, so with a U8 for Q, Y can't be a String.
  const std::string t =
    "trait val M[P: Any val]\n"
    "  fun f[X: P](): (U8 | None) => None\n"
    "  fun f[X: P](): U8 iftype P <: U8 and X <: ";
  const char* rest =
    "primitive B[P: Any val] is M[P]\n"
    "primitive G[Q: Any val]\n"
    "  fun g[Y: Q]() => @sink(addressof B[Q].f[Y])\n"
    "actor Main\n"
    "  new create(env: Env) => G[U16].g[U16]()\n";

  DO(compiles(program(t + "String => 1\n" + rest)));
  DO(compiles(program(t + "String\n" + rest)));
  DO(compiles(program(t + "(U8 | String) => 1\n" + rest)));

  DO(compiles(program(
    "primitive B[M: Any val]\n"
    "  fun f(): (M | String) => \"\"\n"
    "  fun f(): String iftype M <: U8 or M <: String => \"\"\n"
    "primitive G\n"
    "  fun g[M: Any val, Y: (M & String val)]() => @sink(addressof B[M].f)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[String, String]()\n")));
}


TEST_F(AddressofTest, SpecializationThatCanHoldUnderAliasedClause)
{
  // A C trn for X and an Array[C trn] val for Y and Z select f's
  // specialization. The clause on X! makes X a C box, which isn't a bound on X.
  DO(compiles(program(
    "class A1[A]\n"
    "primitive B[X: C #any]\n"
    "  fun f[Y: Any val, Z: Y](): (U64 | None) => None\n"
    "  fun f[Y: Any val, Z: Y](): U64\n"
    "    iftype Y <: A1[X] val and Z <: A1[C trn] val\n"
    "  =>\n"
    "    0\n"
    "primitive G\n"
    "  fun g[X: C #any, Y: Any val, Z: Y]() =>\n"
    "    iftype X! <: C box then @sink(addressof B[X].f[Y, Z]) end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n")));
}


TEST_F(AddressofTest, SpecializationWithTheSameResult)
{
  const char* methods[] =
  {
    "  fun box g(x: A): U64 iftype A <: U8 => 1\n"
    "  fun box g(x: A): U64 => 2\n",

    "  fun box g(x: A): A iftype A <: U8 => x\n"
    "  fun box g(x: A): A => x\n",
  };

  for(const char* m : methods)
  {
    DO(compiles(program(std::string("class B[A: Any val]\n") + m +
      "primitive G\n"
      "  fun g[A: Any val](b: B[A] val) => @sink(addressof b.g)\n"
      "actor Main\n"
      "  new create(env: Env) => G.g[U8](B[U8])\n")));
  }
}


TEST_F(AddressofTest, DefaultTypeArgumentsOfIntersectionsInAUnion)
{
  // The type argument for x.f comes from the members' methods, which replaces
  // the type of `x.f`.
  DO(compiles(program(
    "interface val W\n"
    "  fun w()\n"
    "interface val I1\n"
    "  fun a()\n"
    "  fun f[Z: Any val = U8](x: Z)\n"
    "interface val I2\n"
    "  fun b()\n"
    "  fun f[Z: W](x: Z)\n"
    "interface val I3\n"
    "  fun d()\n"
    "  fun f[Z: Any val = U8](x: Z)\n"
    "primitive P\n"
    "  fun q(x: ((I3 & I2) | (I1 & I2))) => @sink(addressof x.f)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n")));
}


#define PLACEMENT \
  "addressof can only be the last expression of an FFI argument, and can't " \
  "be inside parentheses or another expression"

static std::string in_main(const char* body)
{
  return std::string("use @sink[None](...)\n"
    "class H\n"
    "  var x: U32 = 0\n"
    "  fun ref m() => None\n"
    "  fun @f() => None\n"
    "  fun take(a: Any tag) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = H\n"
    "    var v: U32 = 0\n"
    "    ") + body + "\n";
}


TEST_F(AddressofTest, DiscardedInFFIArgument)
{
  DO(fails(in_main("@sink(addressof h.m; None)"), PLACEMENT));
  DO(fails(in_main("@sink(addressof h.f; None)"), PLACEMENT));
  DO(fails(in_main("@sink(addressof h.x; None)"), PLACEMENT));
  DO(fails(in_main("@sink(addressof v; None)"), PLACEMENT));
  DO(fails(in_main("@sink(None, addressof v; None)"), PLACEMENT));

  // The only error is for the place, although a let has no address either.
  DO(fails(in_main("@sink(addressof h; None)"), PLACEMENT));

  // Only the first one is discarded.
  DO(fails(in_main("@sink(addressof v; addressof h.x)"), PLACEMENT));
  DO(check_error_at(0, 11, 11));
}


TEST_F(AddressofTest, LastInFFIArgument)
{
  DO(compiles(in_main("@sink(addressof h.m)")));
  DO(compiles(in_main("@sink(None; addressof h.x)")));
  DO(compiles(in_main("@sink(var y: U32 = 0; addressof y)")));
}


TEST_F(AddressofTest, NotDirectlyAnFFIArgument)
{
  DO(fails(in_main("@sink((addressof v))"), PLACEMENT));
  DO(fails(in_main("@sink(h.take(addressof v))"), PLACEMENT));
  DO(fails(in_main("h.take(addressof v)"), PLACEMENT));
  DO(fails(in_main("addressof v; None"), PLACEMENT));
}


// A Pointer can't be to an iso^ or a trn^. The type of a field can be one of
// those if the field is read through an ephemeral object.
class AddressofFieldTest : public AddressofTest
{
protected:
  std::string fields(const std::string& method)
  {
    return "use @sink[None](...)\n"
      "class C\n"
      "class Inner\n"
      "  var c: C ref = C\n"
      "struct S\n"
      "  var c: C ref = C\n"
      "  new iso create() => None\n"
      "class G[T: Any #any]\n"
      "  var t: T\n"
      "  new create(t': T) => t = consume t'\n"
      "class Slot\n"
      "  var c_iso: C iso = recover C end\n"
      "  var c_trn: C trn = recover C end\n"
      "  var c_ref: C ref = C\n"
      "  var c_val: C val = C\n"
      "  var c_box: C box = C\n"
      "  var c_tag: C tag = C\n"
      "  var num: U8 = 1\n"
      "  var held: (C iso^ | C ref) = C\n"
      "  var either: (C ref | U8) = 1\n"
      "  var pair: (C ref, C ref) = (C, C)\n"
      "  var mixed: (C iso, U8) = (recover C end, 1)\n"
      "  var inner: Inner ref = Inner\n"
      "  var nested: (Inner iso, U8) = (recover Inner end, 1)\n"
      "  new iso create() => None\n"
      "  new trn make_trn() => None\n"
      "  new ref make_ref() => None\n"
      "primitive P\n"
      "  fun p" + method + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
  }

  // `operand` is for addressof, in a method with the type parameters and the
  // parameters in `signature`. `type` is what the error says about the field.
  // The addressof is in an iftype with `condition`, if there is one.
  void rejects(const std::string& signature, const std::string& operand,
    const char* field, const char* type, const std::string& condition = "")
  {
    std::string body = "@sink(addressof " + operand + ")";

    if(!condition.empty())
      body = "iftype " + condition + " then " + body + " end";

    std::string src = fields(signature + " => " + body);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    std::string error = std::string("can't take the address of field '") +
      field + "' of an ephemeral object";
    std::string info = std::string("read through this object, the type of the "
      "field is ") + type;
    const char* errs[] = {error.c_str(), NULL};
    const char* frame[] = {info.c_str(),
      "the constraint of Pointer's type parameter is #any, which doesn't allow "
      "an ephemeral type",
      "assign the object to a local first, and take the address of the local's "
      "field", NULL};
    const char** frames[] = {frame, NULL};
    DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
  }

  // `x` has an ephemeral type because of its declaration.
  void rejects_declared(const std::string& signature, const std::string& body,
    const char* type, const std::string& extra = "")
  {
    std::string src = fields(signature + " => " + body) + extra;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {
      "can't take the address of 'x', because its type can be ephemeral", NULL};
    const char* frame[] = {type,
      "the constraint of Pointer's type parameter is #any, which doesn't allow "
      "an ephemeral type", NULL};
    const char** frames[] = {frame, NULL};
    DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
  }

  void accepts(const std::string& signature, const std::string& body)
  {
    DO(compiles(fields(signature + " => " + body)));
  }
};


TEST_F(AddressofFieldTest, IsoObject)
{
  DO(rejects("()", "Slot.c_iso", "c_iso", "C iso^, which is ephemeral"));
  DO(rejects("()", "Slot.c_trn", "c_trn", "C iso^, which is ephemeral"));
  DO(rejects("()", "Slot.c_ref", "c_ref", "C iso^, which is ephemeral"));
  DO(rejects("()", "Slot.held", "held", "C iso^, which is ephemeral"));
  DO(rejects("()", "Slot.either", "either",
    "(C iso^ | U8 val), which can be iso^"));
  DO(rejects("()", "Slot.mixed", "mixed",
    "(C iso^, U8 val), which can be iso^"));
  DO(accepts("()", "@sink(addressof Slot.c_val, addressof Slot.c_box, "
    "addressof Slot.c_tag, addressof Slot.num, addressof Slot.pair)"));
}


TEST_F(AddressofFieldTest, TrnObject)
{
  DO(rejects("()", "Slot.make_trn().c_iso", "c_iso",
    "C iso^, which is ephemeral"));
  DO(rejects("()", "Slot.make_trn().c_trn", "c_trn",
    "C trn^, which is ephemeral"));
  DO(rejects("()", "Slot.make_trn().c_ref", "c_ref",
    "C trn^, which is ephemeral"));
  DO(rejects("()", "Slot.make_trn().either", "either",
    "(C trn^ | U8 val), which can be trn^"));
  DO(accepts("()", "@sink(addressof Slot.make_trn().c_val, "
    "addressof Slot.make_trn().c_box, addressof Slot.make_trn().c_tag, "
    "addressof Slot.make_trn().num, addressof Slot.make_trn().pair)"));
}


TEST_F(AddressofFieldTest, OtherWaysToGetAnEphemeralObject)
{
  const char* is_iso = "C iso^, which is ephemeral";

  DO(rejects("(s: Slot iso)", "(consume s).c_ref", "c_ref", is_iso));
  DO(rejects("()", "(recover Slot end).c_ref", "c_ref", is_iso));
  DO(rejects("()", "Slot.inner.c", "c", is_iso));
  DO(rejects("()", "S.c", "c", is_iso));
}


TEST_F(AddressofFieldTest, ObjectThatIsNotEphemeral)
{
  const char* all = "@sink(addressof s.c_iso, addressof s.c_trn, "
    "addressof s.c_ref, addressof s.c_val, addressof s.c_box, "
    "addressof s.c_tag, addressof s.num, addressof s.held, "
    "addressof s.either, addressof s.pair)";

  for(const char* cap : {"iso", "trn", "ref", "val", "box"})
    DO(accepts(std::string("(s: Slot ") + cap + ")", all));

  DO(accepts("()", "let s: Slot iso = Slot; @sink(addressof s.c_ref)"));
  DO(accepts("()", "@sink(addressof Slot.make_ref().c_ref)"));
  DO(accepts("(s: Slot val)", "@sink(addressof (consume s).c_ref)"));
}


TEST_F(AddressofFieldTest, TypeParameter)
{
  const char* is_iso = "C iso^, which is ephemeral";

  DO(rejects("[A: Slot iso](a: A)", "(consume a).c_ref", "c_ref", is_iso));
  DO(rejects("[A: Slot iso]()", "A.c_ref", "c_ref", is_iso));
  DO(accepts("[A: Slot iso](a: A)", "@sink(addressof (consume a).num)"));
  DO(accepts("[A: Slot iso]()", "@sink(addressof A.num, addressof A.pair)"));
  DO(accepts("[A: Slot iso](a: A)", "@sink(addressof a.c_ref)"));
  DO(accepts("[A: Slot #read](a: A)", "@sink(addressof (consume a).c_ref)"));

  // The type of the field is the type parameter.
  DO(rejects("[T: Any #any](g: G[T] iso)", "(consume g).t", "t",
    "iso^->T #any, which can be iso^"));
  DO(rejects("[T: Any #any](g: G[T] trn)", "(consume g).t", "t",
    "trn^->T #any, which can be iso^ or trn^"));
  DO(accepts("[T: Any val](g: G[T] iso)", "@sink(addressof (consume g).t)"));
  DO(accepts("[T: Any #any](g: G[T] iso)", "@sink(addressof g.t)"));
}


TEST_F(AddressofFieldTest, BranchThatNeverRuns)
{
  DO(accepts("[T: Any val](g: G[T] iso)", "iftype T <: Any iso then "
    "@sink(addressof (consume g).t) end"));
  DO(rejects("[T: Any #any](g: G[T] iso)", "(consume g).t", "t",
    "iso^->T iso, which can be iso^", "T <: Any iso"));

  // The type of the field doesn't name the type parameter.
  DO(accepts("[A: Slot val]()", "iftype A <: Slot iso then "
    "@sink(addressof A.c_ref, addressof A.inner.c, "
    "addressof A.nested._1.c) end"));
  DO(rejects("[A: Slot #any]()", "A.c_ref", "c_ref",
    "C iso^, which is ephemeral", "A <: Slot iso"));
}


// Ephemeral declarations are rejected later in verify, so expr_addressof still
// runs on them and must report the declared-type error on an ephemeral object.
TEST_F(AddressofFieldTest, DeclaredTypeIsEphemeral)
{
  const char* local = "can't take the address of 'x', because its type can be "
    "ephemeral";
  const std::string k_decl =
    "class K[T: Any #any*]\n"
    "  var x: T\n"
    "  new create() ? => error\n";

  DO(rejects_declared("()", "var x: C iso^; @sink(addressof x)",
    "the type is C iso^, which is ephemeral"));
  DO(rejects_declared("[A: Any #any*]()", "var x: A; @sink(addressof x)",
    "the type is A #any*, which can be iso^ or trn^"));
  DO(rejects_declared("[A: Any #any]()", "var x: (A^ | None); "
    "@sink(addressof x)",
    "the type is (A #any ^ | None val), which can be iso^ or trn^"));
  DO(rejects_declared("()", "repeat return until var x: C iso^; "
    "@sink(addressof x); true end", "the type is C iso^, which is ephemeral"));
  DO(rejects_declared("(k: K[C iso^] ref)", "@sink(addressof k.x)",
    "the type is C iso^, which is ephemeral", k_decl));
  DO(rejects_declared("(k: K[C iso^] iso)", "@sink(addressof (consume k).x)",
    "the type is C iso^, which is ephemeral", k_decl));
  DO(rejects_declared("[T: Any #any*](k: K[T] iso)",
    "@sink(addressof (consume k).x)",
    "the type is iso^->T #any*, which can be iso^", k_decl));

  // The assignments have errors too.
  std::string src = fields("[A: Any #any*](a: A) => var x: A = consume a; "
    "@sink(addressof x)");
  const char* before[] = {"can't consume to this capability", local, NULL};
  TearDown();
  SetUp();
  DO(test_expected_errors(src.c_str(), "expr", before));

  src = fields("() => var x: C iso^; @sink(addressof x); x = C");
  const char* after[] = {local,
    "Invalid type for field of assignment: C iso^", NULL};
  TearDown();
  SetUp();
  DO(test_expected_errors(src.c_str(), "expr", after));
}
