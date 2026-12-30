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
    "class UMember\n" + methods +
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


// The capability of `this` for a member with capability `cap` on a `.` call
// when the receiver is ephemeral (`consumed` is true) or non-ephemeral.
static std::string this_cap(const std::string& cap, bool consumed)
{
  if(cap == "iso")
    return "ref";

  if(cap == "trn")
    return consumed ? "ref" : "box";

  return cap;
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
    "type U is (D %2 | UMember %2)\n"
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
        // A call without a consume can't use an iso in a union with a box.
        bool must_consume =
          ((std::string(first) == "box") && (std::string(second) == "iso")) ||
          ((std::string(second) == "box") && (std::string(first) == "iso"));
        bool has_trn =
          (std::string(first) == "trn") || (std::string(second) == "trn");

        for(bool consumed : {false, true})
        {
          if(consumed && !must_consume && !has_trn)
            continue;

          if(!consumed && must_consume)
            continue;

          std::string a = this_cap(first, consumed);
          std::string b = this_cap(second, consumed);
          std::string expected = (a == b) ? a : "box";

          // In `((HasSt val & HasEcho val) | D trn)`, consuming produces
          // `D trn^ <: (HasSt val & HasEcho val)`, collapsing the union to val.
          if((receiver == receivers[3]) && consumed &&
            (std::string(first) == "val") && (std::string(second) == "trn"))
            expected = "val";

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
}


TEST_F(UnionReceiverTest, MemberWithAnUnknownCapability)
{
  // The capability of a member isn't known when it depends on a type argument,
  // or on `this` in the method around the call. `this` is `box` anyway if
  // another member gives `box`, or if two others give different capabilities.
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
  DO(compiles(typeparam("(A | N trn)", "String box")));
  DO(compiles(typeparam("(N trn | A)", "String box")));
  DO(fails(typeparam("(A | N trn)", "A->String ref"), RESULT));
  DO(compiles(with_classes(types + "primitive P[A: HasMay ref]\n"
    "  fun f(x: (A | N trn)): (Holder[String ref] | None) =>\n"
    "    (consume x).may()\n")));
  DO(compiles(with_classes(types + "primitive P[A: HasMay trn]\n"
    "  fun f(x: (A | N trn)): (Holder[String ref] | None) =>\n"
    "    (consume x).may()\n")));
  DO(compiles(with_classes(types + "primitive P[A: HasMay #read]\n"
    "  fun f(x: (A | N trn)): (Holder[String box] | None) =>\n"
    "    let g = (consume x)~may()\n"
    "    g()\n")));
  DO(fails(with_classes(types + "primitive P[A: HasMay #read]\n"
    "  fun f(x: (A | N trn)): (Holder[A->String ref] | None) =>\n"
    "    let g = (consume x)~may()\n"
    "    g()\n"), RESULT));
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
  DO(compiles(view("(this->M ref | N trn)", "String box")));
  DO(compiles(view("(N trn | this->M ref)", "String box")));
  DO(fails(view("(this->M ref | N trn)", "this->String ref"), RESULT));
  DO(fails(view("(this->M ref | N box)", "this->String ref"), RESULT));
  DO(compiles(view("(this->M ref | N val)", "this->String ref")));
  DO(compiles(view("(U[this->M ref] | M val)", "String box")));
}


TEST_F(UnionReceiverTest, ParameterWithViewpoint)
{
  auto call = [](const char* caps, const char* recv, const char* arg)
  {
    return with_classes("primitive P\n"
      "  fun f(x: " + std::string(caps) + ", s: String " + arg +
      "): U32 => " + recv + ".echo(s)\n");
  };

  DO(compiles(call("(C ref | D val)", "x", "box")));
  DO(compiles(call("(D trn | C ref)", "x", "box")));
  DO(compiles(call("(D trn | C ref)", "x", "ref")));
  DO(compiles(call("(D trn | C ref)", "(consume x)", "ref")));
  DO(fails(call("(D trn | C ref)", "(consume x)", "box"),
    "argument not assignable to parameter"));
}


TEST_F(UnionReceiverTest, MethodConstraintWithViewpoint)
{
  auto call = [](const char* caps, const char* recv, const char* arg,
    const char* typeargs)
  {
    return with_classes("primitive P\n"
      "  fun f(x: " + std::string(caps) + ", h: Holder[String " + arg +
      "]) =>\n"
      "    " + recv + ".con" + typeargs + "(h)\n");
  };

  for(const char* caps : {"(C ref | D val)", "(D val | C ref)",
    "(C ref | D trn)", "(D trn | C ref)"})
  {
    DO(compiles(call(caps, "x", "box", "[Holder[String box]]")));
    DO(compiles(call(caps, "x", "box", "")));
    DO(fails(call(caps, "x", "val", "[Holder[String val]]"),
      CONSTRAINT));
    DO(fails(call(caps, "x", "ref", "[Holder[String ref]]"),
      CONSTRAINT));
  }

  DO(compiles(call("(C val | D val)", "x", "val", "[Holder[String val]]")));
  DO(compiles(call("(C ref | D trn)", "(consume x)", "ref",
    "[Holder[String ref]]")));
  DO(fails(call("(C ref | D trn)", "(consume x)", "box",
    "[Holder[String box]]"), CONSTRAINT));
}


TEST_F(UnionReceiverTest, PartialApplicationOnConsumedUnionWithTrn)
{
  // A partial application captures its receiver in a non-ephemeral field, so
  // `trn^` in a consumed union dispatches `this` as `box` (including default
  // type arguments resolved at `~`).
  std::string before = "primitive P\n"
    "  fun f(x: (C trn | D ref)): Holder[String ";
  std::string after = "] =>\n    let g = (consume x)~st()\n    g()\n";

  DO(compiles(with_classes(before + "box" + after)));
  DO(fails(with_classes(before + "ref" + after), RESULT));

  std::string def_after = "] =>\n    let g = (consume x)~def()\n    g()\n";
  DO(compiles(with_classes(before + "box" + def_after)));
  DO(fails(with_classes(before + "ref" + def_after), RESULT));

  // Omitted default value parameter whose presence depends on `this` (`box`
  // on `~` vs `ref` on `.` via an intersection member's constraint).
  const std::string val_def_common =
    "class val Cell[A]\n"
    "interface I1\n"
    "  fun box opt[T: Cell[this->String ref] val](a: U32 = 0): U32\n"
    "interface I2\n"
    "  fun box opt[T: Any #any](a: U32): U32\n"
    "class D\n"
    "  new ref create() => None\n"
    "  fun box opt[T: Any #any](a: U32 = 0): U32 => a\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n";
  const std::string val_def_box = val_def_common +
    "  fun f(x: ((I1 trn & I2 trn) | D ref)): U32 =>\n"
    "    let g = (consume x)~opt[Cell[String box] val]()\n"
    "    g()\n";
  const std::string val_def_ref = val_def_common +
    "  fun ok(x: ((I1 trn & I2 trn) | D ref)): U32 =>\n"
    "    (consume x).opt[Cell[String ref] val]()\n";
  const std::string val_def_ref_bad = val_def_common +
    "  fun bad(x: ((I1 trn & I2 trn) | D ref)): U32 =>\n"
    "    let g = (consume x)~opt[Cell[String ref] val]()\n"
    "    g()\n";

  DO(compiles(val_def_box));
  DO(compiles(val_def_ref));
  DO(fails(val_def_ref_bad, "not enough arguments"));
}


TEST_F(UnionReceiverTest, OpenTrnMemberMergesUnionThisToBox)
{
  // Unions mixing `this->C trn` or multi-cap `trn` type parameters with
  // another member merge `this` to `box` during type checking so the static
  // result matches runtime dispatch.
  const std::string base =
    "class val Hold[T]\n"
    "  new val create() => None\n"
    "class Origin\n"
    "interface HasNone\n"
    "  fun box st(): None\n"
    "class C is HasNone\n"
    "  new trn create() => None\n"
    "  fun box st(): None => None\n"
    "class D\n"
    "  fun box st(): Hold[this->String ref] => Hold[this->String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(compiles(base +
    "class Outer\n"
    "  fun box f(x: (this->C trn | D ref)): (Hold[String box] | None) =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "class Outer\n"
    "  fun box f(x: (this->C trn | D ref)): (Hold[String ref] | None) =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "class Outer\n"
    "  fun box f(x: (this->C trn | D val)): (Hold[String box] | None) =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "class Outer\n"
    "  fun box f(x: (this->C trn | D val)): (Hold[String val] | None) =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "class Outer\n"
    "  fun box f(x: (this->D ref | this->C trn)): (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "class Outer\n"
    "  fun box f(x: (this->D ref | this->C trn)):\n"
    "    (Hold[this->String ref] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[T: Origin #read](x: (T->D ref | T->C trn)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[T: Origin #read](x: (T->D ref | T->C trn)):\n"
    "    (Hold[T->String ref] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));

  DO(compiles(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)):\n"
    "    (Hold[String ref] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)):\n"
    "    (Hold[String ref] | None)\n"
    "  =>\n"
    "    (consume x).st()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    (consume x).st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone iso)](x: (A | D ref)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone iso)](x: (A | D ref)):\n"
    "    (Hold[String ref] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone val)](x: (A | D val)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone val)](x: (A | D val)):\n"
    "    (Hold[String val] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    let g = (consume x)~st()\n"
    "    g()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)):\n"
    "    (Hold[String ref] | None)\n"
    "  =>\n"
    "    let g = (consume x)~st()\n"
    "    g()\n", RESULT));

  // Consumed and partially applied arrow members inside unions.
  DO(compiles(base +
    "primitive P\n"
    "  fun f[T: Origin ref](x: (T->C trn | D ref)):\n"
    "    (Hold[String ref] | None)\n"
    "  =>\n"
    "    (consume x).st()\n"));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[T: Origin ref](x: (T->C trn | D ref)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    let g = (consume x)~st()\n"
    "    g()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[T: Origin ref](x: (T->C trn | D ref)):\n"
    "    (Hold[String ref] | None)\n"
    "  =>\n"
    "    let g = (consume x)~st()\n"
    "    g()\n", RESULT));

  // Same-origin `trn` arrows downcast to `box` under the same viewpoint and
  // preserve `this->` / `T->` adaptation.
  const std::string c2 =
    "class C2\n"
    "  new trn create() => None\n"
    "  fun box st(): Hold[this->String ref] => Hold[this->String ref]\n";

  DO(compiles(base + c2 +
    "class Outer\n"
    "  fun box f(x: (this->C2 trn | this->D trn)): Hold[this->String box] =>\n"
    "    x.st()\n"
    "  fun box g(x: (this->C2 trn | this->D box)): Hold[this->String box] =>\n"
    "    x.st()\n"));
  DO(fails(base + c2 +
    "class Outer\n"
    "  fun box f(x: (this->C2 trn | this->D trn)): Hold[this->String ref] =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base + c2 +
    "primitive P\n"
    "  fun f[T: Origin #read](x: (T->C2 trn | T->D trn)): Hold[T->String box]\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base + c2 +
    "primitive P\n"
    "  fun f[T: Origin #read](x: (T->C2 trn | T->D trn)): Hold[T->String ref]\n"
    "  =>\n"
    "    x.st()\n", RESULT));

  // Different-origin `box`-adapted arrows must merge `this` to `box`.
  DO(compiles(base + c2 +
    "primitive P\n"
    "  fun f[T: Origin #read, U: Origin #read](x: (T->C2 trn | U->D trn)):\n"
    "    Hold[String box]\n"
    "  =>\n"
    "    x.st()\n"
    "  fun g[T: Origin #read, U: Origin #read](x: (T->C2 trn | U->D box)):\n"
    "    Hold[String box]\n"
    "  =>\n"
    "    x.st()\n"
    "  fun h[T: Origin #read, U: Origin #read](x: (T->C2 trn | T->U->D trn)):\n"
    "    Hold[String box]\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base + c2 +
    "primitive P\n"
    "  fun f[T: Origin #read, U: Origin #read](x: (T->C2 trn | U->D trn)):\n"
    "    (Hold[T->String box] | Hold[U->String box])\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(fails(base + c2 +
    "primitive P\n"
    "  fun g[T: Origin #read, U: Origin #read](x: (T->C2 trn | U->D box)):\n"
    "    (Hold[T->String box] | Hold[U->String box])\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(fails(base + c2 +
    "primitive P\n"
    "  fun h[T: Origin #read, U: Origin #read](x: (T->C2 trn | T->U->D trn)):\n"
    "    (Hold[T->String box] | Hold[T->U->String box])\n"
    "  =>\n"
    "    x.st()\n", RESULT));

  // Same-origin `ref`-downcast arrows preserve `this->` / `T->` adaptation,
  // and repeated alias occurrences behave identically to their expansion.
  DO(compiles(base + c2 +
    "interface Src[A: #any*]\n"
    "  fun box get(): A\n"
    "type IsoC[T: (Origin #any & (Origin ref | Origin val))] is T->C2 iso\n"
    "type AliasBox is C2 box\n"
    "class Outer\n"
    "  fun box f(s: Src[(this->C2 trn^ | this->D ref)] box):\n"
    "    Hold[this->String ref]\n"
    "  =>\n"
    "    s.get().st()\n"
    "primitive P\n"
    "  fun f[T: (Origin #any & (Origin ref | Origin val))](\n"
    "    x: (T->C2 iso | T->D ref)): Hold[T->String ref]\n"
    "  =>\n"
    "    x.st()\n"
    "  fun g[T: (Origin #any & (Origin ref | Origin val))](\n"
    "    x: (IsoC[T] | IsoC[T])): Hold[T->String ref]\n"
    "  =>\n"
    "    x.st()\n"
    "  fun h[T: (Origin #any & (Origin ref | Origin val))](\n"
    "    x: (T->C2 iso | T->C2 iso)): Hold[T->String ref]\n"
    "  =>\n"
    "    x.st()\n"
    "  fun alias_l[T: Origin #read](x: (T->AliasBox | T->D trn)):\n"
    "    Hold[T->String box]\n"
    "  =>\n"
    "    x.st()\n"
    "  fun alias_r[T: Origin #read](x: (T->D trn | T->AliasBox)):\n"
    "    Hold[T->String box]\n"
    "  =>\n"
    "    x.st()\n"));
}


TEST_F(UnionReceiverTest, OpenIntersectionInUnion)
{
  const std::string forms[] =
  {
    "((this->HasSt trn & this->HasEcho trn) | D ref)",
    "(D ref | (this->HasSt trn & this->HasEcho trn))"
  };

  for(const std::string& type : forms)
  {
    DO(compiles(with_classes("class Outer\n"
      "  fun box f(x: " + type + "): Holder[String box] => x.st()\n")));
    DO(fails(with_classes("class Outer\n"
      "  fun box f(x: " + type + "): Holder[String ref] => x.st()\n"),
      RESULT));
  }

  // Open intersections in a union (including concrete-then-open members)
  // dispatch non-ephemeral `trn` as `box` and consumed `trn^` as `ref`.
  DO(compiles(with_classes(
    "class Origin\n"
    "interface Marker\n"
    "primitive P\n"
    "  fun f[T: Origin #read](x: ((T->HasSt trn & T->Marker trn) | D ref)):\n"
    "    Holder[String box]\n"
    "  =>\n"
    "    x.st()\n"
    "  fun g[T: Origin ref](x: ((Marker trn & T->HasSt trn) | D ref)):\n"
    "    Holder[String ref]\n"
    "  =>\n"
    "    (consume x).st()\n"
    "  fun h[T: Origin ref](x: ((Marker trn & T->HasSt trn) | D ref)):\n"
    "    Holder[String box]\n"
    "  =>\n"
    "    x.st()\n")));
  DO(fails(with_classes(
    "class Origin\n"
    "interface Marker\n"
    "primitive P\n"
    "  fun f[T: Origin #read](x: ((T->HasSt trn & T->Marker trn) | D ref)):\n"
    "    Holder[String ref]\n"
    "  =>\n"
    "    x.st()\n"), RESULT));
  DO(fails(with_classes(
    "class Origin\n"
    "interface Marker\n"
    "primitive P\n"
    "  fun h[T: Origin ref](x: ((Marker trn & T->HasSt trn) | D ref)):\n"
    "    Holder[String ref]\n"
    "  =>\n"
    "    x.st()\n"), RESULT));

  // Repeated type alias, nested intersection, and type parameter narrowing
  // inside an open intersection in a union.
  const std::string member_common =
    "class Origin\n"
    "interface Marker\n"
    "interface Marker2\n"
    "type TSt[T: Origin #read] is T->HasSt trn\n"
    "type TMarker[T: Origin #read] is T->Marker trn\n"
    "type InnerI[T: Origin #read] is (T->HasSt trn & T->Marker trn)\n";

  DO(compiles(with_classes(member_common +
    "primitive P\n"
    "  fun alias_rep[T: Origin #read](\n"
    "    x: ((TSt[T] & TSt[T] & TMarker[T]) | D ref)): Holder[String box]\n"
    "  =>\n"
    "    x.st()\n"
    "  fun nested_i[T: Origin #read](\n"
    "    x: ((InnerI[T] & T->Marker2 trn) | D ref)): Holder[String box]\n"
    "  =>\n"
    "    x.st()\n"
    "  fun tp_trn[A: (HasSt trn | HasSt ref)](x: (A | D ref)):\n"
    "    Holder[String box]\n"
    "  =>\n"
    "    iftype A <: Marker #any then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String box]\n"
    "    end\n"
    "  fun narrow_val[A: HasSt #read](x: (A | D val)): Holder[String val] =>\n"
    "    iftype A <: Marker val then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String val]\n"
    "    end\n"
    "  fun narrow_ref[A: HasSt #read](x: (A | D ref)): Holder[String ref] =>\n"
    "    iftype A <: Marker ref then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String ref]\n"
    "    end\n"
    "  fun narrow_tag[A: (HasSt trn | HasSt ref)](x: (A | D ref)):\n"
    "    Holder[String box]\n"
    "  =>\n"
    "    iftype A <: Marker tag then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String box]\n"
    "    end\n"
    "  fun narrow_union[A: HasSt #read](x: (A | D val)):\n"
    "    Holder[String val]\n"
    "  =>\n"
    "    iftype A <: (Marker val | Marker2 val) then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String val]\n"
    "    end\n")));

  DO(fails(with_classes(member_common +
    "primitive P\n"
    "  fun alias_rep[T: Origin #read](\n"
    "    x: ((TSt[T] & TSt[T] & TMarker[T]) | D ref)): Holder[String ref]\n"
    "  =>\n"
    "    x.st()\n"), RESULT));

  DO(fails(with_classes(member_common +
    "primitive P\n"
    "  fun nested_i[T: Origin #read](\n"
    "    x: ((InnerI[T] & T->Marker2 trn) | D ref)): Holder[String ref]\n"
    "  =>\n"
    "    x.st()\n"), RESULT));

  DO(fails(with_classes(member_common +
    "primitive P\n"
    "  fun tp_trn[A: (HasSt trn | HasSt ref)](x: (A | D ref)):\n"
    "    Holder[String ref]\n"
    "  =>\n"
    "    iftype A <: Marker #any then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String ref]\n"
    "    end\n"), RESULT));

  DO(fails(with_classes(member_common +
    "primitive P\n"
    "  fun narrow_val[A: HasSt #read](x: (A | D val)): Holder[String box] =>\n"
    "    iftype A <: Marker val then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String box]\n"
    "    end\n"), RESULT));

  DO(fails(with_classes(member_common +
    "primitive P\n"
    "  fun narrow_ref[A: HasSt #read](x: (A | D ref)): Holder[String box] =>\n"
    "    iftype A <: Marker ref then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String box]\n"
    "    end\n"), RESULT));

  DO(fails(with_classes(member_common +
    "primitive P\n"
    "  fun narrow_tag[A: (HasSt trn | HasSt ref)](x: (A | D ref)):\n"
    "    Holder[String ref]\n"
    "  =>\n"
    "    iftype A <: Marker tag then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String ref]\n"
    "    end\n"), RESULT));

  DO(fails(with_classes(member_common +
    "primitive P\n"
    "  fun narrow_union[A: HasSt #read](x: (A | D val)):\n"
    "    Holder[String box]\n"
    "  =>\n"
    "    iftype A <: (Marker val | Marker2 val) then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String box]\n"
    "    end\n"), RESULT));
}


TEST_F(UnionReceiverTest, MatchEqWithTrn)
{
  const std::string common =
    "class EqC\n"
    "  fun box eq(that: Holder[this->String ref]): Bool => true\n"
    "class EqD\n"
    "  fun box eq(that: Holder[this->String ref]): Bool => true\n"
    "class EqDefC\n"
    "  fun box eq(that: Holder[this->String ref], extra: U32 = 0): Bool =>\n"
    "    true\n"
    "class EqDefD\n"
    "  fun box eq(that: Holder[this->String ref], extra: U32 = 0): Bool =>\n"
    "    true\n"
    "class EqExtraC\n"
    "  fun box eq(that: Holder[this->String ref], extra: U32): Bool => true\n";

  DO(compiles(with_classes(common +
    "primitive P\n"
    "  fun f(x: (EqC trn | EqD ref), h: Holder[String box]) =>\n"
    "    match h | x => None end\n"
    "  fun g(x: (EqC trn | EqD ref), h: Holder[String ref]) =>\n"
    "    match h | (consume x) => None end\n"
    "  fun def_box(x: (EqDefC trn | EqDefD ref), h: Holder[String box]) =>\n"
    "    match h | x => None end\n"
    "  fun def_ref(x: (EqDefC trn | EqDefD ref), h: Holder[String ref]) =>\n"
    "    match h | (consume x) => None end\n")));

  DO(fails(with_classes(common +
    "primitive P\n"
    "  fun f(x: (EqC trn | EqD ref), h: Holder[String ref]) =>\n"
    "    match h | x => None end\n"),
    "this pattern can never match"));

  DO(fails(with_classes(common +
    "primitive P\n"
    "  fun g(x: (EqC trn | EqD ref), h: Holder[String box]) =>\n"
    "    match h | (consume x) => None end\n"),
    "this pattern can never match"));

  DO(fails(with_classes(common +
    "primitive P\n"
    "  fun def_bad(x: (EqDefC trn | EqDefD ref), h: Holder[String ref]) =>\n"
    "    match h | x => None end\n"),
    "this pattern can never match"));

  DO(fails(with_classes(common +
    "primitive P\n"
    "  fun extra_bad(x: (EqExtraC trn | EqDefD ref),\n"
    "    h: Holder[String box])\n"
    "  =>\n"
    "    match h | x => None end\n"),
    "eq must take a single argument when pattern matching"));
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
  for(const char* second : {"val", "box", "trn"})
  {
    std::string src =
      "use @sink[None](self: Any tag, ...)\n"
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

// A call can treat an iso or trn receiver as a ref if the arguments and the
// result are safe. If the receiver's type is a type parameter, the call has to
// be valid for each capability that the constraint allows.
TEST_F(UnionReceiverTest, TypeParameterThatCanBeIsolated)
{
  const char* unsafe = "this would be possible if the arguments and return "
    "value were all sendable";

  // `error` is NULL if the call is valid.
  const struct { const char* constraint; const char* call;
    const char* error; } calls[] =
  {
    {"(C trn | C ref)", "x.inc()", NULL},
    {"(C ref | C trn)", "x.inc()", NULL},
    {"(C iso | C ref)", "x.inc()", NULL},
    {"(C iso | C trn)", "x.inc()", NULL},
    {"(C iso | C trn | C ref)", "x.inc()", NULL},
    {"(C trn | C ref)", "x.take(recover C2 end)", NULL},
    {"(C trn | C ref)", "x.get()", NULL},
    {"(C trn | C ref)", "x.>inc().>inc()", NULL},
    {"C #any", "iftype A <: (C trn | C ref) then x.inc() end", NULL},

    // An iso or trn can be a ref for the call, and each of the others is a
    // subtype of box.
    {"(C iso | C val)", "x.size()", NULL},
    {"(C iso | C box)", "x.size()", NULL},
    {"(C iso | C box)", "x.look(recover C2 end)", NULL},
    {"(C iso | C trn | C box)", "x.look(recover C2 end)", NULL},
    {"(C iso | C box)", "v.look(recover C2 end)", NULL},

    // A box can come out of a trn, but not out of an iso.
    {"(C trn | C ref)", "let y: C2 box = x.getb()", NULL},
    {"(C iso | C trn)", "let y: C2 box = x.getb()", unsafe},

    // The constraint's set is #any*, and x is an A #any. The result of g() is
    // an A #any*.
    {"C #any*", "iftype A <: (C trn | C ref) then x.inc() end", NULL},
    {"C #any*", "iftype A <: (C trn | C ref) then x.keep(r) end", unsafe},
    {"C #any*", "iftype A <: (C iso | C iso^ | C box) then g().size() end",
      NULL},

    // A capability that can't call the method.
    {"(C trn | C val)", "x.inc()", "when the type argument is val"},
    {"(C trn | C box)", "x.inc()", "when the type argument is box"},
    {"(C iso | C tag)", "x.inc()", "when the type argument is tag"},
    {"C #send", "x.inc()", "when the type argument is val"},
    {"C #any", "x.inc()", "when the type argument is val"},
    {"(C iso | C tag)", "x.size()", "when the type argument is tag"},
    {"C #send", "x.size()", "when the type argument is tag"},

    // A ref can't go into an iso or trn or come out of one, and a box can't
    // come out of an iso.
    {"(C trn | C ref)", "x.keep(r)", unsafe},
    {"(C iso | C ref)", "x.keep(r)", unsafe},
    {"(C trn | C ref)", "let y: C2 ref = x.get()", unsafe},
    {"(C iso | C ref)", "let y: C2 ref = x.get()", unsafe},
    {"(C iso | C box)", "x.look(r)", unsafe},
    {"(C iso | C box)", "v.look(r)", unsafe},
    {"(C iso | C val)", "let y: C2 box = x.see()", unsafe}
  };

  for(const auto& c : calls)
  {
    std::string src =
      "class C2\n"
      "class C\n"
      "  var n: U32 = 0\n"
      "  var o: C2 ref = C2\n"
      "  fun ref inc() => n = 1\n"
      "  fun ref take(x: C2 val) => None\n"
      "  fun ref keep(x: C2 ref) => o = x\n"
      "  fun ref get(): C2 ref => o\n"
      "  fun ref getb(): C2 box => o\n"
      "  fun box see(): C2 box => o\n"
      "  fun box look(x: C2 box): U32 => n\n"
      "  fun box size(): U32 => n\n"
      "primitive P[A: " + std::string(c.constraint) + "]\n"
      "  fun g(): A => g()\n"
      "  fun f(x: A, v: ref->A, r: C2 ref) =>\n"
      "    " + c.call + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      DO(test_expected_error_with_frame(src.c_str(), "expr",
        "receiver type is not a subtype of target type", c.error));
    }
  }
}

// An argument or a result with a type parameter as its type has to be safe for
// each capability that the constraint allows, and for no others.
TEST_F(UnionReceiverTest, TypeParameterMovesIntoOrOutOfIsolated)
{
  const char* call = "receiver type is not a subtype of target type";
  const char* write = "not safe to write right side to left side";

  // `error` is NULL if the move is valid.
  const struct { const char* constraint; const char* receiver;
    const char* body; const char* error; } moves[] =
  {
    {"(C2 trn | C2 val)", "trn", "g.take(consume a)", NULL},
    {"(C2 iso | C2 trn)", "trn", "g.take(consume a)", NULL},
    {"(C2 trn | C2 val)", "trn", "g.n = consume a", NULL},
    {"(C2 val | C2 box)", "trn", "let y: B = g.get()", NULL},
    {"(C2 iso | C2 box)", "trn", "let y: B = g.get()", NULL},

    {"(C2 trn | C2 ref)", "trn", "g.take(consume a)", call},
    {"(C2 val | C2 box)", "trn", "g.take(consume a)", call},
    {"(C2 trn | C2 val)", "iso", "g.take(consume a)", call},
    {"(C2 trn | C2 ref)", "trn", "g.n = consume a", write},
    {"(C2 trn | C2 val)", "trn", "let y: B = g.get()", call},
    {"(C2 val | C2 box)", "iso", "let y: B = g.get()", call}
  };

  for(const auto& m : moves)
  {
    std::string src =
      "class C2\n"
      "class G[X]\n"
      "  var n: X\n"
      "  new create(n': X) => n = consume n'\n"
      "  fun ref take(x: X) => n = consume x\n"
      "  fun ref get(): X^ => get()\n"
      "primitive P[B: " + std::string(m.constraint) + "]\n"
      "  fun f(g: G[B] " + m.receiver + ", a: B) =>\n"
      "    " + m.body + "\n"
      "    None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(m.error == NULL)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERRORS_1(src.c_str(), m.error);
  }
}


// A call on a type parameter with a union in its constraint. The method of each
// member of the union has to accept a receiver of that member's type.
TEST_F(UnionReceiverTest, TypeParameterWithACapabilityForEachMember)
{
  const char* classes =
    "class S\n"
    "interface NeedsRef\n"
    "  fun ref m(): U32\n"
    "class C\n"
    "  let s: S = S\n"
    "  fun ref m(): U32 => 0\n"
    "  fun ref take(x: S): U32 => 0\n"
    "  fun ref get(): S => s\n"
    "  fun tag any(): U32 => 0\n"
    "  fun iso isolated(): U32 => 0\n"
    "  fun trn unique(): U32 => 0\n"
    "class D\n"
    "  let s: S = S\n"
    "  fun box m(): U32 => 0\n"
    "  fun box take(x: S): U32 => 0\n"
    "  fun box get(): this->S => s\n"
    "  fun box any(): U32 => 0\n"
    "  fun box isolated(): U32 => 0\n"
    "  fun box unique(): U32 => 0\n"
    "class F\n"
    "  fun ref m(): U32 => 0\n"
    "class E\n"
    "interface Open\n"
    "type CD is (C ref | D val)\n";

  const char* call = "receiver type is not a subtype of target type";

  const struct { const char* params; const char* type; const char* body;
    const char* error; } calls[] =
  {
    {"A: (C ref | D val)", "A", "x.m()", NULL},
    {"A: (D val | C ref)", "A", "x.m()", NULL},
    {"A: (C ref | D box)", "A", "x.m()", NULL},
    {"A: (C ref | D #read)", "A", "x.m()", NULL},
    {"A: CD", "A", "x.m()", NULL},
    {"A: (NeedsRef ref | D val)", "A", "x.m()", NULL},
    {"A: (C box | D val)", "A", "x.m()", call},
    {"A: (C ref | D tag)", "A", "x.m()", call},
    {"A: (C ref | D #any)", "A", "x.m()", call},
    {"A: (C #read | D val)", "A", "x.m()", call},

    // The kinds of call.
    {"A: (C ref | D val)", "A", "x.>m(); U32(0)", NULL},
    {"A: (C ref | D val)", "A", "let f' = x~m(); f'()", NULL},
    {"A: (C ref | D val)", "A", "x.take(S)", NULL},
    {"A: (C ref | D val)", "A", "x.get(); U32(0)", NULL},
    {"A: (C tag | D val)", "A", "x.any()", NULL},
    {"A: (C tag | D tag)", "A", "x.any()", call},

    // The recovery of an iso is checked for the member that needs it.
    {"A: (C iso | D val)", "A", "x.m()", NULL},
    {"A: (C trn | D val)", "A", "x.m()", NULL},
    {"A: (C iso | D val)", "A", "let y = x.get(); U32(0)", call},

    // Other ways to get to the union.
    {"A: (C ref | D val)", "A!", "x.m()", NULL},
    {"A: (C ref | D val)", "ref->A", "x.m()", NULL},
    {"A: (C ref | D val)", "box->A", "x.m()", call},
    {"A: (C ref | D val)", "val->A", "x.m()", call},
    {"A: (C tag | D val)", "box->A", "x.any()", NULL},
    {"A: (C ref | D val), B: A", "B", "x.m()", NULL},
    {"A: C ref, B: (A | D val)", "B", "x.m()", NULL},
    {"A: (C ref | D val)", "(A | D box)", "x.m()", NULL},
    {"A: (C ref | D val)", "(A | C val)", "x.m()", call},

    // An alias isn't isolated, so it can't be the receiver of a `fun iso` or a
    // `fun trn`.
    {"A: C iso, B: (A | D ref)", "B", "(consume x).isolated()", NULL},
    {"A: C trn, B: (A | D ref)", "B", "(consume x).unique()", NULL},
    {"A: C iso, B: (A | D ref)", "B", "let y = x; y.isolated()", call},
    {"A: C iso, B: (A | D ref)", "ref->B", "let y = x; y.isolated()", call},
    {"A: C iso, B: (A | D ref)", "ref->B", "let y = x; y.unique()", call},
    {"A: C trn, B: (A | D ref)", "ref->B", "let y = x; y.isolated()", call},
    {"A: C trn, B: (A | D ref)", "ref->B", "let y = x; y.unique()", call},
    {"A: C trn, B: (A | D ref)", "ref->B", "let y = x; y.any()", NULL},
    {"A: C trn, B: (A | D ref), E1: B", "ref->E1", "let y = x; y.unique()",
      call},

    // Only the members of an intersection that have the method count.
    {"A: ((C ref | D val) & Any #any)", "A", "x.m()", NULL},
    {"A: (Any #any & (C ref | D val))", "A", "x.m()", NULL},
    {"A: ((C val | D val) & Any #any)", "A", "x.m()", call},
    {"A: ((C ref | D val) & (Open ref | Open val))", "A", "x.m()", NULL},
    {"A: ((C box | D val) & (Open box | Open val))", "A", "x.m()", call},
    {"A: (((C ref | D val) & (Open ref | Open val)) | D val)", "A", "x.m()",
      NULL},

    // A member of the union that the rest of the constraint rules out doesn't
    // count.
    {"A: ((C ref | D val) & (C ref | E ref))", "A", "x.m()", NULL},
    {"A: ((F box | C ref) & (C ref | D val))", "A", "x.m()", NULL},
    {"A: ((C ref | D val) & (C box | D val))", "A", "x.m()", NULL},
    {"A: Any #any", "A",
      "iftype A <: (C ref | D val) then x.m() else 0 end", NULL},
    {"A: (C ref | D val | E ref)", "A",
      "iftype A <: (C ref | D val) then x.m() else 0 end", NULL},
    {"A: (C ref | D val | F box)", "A",
      "iftype A <: (C ref | D val) then x.m() else 0 end", NULL},
    {"A: (C ref | D val | NeedsRef box)", "A",
      "iftype A <: (C ref | D val) then x.m() else 0 end", NULL},
    {"A: (C ref | D val | NeedsRef box)", "A",
      "iftype A <: (D val | NeedsRef box) then x.m() else 0 end", call},

    // Open has no m, so the condition decides.
    {"A: (Open val | C #read | D #read)", "A",
      "iftype A <: (C ref | D box) then x.m() else 0 end", NULL},
    {"A: (C #read | D #read | Open val)", "A",
      "iftype A <: (C ref | D box) then x.m() else 0 end", NULL}
  };

  for(const auto& c : calls)
  {
    std::string src = std::string(classes) +
      "primitive P[" + c.params + "]\n"
      "  fun f(x: " + c.type + "): U32 =>\n"
      "    " + c.body + "\n";

    if(c.error == NULL)
      compiles(src);
    else
      fails(src, c.error);
  }

  // A field has the capability that the receiver of the method gives it.
  const struct { const char* params; const char* cap; const char* method;
    const char* error; } fields[] =
  {
    {"A: (C ref | D val)", "ref", "m", NULL},
    {"A: (C iso | D val)", "ref", "m", NULL},
    {"A: (C tag | D ref)", "box", "any", NULL},
    {"A: (C ref | D val)", "box", "m", call},
    {"A: (C iso | D val)", "box", "m", call}
  };

  for(const auto& f : fields)
  {
    std::string src = std::string(classes) +
      "class H[" + f.params + "]\n"
      "  let x: A\n"
      "  new create(x': A) => x = consume x'\n"
      "  fun " + f.cap + " f(): U32 => x." + f.method + "()\n";

    if(f.error == NULL)
      compiles(src);
    else
      fails(src, f.error);
  }
}


// An `iftype` can leave some of the capabilities in a set. The method has to
// accept a receiver with each one that is left.
TEST_F(UnionReceiverTest, TypeParameterWithSomeCapabilitiesOfASet)
{
  const char* type = "receiver type is not a subtype of target type";

  auto src = [](const char* params, const char* subject, const char* condition,
    const char* method)
  {
    return std::string(
      "class C\n"
      "  fun b(): U32 => 1\n"
      "  fun ref r(): U32 => 1\n"
      "  fun val v(): U32 => 1\n"
      "  fun iso i(): U32 => 1\n"
      "class D\n"
      "  fun b(): U32 => 1\n"
      "  fun ref r(): U32 => 1\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive P[") + params + "]\n"
      "  fun g(): " + subject + " => g()\n"
      "  fun f() => iftype " + subject + " <: " + condition + " then g()." +
      method + "() end\n";
  };

  const struct { const char* condition; const char* method;
    const char* error; } cases[] =
  {
    {"(C iso^ | C box)", "b", NULL},
    {"(C iso^ | C ref)", "r", NULL},
    {"(C iso^ | C val)", "v", NULL},
    {"(C trn^ | C ref)", "r", NULL},
    {"(C trn^ | C val)", "v", NULL},
    {"(C iso^ | C box)", "r", type},
    {"(C iso^ | C box)", "v", type},
    {"(C iso^ | C ref)", "v", type},
    {"(C iso^ | C val)", "r", type},
    {"(C iso^ | C box)", "i", type},
    {"(C iso^ | C tag)", "b", type}
  };

  for(const auto& c : cases)
  {
    // The capabilities of B count, not the ones of the A in its constraint.
    std::string srcs[] =
    {
      src("A: C #any*", "A", c.condition, c.method),
      src("A: C #any*, B: A", "B", c.condition, c.method)
    };

    for(const std::string& s : srcs)
    {
      if(c.error == NULL)
        compiles(s);
      else
        fails(s, c.error);
    }
  }

  const char* two = "A: (C #any* | D #any*)";
  DO(compiles(src(two, "A", "(C iso^ | D box)", "b")));
  DO(compiles(src(two, "A", "(C iso^ | D ref)", "r")));
  DO(fails(src(two, "A", "(C iso^ | D box)", "r"), type));

  // `y` is an A!, so it can be a box.
  DO(fails("class C\n"
    "  fun val v(): U32 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P[A: C #any*]\n"
    "  fun g(): A => g()\n"
    "  fun f() =>\n"
    "    iftype A <: (C trn^ | C val) then let y = g(); y.v() end\n", type));

  // Without the `iftype`, each capability is left.
  DO(fails(src("A: C #any*", "A", "C #any*", "b"), type));
}
