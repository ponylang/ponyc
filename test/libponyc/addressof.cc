#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

#include <cstring>
#include <string>

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define UNKNOWN_TYPE(name, param) \
  "can't take the address of '" name "' on " param ": a type argument's own '" \
  name "' can have a different signature from the function pointer"

#define OTHER_SIGNATURE(name, param, type) \
  "can't take the address of '" name "' on " param ": the method of " type \
  " has a different signature from the function pointer"

#define UNION_ARGUMENT(name, param) \
  "can't take the address of '" name "' on " param ": a union as the type " \
  "argument can have a different signature from the function pointer"

#define OTHER_RESULT(name) \
  "can't take the address of '" name "': the type arguments can select a " \
  "specialization that returns a different type"


// For every type argument, the method has to have the signature of the function
// pointer.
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
    bool set = strstr(p, "#read") != NULL;
    DO(fails(generic(p, "A", "@sink(addressof a.f)", "TC val", "TC"),
      set ? UNKNOWN_TYPE("f", "A #read") : UNKNOWN_TYPE("f", "A val")));
    DO(fails(generic(p, "A", "@sink(addressof a.m)", "TC val", "TC"),
      set ? UNKNOWN_TYPE("m", "A #read") : UNKNOWN_TYPE("m", "A val")));
  }

  DO(fails(generic("B: T val, A: B", "A", "@sink(addressof a.m)",
    "TC val, TC val", "TC"), UNKNOWN_TYPE("m", "A val")));
  DO(fails(generic("A: T val", "(A | C val)", "@sink(addressof a.m)",
    "TC val", "TC"), UNKNOWN_TYPE("m", "A val")));

  // The constructor makes A a type that addressof can name.
  DO(fails(program(
    "trait val Make\n"
    "  new val create()\n"
    "  fun @f(x: U8): U64 => 1\n"
    "class val M is Make\n"
    "  new val create() => None\n"
    "primitive G\n"
    "  fun g[A: Make]() => @sink(addressof A.f)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[M]()\n"), UNKNOWN_TYPE("f", "A val")));

  DO(fails(generic("A: Sum[A] val", "A", "@sink(addressof a.add)", "Num",
    "Num"), UNKNOWN_TYPE("add", "A val")));

  // Through an alias, and a field seen through `this`.
  DO(fails(program(
    "type Al[X: T val] is (X | C val)\n"
    "primitive G\n"
    "  fun g[A: T val](a: Al[A]) => @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[TC val](TC)\n"),
    UNKNOWN_TYPE("m", "A val")));
  DO(fails(program(
    "class Holder[A: T #read]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun box go() => @sink(addressof _a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => Holder[TC val](TC).go()\n"),
    UNKNOWN_TYPE("m", "A #read")));
}


TEST_F(AddressofTest, ErrorsSayWhatToDo)
{
  std::string src = generic("A: T val", "A", "@sink(addressof a.m)", "TC val",
    "TC");
  DO(test_expected_error_with_frame(src.c_str(), "ir",
    UNKNOWN_TYPE("m", "A val"),
    "assign the receiver to a variable first, with a type that has the method "
    "and isn't a type parameter, such as a trait"));

  TearDown();
  SetUp();
  src = program(
    "trait val Make\n"
    "  new val create()\n"
    "  fun @f(x: U8): U64 => 1\n"
    "primitive G\n"
    "  fun g[A: Make]() => @sink(addressof A.f)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");
  DO(test_expected_error_with_frame(src.c_str(), "ir",
    UNKNOWN_TYPE("f", "A val"),
    "use a partial application of 'A~f' instead of the 'addressof'"));

  TearDown();
  SetUp();
  src = generic("A: (C val | E val)", "A", "@sink(addressof a.m)", "C val",
    "C");
  DO(test_expected_error_with_frame(src.c_str(), "ir",
    OTHER_SIGNATURE("m", "A val", "E val"),
    "this parameter has the type Any val"));

  TearDown();
  SetUp();
  src = generic("A: (C val | R val)", "A", "@sink(addressof a.m)", "C val",
    "C");
  DO(test_expected_error_with_frame(src.c_str(), "ir",
    OTHER_SIGNATURE("m", "A val", "C val"),
    "in the function pointer, the result has the type (U64 val | None val)"));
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
    std::string error = std::string("can't take the address of '") + name +
      "' on A val: the method of E val has a different signature from the "
      "function pointer";
    DO(fails(generic("A: (C val | E val)", "A", body.c_str(), "C val", "C"),
      error.c_str()));

    // The method on the union has R's result, so C's result differs from it.
    std::string result = std::string("can't take the address of '") + name +
      "' on A val: the method of C val has a different signature from the "
      "function pointer";
    DO(fails(generic("A: (C val | R val)", "A", body.c_str(), "C val", "C"),
      result.c_str()));
    DO(fails(generic("A: (R val | C val)", "A", body.c_str(), "C val", "C"),
      result.c_str()));
  }

  // The first parameters are the same.
  DO(fails(program(
    "class C2\n"
    "  fun box m(x: U8, y: U8): U64 => 1\n"
    "class E2\n"
    "  fun box m(x: U8, y: Any val): U64 => 1\n"
    "primitive G\n"
    "  fun g[A: (C2 val | E2 val)](a: A) => @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[C2 val](C2)\n"),
    OTHER_SIGNATURE("m", "A val", "E2 val")));

  // The receiver is a field, seen through `this`.
  DO(fails(program(
    "class Holder[A: (C #read | E #read)]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun box go() => @sink(addressof _a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => Holder[C val](C).go()\n"),
    OTHER_SIGNATURE("m", "A #read", "E box")));

  DO(fails(program(
    "type CE is (C val | E val)\n"
    "primitive G\n"
    "  fun g[A: CE](a: A) => @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[C val](C)\n"),
    OTHER_SIGNATURE("m", "A val", "E val")));
}


TEST_F(AddressofTest, IntersectionOfTraitsAsTheConstraint)
{
  DO(fails(program(
    "trait T2\n"
    "  fun box m(x: U8): U64 => 4\n"
    "primitive G\n"
    "  fun g[A: (T val & T2 val)](a: A) => @sink(addressof a.m)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"), UNKNOWN_TYPE("m", "A val")));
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

  DO(fails(program(std::string(main) +
    "class H[A: (C #read | E #read), B: Con #read]\n"
    "  let _a: B->A\n"
    "  new create(a: B->A) => _a = consume a\n"
    "  fun box go() => @sink(addressof _a.m)\n"),
    OTHER_SIGNATURE("m", "A #read", "E box")));

  DO(fails(program(std::string(main) +
    "class B[A: Any val]\n"
    "  fun box g(): U8 iftype A <: U8 => 1\n"
    "  fun box g(): (U8 | None) => None\n"
    "class H[A: Any val]\n"
    "  let _b: B[A] = B[A]\n"
    "  fun box go() => @sink(addressof _b.g)\n"), OTHER_RESULT("g")));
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
  DO(fails(program(std::string(types) +
    "  fun g[A: (X1 | X3)](a: A) => @sink(addressof a.b)\n"),
    OTHER_SIGNATURE("b", "A tag", "X3 tag")));
}


TEST_F(AddressofTest, TypeThatTheConstraintExcludes)
{
  // E has another signature, but it can't be the type argument here.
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

  // E is in both unions, or in the union that the iftype has.
  DO(fails(generic("A: ((C val | E val) & (D val | E val | C val))", "A",
    "@sink(addressof a.m)", "C val", "C"),
    OTHER_SIGNATURE("m", "A val", "E val")));
  DO(fails(generic("A: (C val | D val | E val)", "A",
    "iftype A <: (D val | E val) then @sink(addressof a.m) end", "C val", "C"),
    OTHER_SIGNATURE("m", "A val", "E val")));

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
    "  new create(env: Env) => None\n"),
    OTHER_SIGNATURE("m", "A val", "Z2 val")));

  // An iftype that E passes too excludes nothing.
  DO(fails(generic("A: (C val | E val)", "A",
    "iftype A <: Any val then @sink(addressof a.m) end", "C val", "C"),
    OTHER_SIGNATURE("m", "A val", "E val")));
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

  DO(fails(program(std::string(types) +
    "  fun g[A: (Same[A] & (S1 | S3))](a: A) => @sink(addressof a.same)\n"),
    OTHER_SIGNATURE("same", "A val", "(S1 val | S3 val)")));

  // The method of the union returns ((S3, U8) | (S4, U8) | None), and the
  // function pointer returns (((S3 | S4), U8) | None).
  DO(fails(program(std::string(types) +
    "  fun g[A: (GetTuple[A] & (S3 | S4))](a: A) =>\n"
    "    @sink(addressof a.tuple)\n"),
    OTHER_SIGNATURE("tuple", "A val", "(S3 val | S4 val)")));

  // Without the tuple, both return (S3 | S4 | None).
  DO(compiles(program(std::string(types) +
    "  fun g[A: (Get[A] & (S3 | S4))](a: A) => @sink(addressof a.get)\n")));

  // S3 is a possible receiver only in a union with S1 or S4, and the method of
  // that union takes a U8.
  DO(compiles(program(std::string(types) +
    "  fun g[A: (Same[A] & (S1 | S3))](a: A) => @sink(addressof a.m)\n")));

  // Each method returns the only possible type argument.
  DO(compiles(program(std::string(types) +
    "  fun g[A: (Same[A] & (S6 | S7))](a: A) => @sink(addressof a.same)\n")));

  // A union of the two isn't a Take of the union.
  DO(compiles(program(std::string(types) +
    "  fun g[A: (Take[A] & (S4 | S5))](a: A) => @sink(addressof a.take)\n")));
}


TEST_F(AddressofTest, UnionOfManyTypesAsTheTypeArgument)
{
  // Each P is a Take and a Get of itself. A pair of them isn't a Take of the
  // pair, and no union of them is a Take of the union.
  std::string types;
  std::string all;

  for(int i = 0; i < 13; i++)
  {
    std::string name = "P" + std::to_string(i);
    all += ((i == 0) ? "" : " | ") + name;
    types += "class val " + name + "\n"
      "  fun box take(x: " + name + ") => None\n"
      "  fun box get(): (" + name + " | None) => None\n"
      "  fun box tuple(): ((" + name + ", U8) | None) => None\n"
      "  fun box m[B: Any val](x: U8): U64 => 1\n";
  }

  types +=
    "interface val Take[X: Any val]\n"
    "  fun box take(x: X)\n"
    "interface val Get[X: Any val]\n"
    "  fun box get(): (X | None)\n"
    "interface val GetTuple[X: Any val]\n"
    "  fun box tuple(): ((X, U8) | None)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n";

  DO(compiles(program(types +
    "  fun g[A: (Take[A] & Get[A] & (" + all + "))](a: A) =>\n"
    "    @sink(addressof a.take, addressof a.get)\n")));

  DO(fails(program(types +
    "  fun g[A: (GetTuple[A] & (" + all + "))](a: A) =>\n"
    "    @sink(addressof a.tuple)\n"),
    UNION_ARGUMENT("tuple", "A val")));

  DO(compiles(program(types +
    "  fun g[A: (Get[A] & (" + all + "))](a: A) => @sink(addressof a.get)\n")));

  // Each `m` has the signature of the function pointer, so no union needs a
  // check.
  DO(compiles(program(types +
    "  fun g[A: (" + all + ")](a: A) => @sink(addressof a.m[A])\n")));
}


TEST_F(AddressofTest, UnionThatIsAllowedWithoutItsPairs)
{
  // P0 is a TakeBox of P0 and of the union of all the types, but it isn't one
  // of any other union. With 3 types each union is checked, and with 13 each
  // pair.
  for(int count : {3, 13})
  {
    std::string types;
    std::string all;

    for(int i = 0; i < count; i++)
      all += ((i == 0) ? "P" : " | P") + std::to_string(i);

    for(int i = 0; i < count; i++)
    {
      std::string name = "P" + std::to_string(i);
      types += "class val " + name + "\n"
        "  fun box take(x: (Box[" + name + "] | Box[(" + all + ")])) => None\n"
        "  fun box get(): ((" + name + ", U8) | None) => None\n";
    }

    std::string src = program(types +
      "class val Box[X: Any val]\n"
      "interface val TakeBox[X: Any val]\n"
      "  fun box take(x: Box[X])\n"
      "interface val Get[X: Any val]\n"
      "  fun box get(): ((X, U8) | None)\n"
      "primitive G\n"
      "  fun g[A: (TakeBox[A] & Get[A] & (" + all + "))](a: A) =>\n"
      "    @sink(addressof a.get)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n");

    DO(fails(src, (count == 3) ?
      OTHER_SIGNATURE("get", "A val", "(P0 val | P1 val | P2 val)") :
      UNION_ARGUMENT("get", "A val")));
  }

  // The same with a trait that each type provides twice.
  std::string types;
  std::string all;

  for(int i = 0; i < 13; i++)
    all += ((i == 0) ? "P" : " | P") + std::to_string(i);

  for(int i = 0; i < 13; i++)
  {
    std::string name = "P" + std::to_string(i);
    types += "class val " + name + " is (Of[" + name + "] & Of[(" + all +
      ")])\n"
      "  fun box get(): ((" + name + ", U8) | None) => None\n";
  }

  DO(fails(program(types +
    "trait val Of[X: Any val]\n"
    "interface val Get[X: Any val]\n"
    "  fun box get(): ((X, U8) | None)\n"
    "primitive G\n"
    "  fun g[A: (Of[A] & Get[A] & (" + all + "))](a: A) =>\n"
    "    @sink(addressof a.get)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"),
    UNION_ARGUMENT("get", "A val")));
}


TEST_F(AddressofTest, UnionsThatPairsDoNotDecide)
{
  // As in UnionThatIsAllowedWithoutItsPairs, the constraint allows the union of
  // all the types and no pair.
  std::string all;
  std::string boxes;

  for(int i = 0; i < 13; i++)
  {
    std::string name = "P" + std::to_string(i);
    all += ((i == 0) ? "" : " | ") + name;
    boxes += "Box[" + name + "] | ";
  }

  std::string types =
    "type All is (" + all + ")\n"
    "type Boxes is (" + boxes + "Box[All])\n"
    "class val Box[X: Any val]\n"
    "trait val Of[X: Any val]\n"
    "interface val TakeBox[X: Any val]\n"
    "  fun box take(x: Box[X]) iftype X <: String\n"
    "  fun box take(x: Box[X])\n"
    "interface val Get[X: Any val]\n"
    "  fun box get(): ((X, U8) | None)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n"
    "  fun g[A: (Get[A] & All & ";

  std::string specialized;
  std::string boxed;

  for(int i = 0; i < 13; i++)
  {
    std::string name = "P" + std::to_string(i);
    std::string get = "  fun box get(): ((" + name + ", U8) | None) => None\n";
    specialized += "class val " + name + "\n"
      "  fun box take(x: (Box[" + name + "] | Box[All])) => None\n" + get;
    boxed += "class val " + name + " is Of[Boxes]\n" + get;
  }

  // The interface's method has a specialization.
  DO(fails(program(specialized + types +
    "TakeBox[A])](a: A) => @sink(addressof a.get)\n"),
    UNION_ARGUMENT("get", "A val")));

  // Of[(Box[A] | Boxes)] is the same type for each P and for All.
  DO(fails(program(boxed + types +
    "Of[(Box[A] | Boxes)])](a: A) => @sink(addressof a.get)\n"),
    UNION_ARGUMENT("get", "A val")));
}


TEST_F(AddressofTest, UnionOfThreeTypesWithAnotherSignature)
{
  // Fixed has a Box of each type and of each pair, so the method of P0 has the
  // signature of the function pointer for them, but not for (P0 | P1 | P2).
  std::string classes =
    "class val Box[X: Any val]\n"
    "type Fixed is (Box[P0] | Box[P1] | Box[P2] | Box[(P0 | P1)] |\n"
    "  Box[(P0 | P2)] | Box[(P1 | P2)])\n"
    "class val P0\n"
    "  fun box get[B: Any val](): (U8, Fixed) => (1, Box[P0])\n"
    "class val P1\n"
    "  fun box get[B: Any val](): (U8, Fixed) => (1, Box[P0])\n"
    "class val P2\n"
    "  fun box get[B: Any val](): (U8, Fixed) => (1, Box[P0])\n";
  std::string all = "P0 | P1 | P2";

  for(int i = 3; i < 13; i++)
  {
    std::string name = "P" + std::to_string(i);
    all += " | " + name;
    classes += "class val " + name + "\n"
      "  fun box get[B: Any val](): ((U8, Fixed) | (U8, Box[B])) =>\n"
      "    (1, Box[P0])\n";
  }

  std::string rest =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n"
    "  fun g[A: (";

  DO(fails(program(classes + rest + "P0 | P1 | P2 | P3)](a: A) =>\n"
    "    @sink(addressof a.get[A])\n"),
    OTHER_SIGNATURE("get", "A val", "(P0 val | P1 val | P2 val)")));

  // There are too many unions to check each one.
  DO(fails(program(classes + rest + all + ")](a: A) =>\n"
    "    @sink(addressof a.get[A])\n"),
    "can't take the address of 'get' on A val: a union as the type argument "
    "can have a different signature from the function pointer"));
}


TEST_F(AddressofTest, TupleInAUnionInTheSignature)
{
  // Each tuple in Fixed leaves out one of P0, P1 and P2. So it has a tuple for
  // each type and each pair, but not for (P0 | P1 | P2). The function pointer
  // has the results of Q and of the Ps.
  std::string types;
  std::string classes;
  std::string fixed;

  for(int i = 0; i < 13; i++)
  {
    std::string name = "P" + std::to_string(i);
    types += " | " + name;
    classes += "class val " + name + "\n"
      "  fun box get[X: Any val](): (U8, Fixed) => (1, (P0, 1))\n";
  }

  for(int i = 0; i < 3; i++)
  {
    std::string others = "Q";

    for(int j = 0; j < 13; j++)
    {
      if(j != i)
        others += " | P" + std::to_string(j);
    }

    fixed += ((i == 0) ? "((" : " | ((") + others + "), U8)";
  }

  DO(fails(program(classes +
    "class val Q\n"
    "  fun box get[X: Any val](): ((U8, Fixed) | (U8, (X, U8))) =>\n"
    "    (1, (P0, 1))\n"
    "type Fixed is (" + fixed + ")\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n"
    "  fun g[A: (Q" + types + ")](a: A) =>\n"
    "    @sink(addressof a.get[A])\n"),
    "can't take the address of 'get' on A val: a union as the type argument "
    "can have a different signature from the function pointer"));
}


// Box[(P val | Q val)] and Box[(P ref | Q ref)] are different types, so a
// union with one capability doesn't stand for the others.
static const char* const boxes =
  "class val Box[X: Any #any]\n"
  "type PQ is (P val | Q val)\n"
  "interface Boxed[X: Any #any]\n"
  "  fun box take(x: Box[X]): None\n"
  "  fun box get(): ((Box[X], U8) | None)\n"
  "  fun box one(): (U8 | None)\n"
  "actor Main\n"
  "  new create(env: Env) => None\n";


TEST_F(AddressofTest, UnionAllowedWithOnlyOneCapability)
{
  // The type argument can be PQ or S.
  auto src = [this](const char* get, const char* one, const char* typeparams,
    const char* name)
  {
    std::string methods = std::string(
      "  fun box take(x: Box[PQ]): None => None\n"
      "  fun box get(): ") + get + " => (Box[PQ], 1)\n"
      "  fun box one(): " + one + " => 1\n";

    return program(std::string(boxes) +
      "class P\n" + methods +
      "class Q\n" + methods +
      "class val S\n"
      "  fun box take(x: Box[S]): None => None\n"
      "  fun box get(): ((Box[S], U8) | None) => None\n"
      "  fun box one(): (U8 | None) => None\n"
      "primitive G\n"
      "  fun g[" + typeparams + "](a: A) =>\n"
      "    @sink(addressof a." + name + ")\n");
  };

  const char* direct = "A: (Boxed[A] #read & (P #read | Q #read | S))";
  const char* same = "((Box[PQ], U8) | None)";

  DO(fails(src("(Box[PQ], U8)", "(U8 | None)", direct, "get"),
    OTHER_SIGNATURE("get", "A #read", "(P val | Q val)")));
  DO(compiles(src(same, "(U8 | None)", direct, "get")));

  // The signature of `one` doesn't name the type parameter.
  DO(fails(src(same, "U8", direct, "one"),
    OTHER_SIGNATURE("one", "A #read", "(P val | Q val)")));
  DO(compiles(src(same, "(U8 | None)", direct, "one")));
}


// A Box of P and of Q with each capability in #read, and of only one union of
// them.
static const char* const fixed_boxes =
  "type Fixed is (Box[P ref] | Box[P val] | Box[P box]\n"
  "  | Box[Q ref] | Box[Q val] | Box[Q box] | Box[(P box | Q box)])\n";


TEST_F(AddressofTest, ConstraintThroughAnotherTypeParameter)
{
  // The pointer's result is `((U8, Fixed) | (U8, Box[A]))`. It's the same type
  // as the result of P and Q if `Box[A]` is in `Fixed`.
  auto src = [this](const char* typeparams)
  {
    return program(std::string(boxes) + fixed_boxes +
      "interface Get[X: Any #any]\n"
      "  fun box get(): ((U8, Fixed) | (U8, Box[X]))\n"
      "class P\n"
      "  fun box get(): (U8, Fixed) => (1, Box[P ref])\n"
      "class Q\n"
      "  fun box get(): (U8, Fixed) => (1, Box[P ref])\n"
      "class val S\n"
      "  fun box get(): ((U8, Fixed) | (U8, Box[S])) => (1, Box[S])\n"
      "primitive G\n"
      "  fun g[" + typeparams + "](a: A) =>\n"
      "    @sink(addressof a.get)\n");
  };

  const char* p = OTHER_SIGNATURE("get", "A #read", "(P ref | P val)");
  const char* s = OTHER_SIGNATURE("get", "A #read", "(S val | P ref)");

  DO(fails(src("A: ((Get[A] val & S) | P #read | Q #read)"), p));
  DO(fails(src("B: ((Get[A] val & S) | P #read | Q #read), A: B"), s));
  DO(fails(src("B: Get[A] #read, A: (B & (P #read | Q #read | S))"), p));
}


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
  DO(fails(src("(P ref | Q val)"),
    OTHER_SIGNATURE("get", "A #read", "(P ref | Q val)")));
  DO(fails(src("(P #read | Q #read)"),
    OTHER_SIGNATURE("get", "A #read", "(P ref | P val)")));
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
  DO(fails(tuple("P ref | P val"),
    OTHER_SIGNATURE("get", "A #read", "(S val | P ref)")));

  // In the pointer, `this->Y` is a union with the type for each capability of
  // the receiver. In the method, `this` is `box` for all members. With a `box`
  // member, the type for `box` includes the others, so the pointer has the same
  // signature.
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
  DO(fails(view("P[Y] ref | Q[Y] val"), OTHER_SIGNATURE("put", "A #read",
    "(P[Y #any] ref | Q[Y #any] val)")));
  DO(fails(view("P[Y] #read | Q[Y] #read"), OTHER_SIGNATURE("put", "A #read",
    "(P[Y #any] ref | P[Y #any] val)")));
}


TEST_F(AddressofTest, ConstraintThatExcludesUnions)
{
  // The type argument has to be one class, because the constraint has its
  // constructor. A union of its capabilities would give another signature.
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

  // An iftype can narrow a type parameter that can be a union to one class.
  DO(fails(program(std::string(classes) +
    "interface Getter\n"
    "  fun box get(): Box[this->C]\n"
    "primitive G\n"
    "  fun g[A: Getter #read](a: A) =>\n"
    "    iftype A <: P #read then\n"
    "      @sink(addressof a.get)\n"
    "    end\n"),
    OTHER_SIGNATURE("get", "A #read", "(P ref | P val)")));
}


TEST_F(AddressofTest, MethodTypeArgumentWithSeveralCapabilities)
{
  // The pointer's result is `((U8, Fixed) | (U8, Box[A]))`. It's the same type
  // as the result of P and Q if `Box[A]` is in `Fixed`.
  DO(fails(program(std::string(boxes) + fixed_boxes +
    "class P\n"
    "  fun box get[B: Any #any](): (U8, Fixed) => (1, Box[P ref])\n"
    "class Q\n"
    "  fun box get[B: Any #any](): (U8, Fixed) => (1, Box[P ref])\n"
    "class val S\n"
    "  fun box get[B: Any #any](): ((U8, Fixed) | (U8, Box[B])) =>\n"
    "    (1, Box[P ref])\n"
    "primitive G\n"
    "  fun g[A: (P #read | Q #read | S)](a: A) =>\n"
    "    @sink(addressof a.get[A])\n"),
    OTHER_SIGNATURE("get", "A #read", "(P ref | P val)")));
}


TEST_F(AddressofTest, MethodTypeArgumentThatThePointerDoesNotName)
{
  // The pointer has the parameter of S. It's the same type as the parameter of
  // P and Q if `Box[A]` is in `Fixed`.
  auto src = [this](const char* constraint)
  {
    std::string method =
      "  fun box put[B: Any #any](x: ((U8, Fixed) | (U8, Box[B]))): None =>\n"
      "    None\n";

    return program(std::string(boxes) + fixed_boxes +
      "class P\n" + method +
      "class Q\n" + method +
      "class val S\n"
      "  fun box put[B: Any #any](x: (U8, Fixed)): None => None\n"
      "primitive G\n"
      "  fun g[A: " + constraint + "](a: A) =>\n"
      "    @sink(addressof a.put[A])\n");
  };

  DO(compiles(src("(P box | Q box | S)")));
  DO(fails(src("(P val | Q val | S)"),
    OTHER_SIGNATURE("put", "A val", "(P val | Q val)")));
  DO(fails(src("(P #read | Q #read | S)"),
    OTHER_SIGNATURE("put", "A #read", "(P ref | P val)")));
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

  DO(fails(src(always, wide, only_union), OTHER_RESULT("get")));
  DO(compiles(src(wide, wide, only_union)));

  // Lookup on Q[U8] alone uses the specialization.
  const std::string undecided =
    "  fun box get[B: Any val](): U8 iftype B <: String => 1\n" + narrow;
  const std::string by_class =
    "  fun box get[B: Any val](): U8 iftype X <: U8 => 1\n" + wide;

  DO(fails(src(undecided, by_class, each),
    OTHER_SIGNATURE("get", "A val", "(P val | Q[U8 val] val)")));
}


// `count` classes, each with the method `m`. The last one has `last` instead.
static std::string take_program(int count, const std::string& m,
  const std::string& last, const char* use)
{
  std::string classes;
  std::string all;

  for(int i = 0; i < count; i++)
  {
    std::string name = "P" + std::to_string(i);
    classes += "class val " + name + "\n" + ((i == (count - 1)) ? last : m);
    all += ((i == 0) ? "" : " | ") + name;
  }

  return classes + "type All is (" + all + ")\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "class Holder[A: All]\n"
    "  let f: A\n"
    "  new create(f': A) => f = f'\n"
    "  fun g(a: A) =>\n"
    "    @sink(addressof " + use + "[A])\n";
}


TEST_F(AddressofTest, ManyTypesWithOneSignatureForEachTypeArgument)
{
  for(const char* use : {"a.take", "f.take"})
  {
    for(const char* start : {"  fun box ", "  fun @"})
    {
      std::string take = std::string(start) + "take[B: Any val](x: B): None";
      std::string method = take + " => None\n";

      DO(compiles(program(take_program(13, method, method, use))));

      // The specialization has the same signature.
      DO(compiles(program(take_program(13, method,
        take + " iftype B <: P0 => None\n" + method, use))));

      DO(fails(program(take_program(13, method, std::string(start) +
        "take[B: Any val](x: (B | String)): None => None\n", use)),
        OTHER_SIGNATURE("take", "A val", "P12 val")));
    }
  }
}


TEST_F(AddressofTest, TooManyTypesWithSpecializations)
{
  // The guard is false for each type argument, so the specialization never runs
  // and both programs are valid. But 13 types are too many to look at each
  // union.
  std::string wide = "  fun box take[B: Any val](x: B): (None | U8) => None\n";
  std::string specialized =
    "  fun box take[B: Any val](x: B): None iftype B <: String => None\n" +
    wide;

  DO(compiles(program(take_program(3, wide, specialized, "a.take"))));
  DO(fails(program(take_program(13, wide, specialized, "a.take")),
    "can't take the address of 'take' on A val: a union as the type argument "
    "can have a different signature from the function pointer"));
}


TEST_F(AddressofTest, UnionsOfTypesWithACapabilitySet)
{
  // Only the type itself with `ref` is a type argument for the constraint, so
  // each program is valid. But each capability counts as a type.
  auto src = [this](int count, const char* cap)
  {
    std::string classes;
    std::string all;

    for(int i = 0; i < count; i++)
    {
      std::string name = "P" + std::to_string(i);
      classes += "class " + name + " is Of[" + name + "]\n"
        "  fun box get(): (Box[" + name + "] | None) => None\n";
      all += ((i == 0) ? "" : " | ") + name + " " + cap;
    }

    return program(classes +
      "class val Box[X: Any #any]\n"
      "trait Of[X: Any #any]\n"
      "  fun box get(): (Box[X] | None)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive G\n"
      "  fun g[A: (Of[A] " + cap + " & (" + all + "))](a: A) =>\n"
      "    @sink(addressof a.get)\n");
  };

  DO(compiles(src(3, "#read")));
  DO(compiles(src(4, "#read")));

  DO(fails(src(5, "#read"),
    "can't take the address of 'get' on A #read: a union as the type argument "
    "can have a different signature from the function pointer"));
  const char* hint = "a type counts once for each capability it's listed with, "
    "so list each type with one capability";
  EXPECT_TRUE(has_info(hint));

  // One capability doesn't help with 13 types.
  DO(fails(src(13, "ref"),
    "can't take the address of 'get' on A ref: a union as the type argument "
    "can have a different signature from the function pointer"));
  EXPECT_FALSE(has_info(hint));
}


TEST_F(AddressofTest, UnionsOfMoreThanEightTypes)
{
  // No `pack` takes a Box of a union, so the type argument is one type.
  std::string classes;
  std::string all;

  for(int i = 0; i < 9; i++)
  {
    std::string name = "P" + std::to_string(i);
    all += ((i == 0) ? "" : " | ") + name;
    classes += "class val " + name + "\n"
      "  fun box pack(x: Box[" + name + "]) => None\n"
      "  fun box same(): (" + name + " | None) => None\n";
  }

  DO(compiles(program(classes +
    "class val Box[X: Any val]\n"
    "interface val Shape[X: Any val]\n"
    "  fun box pack(x: Box[X])\n"
    "  fun box same(): (X | None)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n"
    "  fun g[A: (Shape[A] & (" + all + "))](a: A) =>\n"
    "    @sink(addressof a.same)\n")));
}


TEST_F(AddressofTest, TypeInTwoAliases)
{
  // The aliases have 7 types each, and 8 together.
  std::string classes;

  for(int i = 0; i < 8; i++)
  {
    std::string name = "P" + std::to_string(i);
    classes += "class val " + name + "\n"
      "  fun box get(): (Box[" + name + "] | None) => None\n"
      "  fun box pack(x: Box[" + name + "]) => None\n";
  }

  DO(compiles(program(classes +
    "class val Box[X: Any val]\n"
    "interface val Get[X: Any val]\n"
    "  fun box get(): (Box[X] | None)\n"
    "  fun box pack(x: Box[X])\n"
    "type First is (P0 | P1 | P2 | P3 | P4 | P5 | P6)\n"
    "type Last is (P1 | P2 | P3 | P4 | P5 | P6 | P7)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n"
    "  fun g[A: (Get[A] & (First | Last))](a: A) =>\n"
    "    @sink(addressof a.get)\n")));
}


TEST_F(AddressofTest, TypesWithACapabilitySetAndOneSignature)
{
  // The signature of each method is the pointer's, whatever the capability is.
  DO(compiles(program(
    "class C1\n"
    "  fun box id[B: Any #any](x: B): None => None\n"
    "class C2\n"
    "  fun box id[B: Any #any](x: B): None => None\n"
    "class C3\n"
    "  fun box id[B: Any #any](x: B): None => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n"
    "  fun g[A: (C1 #read | C2 #read | C3 #read)](a: A) =>\n"
    "    @sink(addressof a.id[A])\n")));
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

  DO(fails(program(std::string(types) +
    "  fun g[A: (Get[A] & (K[C ref] | K[C val]))](a: A) =>\n"
    "    @sink(addressof a.get)\n"),
    OTHER_SIGNATURE("get", "A val", "(K[C ref] val | K[C val] val)")));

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

  DO(fails(program(std::string(types) +
    "  fun g[B: Any val, A: (K[String] & (C2 | G2[B]))](a: A) =>\n"
    "    @sink(addressof a.k)\n"),
    OTHER_SIGNATURE("k", "A val", "G2[B val] val")));
  DO(fails(program(std::string(types) +
    "  fun g[B: Any val, A: (C2 | G2[B])](a: A) =>\n"
    "    iftype A <: K[String] then @sink(addressof a.k) end\n"),
    OTHER_SIGNATURE("k", "A val", "G2[B val] val")));

  // The type parameter is only in the constraint.
  DO(fails(program(std::string(types) +
    "  fun g[B: Any val, A: (K[B] & (C2 | G3))](a: A) =>\n"
    "    @sink(addressof a.k)\n"), OTHER_SIGNATURE("k", "A val", "G3 val")));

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
  DO(fails(generic("B: ((S1 | S2) & Same[B]), A: B", "A",
    "@sink(addressof a.same)", "S1, S1", "S1"),
    OTHER_SIGNATURE("same", "A val", "S2 val")));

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
  DO(fails(program(
    "primitive P[A: Any val]\n"
    "  fun g[M: Any val](): U8 iftype A <: U16 =>\n"
    "    @sink(addressof P[M].g[U8])\n"
    "    1\n"
    "  fun g[M: Any val](): (U8 | None) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"),
    OTHER_RESULT("g")));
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

  const char* bad[] =
  {
    "  fun g[A: Any val](b: B[A] val) => @sink(addressof b.g)\n",
    "  fun g[A: Any val](b: (B2 val | B[A] val)) => @sink(addressof b.g)\n",
    "  fun g[A: Any val, X: B[A] #read](b: X) => @sink(addressof b.g)\n",
  };

  for(const char* use : bad)
  {
    DO(fails(program(std::string(types) + "primitive G\n" + use),
      OTHER_RESULT("g")));
  }

  DO(fails(program(std::string(types) +
    "primitive G\n"
    "  fun g[A: Any val]() => @sink(addressof P.m[A])\n"),
    OTHER_RESULT("m")));

  // The guard is always true for A, but ponyc gives the pointer the result of
  // the default method, as it does for a call.
  DO(fails(program(std::string(types) +
    "primitive G\n"
    "  fun g[A: U8](b: B[A] val) => @sink(addressof b.g)\n"),
    OTHER_RESULT("g")));

  // With U8 itself, the pointer to B's method has the result of the
  // specialization, and the one to P's method has that of the default method.
  DO(compiles(program(std::string(types) +
    "primitive G\n"
    "  fun g(b: B[U8] val) => @sink(addressof b.g)\n")));
  DO(fails(program(std::string(types) +
    "primitive G\n"
    "  fun g() => @sink(addressof P.m[U8])\n"), OTHER_RESULT("m")));

  // The specialization can't run.
  DO(compiles(program(std::string(types) +
    "primitive G\n"
    "  fun g[A: String](b: B[A] val) =>\n"
    "    @sink(addressof b.g, addressof P.m[A])\n")));
}


TEST_F(AddressofTest, SpecializationWithTheSameResultWhereItsGuardHolds)
{
  // A is U8 where the guard holds.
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

  DO(fails(program(
    "class B[A: Any val]\n"
    "  let _a: A\n"
    "  new val create(a: A) => _a = a\n"
    "  fun box g(): A iftype A <: U8 or A <: U16 => _a\n"
    "  fun box g(): (A | None) => None\n"
    "primitive G\n"
    "  fun g[A: Any val](b: B[A] val) => @sink(addressof b.g)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"), OTHER_RESULT("g")));

  const char* rest =
    "  new val create(a: A) => _a = a\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n";
  const char* any =
    "  fun g[A: Any val](b: B[A] val) => @sink(addressof b.g)\n";
  const char* start = "class B[A: Any val]\n  let _a: A\n";

  // Only the second alternative gives another result.
  DO(fails(program(std::string(start) +
    "  fun box g(): U8 iftype A <: U8 or A <: U16 => 1\n"
    "  fun box g(): A => _a\n" + rest + any), OTHER_RESULT("g")));

  // A can't be U8, and with U16 the results are the same.
  DO(compiles(program(std::string(start) +
    "  fun box g(): U16 iftype A <: U8 or A <: U16 => 1\n"
    "  fun box g(): (A | U16) => _a\n" + rest +
    "  fun g[A: (U16 | String)](b: B[A] val) => @sink(addressof b.g)\n")));

  // The specialization's result names A.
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
  DO(fails(program(t + "(U8 | String) => 1\n" + rest), OTHER_RESULT("f")));

  // Y is an M and a String, so only the second alternative can hold, and where
  // it does, the results are the same.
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
  DO(fails(program(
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
    "  new create(env: Env) => None\n"), OTHER_RESULT("f")));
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
