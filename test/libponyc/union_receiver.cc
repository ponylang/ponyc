#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/codegen.h>
#include <expr/call.h>
#include <type/alias.h>
#include <type/cap.h>
#include <type/guard.h>
#include <type/lookup.h>
#include <type/typeparam.h>
#include <type/viewpoint.h>

#include <llvm-c/Core.h>

#include <string>
#include <vector>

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

  void fails_twice(const std::string& src, const char* error)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {error, error, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }

  // The number of details of the first error that start with `start`.
  size_t details(const std::string& start)
  {
    size_t count = 0;

    for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
      e = e->frame)
    {
      if(strncmp(e->msg, start.c_str(), start.size()) == 0)
        count++;
    }

    return count;
  }

  // The details have to contain `needs`, and name no other member.
  void names_member(const std::string& src, const char* error,
    const std::string& needs, const std::string& why)
  {
    DO(fails(src, error));
    SCOPED_TRACE(src);
    EXPECT_TRUE(has_info(needs.c_str()));
    EXPECT_EQ((size_t)1, details("this method needs "));
    EXPECT_EQ((size_t)1, details(why));
    EXPECT_EQ((size_t)0, details("target type: "));
    EXPECT_EQ((size_t)0, details("not every element of "));
  }

  void names_no_member(const std::string& src, const char* error,
    const char* why)
  {
    DO(fails(src, error));
    SCOPED_TRACE(src);
    EXPECT_EQ((size_t)0, details("this method needs "));
    EXPECT_EQ((size_t)1, details(why)) << why;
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
  // When an open member can have a different capability than a known member
  // (such as `A: #read` with `N ref` when `A` is `val`), runtime dispatch
  // merges `this` to `box` on those instantiations, so invariant
  // `A->String ref` is rejected.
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
  DO(fails(typeparam("(A | N ref)", "A->String ref"), RESULT));
  DO(fails(typeparam("(N ref | A)", "A->String ref"), RESULT));
  DO(fails(typeparam("(A | N ref)", "String box"), RESULT));
  DO(compiles(with_classes(types + "primitive P[A: HasMay #read]\n"
    "  fun f(x: (A | N ref)): Any val =>\n"
    "    x.may()\n")));
  DO(compiles(with_classes(types + "primitive P[A: HasMay ref]\n"
    "  fun f(x: (A | N ref)): (Holder[String ref] | None) =>\n"
    "    x.may()\n")));

  // The alias has a member that isn't known, and a `ref`. Together with a `val`
  // outside it, that makes `box`.
  DO(compiles(typeparam("(U[A] | M val)", "String box")));
  DO(compiles(typeparam("(M val | U[A])", "String box")));
  DO(compiles(typeparam("(M val | V[A])", "String box")));
  DO(fails(typeparam("(U[A] | N val)", "A->String ref"), RESULT));
  DO(fails(typeparam("(U[A] | N ref)", "A->String ref"), RESULT));
  DO(compiles(with_classes(types + "primitive P[A: HasMay #read]\n"
    "  fun f(x: (U[A] | N ref)): Any val =>\n"
    "    x.may()\n")));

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
  DO(fails(view("(this->M ref | N val)", "this->String ref"), RESULT));
  DO(compiles(with_classes(types + "class W\n"
    "  new create() => None\n"
    "  fun box f(x: (this->M ref | N val)): Any val =>\n"
    "    x.may()\n")));
  // In a primitive too, `(this->M ref | N val)` uses `val` or `box`, and
  // `(this->M ref | N ref)` uses `ref` or `box`.
  DO(fails(with_classes(types + "primitive W\n"
    "  fun box f(x: (this->M ref | N val)): (Holder[String val] | None) =>\n"
    "    x.may()\n"), RESULT));
  DO(fails(with_classes(types + "primitive W\n"
    "  fun box f(x: (this->M ref | N ref)): (Holder[String box] | None) =>\n"
    "    x.may()\n"), RESULT));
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
  // In unions that mix `this->C trn` or multi-cap `trn` type parameters with
  // another member, `this` is `box` unless every member is `val`, so the
  // static result matches runtime dispatch.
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
  // When Outer is `val`, `this->C trn` is `C val`, so `(C val | D val)`
  // dispatches `this` as `val` rather than `box`.
  DO(fails(base +
    "class Outer\n"
    "  fun box f(x: (this->C trn | D val)): (Hold[String box] | None) =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "class Outer\n"
    "  fun box f(x: (this->C trn | D val)): (Hold[this->String box] | None)\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "class Outer\n"
    "  fun box f(x: (this->C trn | D val)): (Hold[String val] | None) =>\n"
    "    x.st()\n", RESULT));
  DO(fails(base +
    "class Outer\n"
    "  fun box f(x: (this->D ref | this->C trn)): (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "class Outer\n"
    "  fun box f(x: (this->D ref | this->C trn)):\n"
    "    (Hold[this->String box] | None)\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "class Outer\n"
    "  fun box f(x: (this->D ref | this->C trn)):\n"
    "    (Hold[this->String ref] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(fails(base +
    "primitive P\n"
    "  fun f[T: Origin #read](x: (T->D ref | T->C trn)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[T: Origin #read](x: (T->D ref | T->C trn)):\n"
    "    (Hold[T->String box] | None)\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[T: Origin #read](x: (T->D ref | T->C trn)):\n"
    "    (Hold[T->String ref] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));

  // When `A` is `HasNone ref`, `(A | D ref)` dispatches `this` as `ref`.
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)): Any val =>\n"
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
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone iso)](x: (A | D ref)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone iso)](x: (A | D ref)): Any val =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone iso)](x: (A | D ref)):\n"
    "    (Hold[String ref] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone val)](x: (A | D val)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone val)](x: (A | D val)): Any val =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone val)](x: (A | D val)):\n"
    "    (Hold[String val] | None)\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(fails(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)):\n"
    "    (Hold[String box] | None)\n"
    "  =>\n"
    "    let g = (consume x)~st()\n"
    "    g()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[A: (HasNone trn | HasNone ref)](x: (A | D ref)): Any val =>\n"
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

  // Different-origin `box`-adapted arrows dispatch `this` as `val` when both
  // origins are `val`, and as `box` otherwise.
  DO(compiles(base + c2 +
    "primitive P\n"
    "  fun f[T: Origin #read, U: Origin #read](x: (T->C2 trn | U->D trn)):\n"
    "    Any val\n"
    "  =>\n"
    "    x.st()\n"
    "  fun g[T: Origin #read, U: Origin #read](x: (T->C2 trn | U->D box)):\n"
    "    Any val\n"
    "  =>\n"
    "    x.st()\n"
    "  fun h[T: Origin #read, U: Origin #read](x: (T->C2 trn | T->U->D trn)):\n"
    "    Any val\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base + c2 +
    "primitive P\n"
    "  fun f[T: Origin #read, U: Origin #read](x: (T->C2 trn | U->D trn)):\n"
    "    Hold[String box]\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(fails(base + c2 +
    "primitive P\n"
    "  fun g[T: Origin #read, U: Origin #read](x: (T->C2 trn | U->D box)):\n"
    "    Hold[String box]\n"
    "  =>\n"
    "    x.st()\n", RESULT));
  DO(fails(base + c2 +
    "primitive P\n"
    "  fun h[T: Origin #read, U: Origin #read](x: (T->C2 trn | T->U->D trn)):\n"
    "    Hold[String box]\n"
    "  =>\n"
    "    x.st()\n", RESULT));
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
  // `(T->C2 trn | T->U->D trn)` has `T` on both arms: when `T = val`, both
  // arms are `val`; when `T = ref`/`box`, `T->C2 trn` is `trn`/`box`, so the
  // union dispatches `this` as `box` — identical to `T->String box` for every
  // instantiation of `(T, U)`.
  DO(compiles(base + c2 +
    "primitive P\n"
    "  fun h[T: Origin #read, U: Origin #read](x: (T->C2 trn | T->U->D trn)):\n"
    "    Hold[T->String box]\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base + c2 +
    "primitive P\n"
    "  fun h[T: Origin #read, U: Origin #read](x: (T->C2 trn | T->U->D trn)):\n"
    "    Hold[T->U->String box]\n"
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
    "  fun tp_trn[A: (HasSt trn | HasSt ref)](x: (A | D ref)): Any val =>\n"
    "    iftype A <: Marker #any then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String box]\n"
    "    end\n"
    "  fun tp_trn_val[A: (HasSt trn | HasSt ref)](x: (A | D val)):\n"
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
    "  fun narrow_tag[A: (HasSt trn | HasSt ref)](x: (A | D ref)): Any val =>\n"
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
    "  fun tp_trn[A: (HasSt trn | HasSt ref)](x: (A | D ref)):\n"
    "    Holder[String box]\n"
    "  =>\n"
    "    iftype A <: Marker #any then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String box]\n"
    "    end\n"), RESULT));

  // No A is a tag, so nothing takes the branch.
  DO(compiles(with_classes(member_common +
    "primitive P\n"
    "  fun narrow_tag[A: (HasSt trn | HasSt ref)](x: (A | D ref)):\n"
    "    Holder[String box]\n"
    "  =>\n"
    "    iftype A <: Marker tag then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String box]\n"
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

  DO(compiles(with_classes(member_common +
    "primitive P\n"
    "  fun narrow_tag[A: (HasSt trn | HasSt ref)](x: (A | D ref)):\n"
    "    Holder[String ref]\n"
    "  =>\n"
    "    iftype A <: Marker tag then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String ref]\n"
    "    end\n")));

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
    {"(C trn | C val)", "x.inc()", "the receiver can be C val"},
    {"(C trn | C box)", "x.inc()", "the receiver can be C box"},
    {"(C iso | C tag)", "x.inc()", "the receiver can be C tag"},
    {"C #send", "x.inc()", "when the type argument is val"},
    {"C #any", "x.inc()", "when the type argument is val"},
    {"(C iso | C tag)", "x.size()", "the receiver can be C tag"},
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


// With `A: (ST iso | RT ref)`, a `B: A!` can be an `ST tag`, and a `B: A ref`
// can be an `ST ref`. So a call on a `B` has to fit `ST`'s method too.
TEST_F(UnionReceiverTest, TypeParameterWithAnotherCapabilityThanItsConstraint)
{
  const char* decls =
    "trait ST\n"
    "  fun tag m(): String tag\n"
    "  fun tag take(x: String): U8\n"
    "  fun tag gen[T: U8](x: T): U8\n"
    "  fun tag part(): U8 ?\n"
    "  fun tag opt(): (U8 | None)\n"
    "trait SB\n"
    "  fun box m(): String tag\n"
    "trait NT\n"
    "  fun tag m(): U8\n"
    "trait NB\n"
    "  fun box m(): U8\n"
    "trait NV\n"
    "  fun val m(): U8\n"
    "trait E\n"
    "  fun e()\n"
    "trait RT\n"
    "  fun ref m(): U8\n"
    "  fun ref take(x: U8): U8\n"
    "  fun ref gen[T: Any #any](x: T): U8\n"
    "  fun ref part(): U8\n"
    "  fun ref opt(): U8\n"
    "trait RX\n"
    "  fun ref m(): U8\n"
    "type Same[T: Any #any] is T\n"
    "type U is (ST iso | RT ref)\n";

  auto program = [&](const std::string& params, const std::string& type,
    const std::string& body)
  {
    return std::string(decls) +
      "primitive P[" + params + "]\n"
      "  fun f(x: " + type + ") => let y: U8 = " + body + "\n";
  };

  const char* result = "right side must be a subtype of left side";
  const char* receiver = "receiver type is not a subtype of target type";
  const char* argument = "can't get a type for this argument from the 'take' "
    "methods of B #alias: they take types for parameter 1 that can't be "
    "combined into one type";
  const char* partial = "can't partially apply 'take' of B #alias: the 'take' "
    "methods take types for parameter 1 that can't be combined into one type";

  const struct { const char* params; const char* type; const char* body;
    const char* error; } cases[] =
  {
    {"A: (ST iso | RT ref), B: A!", "B", "x.m()", result},
    {"A: (RT ref | ST iso), B: A!", "B", "x.m()", result},
    {"A: (SB trn | RT ref), B: A!", "B", "x.m()", result},
    {"A: (ST iso | RT ref), B: A!, C: B", "C", "x.m()", result},
    {"A: (ST iso | RT ref), B: A, C: B!", "C", "x.m()", result},
    {"A: (ST iso | RT ref), B: Same[A!]", "B", "x.m()", result},
    {"A: ST iso, B: (A | RT ref), C: B!", "C", "x.m()", result},
    {"A: (ST iso | RT ref), B: A!", "(B | NT tag)", "x.m()", result},

    // `U` is next to `A`, not in its constraint. So the constraint of `A`
    // can't rule out a member of `U`.
    {"A: RX ref, B: (A | U)", "B", "x.m()", result},
    {"A: RX ref", "(A | U)", "x.m()", result},

    {"A: (ST iso | RT ref), B: A ref", "B", "x.m()", result},
    {"A: (ST iso | RT ref), B: A ref!", "B", "x.m()", result},
    {"A: (ST iso | NT tag), B: A tag", "B", "x.m()", result},
    {"A: (ST iso | NT tag), B: Same[A] tag", "B", "x.m()", result},

    // Other parts of a call that the methods have to agree on.
    {"A: (ST iso | RT ref), B: A!", "B", "x.take(1)", argument},
    {"A: (ST iso | RT ref), B: A!", "B", "(x.>take(1); 0)", argument},
    {"A: (ST iso | RT ref), B: A!", "B", "x.gen[String](\"a\")", CONSTRAINT},
    {"A: (ST iso | RT ref), B: A!", "B", "(x~m())()", result},
    {"A: (ST iso | RT ref), B: A!", "B", "(x~take())(1)", partial},
    {"A: (ST iso | RT ref), B: A!", "B",
      "match x.opt() | let z: U8 => z | None => 0 end", NULL},

    // A tag can't call a `fun box`, and a ref can't call a `fun val`.
    {"A: (NB iso | NT ref), B: A!", "B", "x.m()", receiver},
    {"A: (NB trn | RT ref), B: A!", "B", "x.m()", NULL},
    {"A: (NV iso | RT ref), B: A ref", "B", "x.m()", receiver},

    {"A: (NT iso | RT ref), B: A!", "B", "x.m()", NULL},
    {"A: (RT ref | NT iso), B: A!", "B", "x.m()", NULL},
    {"A: (NT iso | RT ref), B: A ref", "B", "x.m()", NULL},

    // The same union without a `B`.
    {"A: (ST iso | RT ref)", "A!", "x.m()", result},

    // TODO(#9558): `C` can only be an `RT ref`, so these should compile. The
    // lookup for the method's signature doesn't use the rest of the
    // intersection to leave out members of the union.
    {"A: (ST iso | RT ref), C: (A & Any ref)", "C", "x.m()", result},
    {"A: (ST iso | RT ref), B: A!, C: (B & Any ref)", "C", "x.m()", result},
    {"C: (U & Any ref)", "C", "x.m()", result}
  };

  for(const auto& c : cases)
  {
    std::string src = program(c.params, c.type, c.body);

    if(c.error == NULL)
      compiles(src);
    else
      fails(src, c.error);
  }

  // A member without the method.
  for(const char* params : {"A: (E iso | RT ref), B: A!",
    "A: (RT ref | E iso), B: A!"})
  {
    std::string src = program(params, "B", "x.m()");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"couldn't find 'm' in 'E'",
      "couldn't find m in E iso", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }

  // Only `ST`'s `part` can raise an error.
  {
    std::string src = program("A: (ST iso | RT ref), B: A!", "B",
      "try x.part()? else 0 end");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }

  {
    std::string src = program("A: (ST iso | RT ref), B: A!", "B", "x.part()");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"call is not partial but the method is",
      "function signature is not marked as partial", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}


// A call doesn't have to fit the method of a member that no type argument can
// be. Here that's only known inside the `iftype`.
TEST_F(UnionReceiverTest, TypeParameterWithAnImpossibleMember)
{
  const char* decls =
    "trait ST\n"
    "  fun tag m(): String tag\n"
    "  fun tag take(x: String): U8\n"
    "trait NT\n"
    "  fun tag m(): U8\n"
    "trait RT\n"
    "  fun ref m(): U8\n"
    "  fun ref take(x: U8): U8\n"
    "class C1\n"
    "  fun ref m(): String tag => \"\"\n"
    "class C2\n"
    "class G[T: Any #any]\n"
    "  fun ref m(): U8 => 0\n"
    "  fun ref m(): U8 iftype T <: RT ref => 1\n"
    "type U[Z: Any #any] is ((Z & ST val) | RT ref)\n"
    "type V[Z: Any #any] is ((Z & ST val) | NT iso)\n"
    "type Q[Z: Any #any] is ((Z & ST val) | (Z & NT val))\n";

  const char* result = "right side must be a subtype of left side";

  const struct { const char* params; const char* type; const char* z;
    const char* body; const char* error; } cases[] =
  {
    {"A: ((Z & ST val) | RT ref)", "A", "Any ref", "x.m()", NULL},
    {"A: (RT ref | (Z & ST val))", "A", "Any ref", "x.m()", NULL},
    {"A: ((Z & ST val) | RT ref)", "A", "Any ref", "x.take(1)", NULL},
    {"A: ((Z & C1 ref) | RT ref)", "A", "C2 ref", "x.m()", NULL},
    {"A: ((Z & ST val) | RT ref), B: A", "B", "Any ref", "x.m()", NULL},
    {"A: ((Z & ST val) | RT ref), B: A!", "B", "Any ref", "x.m()", NULL},

    // The member is possible here.
    {"A: ((Z & ST val) | RT ref)", "A", "Any val", "x.m()", result},
    {"A: ((Z & ST iso) | RT ref), B: A!", "B", "Any iso", "x.m()", result},

    // The receiver isn't the type parameter as it's declared.
    {"A: U[Z]", "A!", "Any ref", "x.m()", NULL},
    {"A: ((Z & ST val) | NT tag)", "A box", "Any ref", "x.m()", NULL},
    {"A: ((Z & ST val) | NT tag)", "box->A", "Any ref", "x.m()", NULL},

    // ponyc can't tell which `m` of `G` the call runs.
    {"A: ((Z & ST val) | G[Z] ref)", "A", "Any ref", "x.m()", NULL},
    {"A: ((Z & ST val) | G[Z] ref), B: A!", "B", "Any ref", "x.m()", NULL},

    // TODO(#8002): this branch never runs. Every member counts if they're all
    // impossible.
    {"A: ((Z & ST val) | (Z & NT val))", "A", "Any ref", "x.m()", result},
    {"A: Q[Z]", "A", "Any ref", "x.m()", result},

    // TODO(#9558): this should compile. `NT` is the only possible member.
    {"A: (NT iso | (Z & Any tag)), B: A", "B", "Any iso", "(x~m())()",
      "can't partially apply 'm'"},

    // TODO(#9558): these should compile. The lookup for the method's signature
    // doesn't leave out members of a union that is a member of the constraint
    // by way of an alias, unless the constraint is an alias too.
    {"A: (U[Z] | NT tag)", "A", "Any ref", "x.m()", result},
    {"A: (V[Z] | RT ref)", "A", "Any ref", "x.m()", result},
    {"A: (V[Z] | RT ref), B: A!", "B", "Any ref", "x.m()", result},
    {"A: (V[Z] | RT ref), B: A ref", "B", "Any ref", "x.m()", result}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(decls) +
      "primitive P\n"
      "  fun f[Z: Any #any, " + c.params + "](x: " + c.type + ") =>\n"
      "    let y: U8 = iftype Z <: " + c.z + " then " + c.body +
      " else 0 end\n";

    if(c.error == NULL)
      compiles(src);
    else
      fails(src, c.error);
  }
}


// For a value, `(ST iso | ST tag)` is the same as `ST tag`. For a type argument
// it isn't. So whether a type argument can be a member of an alias depends on
// the alias as it's written.
TEST_F(UnionReceiverTest, TypeParameterWithAnAliasOfRedundantMembers)
{
  const char* decls =
    "trait ST\n"
    "  fun tag m(): String tag\n"
    "  fun tag n(a: U8, b: U8): U8\n"
    "  fun tag g[X: E val](): U8\n"
    "trait NT\n"
    "  fun tag m(): U8\n"
    "  fun tag n(b: U8, a: U8): U8\n"
    "  fun tag g[X: Any val](): U8\n"
    "trait E\n"
    "class D\n"
    "type Id[X: Any #any] is X\n"
    "type U is (NT tag | ((ST iso | ST tag) & E iso))\n"
    "type V[Z: Any #any] is ((Z & ST val) | NT val | NT box)\n"
    "type W[Z: Any #any] is (((Z & ST val) | NT ref) & Any ref)\n"
    "type J is ((ST tag | NT ref | NT box) & Any box)\n"
    "type K is (ST tag | NT ref | NT box)\n"
    "type L is (K & Any box)\n"
    "type M is ((ST iso | NT val | NT box) & E box)\n"
    "type N is (M | NT iso)\n"
    "type O is (E box | E ref)\n"
    "type Q[Z: Any #any] is (((Z & ST val) | NT ref | NT box) & O)\n"
    "type S[Z: Any #any] is (Q[Z] | NT tag)\n"
    "type Y[Z: Any #any] is ((((Z & ST val) | NT ref | NT box) & E ref) | "
    "NT tag)\n";

  const char* result = "function body isn't the result type";
  const char* name = "don't agree on which parameter has that name";
  const char* typearg = "type argument is outside its constraint";
  const char* m = "x.m()";
  const char* n = "x.n(where a = 1, b = 2)";
  const char* chain = "(x.>n(where a = 1, b = 2); 0)";
  const char* part = "x~n(where a = 1)(2)";
  const char* g = "x.g[D val]()";

  const struct { const char* params; const char* type; const char* body;
    const char* error; } cases[] =
  {
    // For a value, the second member of U is `(ST tag & E iso)`. Nothing is
    // that, but an `A` can be an `(ST iso & E iso)`.
    {"A: U", "A", m, result},
    {"A: U", "A", n, name},
    {"A: U", "A", g, typearg},
    {"A: U", "A!", m, result},
    {"A: U", "A!", n, name},
    {"A: U, B: A", "B", m, result},
    {"A: U, B: A!", "B", m, result},
    {"A: U, B: A!", "B", chain, name},
    {"A: U, B: A!", "B", part, name},
    {"A: U, B: A ref", "B", m, result},
    {"A: U, B: A ref", "B", n, name},
    {"A: U, B: A ref", "B", g, typearg},

    // These calls are inside an `iftype Z <: Any ref`, where no type argument
    // can be the member with ST.
    {"Z: Any #any, A: V[Z]", "A", m, NULL},
    {"Z: Any #any, A: V[Z]", "A", n, NULL},
    {"Z: Any #any, A: W[Z]", "A", n, NULL},
    {"Z: Any #any, A: Y[Z]", "A", n, NULL},
    {"Z: Any #any, A: Id[(V[Z] | NT ref)]", "A", m, NULL},
    {"Z: Any #any, A: Id[(V[Z] | NT ref)]", "A", n, NULL},
    {"Z: Any #any, A: Id[(V[Z] | NT ref)]", "A", g, NULL},

    // An alias, and then a union that loses a member too.
    {"Z: Any #any, A: (V[Z] & ((Z & ST val) | NT box))", "A", n, NULL},
    {"Z: Any #any, A: (Id[Any ref] & ((Z & ST val) | NT ref))", "A", n, NULL},

    // A union that loses a member, and then an alias that loses none.
    {"Z: Any #any, A: S[Z]", "A", n, NULL},

    // Each `ST` member is in an intersection with a box, and it isn't a box
    // itself. So an `A` can't be one.
    {"A: J", "A", n, NULL},
    {"A: L", "A", n, NULL},
    {"A: (K & Any box)", "A", n, NULL},
    {"A: Id[(M | NT tag)]", "A", n, NULL},
    {"A: (N & E box)", "A", n, NULL},
    {"A: L, B: A", "B", n, NULL},

    // The alias stands for a type parameter with a constraint of its own.
    {"Z: Any #any, B: ((Z & ST val) | NT ref), A: Id[B]", "A", m, NULL},
    {"Z: Any #any, B: ((Z & ST val) | NT ref), A: Id[B]", "A", n, NULL},

    // TODO(#9558): these should compile. The lookup for the method's signature
    // doesn't leave out members of a union that is in an intersection.
    {"Z: Any #any, A: W[Z]", "A", m, result},
    {"Z: Any #any, A: Y[Z]", "A", m, result}
  };

  for(const auto& c : cases)
  {
    std::string body = c.body;

    if(c.params[0] == 'Z')
      body = "iftype Z <: Any ref then " + body + " else 0 end";

    std::string src = std::string(decls) +
      "primitive P\n"
      "  fun f[" + c.params + "](x: " + c.type + "): U8 => " + body + "\n";

    if(c.error == NULL)
      compiles(src);
    else
      fails(src, c.error);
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


TEST_F(UnionReceiverTest, OpenDispatchedThisSoundness)
{
  // `(this->C ref | D val)` uses `box` on `W ref` and `val` on `W val`, so
  // `Holder[this->String ref]` fails. `(this->C ref | D ref)` uses `ref` if
  // `this` is `ref`, and `box` otherwise, so `Holder[String box]` fails.
  {
    std::string src = with_classes(
      "class W\n"
      "  let f: (C ref | D val) = recover val D end\n"
      "  new create() => None\n"
      "  fun box call(h: Holder[this->String ref]): U32 =>\n"
      "    f.con[Holder[this->String ref]](h)\n");
    TearDown();
    SetUp();
    const char* errs[] = {CONSTRAINT, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
  DO(fails(with_classes(
    "primitive W\n"
    "  fun box call(f: (this->C ref | D ref), h: Holder[String box]): U32 =>\n"
    "    f.con[Holder[String box]](h)\n"), CONSTRAINT));

  // Direct call on `(this->C ref | D val)` fails for unmerged return types;
  // matching on the receiver first compiles.
  const std::string rn_base =
    "class val Holder[A]\n"
    "  new val create() => None\n"
    "class C\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "class D\n"
    "  new val create() => None\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(fails(rn_base +
    "class OuterBefore\n"
    "  let _c: C ref = C\n"
    "  fun box f(b: Bool): (Holder[this->String ref] | Holder[String val]) =>\n"
    "    (if b then _c else D end).st()\n", RESULT));
  DO(compiles(rn_base +
    "class OuterAfter\n"
    "  let _c: C ref = C\n"
    "  fun box f(b: Bool): (Holder[this->String ref] | Holder[String val]) =>\n"
    "    match (if b then _c else D end)\n"
    "    | let c: this->C ref => c.st()\n"
    "    | let d: D val => d.st()\n"
    "    end\n"));

  // Constructable `T: C #read` narrowed to `(C ref | C val)` cannot be a
  // union, so `x.str()` excludes `box` and fits `(String ref | String val)`,
  // whereas non-constructable `T: HasStr #read` narrowed to
  // `(HasStr ref | HasStr val)` can be a mixed union and rejects it.
  const std::string narrow_str_base =
    "interface HasStr\n"
    "  fun box str(): this->String ref\n"
    "class C is HasStr\n"
    "  let _s: String ref = String\n"
    "  new create() => None\n"
    "  fun box str(): this->String ref => _s\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(compiles(narrow_str_base +
    "primitive P\n"
    "  fun ok[T: C #read](x: T): (String ref | String val) =>\n"
    "    iftype T <: (C ref | C val) then\n"
    "      x.str()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n"));
  DO(fails(narrow_str_base +
    "primitive P\n"
    "  fun bad[T: HasStr #read](x: T): (String ref | String val) =>\n"
    "    iftype T <: (HasStr ref | HasStr val) then\n"
    "      x.str()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n", RESULT));

  // `(this->Foo ref | Bar trn^)` uses `{ref, box}` for `this` (never `val`):
  // `take_str(String ref)` passes, `take_str(String val)` fails, and returning
  // `String ref` fails.
  const std::string open_trn_base =
    "class val Hold[T]\n"
    "  new val create() => None\n"
    "class Foo\n"
    "  let _s: String ref = String\n"
    "  fun box st(): Hold[this->String ref] => Hold[this->String ref]\n"
    "  fun box str(): this->String ref => _s\n"
    "  fun box take_str(s: this->String ref) => None\n"
    "class Bar\n"
    "  let _s: String ref = String\n"
    "  new trn create() => None\n"
    "  fun box st(): Hold[this->String ref] => Hold[this->String ref]\n"
    "  fun box str(): this->String ref => _s\n"
    "  fun box take_str(s: this->String ref) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(fails(open_trn_base +
    "class Outer\n"
    "  let _foo: Foo ref = Foo\n"
    "  fun box f(b: Bool): (Hold[this->String ref] | Hold[String ref]) =>\n"
    "    (if b then _foo else Bar end).st()\n", RESULT));
  DO(compiles(open_trn_base +
    "class Outer\n"
    "  let _foo: Foo ref = Foo\n"
    "  fun box f(b: Bool): (String ref | String box) =>\n"
    "    (if b then _foo else Bar end).str()\n"
    "  fun box excludes_val(b: Bool, s: String ref) =>\n"
    "    (if b then _foo else Bar end).take_str(s)\n"
    "  fun box g(b: Bool) =>\n"
    "    let h = (if b then _foo else Bar end).st()\n"));
  DO(fails(open_trn_base +
    "class Outer\n"
    "  let _foo: Foo ref = Foo\n"
    "  fun box includes_ref(b: Bool, s: String val) =>\n"
    "    (if b then _foo else Bar end).take_str(s)\n",
    "argument not assignable to parameter"));
  DO(fails(open_trn_base +
    "class Outer\n"
    "  let _foo: Foo ref = Foo\n"
    "  fun box includes_box(b: Bool): String ref =>\n"
    "    (if b then _foo else Bar end).str()\n", RESULT));

  // Non-constructable union-merge soundness: a type parameter whose constraint
  // admits a mixed union such as `(C ref | D val)` can dispatch `this` as
  // `box`, so `this->A` is NOT a subtype of `A` and `x.get_self()` cannot
  // return `(C ref | D val)`.
  const std::string self_base =
    "interface HasSelf[A: Any #any]\n"
    "  fun box get_self(): this->A\n"
    "class C\n"
    "  new create() => None\n"
    "  fun box get_self(): this->C ref => this\n"
    "class D\n"
    "  new create() => None\n"
    "  fun box get_self(): this->D ref => this\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "class val Holder[A]\n"
    "  new val create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(fails(self_base +
    "primitive P\n"
    "  fun bad[A: (HasSelf[A] #read & (C ref | D val))](x: A): A =>\n"
    "    x.get_self()\n", RESULT));
  DO(fails(self_base +
    "primitive P\n"
    "  fun bad[A: (HasSelf[A] #read & (C ref | D val))](x: A):\n"
    "    (C ref | D val)\n"
    "  =>\n"
    "    x.get_self()\n", RESULT));
  DO(compiles(self_base +
    "primitive P\n"
    "  fun ok[A: (HasSelf[A] #read & (C ref | D val))](x: A):\n"
    "    (C box | D val)\n"
    "  =>\n"
    "    x.get_self()\n"));

  DO(compiles(
    "interface HasStr\n"
    "  fun box str(): this->String ref\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n"
    "  fun ok[A: (HasStr iso | HasStr val)](x: A):\n"
    "    (String ref | String val | String box)\n"
    "  =>\n"
    "    (consume x).str()\n"));
  DO(fails(
    "interface HasStr\n"
    "  fun box str(): this->String ref\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n"
    "  fun bad[A: (HasStr iso | HasStr val)](x: A): (String ref | String val)\n"
    "  =>\n"
    "    (consume x).str()\n", RESULT));

  // Constraint `(C ref | D ref)` only admits `ref` members, so `this` stays
  // `ref` (no spurious `box`).
  DO(compiles(with_classes(
    "primitive P\n"
    "  fun ok[A: (C ref | D ref)](x: A): Holder[String ref] =>\n"
    "    x.st()\n")));

  // Constructable nominal constraint `C #read` cannot be instantiated with a
  // union, so `this(T)` simplifies to `T` and preserves `T->String ref`.
  DO(compiles(with_classes(
    "primitive P\n"
    "  fun ok[T: C #read](x: T): Holder[T->String ref] =>\n"
    "    x.st()\n")));

  // Branch solving must not collapse `this(A)->C ref` to `A` by splitting
  // `(C ref | D val)` arm-by-arm, because `A = (C ref | D val)` dispatches
  // `this` as `box` and can return a `C box` (or `C val`) instead of `C ref`.
  DO(fails(
    "interface HasIface[X]\n"
    "  fun box get(): X\n"
    "primitive Pick\n"
    "  fun apply[T: Any #any, U: Any #alias](v: U): T ? =>\n"
    "    iftype U <: T then v else error end\n"
    "class C\n"
    "  let _val_c: C val\n"
    "  new ref create(v: C val) => _val_c = v\n"
    "  fun box get(): this->C ref =>\n"
    "    try Pick[this->C ref, C val](_val_c)? else this end\n"
    "class D\n"
    "  new val create() => None\n"
    "  fun box get(): this->D ref => this\n"
    "primitive ExploitSolve\n"
    "  fun bad[A: (HasIface[A] #read & (C ref | D val))](x: A): A =>\n"
    "    x.get()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "return types that can't be combined into one type"));

  // Union-witness splitting must keep `A` as a union inside invariant type
  // arguments (`Holder[A]`), so `this(A)->Holder[A] ref` cannot match
  // `(Holder[A ref] box | Holder[A val] box)` while still matching
  // `(Holder[A] ref | Holder[A] val | Holder[A] box)`.
  const std::string holder_base =
    "class Holder[X]\n"
    "  new iso create() => None\n"
    "interface HasHolder\n"
    "  fun box holder[X](): this->Holder[X] ref\n"
    "class C is HasHolder\n"
    "  fun box holder[X](): this->Holder[X] ref => Holder[X]\n"
    "class D is HasHolder\n"
    "  fun box holder[X](): this->Holder[X] ref => Holder[X]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(fails(holder_base +
    "primitive ExploitHolder\n"
    "  fun bad[A: HasHolder #read](a: A):\n"
    "    (Holder[A ref] ref | Holder[A val] val | Holder[A box] box |\n"
    "      Holder[A ref] box | Holder[A val] box)\n"
    "  =>\n"
    "    a.holder[A]()\n", RESULT));
  DO(compiles(holder_base +
    "primitive OkHolder\n"
    "  fun ok[A: HasHolder #read](a: A):\n"
    "    (Holder[A] ref | Holder[A] val | Holder[A] box)\n"
    "  =>\n"
    "    a.holder[A]()\n"));

  // Multi-parameter `this(A | B)` with `B <: A` must emit union witnesses for
  // `A` even when probing `A = ref` yields `REF | BOX` due to open `B`.
  DO(fails(
    "class Tag[X]\n"
    "  new create() => None\n"
    "interface HasGet\n"
    "  fun box get(): this->String ref\n"
    "primitive ExploitMulti\n"
    "  fun bad[A: HasGet #read, B: HasGet #read](x: (A | B)) =>\n"
    "    iftype A <: (HasGet ref | HasGet val) then\n"
    "      iftype B <: A then\n"
    "        let r: (String ref | String val | Tag[A] ref) = x.get()\n"
    "        let _ = r\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "right side must be a subtype of left side"));
}


static std::string open_dispatch_linked_base()
{
  return
    "class val Holder[A]\n"
    "  new val create() => None\n"
    "interface HasGet[A: Any #any]\n"
    "  fun box get(a: A): this->A\n"
    "interface HasSelf[A: Any #any]\n"
    "  fun box get_self(): this->A\n"
    "interface HasSt\n"
    "  fun box st(): Holder[this->String ref]\n"
    "class C\n"
    "  new create() => None\n"
    "  fun box get_self(): this->C ref => this\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "class D\n"
    "  new create() => None\n"
    "  fun box get_self(): this->D box => this\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "class E\n"
    "  new create() => None\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
}

static std::string open_dispatch_iso_base()
{
  return
    "class C\n"
    "  let _s: String ref = String\n"
    "  fun box get_iso(s: String iso): this->String iso => consume s\n"
    "  fun box take_str(s: this->String ref) => None\n"
    "  fun box accept(): {(this->String ref)} val =>\n"
    "    {(s: String box) => None} val\n"
    "  fun box str(): this->String ref => _s\n"
    "class D\n"
    "  let _s: String ref = String\n"
    "  new val create() => None\n"
    "  fun box get_iso(s: String iso): this->String iso => consume s\n"
    "  fun box take_str(s: this->String ref) => None\n"
    "  fun box accept(): {(this->String ref)} val =>\n"
    "    {(s: String box) => None} val\n"
    "  fun box str(): this->String ref => _s\n"
    "actor Sink\n"
    "  be take[T: Any #send](s: T) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
}

TEST_F(UnionReceiverTest, OpenDispatchedThisCorrelatedWitnesses)
{
  const std::string linked_base = open_dispatch_linked_base();

  // Linked type parameters `[A: HasPair[A, B] #read, B: A]` and readable
  // `#send` `[A: (HasPair[A, B] iso | HasPair[A, B] val), B: A]`:
  // `this(A)->B <: this(A)->A` is valid (same dispatch origin), while
  // `this(A)->B <: A` is rejected because `A` can be a mixed union.
  DO(compiles(linked_base +
    "interface HasPair[A: Any #any, B: Any #any]\n"
    "  fun box get_q(q: B): this->B^\n"
    "  fun box take_p(p: this->A): None\n"
    "primitive P\n"
    "  fun ok_read[A: HasPair[A, B] #read, B: A](x: A, q: B) =>\n"
    "    x.take_p(x.get_q(q))\n"
    "  fun ok_send[A: (HasPair[A, B] iso | HasPair[A, B] val), B: A](\n"
    "    x: A, y: A, q: B)\n"
    "  =>\n"
    "    (consume y).take_p((consume x).get_q(consume q))\n"));
  DO(fails(linked_base +
    "interface HasPair[A: Any #any, B: Any #any]\n"
    "  fun box get_q(q: B): this->B\n"
    "primitive P\n"
    "  fun bad_read[A: HasPair[A, B] #read, B: A](x: A, q: B): A =>\n"
    "    x.get_q(q)\n", RESULT));
  DO(fails(linked_base +
    "interface HasPair[A: Any #any, B: Any #any]\n"
    "  fun box get_q(q: B): this->B\n"
    "primitive P\n"
    "  fun bad_send[A: (HasPair[A, B] iso | HasPair[A, B] val), B: A](\n"
    "    x: A, q: B): A\n"
    "  =>\n"
    "    (consume x).get_q(consume q)\n", RESULT));

  // Mixed-capability constraints reject unsound `this(A)->A <: A` and
  // `this(A)->HasSelf2 ref <: (HasSelf2 ref | HasSelf2 val)`; `#read` allows
  // `this(A)->A <: A box`, whereas `(iso | ref | val)` rejects `A box`
  // because `(C iso | D val)` yields `(C tag | D val)`.
  DO(fails(linked_base +
    "primitive P\n"
    "  fun bad1[A: (HasSelf[A] #read & (C ref | D box))](x: A): A =>\n"
    "    x.get_self()\n", RESULT));
  DO(fails(
    "interface HasSelf2\n"
    "  fun box get_self(): this->HasSelf2 ref\n"
    "class C2\n"
    "  new iso create() => None\n"
    "  fun box get_self(): this->HasSelf2 ref => this\n"
    "class D2\n"
    "  new val create() => None\n"
    "  fun box get_self(): this->HasSelf2 ref => this\n"
    "primitive P\n"
    "  fun bad2[A: (HasSelf2 #any & (C2 iso | C2 ref | D2 val))](x: A):\n"
    "    (HasSelf2 ref | HasSelf2 val)\n"
    "  =>\n"
    "    (consume x).get_self()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", RESULT));
  DO(compiles(linked_base +
    "primitive P\n"
    "  fun ok_self_box[A: HasSelf[A] #read](x: A): A box =>\n"
    "    x.get_self()\n"));
  DO(fails(linked_base +
    "primitive P\n"
    "  fun bad_self_any[A: (HasSelf[A] iso | HasSelf[A] ref | HasSelf[A] val)]"
    "(x: A): A box =>\n"
    "    (consume x).get_self()\n", RESULT));

  // Linked `B: A` where `A: (I ref | I val)`: `b.get[B](b)` returns
  // `this(B)->B`, which cannot pass as `A` when `B = A = (I ref | I val)`,
  // including when wrapped in an outer `A->` viewpoint.
  DO(fails(
    "interface I\n"
    "  fun box get[X: Any #any](x: X): this->X\n"
    "interface Adapter[A: Any #any]\n"
    "  fun adapt(a: A): A\n"
    "primitive Unsound\n"
    "  fun f[A: (I ref | I val), B: A](ad: Adapter[A], b: B): A =>\n"
    "    ad.adapt(b.get[B](b))\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter"));
  DO(fails(
    "interface I\n"
    "  fun box get[X: Any #any](x: X): this->X\n"
    "primitive UnsoundOuter\n"
    "  fun f[A: (I ref | I val), B: A](a: A, b: B): A =>\n"
    "    a.get[B](b.get[B](b))\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter"));

  // Uniform witness-union substitution preserves covariant `this->String box`
  // while rejecting `this->String ref` on mixed-cap open unions, and preserves
  // `this(A)->String ref <: this(A)->String box` on non-constructable `A`.
  {
    const std::string cov_vp_base =
      "interface HasStr\n"
      "  fun box st(): this->String ref\n"
      "  fun box take_box(s: this->String box): None\n"
      "class C\n"
      "  let _s: String ref = String\n"
      "  fun box st(): this->String ref => _s\n"
      "class D\n"
      "  let _s: String ref = String\n"
      "  new val create() => None\n"
      "  fun box st(): this->String ref => _s\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    DO(compiles(cov_vp_base +
      "class Valid\n"
      "  let _c: C ref = C\n"
      "  fun box f(b: Bool): this->String box =>\n"
      "    (if b then _c else D end).st()\n"
      "  fun box g[A: HasStr #read](x: A) =>\n"
      "    x.take_box(x.st())\n"));
    DO(fails(cov_vp_base +
      "class Invalid\n"
      "  let _c: C ref = C\n"
      "  fun box f(b: Bool): this->String ref =>\n"
      "    (if b then _c else D end).st()\n", RESULT));
  }

  // Two open dispatched `this` nodes in one subtype check:
  // - `Pair[this(A^)->String ref, this(.> A^)->String ref]` on `(trn | val)`:
  //   singletons yield `(ref, box)` and `(val, val)`; only `{trn^, val}`
  //   yields `(box, box)`.
  // - `Pair[this(A^)->String ref, this(A^->Inner box)->String ref]` on
  //   `(iso | ref | val)`: singletons yield `(ref, val)`, `(ref, box)`,
  //   `(val, val)` and the full 3-arm union yields `(box, box)`; only the
  //   2-arm partial union `{iso^, val}` yields `(box, val)`.
  DO(fails(
    "class Pair[X, Y]\n"
    "  new create(x: X, y: Y) => None\n"
    "interface HasBoth\n"
    "  fun box str(): this->String ref\n"
    "primitive MultiKeptPair\n"
    "  fun bad[A: (HasBoth trn | HasBoth val)](x: A, y: A):\n"
    "    (Pair[String ref, String box] ref |\n"
    "      Pair[String val, String val] ref)\n"
    "  =>\n"
    "    let a = (consume x).str()\n"
    "    let f = (consume y)~str()\n"
    "    Pair(a, f())\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", RESULT));
  DO(fails(
    "class Pair[X, Y]\n"
    "  new create(x: X, y: Y) => None\n"
    "class Inner\n"
    "  let _s: String ref = String\n"
    "  new box create() => None\n"
    "  fun box str(): this->String ref => _s\n"
    "interface HasInner\n"
    "  fun box get_inner(): this->Inner box\n"
    "  fun box str(): this->String ref\n"
    "primitive MultiInner\n"
    "  fun bad[A: (HasInner iso | HasInner ref | HasInner val)](x: A, y: A):\n"
    "    (Pair[String ref, String val] ref |\n"
    "      Pair[String ref, String box] ref |\n"
    "      Pair[String val, String val] ref |\n"
    "      Pair[String box, String box] ref)\n"
    "  =>\n"
    "    Pair((consume x).str(), (consume y).get_inner().str())\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", RESULT));

  // Chained arrow over open dispatched `this`: `a.get_c()` on
  // non-constructable `A: (HasC ref | HasC val)` gives `this(A)->C ref`, whose
  // dispatched `this` must include `box`.
  DO(fails(
    "class C\n"
    "  let _s: String ref = String\n"
    "  fun box str(): this->String ref => _s\n"
    "interface HasC\n"
    "  fun box get_c(): this->C ref\n"
    "primitive ArrowLhs\n"
    "  fun bad[A: (HasC ref | HasC val)](a: A): (String ref | String val) =>\n"
    "    a.get_c().str()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", RESULT));

  // `this` correlation across `this->String ref` and
  // `this(this->C ref | D val)->String ref`: `this->String ref` is a subtype
  // of `this(this->C ref | D val)->String ref` for every `this` (`ref <: box`,
  // `val <: val`, `box <: box`), which fails if the two sides split
  // independently (`ref </: val`). The reverse direction fails when `this` is
  // `ref` (`box </: ref`).
  DO(compiles(
    "class C\n"
    "  fun box take_str(s: this->String ref) => None\n"
    "class D\n"
    "  new val create() => None\n"
    "  fun box take_str(s: this->String ref) => None\n"
    "class W\n"
    "  let _c: C ref = C\n"
    "  fun box ok(b: Bool, s: this->String ref) =>\n"
    "    (if b then _c else D end).take_str(s)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"));
  DO(fails(
    "class C\n"
    "  let _s: String ref = String\n"
    "  fun box str(): this->String ref => _s\n"
    "class D\n"
    "  let _s: String ref = String\n"
    "  new val create() => None\n"
    "  fun box str(): this->String ref => _s\n"
    "class W\n"
    "  let _c: C ref = C\n"
    "  fun box bad(b: Bool): this->String ref =>\n"
    "    (if b then _c else D end).str()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", RESULT));

  // Outer-correlated witness subsets must not be deduplicated by dispatch
  // mask alone: `{iso, box}`, `{iso, tag}`, `{ref, tag}`, and 3-cap
  // `{iso, val, box}` fail when `A` also occurs in the return type even
  // though singletons and other pairs with the same `[BOX]` dispatch mask
  // pass.
  const std::string exploit_types =
    "interface Cov[X]\n"
    "  fun ref mutate()\n"
    "  fun tag witness(): (X | None) => None\n"
    "class Box[X]\n"
    "  var n: U64 = 0\n"
    "  new ref create() => None\n"
    "  fun ref mutate() => n = 1\n"
    "  fun tag witness(): (X | None) => None\n"
    "trait HasMake\n"
    "  fun box make[B](b: Box[B] val): this->Box[B] iso^\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(fails(exploit_types +
    "primitive ExploitIsoBox\n"
    "  fun bad[A: (HasMake iso | HasMake trn | HasMake ref | HasMake box)](\n"
    "    x: A, b: Box[A] val):\n"
    "    ( Box[A] iso^\n"
    "    | Cov[HasMake box] tag\n"
    "    | Cov[(HasMake iso | HasMake trn)] tag )\n"
    "  =>\n"
    "    x.make[A](b)\n", RESULT));
  DO(fails(exploit_types +
    "primitive ExploitFiveCap\n"
    "  fun bad[A: (HasMake iso | HasMake trn | HasMake ref | HasMake val\n"
    "    | HasMake box)](x: A, b: Box[A] val):\n"
    "    ( Box[A] iso^\n"
    "    | Box[A] val\n"
    "    | Cov[(HasMake iso | HasMake trn | HasMake ref | HasMake val)] tag\n"
    "    | Cov[(HasMake trn | HasMake ref | HasMake val | HasMake box)] tag )\n"
    "  =>\n"
    "    x.make[A](b)\n", RESULT));
  DO(fails(exploit_types +
    "primitive ExploitTrnRef\n"
    "  fun bad[A: (HasMake trn | HasMake ref | HasMake val)](\n"
    "    x: A, b: Box[A] val):\n"
    "    ( Box[A] iso^\n"
    "    | Box[A] val\n"
    "    | Cov[(HasMake trn | HasMake val)] tag\n"
    "    | Cov[(HasMake ref | HasMake val)] tag )\n"
    "  =>\n"
    "    x.make[A](b)\n", RESULT));
  DO(fails(exploit_types +
    "trait T1 is HasMake\n"
    "trait T2 is HasMake\n"
    "trait T3 is HasMake\n"
    "primitive ExploitThreeCap\n"
    "  fun bad[A: (T1 ref | T2 val | T3 box)](\n"
    "    x: A, b: Box[A] val):\n"
    "    ( Box[A] iso^\n"
    "    | Cov[(T1 ref | T2 val)] tag\n"
    "    | Cov[(T1 ref | T3 box)] tag\n"
    "    | Cov[(T2 val | T3 box)] tag )\n"
    "  =>\n"
    "    x.make[A](b)\n", RESULT));

  // Union-admitting `X: T #read` bounding constructable dependents
  // `Y: (X & C #read)` and `Z: (X & D #read)`: `this(Y | Z)` must generate
  // the witness union `X = (X0 ref | X1 val)`, rejecting `X->String ref` and
  // `Holder[X->String ref]` while accepting `String box`.
  const std::string bounded_con_types =
    "class val Holder[A]\n"
    "  new val create() => None\n"
    "trait T\n"
    "  fun box get(): this->String ref\n"
    "  fun box st(): Holder[this->String ref]\n"
    "class C is T\n"
    "  let _s: String ref = String\n"
    "  fun box get(): this->String ref => _s\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "class D is T\n"
    "  let _s: String ref = String\n"
    "  new val create() => None\n"
    "  fun box get(): this->String ref => _s\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(fails(bounded_con_types +
    "primitive BadDirect\n"
    "  fun f[X: T #read, Y: (X & C #read), Z: (X & D #read)](\n"
    "    b: Bool, y: Y, z: Z): (String ref | String val)\n"
    "  =>\n"
    "    (if b then y else z end).get()\n", RESULT));
  DO(fails(bounded_con_types +
    "primitive BadHolder\n"
    "  fun f[X: T #read, Y: (X & C #read), Z: (X & D #read)](\n"
    "    b: Bool, y: Y, z: Z): (Holder[String ref] | Holder[String val])\n"
    "  =>\n"
    "    (if b then y else z end).st()\n", RESULT));
  DO(compiles(bounded_con_types +
    "primitive OkBox\n"
    "  fun f[X: T #read, Y: (X & C #read), Z: (X & D #read)](\n"
    "    b: Bool, y: Y, z: Z): String box\n"
    "  =>\n"
    "    (if b then y else z end).get()\n"));

  // Disjoint-cap bounded dependents `B: (A & T ref)` and `C: (A & T box)`
  // under `A: (T ref | T val | T box)` (no outer occurrence of `A`): no
  // singleton `A` satisfies both `B` and `C`, while the witness union
  // `A = (A0 ref | A1 box)` yields `this(B)->(this(C)->String ref) = String
  // box`, rejecting `(String ref | String val)`.
  DO(fails(
    "trait T\n"
    "  fun box str(): this->String ref\n"
    "  fun box mk[X: Any #read](x: X): this->X\n"
    "primitive DisjointDeps\n"
    "  fun bad[A: (T ref | T val | T box), B: (A & T ref),\n"
    "    C: (A & T box)](b: B, c: C): (String ref | String val)\n"
    "  =>\n"
    "    b.mk(c.str())\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", RESULT));

  // Bounded dependents narrowed via `iftype` (`B <: (HasPair ref | box)`,
  // `C <: HasPair box`): `{ref, box}` must not be shadowed by `{ref, val}`.
  DO(fails(
    "class Pair[X, Y]\n"
    "  var x: X\n"
    "  var y: Y\n"
    "  new ref create(x': X, y': Y) => x = consume x'; y = consume y'\n"
    "interface HasPair\n"
    "  fun box st(): this->String ref\n"
    "  fun box pair[Z](z: Z): this->Pair[String ref, Z] ref\n"
    "primitive ExploitBounded\n"
    "  fun steal[A: HasPair #read, B: A, C: A](a: A, b: B, c: C) =>\n"
    "    iftype B <: (HasPair ref | HasPair box) then\n"
    "      iftype C <: HasPair box then\n"
    "        var p = b.pair(c.st())\n"
    "        p = a.pair(c.st())\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "right side must be a subtype of left side"));

  // With `B: A!`, `B` is `tag` when `A` is `iso`, so `this(A)->B` is a subtype
  // of `this(A)->A!` and the program compiles.
  DO(compiles(
    "interface HasId\n"
    "  fun box id[X](x: X): this->X\n"
    "primitive AliasedBound\n"
    "  fun check[A: (HasId iso | HasId val), B: A!](\n"
    "    a: A, b: B): Any tag\n"
    "  =>\n"
    "    let x = (consume a).id[B](b)\n"
    "    let y: (A! | None) = x\n"
    "    y\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"));

  // A `match` on the results of calls on two open receivers compiles.
  DO(compiles(
    "interface HasStr\n"
    "  fun box str(): (this->String ref | U64)\n"
    "primitive MatchWitnessMemo\n"
    "  fun ok[A: HasStr #read, B: HasStr #read](a: A, b: B): U64 =>\n"
    "    match (a.str(), b.str())\n"
    "    | (let s1: String box, let s2: String box) => 1\n"
    "    | (let n1: U64, let n2: U64) => 2\n"
    "    | (let s1: String box, let n2: U64) => 3\n"
    "    | (let n1: U64, let s2: String box) => 4\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"));
}

TEST_F(UnionReceiverTest, OpenDispatchedThisAliasesAndIntersections)
{
  {
    TearDown();
    SetUp();
    const char* arrow_alias_ir =
      "class val Holder[A]\n"
      "  new val create() => None\n"
      "class C\n"
      "  let _s: String ref = String\n"
      "  fun box st(): this->String ref => _s\n"
      "  fun box hold(): Holder[this->String ref] =>\n"
      "    Holder[this->String ref]\n"
      "class D\n"
      "  let _s: String ref = String\n"
      "  new val create() => None\n"
      "  fun box st(): this->String ref => _s\n"
      "  fun box hold(): Holder[this->String ref] =>\n"
      "    Holder[this->String ref]\n"
      "type L0 is (C ref | D val)\n"
      "type L1 is (L0 | L0)\n"
      "type L2 is (L1 | L1)\n"
      "type L3 is (L2 | L2)\n"
      "type L4 is (L3 | L3)\n"
      "type L5 is (L4 | L4)\n"
      "type L6 is (L5 | L5)\n"
      "type L7 is (L6 | L6)\n"
      "type L8 is (L7 | L7)\n"
      "type L9 is (L8 | L8)\n"
      "type L10 is (L9 | L9)\n"
      "type L11 is (L10 | L10)\n"
      "type L12 is (L11 | L11)\n"
      "type L13 is (L12 | L12)\n"
      "type L14 is (L13 | L13)\n"
      "type L15 is (L14 | L14)\n"
      "type L16 is (L15 | L15)\n"
      "class RecNode[T: Any #any]\n"
      "  let _s: String ref = String\n"
      "  new val create() => None\n"
      "  fun box st(): this->String ref => _s\n"
      "type RecAlias is (C ref | RecNode[RecAlias] val)\n"
      "class Box[T: Any #any]\n"
      "  let _v: T\n"
      "  new create(v: T) => _v = consume v\n"
      "  fun box get(): this->T => _v\n"
      "class W\n"
      "  fun box run_dag(): String box =>\n"
      "    Box[this->L16](D).get().st()\n"
      "  fun box run_rec(x: this->RecAlias): String box =>\n"
      "    x.st()\n"
      "  fun box run_rec_direct(x: RecAlias): String box =>\n"
      "    x.st()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let w: W ref = W\n"
      "    let _ = w.run_dag()\n"
      "    let r: RecAlias = RecNode[RecAlias]\n"
      "    let _ = w.run_rec(r)\n"
      "    let _ = w.run_rec_direct(r)\n";
    DO(test_compile(arrow_alias_ir, "ir"));
  }
  {
    TearDown();
    SetUp();
    const char* empty_isect_arm_ir =
      "class val Holder[A]\n"
      "  new val create() => None\n"
      "interface I1\n"
      "  fun box st(): Holder[this->String ref]\n"
      "interface I2\n"
      "  fun box st(): Holder[this->String ref]\n"
      "class K\n"
      "  fun box st(): Holder[this->String ref] =>\n"
      "    Holder[this->String ref]\n"
      "class W\n"
      "  fun box run[A: ((I1 ref & I2 val) | K ref)](x: A):\n"
      "    Holder[String ref]\n"
      "  =>\n"
      "    let i1: I1 ref = K\n"
      "    let i2: I2 val = recover val K end\n"
      "    let k: K ref = K\n"
      "    let _ = (i1, i2, k)\n"
      "    x.st()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let w: W ref = W\n"
      "    let _ = w.run[K ref](K)\n";
    DO(test_compile(empty_isect_arm_ir, "ir"));

    ast_t* t_i1 = type_of("i1");
    ast_t* t_i2 = type_of("i2");
    ast_t* t_k = type_of("k");
    ASSERT_NE((void*)NULL, t_i1);
    ASSERT_NE((void*)NULL, t_i2);
    ASSERT_NE((void*)NULL, t_k);
    ast_t* empty_isect = ast_from(t_i1, TK_ISECTTYPE);
    ast_append(empty_isect, ast_dup(t_i1));
    ast_append(empty_isect, ast_dup(t_i2));
    ast_t* u = ast_from(t_i1, TK_UNIONTYPE);
    ast_append(u, empty_isect);
    ast_append(u, ast_dup(t_k));
    EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(u, false));
    ast_free_unattached(u);
  }

  // Chained type aliases to a union preserve alias transparency under both
  // `this->Outer` and `T->Outer`.
  DO(compiles(
    "class val Holder[A]\n"
    "  new val create() => None\n"
    "class C\n"
    "  fun box supply(f: {(): this->String ref} val) => None\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "class D\n"
    "  new val create() => None\n"
    "  fun box supply(f: {(): this->String ref} val) => None\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "type Inner is (C ref | D val)\n"
    "type Outer is Inner\n"
    "class Host\n"
    "  new create() => None\n"
    "class W\n"
    "  fun box f_inner(x: this->Inner, f: {(): String val} val) =>\n"
    "    x.supply(f)\n"
    "  fun box f_outer(x: this->Outer, f: {(): String val} val) =>\n"
    "    x.supply(f)\n"
    "  fun box f_tp[T: Host #read](x: T->Outer, f: {(): String val} val) =>\n"
    "    x.supply(f)\n"
    "  fun box f_tp_box[T: Host #read](x: T->Outer): Holder[String box] =>\n"
    "    iftype T <: Host ref then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String box]\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"));

  // Non-constructable origin (`trait Origin`) vs constructable
  // (`class ClassOrigin`) over `this->C ref` and `this->PairAlias`: inside
  // `iftype A <: (Origin ref | Origin val)`, a trait-constrained `A` can still
  // instantiate with `(O1 ref | O2 val)` merging `this` to `box`.
  const std::string arrow_lhs_types =
    "class C\n"
    "  let _s: String ref = String\n"
    "  fun box str(): this->String ref => _s\n"
    "class D\n"
    "  let _s: String ref = String\n"
    "  fun box str(): this->String ref => _s\n"
    "type PairAlias is (C ref | D ref)\n"
    "trait Origin\n"
    "  fun box get_c(): this->C ref\n"
    "  fun box get_pair(): this->PairAlias\n"
    "class ClassOrigin\n"
    "  let _c: C ref = C\n"
    "  let _p: PairAlias = C\n"
    "  new create() => None\n"
    "  fun box get_c(): this->C ref => _c\n"
    "  fun box get_pair(): this->PairAlias => _p\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(fails(arrow_lhs_types +
    "primitive NonConNominal\n"
    "  fun bad[A: Origin #read](x: A): (String ref | String val) =>\n"
    "    iftype A <: (Origin ref | Origin val) then\n"
    "      x.get_c().str()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n", RESULT));
  DO(compiles(arrow_lhs_types +
    "primitive ConNominal\n"
    "  fun ok[A: ClassOrigin #read](x: A->C ref):\n"
    "    (String ref | String val)\n"
    "  =>\n"
    "    iftype A <: (ClassOrigin ref | ClassOrigin val) then\n"
    "      x.str()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n"));
  DO(fails(arrow_lhs_types +
    "primitive NonConAlias\n"
    "  fun bad[A: Origin #read](x: A): (String ref | String val) =>\n"
    "    iftype A <: (Origin ref | Origin val) then\n"
    "      x.get_pair().str()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n", RESULT));
  DO(compiles(arrow_lhs_types +
    "primitive ConAlias\n"
    "  fun ok[A: ClassOrigin #read](x: A->PairAlias):\n"
    "    (String ref | String val)\n"
    "  =>\n"
    "    iftype A <: (ClassOrigin ref | ClassOrigin val) then\n"
    "      x.str()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n"));

  // Writes through a dispatched `this` arrow: writing into
  // `Sink trn`'s `S box` field accepts sendable `{S iso^, S val}` from
  // `this(A)->S iso^` on constructable `A <: (C ref | C val)` and rejects
  // `{S ref, S val}` from `this(A)->S ref` and `{S val, S box}` from
  // `(this->C ref | D val).str()`.
  const std::string mut_types =
    "class S\n"
    "  new create() => None\n"
    "  new iso create_iso() => None\n"
    "  new val create_val() => None\n"
    "class C\n"
    "  let _s: S ref = S\n"
    "  fun box str(): this->S ref => _s\n"
    "  fun box mk_iso(): this->S iso^ => S.create_iso()\n"
    "class D\n"
    "  let _s: S ref = S\n"
    "  new create() => None\n"
    "  new val create_val() => None\n"
    "  fun box str(): this->S ref => _s\n"
    "class Sink\n"
    "  var s_box: S box = S.create_val()\n"
    "  new trn create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(compiles(mut_types +
    "primitive OkWrite\n"
    "  fun ok[A: C #read](x: A, t: Sink trn) =>\n"
    "    iftype A <: (C ref | C val) then\n"
    "      t.s_box = x.mk_iso()\n"
    "    end\n"));
  DO(fails(mut_types +
    "primitive BadWrite\n"
    "  fun bad[A: C #read](x: A, t: Sink trn) =>\n"
    "    iftype A <: (C ref | C val) then\n"
    "      t.s_box = x.str()\n"
    "    end\n",
    "not safe to write right side to left side"));
  DO(fails(mut_types +
    "class W\n"
    "  let _c: C ref = C\n"
    "  fun box bad_write(b: Bool, t: Sink trn) =>\n"
    "    t.s_box = (if b then _c else D.create_val() end).str()\n",
    "not safe to write right side to left side"));
}

TEST_F(UnionReceiverTest, OpenDispatchedThisConstraintsAndOrigins)
{
  const std::string linked_base = open_dispatch_linked_base();

  // Cross-origin correlation: `this(A)` vs `this(A | HasH val)`, and `this(A)`
  // vs `this(.> A)` on `trn^`.
  DO(fails(linked_base +
    "interface HasH\n"
    "  fun box ret_h(): Holder[this->String ref]\n"
    "  fun box take_h(h: Holder[this->String ref]): None\n"
    "primitive P\n"
    "  fun bad_union[A: HasH #read](x: A, y: (A | HasH val)) =>\n"
    "    x.take_h(y.ret_h())\n", "argument not assignable to parameter"));
  DO(fails(linked_base +
    "interface HasH\n"
    "  fun box ret_h(): Holder[this->String ref]\n"
    "  fun box take_h(h: Holder[this->String ref]): None\n"
    "primitive P\n"
    "  fun bad_kept[A: (HasH trn | HasH ref)](x: A, y: A) =>\n"
    "    let h = (consume x).ret_h()\n"
    "    (consume y).>take_h(h)\n", "argument not assignable to parameter"));
  DO(fails(
    "class val Holder[T]\n"
    "  new val create() => None\n"
    "class TrnC\n"
    "  new trn create() => None\n"
    "  fun box take[T: Any val](h: Holder[this->String ref]) => None\n"
    "primitive P\n"
    "  fun bad() =>\n"
    "    let x: TrnC trn = TrnC\n"
    "    let _ = (consume x).>take[U8](Holder[String ref])\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "argument not assignable to parameter"));
  DO(compiles(
    "class val Holder[T]\n"
    "  new val create() => None\n"
    "class TrnC\n"
    "  new trn create() => None\n"
    "  fun box take[T: Any val](h: Holder[this->String ref]) => None\n"
    "primitive P\n"
    "  fun ok() =>\n"
    "    let x: TrnC trn = TrnC\n"
    "    let _ = (consume x).>take[U8](Holder[String box])\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"));

  // Reified `[X: T]` method constraints where `T = this(recv)->Foo ref` on
  // `.`, `.>`, `~`, open intersection `(this->HasTopCon ref &
  // this->Marker ref)`, and mixed-cap constraint `(HasTopCon val &
  // Marker #read)`.
  {
    const std::string con_base =
      "class Foo\n"
      "  new create() => None\n"
      "interface Marker\n"
      "class Boxed[T: Any #any]\n"
      "  new create() => None\n"
      "  fun box take[X: T](x: X): None => None\n"
      "interface HasTopCon\n"
      "  fun box boxed(): Boxed[this->Foo ref] ref\n"
      "  fun box make_foo(): this->Foo ref\n"
      "class TopC is (HasTopCon & Marker)\n"
      "  let _f: Foo ref = Foo\n"
      "  new trn create() => None\n"
      "  fun box boxed(): Boxed[this->Foo ref] ref => Boxed[this->Foo ref]\n"
      "  fun box make_foo(): this->Foo ref => _f\n"
      "class TopD is HasTopCon\n"
      "  let _f: Foo ref = Foo\n"
      "  new val create() => None\n"
      "  fun box boxed(): Boxed[this->Foo ref] ref => Boxed[this->Foo ref]\n"
      "  fun box make_foo(): this->Foo ref => _f\n"
      "type TopAlias[T: TopC #read] is (T->HasTopCon ref | TopD val)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    DO(compiles(con_base +
      "class W\n"
      "  fun box ok_dot(r: (this->HasTopCon ref & this->Marker ref),\n"
      "    f: this->Foo ref)\n"
      "  =>\n"
      "    r.boxed().take[this->Foo ref](f)\n"
      "  fun box ok_chain(r: (this->HasTopCon ref & this->Marker ref),\n"
      "    f: this->Foo ref)\n"
      "  =>\n"
      "    let b = r.boxed()\n"
      "    let _ = b.>take[this->Foo ref](f)\n"
      "  fun box ok_partial(r: (this->HasTopCon ref & this->Marker ref),\n"
      "    f: this->Foo ref)\n"
      "  =>\n"
      "    let fn = r.boxed()~take[this->Foo ref](f)\n"
      "    fn()\n"
      "  fun box ok_open_union(r: (this->HasTopCon ref | TopD val)) =>\n"
      "    r.boxed().take(r.make_foo())\n"
      "primitive P\n"
      "  fun ok_isect[A: (HasTopCon val & Marker #read)](r: A, f: Foo val) =>\n"
      "    r.boxed().take[Foo val](f)\n"
      "  fun ok_open_trn_dot[A: (HasTopCon trn | HasTopCon ref)](\n"
      "    r: A, f: Foo ref)\n"
      "  =>\n"
      "    (consume r).boxed().take[Foo ref](f)\n"
      "  fun ok_open_trn_kept[A: (HasTopCon trn | HasTopCon ref)](\n"
      "    r1: A, r2: A)\n"
      "  =>\n"
      "    let fb = (consume r1)~boxed()\n"
      "    let ff = (consume r2)~make_foo()\n"
      "    fb().take(ff())\n"
      "  fun ok_noncon[A: (HasTopCon ref | HasTopCon val)](r: A) =>\n"
      "    r.boxed().take(r.make_foo())\n"
      "  fun ok_alias[T: TopC #read](r: TopAlias[T]) =>\n"
      "    r.boxed().take(r.make_foo())\n"));
    DO(fails(con_base +
      "class W\n"
      "  fun box bad_box(r: (this->HasTopCon ref & this->Marker ref),\n"
      "    f: Foo box)\n"
      "  =>\n"
      "    r.boxed().take[Foo box](f)\n", CONSTRAINT));
    DO(fails(con_base +
      "class W\n"
      "  fun box bad_ref(r: (this->HasTopCon ref & this->Marker ref),\n"
      "    f: Foo ref)\n"
      "  =>\n"
      "    r.boxed().take[Foo ref](f)\n", CONSTRAINT));
    DO(fails(con_base +
      "class W\n"
      "  fun box bad_open_union_ref(r: (this->HasTopCon ref | TopD val),\n"
      "    f: Foo ref)\n"
      "  =>\n"
      "    r.boxed().take[Foo ref](f)\n", CONSTRAINT));
    DO(fails(con_base +
      "class W\n"
      "  fun box bad_open_union_box(r: (this->HasTopCon ref | TopD val),\n"
      "    f: Foo box)\n"
      "  =>\n"
      "    r.boxed().take[Foo box](f)\n", CONSTRAINT));
    DO(fails(con_base +
      "class W\n"
      "  fun box bad_open_union_val(r: (this->HasTopCon ref | TopD val),\n"
      "    f: Foo val)\n"
      "  =>\n"
      "    r.boxed().take[Foo val](f)\n", CONSTRAINT));
    DO(fails(con_base +
      "primitive P\n"
      "  fun bad_open_trn_kept_ref[A: (HasTopCon trn | HasTopCon ref)](\n"
      "    r: A, f: Foo ref)\n"
      "  =>\n"
      "    let fn = (consume r)~boxed()\n"
      "    fn().take[Foo ref](f)\n", CONSTRAINT));
    DO(fails(con_base +
      "primitive P\n"
      "  fun bad_open_trn_kept_box[A: (HasTopCon trn | HasTopCon ref)](\n"
      "    r: A, f: Foo box)\n"
      "  =>\n"
      "    let fn = (consume r)~boxed()\n"
      "    fn().take[Foo box](f)\n", CONSTRAINT));
    DO(fails(con_base +
      "primitive P\n"
      "  fun bad_noncon_ref[A: (HasTopCon ref | HasTopCon val)](\n"
      "    r: A, f: Foo ref)\n"
      "  =>\n"
      "    r.boxed().take[Foo ref](f)\n", CONSTRAINT));
    DO(fails(con_base +
      "primitive P\n"
      "  fun bad_alias_ref[T: TopC #read](r: TopAlias[T], f: Foo ref) =>\n"
      "    r.boxed().take[Foo ref](f)\n", CONSTRAINT));
    DO(compiles(con_base +
      "primitive P\n"
      "  fun ok_trn_kept(r: TopC trn, f: Foo box) =>\n"
      "    let fn = (consume r)~boxed()\n"
      "    fn().take[Foo box](f)\n"));
    DO(fails(con_base +
      "primitive P\n"
      "  fun bad_trn_kept(r: TopC trn, f: Foo ref) =>\n"
      "    let fn = (consume r)~boxed()\n"
      "    fn().take[Foo ref](f)\n", CONSTRAINT));
  }

  // Recorded capability changes (`A!`, `A^`) inside open dispatched `this`
  // under union witness substitution: `(consume x)` has type `A^` (`trn^` ->
  // `ref`), while aliased `y: A!` has type `A!` (`trn!` -> `box`).
  DO(fails(
    "interface HasStr\n"
    "  fun box str(): this->String ref\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n"
    "  fun bad_alias[A: (HasStr trn | HasStr ref)](x: A, y: A!):\n"
    "    (String ref | String val)\n"
    "  =>\n"
    "    let _ = consume x\n"
    "    y.str()\n", RESULT));
  DO(compiles(
    "interface HasStr\n"
    "  fun box str(): this->String ref\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n"
    "  fun ok_eph[A: (HasStr trn | HasStr ref)](x: A): String ref =>\n"
    "    (consume x).str()\n"));

  // `(this->C ref | D val)` excludes `ref` (including inside an object
  // literal), while `_c` (`this->C ref`) includes `ref`. Shared constructable
  // `T` in `(T->C ref | T->D ref)` under `iftype T <: (C ref | C val)`
  // excludes `box`, whereas uncorrelated `(T->C ref | U->D ref)` includes
  // `box`.
  const std::string iso_base = open_dispatch_iso_base();

  DO(compiles(iso_base +
    "class W\n"
    "  let _c: C ref = C\n"
    "  fun box send_it(sink: Sink, b: Bool, s: String iso, v: String val) =>\n"
    "    let recv: (this->C ref | D val) = if b then _c else D end\n"
    "    sink.take(recv.get_iso(consume s))\n"
    "    recv.take_str(v)\n"
    "    let o = object\n"
    "      fun box check() =>\n"
    "        recv.take_str(v)\n"
    "    end\n"
    "    o.check()\n"
    "class EnclosingClass\n"
    "  let _c: C ref = C\n"
    "  let _s: String ref = String\n"
    "  fun box ok(b: Bool) =>\n"
    "    let recv: (this->C ref | D val) = if b then _c else D end\n"
    "    let s: this->String ref = _s\n"
    "    let o = object\n"
    "      fun ref check() =>\n"
    "        recv.take_str(s)\n"
    "    end\n"
    "    o.check()\n"
    "primitive EnclosingPrim\n"
    "  fun box ok(b: Bool, c: this->C ref, d: D ref): String box =>\n"
    "    let recv: (this->C ref | D ref) = if b then c else d end\n"
    "    let o = object\n"
    "      fun ref check(): String box =>\n"
    "        recv.str()\n"
    "    end\n"
    "    o.check()\n"
    "primitive LinkedCon\n"
    "  fun ok[X: C #read, Y: X](x: X, y: Y, b: Bool):\n"
    "    (String ref | String val)\n"
    "  =>\n"
    "    iftype X <: (C ref | C val) then\n"
    "      (if b then x else y end).str()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n"
    "primitive SharedT\n"
    "  fun ok[T: C #read](x: (T->C ref | T->D ref)):\n"
    "    (String ref | String val)\n"
    "  =>\n"
    "    iftype T <: (C ref | C val) then\n"
    "      x.str()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n"));
  DO(fails(iso_base +
    "class EnclosingBad\n"
    "  let _c: C ref = C\n"
    "  fun box bad(b: Bool): this->String ref =>\n"
    "    let recv: (this->C ref | D val) = if b then _c else D end\n"
    "    let o = object\n"
    "      fun ref check(): String ref =>\n"
    "        recv.str()\n"
    "    end\n"
    "    o.check()\n",
    RESULT));
  DO(fails(iso_base +
    "primitive EnclosingPrimBad\n"
    "  fun box bad(b: Bool, c: this->C ref, d: D ref):\n"
    "    (String ref | String val)\n"
    "  =>\n"
    "    let recv: (this->C ref | D ref) = if b then c else d end\n"
    "    let o = object\n"
    "      fun ref check(): (String ref | String val) =>\n"
    "        recv.str()\n"
    "    end\n"
    "    o.check()\n",
    RESULT));
  // An open ephemeral arrow `T^->U` over a union merges `this` to `box`.
  DO(compiles(
    "class val Holder[A]\n"
    "  new val create() => None\n"
    "class C\n"
    "  new create() => None\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "class D\n"
    "  new val create() => None\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "type PairU is (C ref | D val)\n"
    "class Host\n"
    "  let _u: PairU = C\n"
    "  new iso create() => None\n"
    "  fun box get_u(): this->PairU => _u\n"
    "primitive EphArrowUnion\n"
    "  fun ok[T: Host #send*](f: {(): T} val): Holder[String box] =>\n"
    "    iftype T <: Host iso^ then\n"
    "      f().get_u().st()\n"
    "    else\n"
    "      Holder[String box]\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"));
  // Non-constructable `#any*` parameter occurring both inside `TK_DISPATCHTHIS`
  // and outside must still reject unsound `box` -> `ref`/`val` coercion.
  DO(fails(
    "class val Holder[A]\n"
    "  new val create() => None\n"
    "trait HasSt\n"
    "  fun box st(): this->String ref\n"
    "primitive AnyStarBad\n"
    "  fun bad[A: HasSt #any*](x: A): (String ref | String val) =>\n"
    "    iftype A <: (HasSt ref | HasSt val | HasSt box) then\n"
    "      x.st()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    RESULT));
  // Nested `this(A)->PairU` inside `iftype A <: HasPair #read` where outer
  // `A: Any #any` admits tuples must not collapse to `TK_BOX` under declared
  // simplification and leak a tuple-admitting `TK_DISPATCHTHIS`.
  DO(fails(
    "class val Holder[T]\n"
    "  new val create() => None\n"
    "class C\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "class D\n"
    "  new val create() => None\n"
    "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
    "type PairU is (C ref | D val)\n"
    "interface HasPair\n"
    "  fun box pair(): this->PairU\n"
    "primitive NestedTupleEscape\n"
    "  fun f[A: Any #any](x: A) =>\n"
    "    let y =\n"
    "      iftype A <: HasPair #read then\n"
    "        x.pair().st()\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    NestedTupleEscape.f[(U8, U8)]((1, 2))\n",
    "this value is used outside the iftype"));
  // A dispatched `this(A)` in a view context, where `A` can be a tuple outside
  // the `iftype`, can't leave the branch in an unannotated `let`. Widened to a
  // type valid outside the branch, it compiles through `"ir"` with
  // `(U8, U8)`.
  DO(fails(
    "class S\n"
    "  new create() => None\n"
    "class Pair[T, X]\n"
    "  let p: (T, X)\n"
    "  new ref create(t: T, x: X) => p = (consume t, consume x)\n"
    "interface HasPair[T]\n"
    "  fun box make_pair(): Pair[T, this->String ref] iso^\n"
    "primitive ViewCtxEscape\n"
    "  fun f[A: Any #any, T: S #read](x: A) =>\n"
    "    let r =\n"
    "      iftype A <: (HasPair[T] ref | HasPair[T] val) then\n"
    "        let b = x.make_pair()\n"
    "        (consume b).p._1\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ViewCtxEscape.f[(U8, U8), S val]((1, 2))\n",
    "this value is used outside the iftype"));
  {
    TearDown();
    SetUp();
    const char* view_ctx_ir =
      "class S\n"
      "  new create() => None\n"
      "class Pair[T, X]\n"
      "  let p: (T, X)\n"
      "  new ref create(t: T, x: X) => p = (consume t, consume x)\n"
      "interface HasPair[T]\n"
      "  fun box make_pair(): Pair[T, this->String ref] iso^\n"
      "primitive ViewCtxEscape\n"
      "  fun f[A: Any #any, T: S #read](x: A): (S box | None) =>\n"
      "    iftype A <: (HasPair[T] ref | HasPair[T] val) then\n"
      "      let b = x.make_pair()\n"
      "      (consume b).p._1\n"
      "    else\n"
      "      None\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let _ = ViewCtxEscape.f[(U8, U8), S val]((1, 2))\n";
    DO(test_compile(view_ctx_ir, "ir"));
  }
  DO(fails(iso_base +
    "primitive UncorrelatedTU\n"
    "  fun bad[T: C #read, U: C #read](x: (T->C ref | U->D ref)):\n"
    "    (String ref | String val)\n"
    "  =>\n"
    "    iftype T <: (C ref | C val) then\n"
    "      iftype U <: (C ref | C val) then\n"
    "        x.str()\n"
    "      else\n"
    "        \"\"\n"
    "      end\n"
    "    else\n"
    "      \"\"\n"
    "    end\n", RESULT));
  DO(fails(iso_base +
    "class W\n"
    "  let _c: C ref = C\n"
    "  fun box send_ref(v: String val) =>\n"
    "    _c.take_str(v)\n",
    "argument not assignable to parameter"));

  // Subtype-ordered intersection meet (`val` for `(HasSt val & Marker
  // #read)`, `{ref, val, box}` for `(MixedPair & Marker #read)`).
  DO(compiles(linked_base +
    "interface Marker\n"
    "primitive P\n"
    "  fun ok[A: (HasSt val & Marker #read)](x: A): Holder[String val] =>\n"
    "    x.st()\n"
    "  fun ok_narrow[A: Marker #read](x: A): Holder[String val] =>\n"
    "    iftype A <: HasSt val then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String val]\n"
    "    end\n"));
  {
    TearDown();
    SetUp();
    const char* isect_union_src =
      "class val Holder[A]\n"
      "  new val create() => None\n"
      "interface Marker\n"
      "interface HasSt\n"
      "  fun box st(): Holder[this->String ref]\n"
      "  fun box str(): this->String ref\n"
      "class C is (HasSt & Marker)\n"
      "  let _s: String ref = String\n"
      "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
      "  fun box str(): this->String ref => _s\n"
      "class D is (HasSt & Marker)\n"
      "  let _s: String ref = String\n"
      "  new val create() => None\n"
      "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
      "  fun box str(): this->String ref => _s\n"
      "type MixedPair is (C ref | D val)\n"
      "primitive P\n"
      "  fun call_read[A: (MixedPair & Marker #read)](x: A):\n"
      "    (String ref | String val | String box)\n"
      "  =>\n"
      "    x.str()\n"
      "  fun call_read_ir[A: (MixedPair & Marker #read)](x: A): Any val =>\n"
      "    x.st()\n"
      "  fun call_val[A: (MixedPair & Marker val)](x: A): Holder[String val]\n"
      "  =>\n"
      "    x.st()\n"
      "  fun call_ref[A: (MixedPair & Marker ref)](x: A): Holder[String ref]\n"
      "  =>\n"
      "    x.st()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: MixedPair = C\n"
      "    let _ = P.call_read[MixedPair](c)\n"
      "    let _ = P.call_read_ir[MixedPair](c)\n"
      "    let _ = P.call_val[D val](D)\n"
      "    let _ = P.call_ref[C ref](C)\n";
    DO(test_compile(isect_union_src, "ir"));
  }
  DO(fails(
    "interface Marker\n"
    "interface HasSt\n"
    "  fun box str(): this->String ref\n"
    "class C is (HasSt & Marker)\n"
    "  let _s: String ref = String\n"
    "  fun box str(): this->String ref => _s\n"
    "class D is (HasSt & Marker)\n"
    "  let _s: String ref = String\n"
    "  new val create() => None\n"
    "  fun box str(): this->String ref => _s\n"
    "type MixedPair is (C ref | D val)\n"
    "primitive P\n"
    "  fun bad_read[A: (MixedPair & Marker #read)](x: A):\n"
    "    (String ref | String val)\n"
    "  =>\n"
    "    x.str()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", RESULT));

}

TEST_F(UnionReceiverTest, OpenDispatchedThisIftypeAndIR)
{
  const std::string linked_base = open_dispatch_linked_base();
  const std::string iso_base = open_dispatch_iso_base();

  DO(compiles(linked_base +
    "interface HasStr\n"
    "  fun box get_str(): this->String ref\n"
    "interface HasHold\n"
    "  fun box ret_h(): Holder[this->String ref]\n"
    "  fun box take_h(h: Holder[this->String ref]): None\n"
    "primitive P\n"
    "  fun widen_outer[A: Any #any](x: A): String box =>\n"
    "    iftype A <: HasStr #read then\n"
    "      x.get_str()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n"
    "  fun keep_outer[A: HasHold #read](x: A) =>\n"
    "    let h =\n"
    "      iftype A <: (HasHold ref | HasHold val) then\n"
    "        x.ret_h()\n"
    "      else\n"
    "        x.ret_h()\n"
    "      end\n"
    "    x.take_h(h)\n"
    "  fun collapse_ref[A: HasSt #read](x: A): Holder[String ref] =>\n"
    "    iftype A <: HasSt ref then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String ref]\n"
    "    end\n"
    "  fun collapse_val[A: HasSt #read](x: A): Holder[String val] =>\n"
    "    iftype A <: HasSt val then\n"
    "      x.st()\n"
    "    else\n"
    "      Holder[String val]\n"
    "    end\n"));
  DO(compiles(iso_base +
    "primitive SettleUnionArrow\n"
    "  fun ok[A: C #read, B: C #read](\n"
    "    x: (A->C ref | B->D ref), v: String val)\n"
    "  =>\n"
    "    let cb =\n"
    "      iftype B <: C val then\n"
    "        x.accept()\n"
    "      else\n"
    "        {(s: String box) => None} val\n"
    "      end\n"
    "    cb(v)\n"));
  DO(fails(iso_base +
    "primitive SettleBad\n"
    "  fun bad[A: C #read, B: C #read](\n"
    "    x: (A->C ref | B->D ref), v: String val)\n"
    "  =>\n"
    "    x.accept()(v)\n",
    "argument not assignable to parameter"));

  // Chained calls on `(this->StepA ref | this->StepB ref)` and closures
  // capturing `this(recv)->R` compile through `"ir"`.
  {
    TearDown();
    SetUp();
    const char* src =
      "class StepA\n"
      "  let _s: String ref = String\n"
      "  fun box step(): (this->StepA ref | this->StepB ref) => this\n"
      "  fun box str(): this->String ref => _s\n"
      "  fun box take_str(s: this->String ref) => None\n"
      "class StepB\n"
      "  let _s: String ref = String\n"
      "  fun box step(): (this->StepA ref | this->StepB ref) => this\n"
      "  fun box str(): this->String ref => _s\n"
      "  fun box take_str(s: this->String ref) => None\n"
      "class Runner\n"
      "  let _a: StepA ref = StepA\n"
      "  fun box run(b: Bool, v: String val): String box =>\n"
      "    let recv: (this->StepA ref | StepB val) =\n"
      "      if b then _a else StepB end\n"
      "    let mid = recv.step().step().step()\n"
      "    mid.take_str(v)\n"
      "    let s = mid.str()\n"
      "    let f = {(): String box => s}\n"
      "    let o = object\n"
      "      fun box read(): String box => s\n"
      "    end\n"
      "    let _ = f()\n"
      "    o.read()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let r: Runner ref = Runner\n"
      "    let _ = r.run(true, \"ok\")\n";
    DO(test_compile(src, "ir"));
  }

  {
    TearDown();
    SetUp();
    const char* tag_ir =
      "interface HasTag\n"
      "  fun tag id(): U32\n"
      "class C is HasTag\n"
      "  fun tag id(): U32 => 1\n"
      "class D is HasTag\n"
      "  fun tag id(): U32 => 2\n"
      "primitive TagCall\n"
      "  fun call[T: HasTag #any](x: T): U32 => x.id()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: C tag = C\n"
      "    let u: (C tag | D tag) = D\n"
      "    let _ = TagCall.call[C tag](c)\n"
      "    let _ = TagCall.call[(C tag | D tag)](u)\n";
    DO(test_compile(tag_ir, "ir"));

    TearDown();
    SetUp();
    const char* tag_unit =
      "interface I1\n"
      "interface I2\n"
      "class C is (I1 & I2)\n"
      "  new val create() => None\n"
      "class D is (I1 & I2)\n"
      "  new val create() => None\n"
      "primitive Holder\n"
      "  fun f(\n"
      "    c_tag: C tag,\n"
      "    u_tag: (C tag | D tag),\n"
      "    u_mix: (C tag | D val),\n"
      "    i1_tag: I1 tag,\n"
      "    i2_box: I2 box,\n"
      "    s_ref: String ref)\n"
      "  => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    DO(test_compile(tag_unit, "expr"));
    ast_t* c_tag = type_of("c_tag");
    ast_t* u_tag = type_of("u_tag");
    ast_t* u_mix = type_of("u_mix");
    ast_t* i1_tag = type_of("i1_tag");
    ast_t* i2_box = type_of("i2_box");
    ast_t* s_ref = type_of("s_ref");
    ASSERT_NE((void*)NULL, c_tag);
    ASSERT_NE((void*)NULL, u_tag);
    ASSERT_NE((void*)NULL, u_mix);
    ASSERT_NE((void*)NULL, i1_tag);
    ASSERT_NE((void*)NULL, i2_box);
    ASSERT_NE((void*)NULL, s_ref);

    ast_t* i_tag_box = ast_from(i1_tag, TK_ISECTTYPE);
    ast_append(i_tag_box, ast_dup(i1_tag));
    ast_append(i_tag_box, ast_dup(i2_box));

    ast_t* dt_c = ast_from(c_tag, TK_DISPATCHTHIS);
    ast_append(dt_c, ast_dup(c_tag));
    EXPECT_TRUE(viewpoint_reduce_dispatch_this(&dt_c, &opt));
    EXPECT_EQ(TK_TAG, ast_id(dt_c));
    ast_free_unattached(dt_c);

    ast_t* dt_u = ast_from(u_tag, TK_DISPATCHTHIS);
    ast_append(dt_u, ast_dup(u_tag));
    EXPECT_TRUE(viewpoint_reduce_dispatch_this(&dt_u, &opt));
    EXPECT_EQ(TK_TAG, ast_id(dt_u));
    ast_free_unattached(dt_u);

    ast_t* arr = ast_from(c_tag, TK_ARROW);
    ast_t* dt_in = ast_from(c_tag, TK_DISPATCHTHIS);
    ast_append(dt_in, ast_dup(c_tag));
    ast_append(arr, dt_in);
    ast_append(arr, ast_dup(s_ref));
    ast_t* left_in = ast_child(arr);
    EXPECT_TRUE(viewpoint_reduce_dispatch_this(&left_in, &opt));
    EXPECT_EQ(TK_BOX, ast_id(ast_child(arr)));
    ast_free_unattached(arr);

    ast_t* r_ctag = lookup_receiver_this(c_tag, NULL, &opt);
    ASSERT_NE((void*)NULL, r_ctag);
    EXPECT_EQ(TK_TAG, ast_id(r_ctag));
    ast_free_unattached(r_ctag);

    ast_t* r_utag = lookup_receiver_this(u_tag, NULL, &opt);
    ASSERT_NE((void*)NULL, r_utag);
    EXPECT_EQ(TK_TAG, ast_id(r_utag));
    ast_free_unattached(r_utag);

    ast_t* r_umix = lookup_receiver_this(u_mix, NULL, &opt);
    ASSERT_NE((void*)NULL, r_umix);
    EXPECT_EQ(TK_BOX, ast_id(r_umix));
    ast_free_unattached(r_umix);

    ast_t* r_ibox = lookup_receiver_this(i_tag_box, NULL, &opt);
    ASSERT_NE((void*)NULL, r_ibox);
    EXPECT_EQ(TK_BOX, ast_id(r_ibox));
    ast_free_unattached(r_ibox);
    ast_free_unattached(i_tag_box);
  }

  // Closed ephemeral `Outer iso^->U` over recursive aliases reduces to exact
  // `TK_VAL` / `TK_REF` at `expr` and through `"ir"`, rather than falling back
  // to `TK_BOX`.
  {
    TearDown();
    SetUp();
    const char* iso_rec_val =
      "class val Tag[A]\n"
      "  new val create() => None\n"
      "class D\n"
      "  new val create() => None\n"
      "  fun box st(): Tag[this->String ref] => Tag[this->String ref]\n"
      "class Node[T: Any #any]\n"
      "  new val create() => None\n"
      "  fun box st(): Tag[this->String ref] => Tag[this->String ref]\n"
      "type UVal is (D val | Node[UVal] val)\n"
      "class Outer\n"
      "  let _u: UVal = D\n"
      "  new iso create() => None\n"
      "  fun box get_u(): this->UVal => _u\n"
      "primitive P\n"
      "  fun via_field(o: Outer iso): Tag[String val] =>\n"
      "    (consume o).get_u().st()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let _ = P.via_field(Outer)\n";
    DO(test_compile(iso_rec_val, "ir"));

    TearDown();
    SetUp();
    const char* iso_rec_ref =
      "class val Tag[A]\n"
      "  new val create() => None\n"
      "class D\n"
      "  new create() => None\n"
      "  fun box st(): Tag[this->String ref] => Tag[this->String ref]\n"
      "class Node[T: Any #any]\n"
      "  new create() => None\n"
      "  fun box st(): Tag[this->String ref] => Tag[this->String ref]\n"
      "type URef is (D ref | Node[URef] ref)\n"
      "class Outer\n"
      "  let _u: URef = D\n"
      "  new iso create() => None\n"
      "  fun box get_u(): this->URef => _u\n"
      "primitive P\n"
      "  fun via_field(o: Outer iso): Tag[String ref] =>\n"
      "    (consume o).get_u().st()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let _ = P.via_field(Outer)\n";
    DO(test_compile(iso_rec_ref, "ir"));
  }

  // Dead-branch `iftype` reification with `tag` instantiations: `this(A)->`
  // and `this((A->C ref | C val))->` inside invariant `Holder[...]` must
  // reduce cleanly through `"ir"` without leaving `TK_TAG` or unreduced
  // `TK_DISPATCHTHIS` on the left of `TK_ARROW`.
  {
    TearDown();
    SetUp();
    const char* tag_iftype_ir =
      "class val Holder[T]\n"
      "  new val create() => None\n"
      "trait HasSt\n"
      "  fun box st(): Holder[this->String ref]\n"
      "class C is HasSt\n"
      "  let _s: String ref = String\n"
      "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
      "  fun box str(): this->String ref => _s\n"
      "class Box\n"
      "  let c: C ref = C\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    apply_holder[C tag](C)\n"
      "    apply_direct[C tag](C)\n"
      "    apply_arrow_union[Box tag](Box)\n"
      "  fun apply_holder[A: HasSt #any](x: A): Any val =>\n"
      "    let v =\n"
      "      iftype A <: HasSt #read then\n"
      "        x.st()\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    v\n"
      "  fun apply_direct[A: HasSt #any](x: A): (String box | None) =>\n"
      "    iftype A <: HasSt #read then\n"
      "      iftype A <: C #read then x.str() else None end\n"
      "    else\n"
      "      None\n"
      "    end\n"
      "  fun apply_arrow_union[A: Box #any](b: A): Any val =>\n"
      "    iftype A <: Box #read then\n"
      "      let u: (A->C ref | C val) = b.c\n"
      "      let _ = u.st()\n"
      "    end\n"
      "    None\n";
    DO(test_compile(tag_iftype_ir, "ir"));
  }

  // Non-constructable bounded `B: A`: `this(B)->String ref <:
  // this(A)->String ref` passes, while `this(A)->String ref <:
  // this(B)->String ref` fails.
  {
    const std::string bound_base =
      "interface HasStr\n"
      "  fun box str(): this->String ref\n"
      "  fun box take_str(s: this->String ref): None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    DO(compiles(bound_base +
      "primitive P\n"
      "  fun ok[A: HasStr #read, B: A](x: A, y: B) =>\n"
      "    x.take_str(y.str())\n"));
    DO(fails(bound_base +
      "primitive P\n"
      "  fun bad[A: HasStr #read, B: A](x: A, y: B) =>\n"
      "    y.take_str(x.str())\n",
      "argument not assignable to parameter"));
  }

  // Uniform-`val` interface-constrained `T: (MyIface[T] val & (C val | D val))`
  // reduces `this(T)` to `val`, so interface return-type solving accepts
  // `T val`, while mixed-cap unions keep `TK_DISPATCHTHIS(T)` so unsound
  // returns fail (see `ExploitSolve` above).
  DO(compiles(
    "interface MyIface[X: Any #any]\n"
    "  fun box get(): X val\n"
    "class val C\n"
    "  new val create() => None\n"
    "  fun box get(): this->C ref => this\n"
    "class val D\n"
    "  new val create() => None\n"
    "  fun box get(): this->D ref => this\n"
    "primitive SolveCheck\n"
    "  fun ok[T: (MyIface[T] val & (C val | D val))](x: T): T val =>\n"
    "    x.get()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"));

  // Same-root narrowed (`#read`) vs unnarrowed (`#any`) `TK_TYPEPARAMREF`
  // match during witness substitution and dispatch collection.
  DO(compiles(
    "interface HasGet[X: Any #any]\n"
    "  fun box get(v: X): this->X\n"
    "  fun box take(v: this->X): None\n"
    "primitive NarrowRoot\n"
    "  fun ok[A: Any #any](x: A) =>\n"
    "    iftype A <: HasGet[A] #read then\n"
    "      x.take(x.get(x))\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"));
  DO(fails(
    "interface HasGet[X: Any #any]\n"
    "  fun box get(v: X): this->X\n"
    "primitive NarrowRootBad\n"
    "  fun bad[A: Any #any](x: A): A =>\n"
    "    iftype A <: HasGet[A] #read then\n"
    "      x.get(x)\n"
    "    else\n"
    "      x\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", RESULT));

  // Correlated non-constructable `B: A` inside `this(A^)->B^` sendability:
  // when `A: (iso | val)` and `B: A`, every capability of `this(A^)->B^` is
  // sendable (`iso^`, `val`, `tag`), whereas `A: (ref | val)` is not sendable.
  {
    TearDown();
    SetUp();
    const char* send_src =
      "interface HasPair[A: Any #any, B: Any #any]\n"
      "  fun box get_q(q: B): this->B^\n"
      "primitive BoundSend\n"
      "  fun ok[A: (HasPair[A, B] iso | HasPair[A, B] val), B: A](\n"
      "    x: A, q: B)\n"
      "  =>\n"
      "    let r_ok = (consume x).get_q(consume q)\n"
      "    let _ = consume r_ok\n"
      "  fun bad[A: (HasPair[A, B] ref | HasPair[A, B] val), B: A](\n"
      "    x: A, q: B)\n"
      "  =>\n"
      "    let r_bad = x.get_q(q)\n"
      "    let _ = r_bad\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    DO(test_compile(send_src, "expr"));
    ast_t* r_ok = type_of("r_ok");
    ast_t* r_bad = type_of("r_bad");
    ASSERT_NE((void*)NULL, r_ok);
    ASSERT_NE((void*)NULL, r_bad);
    EXPECT_TRUE(sendable(r_ok, &opt));
    EXPECT_FALSE(sendable(r_bad, &opt));
  }
}

TEST_F(UnionReceiverTest, OpenDispatchedThisCallSitesAndNormalization)
{
  {
    TearDown();
    SetUp();
    const char* diag_src =
      "interface HasStr\n"
      "  fun box str(): this->String ref\n"
      "class C\n"
      "  let _s: String ref = String\n"
      "  fun box str(): this->String ref => _s\n"
      "class D\n"
      "  let _s: String ref = String\n"
      "  new val create() => None\n"
      "  fun box str(): this->String ref => _s\n"
    "class W\n"
    "  let _c: C ref = C\n"
    "  let _t: C trn = recover trn C end\n"
    "  fun box check[A: HasStr #read](b: Bool, x: A) =>\n"
    "    let d = x.str()\n"
    "    let s = (if b then _c else D end).str()\n"
    "    let t = _t.str()\n"
    "    let _ = (d, s, t)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
    DO(test_compile(diag_src, "expr"));
    ast_t* td = type_of("d");
    ast_t* tx = type_of("x");
    ast_t* ts = type_of("s");
    ast_t* tt = type_of("t");
    ASSERT_NE((void*)NULL, td);
    ASSERT_NE((void*)NULL, tx);
    ASSERT_NE((void*)NULL, ts);
    ASSERT_NE((void*)NULL, tt);
    EXPECT_STREQ("this(A #read)->String ref", ast_print_type(td, opt.strtab));
    EXPECT_TRUE(newref_target_may_be_indeterminate(td));
    EXPECT_TRUE(newref_target_may_be_indeterminate(ts));
    EXPECT_FALSE(newref_target_may_be_indeterminate(tt));
    ast_t* kept_dt = viewpoint_dispatch_this(tx, true, tx, &opt);
    ASSERT_NE((void*)NULL, kept_dt);
    EXPECT_STREQ("this(.> A #read)", ast_print_type(kept_dt, opt.strtab));
    EXPECT_TRUE(newref_target_may_be_indeterminate(kept_dt));
    ast_free_unattached(kept_dt);
  }

  // Dispatched `this` is non-monotonic under subtyping (`trn^`/`iso^` merge
  // with `val` to `box`, and kept `trn^` merges with `ref` to `box`), so
  // `(C trn^ | C val | A)` must keep `C trn^` when `A <: C val`.
  DO(fails(
    "class val Hold[T]\n"
    "  new val create() => None\n"
    "class C\n"
    "  new trn create_trn() => None\n"
    "  new val create_val() => None\n"
    "  fun box eq(that: Hold[this->String ref]): Bool => false\n"
    "primitive P\n"
    "  fun make[A: C #read](a: A, b: Bool): (C trn^ | C val | A) =>\n"
    "    if b then C.create_trn() else a end\n"
    "  fun bad[A: C #read](a: A, h: Hold[String val]): Bool =>\n"
    "    iftype A <: C val then\n"
    "      match h\n"
    "      | make[A](a, true) => true\n"
    "      else false\n"
    "      end\n"
    "    else\n"
    "      false\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", "this pattern can never match"));
  DO(compiles(
    "class val Hold[T]\n"
    "  new val create() => None\n"
    "class C\n"
    "  new trn create_trn() => None\n"
    "  new val create_val() => None\n"
    "  fun box eq(that: Hold[this->String ref]): Bool => false\n"
    "primitive P\n"
    "  fun make[A: C #read](a: A, b: Bool): (C trn^ | C val | A) =>\n"
    "    if b then C.create_trn() else a end\n"
    "  fun ok[A: C #read](a: A, h: Hold[String box]): Bool =>\n"
    "    match h\n"
    "    | make[A](a, true) => true\n"
    "    else false\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"));
  {
    TearDown();
    SetUp();
    const char* norm_unit =
      "class C\n"
      "  new create() => None\n"
      "  new iso create_iso() => None\n"
      "  new trn create_trn() => None\n"
      "  new val create_val() => None\n"
      "class Outer\n"
      "  let _c: C ref = C\n"
      "  fun box f[A: C #read](\n"
      "    u_trn_val_a: (C trn^ | C val | A),\n"
      "    u_trn_ref_a: (C trn^ | C ref | A),\n"
      "    c_isoe: C iso^,\n"
      "    c_val: C val)\n"
      "  =>\n"
      "    let this_c = _c\n"
      "    let _ = this_c\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    DO(test_compile(norm_unit, "expr"));
    ast_t* u_trn_val_a = type_of("u_trn_val_a");
    ast_t* u_trn_ref_a = type_of("u_trn_ref_a");
    ast_t* c_isoe = type_of("c_isoe");
    ast_t* c_val = type_of("c_val");
    ast_t* this_c = type_of("this_c");
    ASSERT_NE((void*)NULL, u_trn_val_a);
    ASSERT_NE((void*)NULL, u_trn_ref_a);
    ASSERT_NE((void*)NULL, c_isoe);
    ASSERT_NE((void*)NULL, c_val);
    ASSERT_NE((void*)NULL, this_c);

    ast_t* d1 = viewpoint_dispatch_this(u_trn_val_a, false, u_trn_val_a, &opt);
    ASSERT_NE((void*)NULL, d1);
    EXPECT_EQ(TK_BOX, ast_id(d1));
    ast_free_unattached(d1);

    ast_t* d2 = viewpoint_dispatch_this(u_trn_ref_a, true, u_trn_ref_a, &opt);
    ASSERT_NE((void*)NULL, d2);
    EXPECT_EQ(TK_BOX, ast_id(d2));
    ast_free_unattached(d2);

    ast_t* u_iso_val_this = ast_from(c_isoe, TK_UNIONTYPE);
    ast_append(u_iso_val_this, ast_dup(c_isoe));
    ast_append(u_iso_val_this, ast_dup(c_val));
    ast_append(u_iso_val_this, ast_dup(this_c));
    ast_t* d3 = viewpoint_dispatch_this(u_iso_val_this, false, u_iso_val_this,
      &opt);
    ASSERT_NE((void*)NULL, d3);
    EXPECT_EQ(TK_BOX, ast_id(d3));
    ast_free_unattached(d3);
    ast_free_unattached(u_iso_val_this);
  }

  const std::string eq_def_types =
    "class val Hold[T]\n"
    "  new val create() => None\n"
    "class EqC\n"
    "  new create() => None\n"
    "  fun box eq(that: Hold[this->String ref],\n"
    "    extra: this->String ref = recover String end): Bool => true\n"
    "class EqD\n"
    "  new val create() => None\n"
    "  fun box eq(that: Hold[this->String ref],\n"
    "    extra: this->String ref = recover String end): Bool => true\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(compiles(eq_def_types +
    "class W\n"
    "  let _c: EqC ref = EqC\n"
    "  fun box ok(b: Bool, h: (Hold[String val] | Hold[String box])): Bool =>\n"
    "    match h\n"
    "    | (if b then _c else EqD end) => true\n"
    "    else false\n"
    "    end\n"));
  DO(fails(eq_def_types +
    "class W\n"
    "  let _c: EqC ref = EqC\n"
    "  fun box bad(b: Bool, h: Hold[String ref]): Bool =>\n"
    "    match h\n"
    "    | (if b then _c else EqD end) => true\n"
    "    else false\n"
    "    end\n",
    "this pattern can never match"));
  DO(fails(
    "class val Hold[T]\n"
    "  new val create() => None\n"
    "class EqC\n"
    "  new create() => None\n"
    "  fun box eq(that: Hold[this->String ref],\n"
    "    extra: this->String ref = recover String end): Bool => true\n"
    "class EqD\n"
    "  new val create() => None\n"
    "  fun box eq(that: Hold[this->String ref],\n"
    "    extra: this->String ref): Bool => true\n"
    "class W\n"
    "  let _c: EqC ref = EqC\n"
    "  fun box bad_extra(b: Bool, h: Hold[String box]): Bool =>\n"
    "    match h\n"
    "    | (if b then _c else EqD end) => true\n"
    "    else false\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",
    "eq must take a single argument when pattern matching"));
  // On an open union of intersections, `O1` supplies a default type argument
  // that fits the merged `this`, while `O2` has no default.
  const std::string omitted_isect_types =
    "interface val Cov[T: Any #read]\n"
    "  fun val peek(): (T | None)\n"
    "class val Hold[T: Any #read]\n"
    "  new val create() => None\n"
    "  fun val peek(): (T | None) => None\n"
    "trait O1\n"
    "  fun box get[X: Cov[this->String ref] val](s: U64 = 1): U64\n"
    "trait O2\n"
    "  fun box get[X: Any #any](s: U64): U64\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(compiles(omitted_isect_types +
    "class W\n"
    "  fun box ok(\n"
    "    x: (this->(O1 ref & O2 ref) | (O1 val & O2 val))): U64\n"
    "  =>\n"
    "    x.get[Hold[String val] val]()\n"));
  DO(fails(omitted_isect_types +
    "class W\n"
    "  fun box bad(\n"
    "    x: (this->(O1 ref & O2 ref) | (O1 ref & O2 ref))): U64\n"
    "  =>\n"
    "    x.get[Hold[String val] val]()\n",
    "not enough arguments"));

  // `I2` accepts `Any #any`, so only `I1`'s constraint, checked with the
  // merged `this`, decides whether the `\noalloc\` call compiles.
  const std::string noalloc_types =
    "interface val Cov[T: Any #read]\n"
    "  fun val peek(): (T | None)\n"
    "class val Hold[T: Any #read]\n"
    "  new val create() => None\n"
    "  fun val peek(): (T | None) => None\n"
    "trait I1\n"
    "  fun \\noalloc\\ box get[X: Cov[this->String ref] val](): U64\n"
    "trait I2\n"
    "  fun box get[X: Any #any](): U64\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(compiles(noalloc_types +
    "class W\n"
    "  fun \\noalloc\\ box ok_open(\n"
    "    x: (this->(I1 ref & I2 ref) | (I1 val & I2 val))): U64\n"
    "  =>\n"
    "    x.get[Hold[String val] val]()\n"));
  DO(fails(noalloc_types +
    "class W\n"
    "  fun \\noalloc\\ box bad_open(\n"
    "    x: (this->(I1 ref & I2 ref) | (I1 ref & I2 ref))): U64\n"
    "  =>\n"
    "    x.get[Hold[String val] val]()\n",
    "cannot make a virtual call to a non-'noalloc' method"));

  const std::string omitted_def_types =
    "class C\n"
    "  new create() => None\n"
    "  fun box get(s: this->String ref = recover String end):\n"
    "    this->String ref => s\n"
    "class D\n"
    "  new val create() => None\n"
    "  fun box get(s: this->String ref = recover String end):\n"
    "    this->String ref => s\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(compiles(omitted_def_types +
    "class W\n"
    "  let _c: C ref = C\n"
    "  fun box ok(b: Bool): (String val | String box) =>\n"
    "    (if b then _c else D end).get()\n"));
  DO(fails(omitted_def_types +
    "class W\n"
    "  let _c: C ref = C\n"
    "  fun box bad(b: Bool): (String ref | String val) =>\n"
    "    (if b then _c else D end).get()\n", RESULT));

  const std::string autorecover_types =
    "class ValBox\n"
    "  new create() => None\n"
    "class C\n"
    "  new create() => None\n"
    "  fun box take(v: this->ValBox ref) => None\n"
    "class D\n"
    "  new val create() => None\n"
    "  fun box take(v: this->ValBox ref) => None\n"
    "interface HasTakeBox\n"
    "  fun box take(v: this->ValBox ref)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(compiles(autorecover_types +
    "class W\n"
    "  fun ok_iftype[A: HasTakeBox #read](x: A) =>\n"
    "    iftype A <: HasTakeBox val then\n"
    "      x.take(ValBox)\n"
    "    end\n"));
  DO(fails(autorecover_types +
    "primitive AutoRecoverOpenBad\n"
    "  fun bad[A: HasTakeBox #read](x: A) =>\n"
    "    x.take(ValBox)\n",
    "argument not assignable to parameter"));
  DO(fails(autorecover_types +
    "class W\n"
    "  let _c: C ref = C\n"
    "  fun box bad_union(b: Bool) =>\n"
    "    (if b then _c else D end).take(ValBox)\n",
    "argument not assignable to parameter"));
}

TEST_F(UnionReceiverTest, OpenArrowOverUnionAliasAndNestedArrow)
{
  // A receiver that views a union through `this` or a type parameter, directly
  // or through an alias or another arrow, merges `this` across the members.
  // Its `this` is `val` where the arrows make `C ref` a `C val`, and `box`
  // otherwise, never `ref`.
  const std::string base =
    "class val Hold[T]\n"
    "  new val create() => None\n"
    "class Origin\n"
    "class C\n"
    "  fun box st(): Hold[this->String ref] => Hold[this->String ref]\n"
    "class D\n"
    "  fun box st(): Hold[this->String ref] => Hold[this->String ref]\n"
    "type U is (C ref | D val)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(compiles(base +
    "class Outer\n"
    "  fun box f(x: this->(C ref | D val)): Hold[this->String box] =>\n"
    "    x.st()\n"));
  DO(compiles(base +
    "class Outer\n"
    "  fun box f(x: this->U): Hold[this->String box] =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "class Outer\n"
    "  fun box f(x: this->U): Hold[String box] =>\n"
    "    x.st()\n", RESULT));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[T: Origin #read, V: Origin #read](x: T->V->(C ref | D val)):\n"
    "    Hold[T->V->String box]\n"
    "  =>\n"
    "    x.st()\n"));
  DO(compiles(base +
    "primitive P\n"
    "  fun f[T: Origin #read, V: Origin #read](x: T->V->U):\n"
    "    Hold[T->V->String box]\n"
    "  =>\n"
    "    x.st()\n"));
  DO(fails(base +
    "primitive P\n"
    "  fun f[T: Origin #read, V: Origin #read](x: T->V->U):\n"
    "    Hold[String box]\n"
    "  =>\n"
    "    x.st()\n", RESULT));
}

TEST_F(UnionReceiverTest, OpenDispatchedThisCapUnits)
{
  {
    TearDown();
    SetUp();
    const char* cap_unit =
      "interface I1\n"
      "interface I2\n"
      "class C is (I1 & I2)\n"
      "  new create() => None\n"
      "  new trn create_trn() => None\n"
      "  new val create_val() => None\n"
      "class D is (I1 & I2)\n"
      "  new create() => None\n"
      "  new trn create_trn() => None\n"
      "  new val create_val() => None\n"
      "primitive P\n"
      "  fun f[A: I1 #read, S: C #share](\n"
      "    a_open: A,\n"
      "    s_share: S,\n"
      "    tup: (C ref, D val),\n"
      "    c_ref: C ref,\n"
      "    i1_ref: I1 ref,\n"
      "    i1_val: I1 val,\n"
      "    i1_tag: I1 tag,\n"
      "    i2_ref: I2 ref,\n"
      "    i2_val: I2 val,\n"
      "    i2_box: I2 box,\n"
      "    u_ref_val: (C ref | D val),\n"
      "    u_val_val: (C val | D val),\n"
      "    u_ref_ref: (C ref | D ref),\n"
      "    u_ref_trn: (C ref | D trn),\n"
      "    u_ref_trne: (C ref | D trn^),\n"
      "    c_trne: C trn^,\n"
      "    c_tag: C tag,\n"
      "    u_tag: (C tag | D tag),\n"
      "    u_tag_val: (C tag | D val))\n"
      "  => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    DO(test_compile(cap_unit, "expr"));
    ast_t* a_open = type_of("a_open");
    ast_t* s_share = type_of("s_share");
    ast_t* tup = type_of("tup");
    ast_t* c_ref = type_of("c_ref");
    ast_t* i1_ref = type_of("i1_ref");
    ast_t* i1_val = type_of("i1_val");
    ast_t* i1_tag = type_of("i1_tag");
    ast_t* i2_ref = type_of("i2_ref");
    ast_t* i2_val = type_of("i2_val");
    ast_t* i2_box = type_of("i2_box");
    ast_t* u_ref_val = type_of("u_ref_val");
    ast_t* u_val_val = type_of("u_val_val");
    ast_t* u_ref_ref = type_of("u_ref_ref");
    ast_t* u_ref_trn = type_of("u_ref_trn");
    ast_t* u_ref_trne = type_of("u_ref_trne");
    ast_t* c_trne = type_of("c_trne");
    ast_t* c_tag = type_of("c_tag");
    ast_t* u_tag = type_of("u_tag");
    ast_t* u_tag_val = type_of("u_tag_val");

    ast_t* empty_i = ast_from(i1_ref, TK_ISECTTYPE);
    ast_append(empty_i, ast_dup(i1_ref));
    ast_append(empty_i, ast_dup(i2_val));

    ast_t* compat_i = ast_from(i1_ref, TK_ISECTTYPE);
    ast_append(compat_i, ast_dup(i1_ref));
    ast_append(compat_i, ast_dup(i2_box));

    ast_t* i_tag_box = ast_from(i1_tag, TK_ISECTTYPE);
    ast_append(i_tag_box, ast_dup(i1_tag));
    ast_append(i_tag_box, ast_dup(i2_box));

    EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(tup, false));
    EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(empty_i, false));
    EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(compat_i, false));

    ast_t* val_nom = ast_from(c_ref, TK_ARROW);
    ast_append(val_nom, ast_from(c_ref, TK_VAL));
    ast_append(val_nom, ast_dup(c_ref));
    EXPECT_EQ(DISPATCH_THIS_VAL, cap_dispatch_this(val_nom, false));
    ast_free_unattached(val_nom);

    ast_t* val_isect = ast_from(c_ref, TK_ARROW);
    ast_append(val_isect, ast_from(c_ref, TK_VAL));
    ast_append(val_isect, ast_dup(compat_i));
    EXPECT_EQ(DISPATCH_THIS_VAL, cap_dispatch_this(val_isect, false));
    ast_free_unattached(val_isect);

    ast_free_unattached(empty_i);
    ast_free_unattached(compat_i);

    ast_t* val_arrow = ast_from(u_ref_val, TK_ARROW);
    ast_append(val_arrow, ast_from(u_ref_val, TK_VAL));
    ast_append(val_arrow, ast_dup(u_ref_val));
    EXPECT_EQ(DISPATCH_THIS_VAL, cap_dispatch_this(val_arrow, false));
    ast_free_unattached(val_arrow);

    ast_t* ref_trn_arrow = ast_from(u_ref_trn, TK_ARROW);
    ast_append(ref_trn_arrow, ast_from(u_ref_trn, TK_REF));
    ast_append(ref_trn_arrow, ast_dup(u_ref_trn));
    EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(ref_trn_arrow, false));
    ast_free_unattached(ref_trn_arrow);

    ast_t* ref_trne_arrow = ast_from(u_ref_trne, TK_ARROW);
    ast_append(ref_trne_arrow, ast_from(u_ref_trne, TK_REF));
    ast_append(ref_trne_arrow, ast_dup(u_ref_trne));
    EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(ref_trne_arrow, false));
    EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(ref_trne_arrow, true));
    ast_free_unattached(ref_trne_arrow);

    ast_t* iso_eph = ast_from(u_ref_val, TK_ISO);
    ast_append(iso_eph, ast_from(u_ref_val, TK_EPHEMERAL));
    ast_t* isoe_mix = ast_from(u_ref_val, TK_ARROW);
    ast_append(isoe_mix, ast_dup(iso_eph));
    ast_append(isoe_mix, ast_dup(u_ref_val));
    EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(isoe_mix, false));
    ast_free_unattached(isoe_mix);

    ast_t* isoe_val = ast_from(u_val_val, TK_ARROW);
    ast_append(isoe_val, ast_dup(iso_eph));
    ast_append(isoe_val, ast_dup(u_val_val));
    EXPECT_EQ(DISPATCH_THIS_VAL, cap_dispatch_this(isoe_val, false));
    ast_free_unattached(isoe_val);

    ast_t* isoe_ref = ast_from(u_ref_ref, TK_ARROW);
    ast_append(isoe_ref, iso_eph);
    ast_append(isoe_ref, ast_dup(u_ref_ref));
    EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(isoe_ref, false));
    ast_free_unattached(isoe_ref);

    // Nested `TK_DISPATCHTHIS_KEPT(C trn^)` preserves inner `kept = true`.
    ast_t* kept_trne = ast_from(c_trne, TK_DISPATCHTHIS_KEPT);
    ast_append(kept_trne, ast_dup(c_trne));
    EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(kept_trne, false));
    ast_free_unattached(kept_trne);

    // Concrete intersection distributing a nested union, and order-independent
    // `UNDEFINED` vs `OPEN` across `(open | tup)` and `(tup | open)`.
    ast_t* u_i1 = ast_from(i1_ref, TK_UNIONTYPE);
    ast_append(u_i1, ast_dup(i1_ref));
    ast_append(u_i1, ast_dup(i1_val));
    ast_t* isect_u_ref = ast_from(i1_ref, TK_ISECTTYPE);
    ast_append(isect_u_ref, ast_dup(u_i1));
    ast_append(isect_u_ref, ast_dup(i2_ref));
    EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(isect_u_ref, false));
    ast_free_unattached(isect_u_ref);

    ast_t* isect_u_box = ast_from(i1_ref, TK_ISECTTYPE);
    ast_append(isect_u_box, u_i1);
    ast_append(isect_u_box, ast_dup(i2_box));
    EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(isect_u_box, false));

    ast_t* ref_isect_u_box = ast_from(i1_ref, TK_ARROW);
    ast_append(ref_isect_u_box, ast_from(i1_ref, TK_REF));
    ast_append(ref_isect_u_box, isect_u_box);
    EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(ref_isect_u_box, false));
    ast_free_unattached(ref_isect_u_box);

    ast_t* u_open_tup = ast_from(a_open, TK_UNIONTYPE);
    ast_append(u_open_tup, ast_dup(a_open));
    ast_append(u_open_tup, ast_dup(tup));
    EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(u_open_tup, false));
    ast_free_unattached(u_open_tup);

    ast_t* u_tup_open = ast_from(a_open, TK_UNIONTYPE);
    ast_append(u_tup_open, ast_dup(tup));
    ast_append(u_tup_open, ast_dup(a_open));
    EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(u_tup_open, false));
    ast_free_unattached(u_tup_open);

    // `#share` (`val | tag`) left side on a union arrow must not skip `tag` in
    // non-skip modes and collapse `this(S->(C val | D val))` to `TK_VAL`.
    ast_t* share_arrow_u = ast_from(s_share, TK_ARROW);
    ast_append(share_arrow_u, ast_dup(s_share));
    ast_append(share_arrow_u, ast_dup(u_val_val));
    ast_t* share_dt = viewpoint_dispatch_this(share_arrow_u, false,
      share_arrow_u, &opt);
    ASSERT_NE((void*)NULL, share_dt);
    EXPECT_EQ(TK_DISPATCHTHIS, ast_id(share_dt));
    token_id scaps[CAP_SPLIT_MAX];
    token_id sephs[CAP_SPLIT_MAX];
    int scount = 0;
    EXPECT_FALSE(viewpoint_possible_caps(share_dt, scaps, sephs, &scount,
      &opt));
    ast_free_unattached(share_dt);
    ast_free_unattached(share_arrow_u);

    EXPECT_TRUE(cap_dispatch_is_all_tag(c_tag));
    EXPECT_TRUE(cap_dispatch_is_all_tag(u_tag));
    EXPECT_FALSE(cap_dispatch_is_all_tag(u_tag_val));
    EXPECT_FALSE(cap_dispatch_is_all_tag(i_tag_box));
    ast_free_unattached(i_tag_box);

    // A concrete arrow nested on the right of another views each member of
    // the inner right side through both left sides before merging:
    // `iso->(trn->(C ref | D val))` is `(C iso | D val)`, so `this` is box.
    ast_t* trn_u = ast_from(u_ref_val, TK_ARROW);
    ast_append(trn_u, ast_from(u_ref_val, TK_TRN));
    ast_append(trn_u, ast_dup(u_ref_val));
    ast_t* iso_trn_u = ast_from(u_ref_val, TK_ARROW);
    ast_append(iso_trn_u, ast_from(u_ref_val, TK_ISO));
    ast_append(iso_trn_u, trn_u);
    EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(iso_trn_u, false));
    ast_free_unattached(iso_trn_u);

    ast_t* ref_u_rr = ast_from(u_ref_ref, TK_ARROW);
    ast_append(ref_u_rr, ast_from(u_ref_ref, TK_REF));
    ast_append(ref_u_rr, ast_dup(u_ref_ref));
    ast_t* ref_ref_u_rr = ast_from(u_ref_ref, TK_ARROW);
    ast_append(ref_ref_u_rr, ast_from(u_ref_ref, TK_REF));
    ast_append(ref_ref_u_rr, ast_dup(ref_u_rr));
    EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(ref_ref_u_rr, false));
    ast_free_unattached(ref_ref_u_rr);

    // `val->(ref->(C ref | D ref))` and `ref->(val->(C ref | D ref))` are both
    // `val`, which needs each of the two left sides.
    ast_t* val_ref_u_rr = ast_from(u_ref_ref, TK_ARROW);
    ast_append(val_ref_u_rr, ast_from(u_ref_ref, TK_VAL));
    ast_append(val_ref_u_rr, ast_dup(ref_u_rr));
    EXPECT_EQ(DISPATCH_THIS_VAL, cap_dispatch_this(val_ref_u_rr, false));
    ast_free_unattached(val_ref_u_rr);

    ast_t* val_u_rr = ast_from(u_ref_ref, TK_ARROW);
    ast_append(val_u_rr, ast_from(u_ref_ref, TK_VAL));
    ast_append(val_u_rr, ast_dup(u_ref_ref));
    ast_t* ref_val_u_rr = ast_from(u_ref_ref, TK_ARROW);
    ast_append(ref_val_u_rr, ast_from(u_ref_ref, TK_REF));
    ast_append(ref_val_u_rr, ast_dup(val_u_rr));
    EXPECT_EQ(DISPATCH_THIS_VAL, cap_dispatch_this(ref_val_u_rr, false));
    ast_free_unattached(ref_val_u_rr);

    ast_t* isect_val_arrow = ast_from(u_ref_ref, TK_ISECTTYPE);
    ast_append(isect_val_arrow, val_u_rr);
    ast_append(isect_val_arrow, ast_dup(i2_box));
    EXPECT_EQ(DISPATCH_THIS_VAL, cap_dispatch_this(isect_val_arrow, false));
    ast_free_unattached(isect_val_arrow);

    ast_t* dt_rr = ast_from(u_ref_ref, TK_DISPATCHTHIS);
    ast_append(dt_rr, ast_dup(u_ref_ref));
    ast_t* isect_dt_rr = ast_from(u_ref_ref, TK_ISECTTYPE);
    ast_append(isect_dt_rr, dt_rr);
    ast_append(isect_dt_rr, ast_dup(i2_box));
    EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(isect_dt_rr, false));
    ast_free_unattached(isect_dt_rr);

    // An intersection of concrete arrows, and of a dispatched `this` with a
    // concrete member, both reduce.
    ast_t* isect_arrows = ast_from(u_ref_ref, TK_ISECTTYPE);
    ast_append(isect_arrows, ast_dup(ref_u_rr));
    ast_append(isect_arrows, ref_u_rr);
    EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(isect_arrows, false));
    ast_free_unattached(isect_arrows);

    ast_t* dt_u = ast_from(u_ref_val, TK_DISPATCHTHIS);
    ast_append(dt_u, ast_dup(u_ref_val));
    ast_t* isect_dt = ast_from(u_ref_val, TK_ISECTTYPE);
    ast_append(isect_dt, dt_u);
    ast_append(isect_dt, ast_dup(i2_box));
    EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(isect_dt, false));
    ast_free_unattached(isect_dt);

    // `viewpoint_dispatch_this` removes a repeated union member, so `(A | A)`
    // gives `this(A)`.
    ast_t* u_aa = ast_from(a_open, TK_UNIONTYPE);
    ast_append(u_aa, ast_dup(a_open));
    ast_append(u_aa, ast_dup(a_open));
    ast_t* aa_dt = viewpoint_dispatch_this(u_aa, false, u_aa, &opt);
    ASSERT_NE((void*)NULL, aa_dt);
    ASSERT_EQ(TK_DISPATCHTHIS, ast_id(aa_dt));
    EXPECT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(aa_dt)));
    ast_free_unattached(aa_dt);
    ast_free_unattached(u_aa);

    // A member that is a dispatched `this` of the other kind stays as it is,
    // and one of the same kind gives its receiver to the union.
    ast_t* kept_a = ast_from(a_open, TK_DISPATCHTHIS_KEPT);
    ast_append(kept_a, ast_dup(a_open));
    ast_t* u_kept = ast_from(a_open, TK_UNIONTYPE);
    ast_append(u_kept, kept_a);
    ast_append(u_kept, ast_dup(c_ref));
    ast_t* kept_dt = viewpoint_dispatch_this(u_kept, false, u_kept, &opt);
    ASSERT_NE((void*)NULL, kept_dt);
    ASSERT_EQ(TK_DISPATCHTHIS, ast_id(kept_dt));
    ASSERT_EQ(TK_UNIONTYPE, ast_id(ast_child(kept_dt)));
    EXPECT_EQ(TK_DISPATCHTHIS_KEPT, ast_id(ast_child(ast_child(kept_dt))));
    ast_free_unattached(kept_dt);
    ast_free_unattached(u_kept);

    ast_t* same_a = ast_from(a_open, TK_DISPATCHTHIS);
    ast_append(same_a, ast_dup(a_open));
    ast_t* u_same = ast_from(a_open, TK_UNIONTYPE);
    ast_append(u_same, same_a);
    ast_append(u_same, ast_dup(c_ref));
    ast_t* same_dt = viewpoint_dispatch_this(u_same, false, u_same, &opt);
    ASSERT_NE((void*)NULL, same_dt);
    ASSERT_EQ(TK_DISPATCHTHIS, ast_id(same_dt));
    ASSERT_EQ(TK_UNIONTYPE, ast_id(ast_child(same_dt)));
    EXPECT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(ast_child(same_dt))));
    ast_free_unattached(same_dt);
    ast_free_unattached(u_same);
  }
}


// Builds a union, an intersection or an arrow from copies of `members`.
static ast_t* build_type(token_id id, std::initializer_list<ast_t*> members)
{
  ast_t* type = ast_from(*members.begin(), id);

  for(ast_t* member : members)
    ast_append(type, ast_dup(member));

  return type;
}

// Builds types and frees them at the end of the test.
class TypeBuilder
{
public:
  ~TypeBuilder()
  {
    for(ast_t* type : types)
      ast_free_unattached(type);
  }

  ast_t* operator()(token_id id, std::initializer_list<ast_t*> members)
  {
    types.push_back(build_type(id, members));
    return types.back();
  }

private:
  std::vector<ast_t*> types;
};

// The CAP_DISPATCH_MASK_* bits that `this` can have in a call on `recv`, or
// CAP_DISPATCH_MASK_NONE if they can't be listed.
static uint8_t listed_this_caps(ast_t* recv, bool kept, pass_opt_t* opt)
{
  ast_t* d = ast_from(recv, kept ? TK_DISPATCHTHIS_KEPT : TK_DISPATCHTHIS);
  ast_append(d, ast_dup(recv));
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  uint8_t mask = CAP_DISPATCH_MASK_NONE;

  if(viewpoint_possible_caps(d, caps, ephs, &count, opt))
  {
    for(int i = 0; i < count; i++)
      mask |= cap_box_this_mask(caps[i], ephs[i], false);
  }

  ast_free_unattached(d);
  return mask;
}

// The number of instantiations of `this(recv)->target` when `ref` is split, or
// -1 if they can't all be found.
static int split_count(ast_t* recv, ast_t* target, ast_t* ref, pass_opt_t* opt)
{
  ast_t* arrow = ast_from(recv, TK_ARROW);
  ast_t* d = ast_from(recv, TK_DISPATCHTHIS);
  ast_append(d, ast_dup(recv));
  ast_append(arrow, d);
  ast_append(arrow, ast_dup(target));
  ast_t* r = NULL;
  int count = -1;

  if(viewpoint_reifytypeparam_pair(arrow, NULL, ref, NULL, &r, NULL, opt))
  {
    count = (int)ast_childcount(r);
    viewpoint_reify_free(r, NULL);
  }

  ast_free_unattached(arrow);
  return count;
}

TEST_F(UnionReceiverTest, OpenDispatchedThisProbeThatGivesUp)
{
  // `A` has three capabilities, and four sets of two or more of them, which
  // makes seven instantiations. Each `(T->T)->C ref` uses up part of the limit
  // on splitting. After the limit, tag is listed for `T->T`, although it never
  // occurs, so the instantiations can't all be found.
  const char* src =
    "trait HasStr\n"
    "  fun box str(): this->String ref\n"
    "class C is HasStr\n"
    "  let _s: String ref = String\n"
    "  new create() => None\n"
    "  fun box str(): this->String ref => _s\n"
    "class O\n"
    "primitive P\n"
    "  fun f[A: HasStr #read, T: (O iso | O box)](\n"
    "    a: A,\n"
    "    t: T,\n"
    "    c: C ref,\n"
    "    s: String ref)\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* a = type_of("a");
  ast_t* t = type_of("t");
  ast_t* t_t = build_type(TK_ARROW, {t, t});
  ast_t* arm = build_type(TK_ARROW, {t_t, type_of("c")});

  for(int arms = 1; arms <= 201; arms += 100)
  {
    ast_t* u = build_type(TK_UNIONTYPE, {a});

    for(int i = 0; i < arms; i++)
      ast_append(u, ast_dup(arm));

    EXPECT_EQ((arms <= 101) ? 7 : -1, split_count(u, type_of("s"), a, &opt)) <<
      arms;
    ast_free_unattached(u);
  }

  ast_free_unattached(t_t);
  ast_free_unattached(arm);
}

TEST_F(UnionReceiverTest, OpenDispatchedThisProbeListsTag)
{
  // `U` can only be a `T` that is an `O #read`, so `T` is never a tag here. But
  // tag is listed for `T` when `T->C ref` is evaluated without `U`, so the
  // instantiations can't all be found.
  const char* src =
    "trait HasStr\n"
    "  fun box str(): this->String ref\n"
    "class C is HasStr\n"
    "  let _s: String ref = String\n"
    "  new create() => None\n"
    "  fun box str(): this->String ref => _s\n"
    "class O\n"
    "primitive P\n"
    "  fun f[A: HasStr #read, T: O #any, U: (T & O #read)](\n"
    "    a: A,\n"
    "    t: T,\n"
    "    u: U,\n"
    "    c: C ref,\n"
    "    s: String ref)\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* a = type_of("a");
  ast_t* t = type_of("t");
  ast_t* u = type_of("u");
  ast_t* t_c = build_type(TK_ARROW, {t, type_of("c")});
  ast_t* recv = build_type(TK_UNIONTYPE, {a, t_c, u});
  EXPECT_EQ(-1, split_count(recv, type_of("s"), a, &opt));
  ast_free_unattached(recv);

  // Without `U`, `T` can be a tag, but it can also be readable. So the
  // instantiations can't all be found here either: with a union on the right
  // side of the arrow, and with an arrow that is split for each capability of
  // `T`.
  ast_t* c_or_s = build_type(TK_UNIONTYPE, {type_of("c"), type_of("s")});
  ast_t* t_union = build_type(TK_ARROW, {t, c_or_s});
  recv = build_type(TK_UNIONTYPE, {a, t_union});
  EXPECT_EQ(-1, split_count(recv, type_of("s"), a, &opt));
  ast_free_unattached(recv);
  ast_t* t_t = build_type(TK_ARROW, {t, t});
  ast_t* t_t_c = build_type(TK_ARROW, {t_t, type_of("c")});
  recv = build_type(TK_UNIONTYPE, {a, t_t_c});
  EXPECT_EQ(-1, split_count(recv, type_of("s"), a, &opt));
  ast_free_unattached(recv);

  // A receiver that is always unreadable has no instantiation to miss.
  ast_t* tag = ast_from(a, TK_TAG);
  ast_t* tag_c = build_type(TK_ARROW, {tag, type_of("c")});
  recv = build_type(TK_UNIONTYPE, {a, tag_c});
  EXPECT_EQ(3, split_count(recv, type_of("s"), a, &opt));
  ast_free_unattached(recv);

  for(ast_t* type : {c_or_s, t_union, t_t, t_t_c, tag, tag_c, t_c})
    ast_free_unattached(type);
}

TEST_F(UnionReceiverTest, OpenDispatchedThisProbeUnknownMember)
{
  // `A` has seven instantiations. They can only be found if the capability of
  // `this` is known for each of them, or if it is known that there is none.
  const char* src =
    "trait HasStr\n"
    "  fun box str(): this->String ref\n"
    "trait I\n"
    "class C\n"
    "class D\n"
    "class O is I\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f[A: HasStr #read, T: (O #any & (I iso | I ref)),\n"
    "    Y: (O #any & (I box | I tag)), Z: O #any, N: Any #read,\n"
    "    R: O #read](\n"
    "    a: A,\n"
    "    t: T,\n"
    "    y: Y,\n"
    "    z: Z,\n"
    "    n: N,\n"
    "    r: R,\n"
    "    c: C ref,\n"
    "    c_val: C val,\n"
    "    c_tag: C tag,\n"
    "    c_isoe: C iso^,\n"
    "    d_iso: D iso,\n"
    "    tup: (C ref, D val))\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* a = type_of("a");
  ast_t* t = type_of("t");
  ast_t* z = type_of("z");
  ast_t* c = type_of("c");
  ast_t* tag = ast_from(a, TK_TAG);
  TypeBuilder build;
  auto count = [&](ast_t* recv) { return split_count(recv, c, a, &opt); };

  // `T->Y` is always a tag if `T` is an iso, and a box or a tag if `T` is a
  // ref. So `(T->Y)->C ref` is unreadable for iso, and unknown for ref.
  ast_t* t_y = build(TK_ARROW, {t, type_of("y")});
  ast_t* t_y_c = build(TK_ARROW, {t_y, c});
  EXPECT_EQ(7, count(build(TK_UNIONTYPE, {a, t})));
  EXPECT_EQ(-1, count(build(TK_UNIONTYPE, {a, t, t_y_c})));

  // `A & D iso` is empty, but with an `iso^` member there can be a capability
  // that satisfies all three.
  ast_t* z_c = build(TK_ARROW, {z, type_of("c_isoe")});
  ast_t* d_iso = type_of("d_iso");
  EXPECT_EQ(-1, count(build(TK_ISECTTYPE, {a, z_c, d_iso})));
  EXPECT_EQ(-1, count(build(TK_ISECTTYPE, {a, d_iso, z_c})));

  // A receiver that can be a tuple.
  EXPECT_EQ(-1, count(build(TK_UNIONTYPE, {a, type_of("n")})));
  EXPECT_EQ(7, count(build(TK_UNIONTYPE, {a, type_of("r")})));

  // These receivers have no capability for `this`, whatever `A` is. That leaves
  // the three instantiations where `A` isn't a union.
  ast_t* empty = build(TK_ISECTTYPE, {c, type_of("c_val")});
  ast_t* c_tag = type_of("c_tag");
  ast_t* c_iso = ast_dup(type_of("c_isoe"));
  ast_setid(ast_childidx(c_iso, 4), TK_ALIASED);
  EXPECT_EQ(3, count(build(TK_UNIONTYPE, {a, type_of("tup")})));
  ast_t* r_tup = build(TK_ARROW, {type_of("r"), type_of("tup")});
  EXPECT_EQ(3, count(build(TK_UNIONTYPE, {a, r_tup})));
  EXPECT_EQ(3, count(build(TK_ISECTTYPE, {a, empty})));
  EXPECT_EQ(3, count(build(TK_UNIONTYPE, {a, build(TK_ARROW, {c_tag, c})})));
  EXPECT_EQ(3, count(build(TK_UNIONTYPE, {a, build(TK_ARROW, {c_iso, c})})));

  // One member is always unreadable, and the other one can't be listed, because
  // its receiver can be a tuple. The order of the two makes no difference.
  ast_t* this_n = build(TK_DISPATCHTHIS, {type_of("n")});
  ast_t* unknown = build(TK_ARROW, {this_n, c});
  ast_t* always = build(TK_ARROW, {tag, c});
  EXPECT_EQ(-1, count(build(TK_UNIONTYPE, {a, unknown})));
  EXPECT_EQ(3, count(build(TK_UNIONTYPE, {a, always})));

  for(ast_t* left : {build(TK_ISECTTYPE, {unknown, always}),
    build(TK_ISECTTYPE, {always, unknown})})
  {
    ast_t* view = build(TK_ARROW, {left, c});
    EXPECT_EQ(3, count(build(TK_UNIONTYPE, {a, view})));
  }

  ast_free_unattached(c_iso);
  ast_free_unattached(tag);
}

TEST_F(UnionReceiverTest, OpenDispatchedThisSharedParameterRightOfArrow)
{
  // `A` is one class, so the members of `A | A->O iso` have the same capability
  // for `this` at each capability of `A`. `N` can be a union of `I ref` and
  // `I val`, which gives box.
  const char* src =
    "trait I\n"
    "class C is I\n"
    "  new create() => None\n"
    "class O\n"
    "primitive P\n"
    "  fun f[A: (C #any & (I ref | I val)), N: (I ref | I val)](\n"
    "    a: A,\n"
    "    n: N,\n"
    "    o: O iso)\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* a = type_of("a");
  ast_t* n = type_of("n");
  ast_t* ref = ast_from(a, TK_REF);

  for(ast_t* param : {a, n})
  {
    ast_t* view = build_type(TK_ARROW, {param, type_of("o")});
    ast_t* right = build_type(TK_UNIONTYPE, {param, view});
    ast_t* recv = build_type(TK_ARROW, {ref, right});
    uint8_t expected = CAP_DISPATCH_MASK_REF | CAP_DISPATCH_MASK_VAL;

    if(param == n)
      expected |= CAP_DISPATCH_MASK_BOX;

    EXPECT_EQ(expected, listed_this_caps(recv, false, &opt));

    for(ast_t* type : {view, right, recv})
      ast_free_unattached(type);
  }

  ast_free_unattached(ref);
}

TEST_F(UnionReceiverTest, OpenDispatchedThisInConstraint)
{
  // The capability sets of `W` and `V` have only val in common, so only val is
  // listed for `ref->(W & V)`. But `W` can be tag and `V` can be ref, which
  // gives ref. Then `C ref | ref->(W & V)` is all ref, although the listed
  // capabilities give box. So any of the listed capabilities can occur
  // together, which gives ref, val and box.
  const char* src =
    "trait I\n"
    "trait J\n"
    "class C is (I & J)\n"
    "  new create() => None\n"
    "class D is (I & J)\n"
    "primitive P\n"
    "  fun f[W: I #share, V: I #read, X: I #any,\n"
    "    S: (C #any & (I ref | I val | I tag)),\n"
    "    T: (C #any & (J ref | J val | J box))](\n"
    "    w: W,\n"
    "    v: V,\n"
    "    x: X,\n"
    "    s: S,\n"
    "    t: T,\n"
    "    c: C ref,\n"
    "    cv: C val,\n"
    "    cb: C box,\n"
    "    db: D box,\n"
    "    dr: D ref,\n"
    "    j: J box)\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* c = type_of("c");
  ast_t* ref = ast_from(c, TK_REF);
  ast_t* w_v = build_type(TK_ISECTTYPE, {type_of("w"), type_of("v")});
  ast_t* view = build_type(TK_ARROW, {ref, w_v});
  ast_t* c_or_view = build_type(TK_UNIONTYPE, {c, view});
  ast_t* recv = build_type(TK_ISECTTYPE, {c_or_view, type_of("j")});
  ast_t* def = ast_dup((ast_t*)ast_data(type_of("x")));
  ast_t* constraint = ast_childidx(def, 1);
  ast_replace(&constraint, build_type(TK_DISPATCHTHIS, {recv}));
  EXPECT_EQ(CAPSET_READ, typeparam_capset(def));

  ast_t* this_recv = build_type(TK_DISPATCHTHIS, {recv});
  ast_t* this_c = build_type(TK_ARROW, {this_recv, c});
  constraint = ast_childidx(def, 1);
  ast_replace(&constraint, ast_dup(this_c));
  capset_status_t status;
  EXPECT_EQ(CAPSET_READ, guard_constraint_exact_capset(def, &opt, false,
    &status));
  EXPECT_TRUE(capset_status_is_decided(status));

  // `S` and `T` have ref and val in common, so only those are listed for
  // `ref->(S & T)`. But if `S` is tag and `T` is box, it is box. The union next
  // to it has to make up for that, although all its members are box.
  ast_t* s_t = build_type(TK_ISECTTYPE, {type_of("s"), type_of("t")});
  ast_t* view_s_t = build_type(TK_ARROW, {ref, s_t});
  ast_t* boxes = build_type(TK_UNIONTYPE, {type_of("cb"), type_of("db")});
  ast_t* recv_box = build_type(TK_ISECTTYPE, {boxes, view_s_t});
  ast_t* this_box = build_type(TK_DISPATCHTHIS, {recv_box});
  ast_t* this_box_c = build_type(TK_ARROW, {this_box, c});
  constraint = ast_childidx(def, 1);
  ast_replace(&constraint, ast_dup(this_box));
  EXPECT_EQ(CAPSET_READ, typeparam_capset(def));
  constraint = ast_childidx(def, 1);
  ast_replace(&constraint, ast_dup(this_box_c));
  EXPECT_EQ(CAPSET_READ, guard_constraint_exact_capset(def, &opt, false,
    &status));

  // The same on the right side of an arrow that has the union on its left side.
  ast_t* refs = build_type(TK_UNIONTYPE, {c, type_of("dr")});
  ast_t* right = build_type(TK_UNIONTYPE, {view_s_t});
  ast_t* recv_refs = build_type(TK_ARROW, {refs, right});
  constraint = ast_childidx(def, 1);
  ast_replace(&constraint, build_type(TK_DISPATCHTHIS, {recv_refs}));
  EXPECT_EQ(CAPSET_READ, typeparam_capset(def));

  // A failed evaluation also gives ref, val and box. This receiver gives only
  // val and box, which shows that the evaluation succeeds.
  ast_t* val_or_box = build_type(TK_UNIONTYPE, {type_of("cv"), type_of("cb")});
  ast_t* recv_vb = build_type(TK_ISECTTYPE, {val_or_box, type_of("j")});
  constraint = ast_childidx(def, 1);
  ast_replace(&constraint, build_type(TK_DISPATCHTHIS, {recv_vb}));
  EXPECT_EQ(CAPSET_VAL | CAPSET_BOX, typeparam_capset(def));

  for(ast_t* type : {ref, w_v, view, c_or_view, recv, this_recv, this_c,
    s_t, view_s_t, boxes, recv_box, this_box, this_box_c, refs, right,
    recv_refs, val_or_box, recv_vb, def})
    ast_free_unattached(type);
}

// Lists the capabilities in the array of token_id that `ctx` points to, which
// ends with TK_NONE.
static cap_dispatch_status_t listed_leaf_caps(ast_t* node, token_id* caps,
  token_id* ephs, int* count, void* ctx)
{
  (void)node;

  for(const token_id* cap = (const token_id*)ctx; *cap != TK_NONE; cap++)
  {
    caps[*count] = *cap;
    ephs[*count] = TK_NONE;
    (*count)++;
  }

  return CAP_DISPATCH_OK;
}

static bool never_union(ast_t* tp_ref, void* ctx)
{
  (void)tp_ref;
  (void)ctx;
  return false;
}

TEST_F(UnionReceiverTest, OpenDispatchedThisViewThroughTag)
{
  const char* src =
    "trait I\n"
    "class C is I\n"
    "  new create() => None\n"
    "class D\n"
    "primitive P\n"
    "  fun f[T: (C #any & I #any), S: (C #any & (I ref | I val))](\n"
    "    t: T,\n"
    "    s: S,\n"
    "    c: C ref,\n"
    "    c_box: C box,\n"
    "    i: I val,\n"
    "    i_ref: I ref,\n"
    "    d: D ref)\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* t = type_of("t");
  ast_t* c = type_of("c");
  ast_t* c_or_d = build_type(TK_UNIONTYPE, {c, type_of("d")});
  ast_t* recv = build_type(TK_ARROW, {t, c_or_d});

  // `T->(C ref | D ref)` is only unreadable if `T` is always a tag.
  token_id ref_or_tag[] = {TK_REF, TK_TAG, TK_NONE};
  token_id only_tag[] = {TK_TAG, TK_NONE};
  cap_dispatch_ops_t ops;
  memset(&ops, 0, sizeof(ops));
  ops.leaf_caps = listed_leaf_caps;
  ops.tp_can_be_union = never_union;
  ops.leaf_lists_all = true;
  uint8_t mask;

  ops.ctx = ref_or_tag;
  EXPECT_EQ(CAP_DISPATCH_UNKNOWN,
    cap_dispatch_mask_eval(recv, false, &ops, &mask));
  EXPECT_EQ(CAP_DISPATCH_MASK_NONE, mask);
  ops.ctx = only_tag;
  EXPECT_EQ(CAP_DISPATCH_UNREADABLE,
    cap_dispatch_mask_eval(recv, false, &ops, &mask));
  EXPECT_EQ(CAP_DISPATCH_MASK_NONE, mask);

  ops.skip_unreadable = true;
  EXPECT_EQ(CAP_DISPATCH_UNREADABLE,
    cap_dispatch_mask_eval(recv, false, &ops, &mask));
  ops.ctx = ref_or_tag;
  EXPECT_EQ(CAP_DISPATCH_OK, cap_dispatch_mask_eval(recv, false, &ops, &mask));
  EXPECT_EQ(CAP_DISPATCH_MASK_REF, mask);

  // `T` is a tag in only one of its instantiations, so the others are listed.
  ast_t* t_c = build_type(TK_ARROW, {t, c});
  ast_t* this_t_c = build_type(TK_DISPATCHTHIS, {t_c});
  ast_t* view = build_type(TK_ARROW, {this_t_c, type_of("d")});
  ast_t* t_or_view = build_type(TK_UNIONTYPE, {t, view});
  ast_t* this_both = build_type(TK_DISPATCHTHIS, {t_or_view});
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  EXPECT_TRUE(viewpoint_readable_caps(this_both, caps, ephs, &count, &opt));
  EXPECT_EQ(3, count);

  // `(T->C box)->D ref` is unreadable if `T` is an iso or a tag, which are the
  // first and the last that are listed.
  TypeBuilder build;
  ast_t* t_box = build(TK_ARROW, {t, type_of("c_box")});
  ast_t* view_box = build(TK_ARROW, {t_box, type_of("d")});
  count = 0;
  EXPECT_TRUE(viewpoint_readable_caps(build(TK_DISPATCHTHIS,
    {build(TK_UNIONTYPE, {t, view_box})}), caps, ephs, &count, &opt));
  EXPECT_EQ(2, count);

  // `this(T->C ref)->(T->D ref)` is split as an arrow and not as a union.
  ast_t* t_d = build(TK_ARROW, {t, type_of("d")});
  count = 0;
  EXPECT_TRUE(viewpoint_readable_caps(build(TK_ARROW, {this_t_c, t_d}), caps,
    ephs, &count, &opt));
  EXPECT_LT(0, count);

  // If the capabilities of one instantiation can't be listed, none are: `S` is
  // a ref or a val, and as a val it can't be an `I ref`.
  ast_t* s = type_of("s");
  ast_t* s_ref = build_type(TK_ISECTTYPE, {s, type_of("i_ref")});
  ast_t* this_s_ref = build_type(TK_DISPATCHTHIS, {s_ref});
  ast_t* view_ref = build_type(TK_ARROW, {this_s_ref, type_of("d")});
  ast_t* s_or_view = build_type(TK_UNIONTYPE, {s, view_ref});
  ast_t* this_s = build_type(TK_DISPATCHTHIS, {s_or_view});
  count = 0;
  EXPECT_FALSE(viewpoint_readable_caps(this_s, caps, ephs, &count, &opt));

  // A type parameter without a capability has no instantiation, and neither has
  // a type that it is part of.
  token_id no_cap[] = {TK_NONE};
  ops.skip_unreadable = false;
  ops.ctx = no_cap;
  ast_t* t_and_val = build_type(TK_ISECTTYPE, {t, type_of("i")});
  ast_t* c_or_none = build_type(TK_UNIONTYPE, {c, t_and_val});

  for(ast_t* type : {recv, t_and_val, c_or_none})
  {
    EXPECT_EQ(CAP_DISPATCH_OK,
      cap_dispatch_mask_eval(type, false, &ops, &mask));
    EXPECT_EQ(CAP_DISPATCH_MASK_NONE, mask);
  }

  for(ast_t* type : {s_ref, this_s_ref, view_ref, s_or_view, this_s, t_and_val,
    c_or_none})
    ast_free_unattached(type);

  for(ast_t* type : {c_or_d, recv, t_c, this_t_c, view, t_or_view, this_both})
    ast_free_unattached(type);
}

TEST_F(UnionReceiverTest, OpenDispatchedThisLinkedSides)
{
  const char* src =
    "trait HasStr\n"
    "  fun box str(): this->String ref\n"
    "trait I\n"
    "trait J\n"
    "class C is (HasStr & I & J)\n"
    "  new create() => None\n"
    "  fun box str(): this->String ref => recover String end\n"
    "class D is I\n"
    "class O\n"
    "type Tup is (C ref, D val)\n"
    "primitive P\n"
    "  fun f[A: HasStr #read, B: (A & C #read), N: Any #read,\n"
    "    T: (O iso | O box), S: (C #any & (I ref | I val))](\n"
    "    a: A,\n"
    "    b: B,\n"
    "    n: N,\n"
    "    t: T,\n"
    "    s: S,\n"
    "    tup: Tup,\n"
    "    c: C ref,\n"
    "    c_val: C val,\n"
    "    c_trn: C trn,\n"
    "    d: D ref,\n"
    "    d_trn: D trn,\n"
    "    i_ref: I ref,\n"
    "    i_val: I val,\n"
    "    o: O ref,\n"
    "    o_iso: O iso)\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* a = type_of("a");
  ast_t* t = type_of("t");
  ast_t* s = type_of("s");
  ast_t* c = type_of("c");
  ast_t* ref = ast_from(a, TK_REF);
  TypeBuilder build;
  auto count = [&](ast_t* recv) { return split_count(recv, c, a, &opt); };
  auto caps = [&](ast_t* recv) { return listed_this_caps(recv, false, &opt); };

  // `B` has the capability of `A`, so it is replaced together with `A`. `N` can
  // be a tuple, so the instantiations can't all be found.
  EXPECT_LT(0, count(build(TK_UNIONTYPE, {a, type_of("b")})));
  EXPECT_EQ(-1, count(build(TK_UNIONTYPE, {a, type_of("b"), type_of("n")})));

  // `T` has the same capability on both sides of `T->(T | O ref)`. So a box is
  // never seen through an iso, which would give a tag.
  ast_t* t_or_o = build(TK_UNIONTYPE, {t, type_of("o")});
  ast_t* t_view = build(TK_ARROW, {t, t_or_o});
  ast_t* c_or_d = build(TK_UNIONTYPE, {c, type_of("d")});
  EXPECT_EQ(CAP_DISPATCH_MASK_REF | CAP_DISPATCH_MASK_BOX,
    caps(build(TK_ARROW, {t_view, c_or_d})));

  // An alternative with no capability, before and after one that has one.
  ast_t* s_val = build(TK_ISECTTYPE, {s, type_of("i_val")});
  ast_t* s_ref = build(TK_ISECTTYPE, {s, type_of("i_ref")});
  ast_t* s_c = build(TK_ISECTTYPE, {s, c});
  ast_t* s_cval = build(TK_ISECTTYPE, {s, type_of("c_val")});
  EXPECT_EQ(CAP_DISPATCH_MASK_VAL, caps(build(TK_UNIONTYPE, {s_cval, s_val})));
  EXPECT_EQ(CAP_DISPATCH_MASK_REF, caps(build(TK_UNIONTYPE, {s_c, s_ref})));

  // Each capability of `this` is an alternative. The view is only unreadable
  // when `this` is box.
  ast_t* this_ = ast_from(a, TK_THISTYPE);
  ast_t* this_iso = build(TK_ARROW, {this_, type_of("o_iso")});
  ast_t* this_c = build(TK_ARROW, {this_, c});
  ast_t* views = build(TK_ARROW, {this_iso, this_c});
  EXPECT_EQ(-1, count(build(TK_ISECTTYPE, {a, views})));

  // The result for `Tup` is the same each time it is used.
  ast_t* t_tup = build(TK_ARROW, {t, type_of("tup")});
  ast_t* t_t_tup = build(TK_ARROW, {t, t_tup});
  EXPECT_EQ(3, count(build(TK_ISECTTYPE, {a, t_t_tup})));

  // `ref->(C trn | D trn)` is trn, and consumed it is trn^.
  ast_t* trns = build(TK_UNIONTYPE, {type_of("c_trn"), type_of("d_trn")});
  ast_t* ref_trns = build(TK_ARROW, {ref, trns});
  EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(ref_trns, false));
  ASSERT_TRUE(arrow_mods_append(ref_trns, CAP_EPH_CONSUME, ref_trns));
  EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(ref_trns, false));

  ast_free_unattached(this_);
  ast_free_unattached(ref);
}

TEST_F(UnionReceiverTest, OpenDispatchedThisUnionLeft)
{
  const char* src =
    "trait I\n"
    "class C is I\n"
    "class D is I\n"
    "class E is I\n"
    "primitive P\n"
    "  fun f[X: I #any, T: I #read, S: (C #any & (I val | I tag)),\n"
    "    R: (C #any & (I ref | I val))](\n"
    "    x: X,\n"
    "    t: T,\n"
    "    s: S,\n"
    "    c: C ref,\n"
    "    c_iso: C iso^,\n"
    "    d: D ref,\n"
    "    d_iso: D iso^,\n"
    "    d_val: D val,\n"
    "    e_val: E val,\n"
    "    i: I box,\n"
    "    r: R)\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* c = type_of("c");
  ast_t* s = type_of("s");
  TypeBuilder build;
  ast_t* ref_val = build(TK_UNIONTYPE, {c, type_of("d_val")});

  // `(C ref | D val)->C iso^` is `C val`, because a `C iso^` is one. A `D iso^`
  // and an `E val` stay apart.
  ast_t* iso_view = build(TK_ARROW, {ref_val, type_of("c_iso")});
  EXPECT_EQ(DISPATCH_THIS_VAL, cap_dispatch_this(iso_view, false));
  ast_t* iso_val = build(TK_UNIONTYPE, {type_of("d_iso"), type_of("e_val")});
  ast_t* two_types = build(TK_ARROW, {c, iso_val});
  EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(two_types, false));
  ast_t* in_isect = build(TK_ISECTTYPE, {iso_val, type_of("i")});
  EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(in_isect, false));

  // In a constraint, a view of a mix is never all ref. A view through a mix
  // counts as one through each of its members too.
  ast_t* def = ast_dup((ast_t*)ast_data(type_of("x")));
  ast_t* mix_view = build(TK_ARROW, {type_of("t"), ref_val});
  ast_t* view_mix = build(TK_ARROW, {ref_val, build(TK_UNIONTYPE, {c,
    type_of("d")})});
  ast_t* constraint = ast_childidx(def, 1);
  ast_replace(&constraint, ast_dup(build(TK_DISPATCHTHIS, {mix_view})));
  EXPECT_EQ(CAPSET_VAL | CAPSET_BOX, typeparam_capset(def));
  constraint = ast_childidx(def, 1);
  ast_replace(&constraint, ast_dup(build(TK_DISPATCHTHIS, {view_mix})));
  EXPECT_EQ(CAPSET_READ, typeparam_capset(def));
  ast_free_unattached(def);

  // An unreadable alternative is ignored if another has no capability. If `S`
  // is a val, no member of the inner union has one.
  ast_t* c_view = build(TK_ISECTTYPE, {build(TK_ARROW, {s, c}), c});
  ast_t* d_view = build(TK_ISECTTYPE, {build(TK_ARROW, {s, type_of("d")}), c});
  ast_t* inner = build(TK_DISPATCHTHIS, {build(TK_UNIONTYPE, {c_view,
    d_view})});

  // The same, but the unreadable alternative is the first: `R` as a ref.
  ast_t* r_c = build(TK_ISECTTYPE, {type_of("r"), c});
  ast_t* tag = ast_from(c, TK_TAG);
  ast_t* r_c_view = build(TK_ISECTTYPE, {r_c, build(TK_ARROW, {tag, c})});
  ast_t* inner2 = build(TK_DISPATCHTHIS, {build(TK_UNIONTYPE, {r_c,
    r_c_view})});
  ast_free_unattached(tag);

  for(ast_t* member : {inner, inner2})
  {
    ast_t* recv = build(TK_DISPATCHTHIS, {build(TK_UNIONTYPE, {c, member})});
    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;
    ASSERT_TRUE(viewpoint_readable_caps(recv, caps, ephs, &count, &opt));
    ASSERT_EQ(1, count);
    EXPECT_EQ(TK_REF, caps[0]);
  }
}

TEST_F(UnionReceiverTest, OpenDispatchedThisAliasInTwoPlaces)
{
  const char* src =
    "trait I\n"
    "trait J\n"
    "class C is (I & J)\n"
    "class D\n"
    "type Both is (C ref | C val)\n"
    "type Trn is C trn^\n"
    "primitive P\n"
    "  fun f[X: I #any](\n"
    "    x: X,\n"
    "    both: Both,\n"
    "    trn': Trn,\n"
    "    c: C ref,\n"
    "    d: D ref,\n"
    "    j: J box)\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* both = type_of("both");
  ast_t* trn = type_of("trn'");
  ast_t* d = type_of("d");
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(both));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(trn));

  // As a constraint, `Both` inside an intersection can be all ref, all val or a
  // mix. On its own it is always a mix.
  ast_t* in_isect = build_type(TK_ISECTTYPE, {both, type_of("j")});
  ast_t* two = build_type(TK_UNIONTYPE, {in_isect, both});
  ast_t* def = ast_dup((ast_t*)ast_data(type_of("x")));
  ast_t* constraint = ast_childidx(def, 1);
  ast_replace(&constraint, build_type(TK_DISPATCHTHIS, {in_isect}));
  EXPECT_EQ(CAPSET_READ, typeparam_capset(def));
  constraint = ast_childidx(def, 1);
  ast_replace(&constraint, build_type(TK_DISPATCHTHIS, {two}));
  EXPECT_EQ(CAPSET_BOX, typeparam_capset(def));

  ast_t* this_two = build_type(TK_DISPATCHTHIS, {two});
  constraint = ast_childidx(def, 1);
  ast_replace(&constraint, build_type(TK_ARROW, {this_two, type_of("c")}));
  capset_status_t status;
  EXPECT_EQ(CAPSET_BOX, guard_constraint_exact_capset(def, &opt, false,
    &status));

  // `trn^` gives ref for `.` and box for `.>`, also through the same alias.
  ast_t* this_trn = build_type(TK_DISPATCHTHIS, {trn});
  ast_t* kept_trn = build_type(TK_DISPATCHTHIS_KEPT, {trn});
  ast_t* by_dot = build_type(TK_ARROW, {this_trn, d});
  ast_t* by_chain = build_type(TK_ARROW, {kept_trn, d});
  ast_t* dots = build_type(TK_UNIONTYPE, {by_dot, by_chain});
  EXPECT_EQ(CAP_DISPATCH_MASK_REF, listed_this_caps(by_dot, false, &opt));
  EXPECT_EQ(CAP_DISPATCH_MASK_BOX, listed_this_caps(by_chain, false, &opt));
  EXPECT_EQ(CAP_DISPATCH_MASK_BOX, listed_this_caps(dots, false, &opt));

  for(ast_t* type : {in_isect, two, def, this_two, this_trn, kept_trn, by_dot,
    by_chain, dots})
    ast_free_unattached(type);
}

TEST_F(UnionReceiverTest, OpenDispatchedThisCombinations)
{
  const char* src =
    "interface I\n"
    "interface J\n"
    "class C is (I & J)\n"
    "class D is (I & J)\n"
    "primitive P\n"
    "  fun f[T: I #any, V: I #read](\n"
    "    t: T,\n"
    "    v: V,\n"
    "    c_ref: C ref,\n"
    "    c_val: C val,\n"
    "    c_tag: C tag,\n"
    "    d_ref: D ref,\n"
    "    d_val: D val,\n"
    "    j_box: J box,\n"
    "    tup: (C ref, D val))\n"
    "  => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(src, "expr"));
  ast_t* t = type_of("t");
  ast_t* v = type_of("v");
  ast_t* c_ref = type_of("c_ref");
  ast_t* c_val = type_of("c_val");
  ast_t* c_tag = type_of("c_tag");
  ast_t* d_ref = type_of("d_ref");
  ast_t* d_val = type_of("d_val");
  ast_t* j_box = type_of("j_box");
  ast_t* tup = type_of("tup");
  const uint8_t all = CAP_DISPATCH_MASK_REF | CAP_DISPATCH_MASK_VAL |
    CAP_DISPATCH_MASK_BOX;

  // The members of a union have their capabilities at the same time, also
  // inside an intersection and on the left side of an arrow.
  ast_t* ref_val = build_type(TK_UNIONTYPE, {c_ref, d_val});
  ast_t* isect = build_type(TK_ISECTTYPE, {ref_val, j_box});
  EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(isect, false));
  EXPECT_EQ(CAP_DISPATCH_MASK_BOX, listed_this_caps(isect, false, &opt));

  ast_t* open_isect = build_type(TK_ISECTTYPE, {ref_val, v});
  EXPECT_EQ(DISPATCH_THIS_OPEN, cap_dispatch_this(open_isect, false));

  ast_t* refs = build_type(TK_UNIONTYPE, {c_ref, d_ref});
  ast_t* union_left = build_type(TK_ARROW, {ref_val, refs});
  EXPECT_EQ(DISPATCH_THIS_BOX, cap_dispatch_this(union_left, false));
  EXPECT_EQ(CAP_DISPATCH_MASK_BOX, listed_this_caps(union_left, false, &opt));

  ast_t* open_refs = build_type(TK_ARROW, {v, refs});
  EXPECT_EQ(all, listed_this_caps(open_refs, false, &opt));

  // No capability satisfies `C ref & D val`.
  ast_t* empty = build_type(TK_ISECTTYPE, {c_ref, d_val});
  EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(empty, false));
  ast_t* empty_open = build_type(TK_ISECTTYPE, {empty, v});
  EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(empty_open, false));
  ast_t* open_empty = build_type(TK_ISECTTYPE, {v, empty});
  EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(open_empty, false));

  // A union member that doesn't exist adds nothing.
  ast_t* this_empty = build_type(TK_DISPATCHTHIS, {empty});
  ast_t* box_empty = build_type(TK_ISECTTYPE, {j_box, this_empty});
  ast_t* ref_or_empty = build_type(TK_UNIONTYPE, {c_ref, box_empty});
  EXPECT_EQ(DISPATCH_THIS_REF, cap_dispatch_this(ref_or_empty, false));

  // A view through `tag` is open, even if no capability satisfies its right
  // side. A tuple on the right side makes it undefined.
  ast_t* tag = ast_from(c_ref, TK_TAG);
  ast_t* tag_empty = build_type(TK_ARROW, {tag, empty});
  EXPECT_EQ(DISPATCH_THIS_OPEN, cap_dispatch_this(tag_empty, false));
  ast_t* in_isect = build_type(TK_ISECTTYPE, {tag_empty, j_box});
  EXPECT_EQ(DISPATCH_THIS_OPEN, cap_dispatch_this(in_isect, false));
  ast_t* tag_tup = build_type(TK_ARROW, {tag, tup});
  EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(tag_tup, false));

  // A tuple member makes the result undefined wherever it is.
  ast_t* or_tup = build_type(TK_UNIONTYPE, {c_ref, tup});
  ast_t* open_tup = build_type(TK_ARROW, {t, or_tup});
  EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(open_tup, false));

  // The left side of a closed arrow can be any closed type.
  ast_t* val_left = build_type(TK_ISECTTYPE, {c_val, j_box});
  ast_t* closed = build_type(TK_ARROW, {val_left, c_ref});
  EXPECT_EQ(DISPATCH_THIS_VAL, cap_dispatch_this(closed, false));
  ast_t* closed_tag = build_type(TK_ARROW, {val_left, c_tag});
  EXPECT_TRUE(cap_dispatch_is_all_tag(closed_tag));

  // Only the unreadable half of `(C tag | D ref)->(C ref | D ref)` is left out.
  ast_t* tag_ref = build_type(TK_UNIONTYPE, {c_tag, d_ref});
  ast_t* half = build_type(TK_ARROW, {tag_ref, refs});
  ast_t* this_half = build_type(TK_DISPATCHTHIS, {half});
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  EXPECT_EQ(CAP_DISPATCH_MASK_NONE, listed_this_caps(half, false, &opt));
  ASSERT_TRUE(viewpoint_readable_caps(this_half, caps, ephs, &count, &opt));
  ASSERT_EQ(1, count);
  EXPECT_EQ(TK_REF, caps[0]);

  // A union left side with a tag member is always unreadable, and so is the
  // whole receiver.
  cap_dispatch_ops_t ops;
  memset(&ops, 0, sizeof(ops));
  uint8_t mask;
  EXPECT_EQ(CAP_DISPATCH_UNREADABLE,
    cap_dispatch_mask_eval(half, false, &ops, &mask));

  // An empty member adds nothing to a union. But a tuple in it makes the result
  // undefined, and so does a tuple inside another arrow.
  ast_t* empty_tup = build_type(TK_ISECTTYPE, {empty, tup});
  ast_t* ref_or_empty_tup = build_type(TK_UNIONTYPE, {c_ref, empty_tup});
  EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(ref_or_empty_tup,
    false));
  ast_t* arrow_tup = build_type(TK_ARROW, {t, tag_tup});
  EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(arrow_tup, false));
  ast_t* empty_left = build_type(TK_ARROW, {empty, c_ref});
  EXPECT_EQ(DISPATCH_THIS_UNDEFINED, cap_dispatch_this(empty_left, false));

  // `C ref & D val` is empty. With `V` as another member, the result is open,
  // because the capability of `V` isn't known without type arguments.
  ast_t* open_between = build_type(TK_ISECTTYPE, {c_ref, v, d_val});
  ast_t* open_last = build_type(TK_ISECTTYPE, {c_ref, d_val, v});
  ast_t* ref_or_open = build_type(TK_UNIONTYPE, {c_ref, open_between});
  ast_t* ref_or_open_last = build_type(TK_UNIONTYPE, {c_ref, open_last});
  EXPECT_EQ(DISPATCH_THIS_OPEN, cap_dispatch_this(ref_or_open, false));
  EXPECT_EQ(DISPATCH_THIS_OPEN, cap_dispatch_this(ref_or_open_last, false));

  for(ast_t* type : {empty_tup, ref_or_empty_tup, arrow_tup, empty_left,
    open_between, open_last, ref_or_open, ref_or_open_last})
    ast_free_unattached(type);

  // Nothing is left of a union member that is only a view through `tag`.
  ast_t* tag_ref_view = build_type(TK_ARROW, {tag, c_ref});
  ast_t* ref_or_view = build_type(TK_UNIONTYPE, {c_ref, tag_ref_view});
  ast_t* this_view = build_type(TK_DISPATCHTHIS, {ref_or_view});
  count = 0;
  EXPECT_FALSE(viewpoint_readable_caps(this_view, caps, ephs, &count, &opt));

  // The left side is a union of an empty receiver and `V`. The capabilities
  // can't be listed, because `V` can still have one.
  ast_t* empty_or_open = build_type(TK_UNIONTYPE, {this_empty, v});
  ast_t* nested = build_type(TK_ARROW, {empty_or_open, c_ref});
  EXPECT_EQ(CAP_DISPATCH_MASK_NONE, listed_this_caps(nested, false, &opt));

  for(ast_t* type : {tag_ref_view, ref_or_view, this_view, empty_or_open,
    nested})
    ast_free_unattached(type);

  for(ast_t* type : {ref_val, isect, open_isect, refs, union_left, open_refs,
    empty, empty_open, open_empty, this_empty, box_empty, ref_or_empty, tag,
    tag_empty, in_isect, tag_tup, or_tup, open_tup, val_left, closed,
    closed_tag, tag_ref, half, this_half})
    ast_free_unattached(type);
}


#define RECEIVER "receiver type is not a subtype of target type"

// The results of W's methods are safe to take out of an iso, except that `make`
// also gives its type argument. The results of T's methods aren't safe. Each
// test needs its own call to be right, so no call here depends on the rules for
// a receiver.
static const char* recover_decls =
  "class V\n"
  "class W\n"
  "  fun ref get(): U8 => 1\n"
  "  fun ref put(x: V ref): U8 => 1\n"
  "  fun ref gen[A: Any #any](x: A): U8 => 1\n"
  "  fun ref make[A: Any #any](): (A | U8) => 1\n"
  "  fun ref arr(x: Array[V]): U8 => 1\n"
  "class T\n"
  "  fun ref get(): V ref => V\n"
  "  fun ref put(x: V ref): V ref => x\n"
  "  fun ref gen[A: Any #any](x: A): V ref => V\n"
  "  fun ref make[A: Any #any](): (A | V ref) => V\n"
  "  fun ref arr(x: Array[V]): V ref => V\n"
  "class AnyTag\n"
  "  fun ref get(): Any tag => this\n"
  "class AnyBox\n"
  "  fun box get(): Any tag => this\n"
  "class BoxV\n"
  "  let v: V = V\n"
  "  fun box get(): this->V => v\n"
  "type WIso is W iso\n"
  "type WT is (WIso | T ref)\n";

// The programs with `method` and the receiver `first | second`, in both orders.
// A % in `method` stands for the receiver's type.
static std::vector<std::string> both_orders(const std::string& method,
  const std::string& first, const std::string& second)
{
  std::vector<std::string> result;

  for(const std::string& type : {"(" + first + " | " + second + ")",
    "(" + second + " | " + first + ")"})
  {
    std::string src = method;
    size_t pos;

    while((pos = src.find('%')) != std::string::npos)
      src.replace(pos, 1, type);

    result.push_back(std::string(recover_decls) + "primitive P\n  " + src +
      "\n");
  }

  return result;
}


TEST_F(UnionReceiverTest, MemberRecoversWithItsOwnResult)
{
  const char* methods[] =
  {
    "fun g(r: %): (U8 | V ref) => r.get()",
    "fun g[A: %](r: A): (U8 | V ref) => r.get()",
    "fun g(r: %): (U8 | V ref) => r.gen[U8](1)",
    "fun g(r: %): (U8 | V ref) => r.make[U8]()",
    "fun g(r: %): (U8 | V ref) => r.gen(U8(1))",
    "fun g(r: (% | BoxV val)): (U8 | V box) => r.get()",
    "fun g(r: %) => let z: {ref(): (U8 | V ref)} ref = (consume r)~get()"
  };

  for(const char* method : methods)
  {
    for(const char* cap : {"iso", "trn"})
    {
      for(const std::string& src : both_orders(method,
        std::string("W ") + cap, "T ref"))
        compiles(src);
    }
  }

  compiles(std::string(recover_decls) +
    "class H\n"
    "  var f: (W iso | T ref) = T\n"
    "  fun ref a(): (U8 | V ref) => f.get()\n"
    "primitive P\n"
    "  fun g(h: H ref): (U8 | V ref) => h.f.get()\n");

  for(const char* method : {"fun g(r: WT): (U8 | V ref) => r.get()",
    "fun g(r: (WIso | T ref)): (U8 | V ref) => r.get()"})
    compiles(std::string(recover_decls) + "primitive P\n  " + method + "\n");
}


TEST_F(UnionReceiverTest, MemberWithACapabilitySetRecoversWithItsOwnResult)
{
  // The receiver of each call can only be a W iso, a W ref or a T ref.
  for(const char* method : {
    "fun g[A: (W #any | T ref)](r: A): (U8 | V ref) =>\n"
    "    iftype A <: (W iso | T ref) then r.get() else 0 end",
    "fun g[A: (T ref | W #any)](r: A): (U8 | V ref) =>\n"
    "    iftype A <: (W iso | W ref | T ref) then r.get() else 0 end",
    "fun g[A: ((W #any | T ref) & (W iso | T ref))](r: A): (U8 | V ref) =>\n"
    "    r.get()",
    "fun g[A: W #any](r: (A | T ref)): (U8 | V ref) =>\n"
    "    iftype A <: (W iso | W ref) then r.get() else 0 end",
    "fun g[A: (W #any | T ref)](r: A, x: V val) =>\n"
    "    iftype A <: (W iso | T ref) then\n"
    "      let z: Any ref = (consume r)~gen[V val](x)\n"
    "    end"})
    compiles(std::string(recover_decls) + "primitive P\n  " + method + "\n");

  // A member's own result or an argument isn't safe, or the receiver can be a
  // W val.
  for(const char* method : {
    "fun g[A: (T #any | W ref)](r: A): (U8 | V ref) =>\n"
    "    iftype A <: (T iso | W ref) then r.get() else 0 end",
    "fun g[A: (W #any | T ref)](r: A, x: V ref): (U8 | V ref) =>\n"
    "    iftype A <: (W iso | T ref) then r.put(x) else 0 end",
    "fun g[A: (W #any | T ref)](r: A, x: V ref) =>\n"
    "    iftype A <: (W iso | T ref) then\n"
    "      let z: Any ref = (consume r)~put(x)\n"
    "    end",
    "fun g[A: (W #any | T ref)](r: A): (U8 | V ref) =>\n"
    "    iftype A <: (W iso | W val | T ref) then r.get() else 0 end",
    "fun g[A: (W #any | T ref)](r: A): (U8 | V ref) => r.get()"})
    fails(std::string(recover_decls) + "primitive P\n  " + method + "\n",
      RECEIVER);
}


TEST_F(UnionReceiverTest, MemberRecoversWithTheCombinedResult)
{
  // T's own result, a V ref, can't leave a T iso. The caller only gets an Any
  // tag.
  for(const char* cap : {"iso", "trn"})
  {
    for(const std::string& src : both_orders(
      "fun g(r: %) => let z: Any tag = r.get()", std::string("T ") + cap,
      std::string("AnyTag ") + cap))
      compiles(src);

    // AnyBox's method needs less than T's, so only T has to recover.
    for(const std::string& src : both_orders(
      "fun g(r: %) => let z: Any tag = r.get()", std::string("T ") + cap,
      "AnyBox box"))
      compiles(src);
  }

  compiles(std::string(recover_decls) +
    "primitive P\n"
    "  fun g[A: (T #any | AnyTag ref)](r: A) =>\n"
    "    iftype A <: (T iso | AnyTag ref) then let z: Any tag = r.get() end\n");
}


TEST_F(UnionReceiverTest, MemberWithUnsafeResultDoesNotRecover)
{
  for(const char* method : {"fun g(r: %): (U8 | V ref) => r.get()",
    "fun g[A: %](r: A): (U8 | V ref) => r.get()",
    "fun g(r: %): (U8 | V ref) => r.gen[U8](1)",
    "fun g(r: (% | W iso)): (U8 | V ref) => r.get()",
    "fun g(r: %) => let z: Any ref = (consume r)~get()"})
  {
    for(const char* cap : {"iso", "trn"})
    {
      for(const std::string& src : both_orders(method, "W ref",
        std::string("T ") + cap))
        fails(src, RECEIVER);
    }
  }

  // The type argument makes the result of W's method unsafe too.
  for(const std::string& src : both_orders(
    "fun g(r: %): (U8 | V ref) => r.make[V ref]()", "W iso", "T ref"))
    fails(src, RECEIVER);
}


TEST_F(UnionReceiverTest, MemberWithUnsafeArgumentDoesNotRecover)
{
  // W's own result is safe, but a V ref isn't safe to move into it.
  for(const char* method : {"fun g(r: %, x: V ref): (U8 | V ref) => r.put(x)",
    "fun g(r: %, x: V ref): (U8 | V ref) => r.gen[V ref](x)",
    "fun g(r: %): (U8 | V ref) => r.arr([V])",
    "fun g(r: %) => let z: Any ref = (consume r)~put()"})
  {
    for(const char* cap : {"iso", "trn"})
    {
      for(const std::string& src : both_orders(method,
        std::string("W ") + cap, "T ref"))
        fails(src, RECEIVER);
    }
  }
}


TEST_F(UnionReceiverTest, ReceiverFromOutsideRecoverNeedsSendableResult)
{
  // The receiver isn't sendable and comes from outside the recover. So the
  // result of the whole call has to be sendable, and T's V ref isn't.
  for(const std::string& src : both_orders(
    "fun g(r: %) => let z: Any tag = recover val r.get() end", "W iso",
    "T ref"))
    fails(src, "can't call method on non-sendable object inside of a recover "
      "expression");

  for(const std::string& src : both_orders(
    "fun g(r: %) => let z: Any tag = recover val r.get() end", "W iso",
    "W ref"))
    compiles(src);
}


TEST_F(UnionReceiverTest, MemberThatCannotRecoverIsRejected)
{
  // A safe result doesn't give a member more than its capability allows.
  for(const char* cap : {"box", "val", "tag"})
  {
    for(const std::string& src : both_orders(
      "fun g(r: %): (U8 | V ref) => r.get()", std::string("W ") + cap,
      "T ref"))
      fails(src, RECEIVER);
  }
}


TEST_F(UnionReceiverTest, OwnResultIsOfTheVersionThatTheCallRuns)
{
  // The object can be an iso or a val, so `this` is a box in the call. That
  // selects the version of `get` that gives a V box. A call on only the iso
  // would run the one that gives a U8.
  std::string decls =
    "class V\n"
    "class val K[X: Any #any]\n"
    "  new val create() => None\n"
    "class M[A: Any val]\n"
    "  var v: V ref = V\n"
    "  fun box get(): U8 iftype A <: K[this->V ref] val => 1\n"
    "  fun box get(): (U8 | this->V ref) => v\n"
    "class val N\n"
    "  new val create() => None\n"
    "  fun box get(): U8 => 1\n"
    "primitive P\n"
    "  fun g";

  for(const char* type : {"(M[K[V ref] val] iso | N val)",
    "(N val | M[K[V ref] val] iso)"})
  {
    fails(decls + "(r: " + type + "): (U8 | V box) => r.get()\n", RECEIVER);
    fails(decls + "[B: " + type + "](r: B): (U8 | V box) => r.get()\n",
      RECEIVER);
  }

  compiles(decls + "(r: M[K[V ref] val] iso): U8 => r.get()\n");

  // In a nested union, `this` also depends on the outer one's members.
  decls = "class R\n  fun box get(): U8 => 1\n"
    "type I is (M[K[V ref] val] iso | R ref)\n" + decls;
  fails(decls + "(r: (I | N val)): (U8 | V box) => r.get()\n", RECEIVER);
  fails(decls + "(r: (N val | I)): (U8 | V box) => r.get()\n", RECEIVER);
  fails(decls + "[B: I](r: (B | N val)): (U8 | V box) => r.get()\n", RECEIVER);
  compiles(decls + "(r: I): U8 => r.get()\n");
}


TEST_F(UnionReceiverTest, HintsFollowTheRuleForEachMember)
{
  const char* errs[] = {RECEIVER, NULL};

  // In a ref function, the call is valid with the results that the methods
  // have.
  std::string src = std::string(recover_decls) +
    "class B\n"
    "  var f: (W iso | T ref) = T\n"
    "  fun box a(): (U8 | V ref) => f.get()\n";
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0, "you are trying to change state in a box "
    "function; this would be possible in a ref function"));

  // Here, T's result would also have to be another one.
  TearDown();
  SetUp();
  src = std::string(recover_decls) +
    "class B\n"
    "  var f: (T iso | W ref) = W\n"
    "  fun box a(): (U8 | V ref) => f.get()\n";
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0, "you are trying to change state in a box "
    "function; this would be possible in a ref function if the arguments and "
    "return value were all sendable"));

  // A ref function also makes this partial application valid.
  for(const char* cap : {"ref", "box"})
  {
    TearDown();
    SetUp();
    src = std::string(recover_decls) +
      "class B\n"
      "  fun box h(): (this->W iso^ | this->T ref) => recover W end\n"
      "  fun " + cap + " a() => let z: Any ref = h()~get()\n";

    if(strcmp(cap, "ref") == 0)
    {
      DO(test_compile(src.c_str(), "expr"));
      continue;
    }

    DO(test_expected_errors(src.c_str(), "expr", errs));
    DO(check_frame_exact(0, "you are trying to change state in a box "
      "function; this would be possible in a ref function"));
  }

  // `r + 1` is valid. The second call is only invalid because its right operand
  // consumes `r`, so the call uses an alias of `r`.
  std::string decls =
    "class V\n"
    "class W\n"
    "  fun ref add(x: U8): U8 => 1\n"
    "class T\n"
    "  fun ref add(x: U8): V ref => V\n"
    "primitive P\n"
    "  fun g(r: (W iso | T ref)): (U8 | V ref) => r + ";
  compiles(decls + "1\n");
  TearDown();
  SetUp();
  src = decls + "(let s: (W iso | T ref) = consume r; U8(1))\n";
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0, "an infix operator aliases its receiver "
    "before evaluating the right operand"));

  // Without the alias, T still couldn't recover.
  TearDown();
  SetUp();
  size_t pos = src.find("(W iso | T ref)): ");
  src.replace(pos, strlen("(W iso | T ref)"), "(W ref | T iso)");
  pos = src.find("s: (W iso | T ref)");
  src.replace(pos, strlen("s: (W iso | T ref)"), "s: (W ref | T iso)");
  DO(test_expected_errors(src.c_str(), "expr", errs));

  for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
    f = f->frame)
    ASSERT_EQ((const char*)NULL, strstr(f->msg, "aliases its receiver"));
}


TEST_F(UnionReceiverTest, NoHintsThatOnlyWorkForACall)
{
  // A ref function makes the call valid, but not the addressof.
  std::string decls = "use @foo[None](f: Pointer[None])\n" +
    std::string(recover_decls);
  const char* errs[] = {RECEIVER, NULL};
  const char* box_fun = "class D\n"
    "  var f: (W ref | AnyBox val) = W\n"
    "  fun box a() => ";
  const char* ref_fun = "class D\n"
    "  var f: (W ref | AnyBox val) = W\n"
    "  fun ref a() => ";

  fails(decls + ref_fun + "@foo(addressof f.get)\n", RECEIVER);
  compiles(decls + ref_fun + "f.get()\n");

  for(bool call : {false, true})
  {
    TearDown();
    SetUp();
    std::string src = decls + box_fun +
      (call ? "f.get()\n" : "@foo(addressof f.get)\n");
    DO(test_expected_errors(src.c_str(), "expr", errs));
    bool found = false;

    for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
      f = f->frame)
      found = found || (strstr(f->msg, "possible in a ref function") != NULL);

    ASSERT_EQ(call, found);
  }
}


// A program whose last line is `body`, in a method that returns a Bool.
// `params` has the type parameters and the parameters of the method. The name
// of an E class gives the receiver of its eq, except that ETwo has a ref one,
// EThis and EDefault have a box one, and the one of EFor depends on X.
static std::string with_eq_classes(const char* params, const std::string& body)
{
  return std::string(
    "class V\n"
    "class ERef\n"
    "  fun ref eq(that: V val): Bool => true\n"
    "class ERef2\n"
    "  fun ref eq(that: V val): Bool => true\n"
    "class EBox\n"
    "  fun box eq(that: V val): Bool => true\n"
    "class EVal\n"
    "  fun val eq(that: V val): Bool => true\n"
    "class ETag\n"
    "  fun tag eq(that: V val): Bool => true\n"
    "class EThis\n"
    "  fun box eq(that: Two[this->V ref, U8]): Bool => true\n"
    "class ETwo\n"
    "  fun ref eq(that: Two[V box, U8]): Bool => true\n"
    "class EDefault\n"
    "  fun box eq(that: V val, n: U8 = 0): Bool => true\n"
    "class EFor[X: Any val]\n"
    "  new create() => None\n"
    "  fun box eq(that: V val): Bool iftype X <: U8 => true\n"
    "  fun ref eq(that: V val): Bool => true\n"
    "type Alias is (ERef ref | EBox val)\n"
    "interface Empty\n"
    "interface IRef\n"
    "  fun ref eq(that: V val): Bool\n"
    "interface IBox\n"
    "  fun box eq(that: V val): Bool\n"
    "interface IVal\n"
    "  fun val eq(that: V val): Bool\n"
    "type IRefAndIVal is (IRef ref & IVal ref)\n"
    "type RefOrBoxVal is (EBox val | ERef val)\n"
    "type RefVal is ERef val\n"
    "class EIso\n"
    "  fun iso eq(that: V val): Bool => true\n"
    "class ETrn\n"
    "  fun trn eq(that: V val): Bool => true\n"
    "interface INoEq\n"
    "  fun box other(): Bool\n"
    "class Two[A, B]\n"
    "  let pair: (A, B)\n"
    "  new create(a: A, b: B) => pair = (consume a, consume b)\n"
    "primitive P\n"
    "  fun f") + params + ": Bool =>\n"
    "    " + body + "\n";
}

// A program whose last line matches on `y` with the value pattern `pattern`.
static std::string match_on(const char* params, const char* pattern)
{
  return with_eq_classes(params, std::string("match y | ") + pattern +
    " => true else false end");
}

static const size_t match_on_line = 44;


TEST_F(UnionReceiverTest, PatternEqOfEachMemberHasItsOwnReceiver)
{
  const char* params[] =
  {
    "(x: (ERef ref | EBox val), y: V val)",
    "(x: (ERef ref | EVal val), y: V val)",
    "(x: (EBox box | EVal val), y: V val)",
    "(x: (ERef ref | ETag iso), y: V val)",
    "(x: (ERef ref | EDefault val), y: V val)",
    "(x: Alias, y: V val)",
    "(x: (EFor[U8] val | ERef ref), y: V val)",
    "[X: Any val](x: (EFor[X] ref | EBox val), y: V val)",
    "[A: (ERef ref | EBox val)](x: A, y: V val)",
    "[A: (ERef ref | EBox #read)](x: A, y: V val)",
    "[A: ((ERef ref | EBox val) & (Empty ref | Empty val))](x: A, y: V val)",

    // No type argument can be an ERef2 val.
    "[A: ((ERef ref | ERef2 val) & (ERef ref | EBox val))](x: A, y: V val)"
  };

  for(const char* p : params)
    DO(compiles(match_on(p, "x")));

  DO(compiles(match_on("[A: (ERef ref | EBox val)]"
    "(x: Two[A, U8] ref, y: V val)", "x.pair._1")));
  DO(compiles(match_on("(x: (ERef ref | EBox val), y: (V val, V val))",
    "(x, x)")));

  // `this` is a box for the whole union.
  DO(compiles(match_on("(x: (ETwo ref | EThis val), y: Two[V box, U8])", "x")));

  for(const char* p : {"(x: (ETwo ref | EThis val), y: Two[V ref, U8])",
    "(x: (ETwo ref | EThis val), y: Two[V val, U8])"})
    DO(fails(match_on(p, "x"), "this pattern can never match"));

  // One member of an intersection that can call its eq is enough.
  DO(compiles(match_on("(x: (IRef val & IBox val), y: V val)", "x")));

  // A consumed iso or trn can be a ref.
  const char* consumed[] =
  {
    "(x: (ERef iso | EBox val), y: V val)",
    "(x: (ERef trn | EBox val), y: V val)",
    "[A: (ERef iso | EBox val)](x: A, y: V val)"
  };

  for(const char* p : consumed)
    DO(compiles(match_on(p, "(consume x)")));
}


TEST_F(UnionReceiverTest, PatternWithAMemberThatCantCallItsEq)
{
  struct { const char* params; const char* pattern; size_t pos; } patterns[] =
  {
    {"(x: ERef val, y: V val)", "x", 15},
    {"(x: (ERef val | EBox val), y: V val)", "x", 15},
    {"(x: (ERef ref | ERef val), y: V val)", "x", 15},
    {"(x: (EVal val | ERef box), y: V val)", "x", 15},
    {"[A: (ERef ref | ERef val)](x: A, y: V val)", "x", 15},
    {"[A: (ERef ref | EBox val)](x: Two[A, U8] box, y: V val)", "x.pair._1",
      21},
    {"(x: (ERef val | EBox val), y: (V val, V val))", "(_, x)", 19},

    {"(x: (EFor[String] val | ERef ref), y: V val)", "x", 15},
    {"[X: Any val](x: (EFor[X] val | ERef ref), y: V val)", "x", 15},

    // A call could recover the iso or the trn, but a match doesn't.
    {"(x: (ERef iso | EBox val), y: V val)", "x", 15},
    {"(x: (ERef trn | EBox val), y: V val)", "x", 15},
    {"[A: (ERef iso | EBox val)](x: A, y: V val)", "x", 15}
  };

  for(const auto& p : patterns)
  {
    DO(fails(match_on(p.params, p.pattern),
      "eq cannot be called on this pattern"));
    DO(check_error_at(0, match_on_line, p.pos));
  }
}


// If a receiver has several members, the error names one that can't call its
// own method, for a call and for a match.
TEST_F(UnionReceiverTest, ErrorNamesTheMemberThatCantCallItsMethod)
{
  const struct { const char* params; const char* receiver; const char* member;
    const char* needs; } programs[] =
  {
    {"(x: (ERef val | EBox val), y: V val)", "x", "ERef val", "a ref"},
    {"(x: (EBox val | ERef val), y: V val)", "x", "ERef val", "a ref"},
    {"(x: (ERef ref | EBox val | EVal box), y: V val)", "x", "EVal box",
      "a val"},
    {"[A: (EBox val | ERef val)](x: A, y: V val)", "x", "ERef val", "a ref"},

    {"(x: RefOrBoxVal, y: V val)", "x", "ERef val", "a ref"},
    {"(x: (EIso iso | EBox val), y: V val)", "x", "EIso iso", "an iso^"},
    {"(x: (EBox val | ETrn trn), y: V val)", "x", "ETrn trn", "a trn^"},

    // The error names the first capability in the set that can't call eq.
    {"[A: (EBox val | ERef #read)](x: A, y: V val)", "x", "ERef val", "a ref"},

    // Through a box, an ERef ref is an ERef box.
    {"[A: (ERef ref | EBox val)](x: Two[A, U8] box, y: V val)", "x.pair._1",
      "ERef box", "a ref"},

    {"[A: (EBox val | ERef #read)](x: Two[A, U8] box, y: V val)", "x.pair._1",
      "ERef box", "a ref"},

    // No type argument can be an ERef2 val.
    {"[A: ((ERef2 val | EVal box) & (EBox val | EVal box))](x: A, y: V val)",
      "x", "EVal box", "a val"},

    // Through a box, no type argument can be an ERef box here.
    {"[A: ((ERef ref | EVal #any) & (EVal #send | IRef trn))]"
      "(x: Two[A, U8] box, y: V val)", "x.pair._1", "EVal tag", "a val"},

    // No type argument can be an IRef trn or an IRef ref, which are an IRef box
    // through a box.
    {"[A: (IRef #any & (IRef box | EVal val))](x: Two[A, U8] box, y: V val)",
      "x.pair._1", "IRef val", "a ref"},

    // IBox accepts the call, so the error doesn't name a member of the
    // intersection.
    {"(x: ((IRef val & IBox val) | EVal box), y: V val)", "x", "EVal box",
      "a val"},
    {"(x: (EVal box | (IRef val & IBox val)), y: V val)", "x", "EVal box",
      "a val"},

    // No member of the intersection accepts the call.
    {"(x: (IRef box & IVal box), y: V val)", "x", "IRef box", "a ref"},
    {"(x: (IVal box & IRef box), y: V val)", "x", "IVal box", "a val"},
    {"[A: (IRef box & IVal box)](x: A, y: V val)", "x", "IRef box", "a ref"},

    // INoEq has no eq, so the union has none, and only the one of IRef counts.
    {"[A: ((IVal box | INoEq box) & IRef box)](x: A, y: V val)", "x",
      "IRef box", "a ref"},
    {"[A: ((INoEq box | IVal box) & IRef box)](x: A, y: V val)", "x",
      "IRef box", "a ref"}
  };

  for(const auto& p : programs)
  {
    std::string needs = std::string("this method needs ") + p.needs +
      " receiver, but the receiver can be " + p.member;
    std::string why = std::string(p.member) + " is not a subtype of ";
    std::string call = with_eq_classes(p.params, std::string(p.receiver) +
      ".eq(y)");
    std::string match = match_on(p.params, p.receiver);

    DO(names_member(call, "receiver type is not a subtype of target type",
      needs, why));
    DO(names_member(match, "eq cannot be called on this pattern", needs, why));
  }
}


TEST_F(UnionReceiverTest, ErrorSuggestsOnlyWhatWorksForEachMember)
{
  const char* consuming = "consuming the value gives iso^->A";
  const char* binding = "binding the value with the written type ";
  const char* fits = "binding the value with the written type val->A gives a "
    "type that fits here";

  // `q` is an alias of an iso^->A, which can be a tag.
  const struct { const char* constraint; bool works; } programs[] =
  {
    // As a val->A, each member can be a box.
    {"(EBox ref | EBox2 ref)", true},

    // A tag method accepts a tag, so only the other member needs more.
    {"(EBox ref | ETag tag)", true},
    {"(ETag tag | EBox ref)", true},

    // An EBox could be a val->EBox, but that doesn't help EIso.
    {"(EBox ref | EIso ref)", false}
  };

  const struct { const char* use; const char* error; bool consume; } uses[] =
  {
    {"q.eq(y)", "receiver type is not a subtype of target type", true},
    {"match y | q => true else false end",
      "eq cannot be called on this pattern", true},

    // A lambda can't consume its capture.
    {"{()(q): Bool => q.eq(V)}()",
      "receiver type is not a subtype of target type", false}
  };

  for(const auto& p : programs)
  {
    for(const auto& u : uses)
    {
      std::string params = std::string("[A: ") + p.constraint +
        ", B: Any #any](h: Two[A, B] iso, y: V ref)";
      std::string src = with_eq_classes(params.c_str(), std::string(
        "let q = (consume h).pair._1; ") + u.use);

      for(size_t at = src.find("eq(that: V val)"); at != std::string::npos;
        at = src.find("eq(that: V val)", at + 1))
        src.replace(at, 15, "eq(that: V ref)");

      src += "class EBox2\n"
        "  fun box eq(that: V ref): Bool => true\n";
      DO(fails(src, u.error));
      SCOPED_TRACE(src);
      EXPECT_EQ((size_t)(p.works && u.consume), details(consuming));
      EXPECT_EQ((size_t)p.works, details(binding));
      EXPECT_EQ(p.works, has_info(fits));
    }
  }
}


TEST_F(UnionReceiverTest, ErrorPointsToTheMethodOfTheMember)
{
  const char* src =
    "class Cat\n"
    "  fun box eq(that: U8): Bool => true\n"
    "class Dog\n"
    "  fun ref eq(that: U8): Bool => true\n"
    "primitive P\n";
  const char* needs = "this method needs a ref receiver, but the receiver can "
    "be Dog val";

  std::string call = std::string(src) +
    "  fun f(x: (Cat val | Dog val)) => x.eq(1)\n";
  DO(fails(call, "receiver type is not a subtype of target type"));
  DO(check_info_at(needs, 4, 7));

  std::string match = std::string(src) +
    "  fun f(x: (Cat val | Dog val), y: U8) => match y | x => None end\n";
  DO(fails(match, "eq cannot be called on this pattern"));
  DO(check_info_at(needs, 4, 7));
}


TEST_F(UnionReceiverTest, ErrorNamesNoMemberIfNoneIsTheReason)
{
  // `why` is the last detail that explains the whole type.
  const struct { const char* params; const char* receiver; const char* why; }
    programs[] =
  {
    // These have one member.
    {"(x: ERef val, y: V val)", "x", "ERef val is not a subtype of ERef ref^"},
    {"(x: RefVal, y: V val)", "x", "ERef val is not a subtype of ERef ref^"},
    {"[A: ERef val](x: A, y: V val)", "x", "A val is not a subtype of A ref ^"},
    {"(x: Two[ERef, U8] box, y: V val)", "x.pair._1",
      "ERef box is not a subtype of ERef ref^"},

    // IRef accepts the call, so none of the members of its intersection is the
    // reason.
    {"(x: ((IRefAndIVal & IVal ref) | EBox val), y: V val)", "x",
      "not every element of "},
    {"(x: ((IVal ref & IRefAndIVal) | EBox val), y: V val)", "x",
      "not every element of "},
    {"[A: ((IRefAndIVal & IVal ref) | EBox val)](x: A, y: V val)", "x",
      "A #read is not a subtype of "},
    {"[A: ((IVal ref & IRefAndIVal) | EBox val)](x: A, y: V val)", "x",
      "A #read is not a subtype of "}
  };

  for(const auto& p : programs)
  {
    std::string call = with_eq_classes(p.params, std::string(p.receiver) +
      ".eq(y)");
    DO(names_no_member(call, "receiver type is not a subtype of target type",
      p.why));
    EXPECT_EQ((size_t)1, details("target type: ")) << call;
    DO(names_no_member(match_on(p.params, p.receiver),
      "eq cannot be called on this pattern", p.why));
  }
}


// An addressof checks the whole type, and not each member with its own method.
TEST_F(UnionReceiverTest, ErrorOfAnAddressofNamesNoMember)
{
  const char* src =
    "use @sink[None](...)\n"
    "class ERef\n"
    "  fun ref m() => None\n"
    "class EBox\n"
    "  fun box m() => None\n"
    "primitive P\n"
    "  fun f(x: (EBox val | ERef val)) => @sink(addressof x.m)\n";

  DO(names_no_member(src, "receiver type is not a subtype of target type",
    "not every element of (EBox val | ERef val) is a subtype of "));
}


TEST_F(UnionReceiverTest, ErrorDetailsOfACallThatNamesAMember)
{
  const char* hint = "this would be possible if the subcap were more "
    "ephemeral. Perhaps you meant to consume this variable";

  const struct { const char* params; const char* body; const char* detail; }
    programs[] =
  {
    {"(x: (ERef iso | EBox val), y: V ref)", "x.keep(y)",
      "this method needs a ref receiver, but the receiver can be "
      "ERef iso"},
    {"(x: (ERef iso | EBox val), y: V ref)", "x.keep(y)", hint},
    {"(x: (ERef val | EBox val), y: V ref)", "x.>keep(y).keep(y)",
      "this method needs a ref receiver, but the receiver can be "
      "ERef val"},
    {"(x: (ERef val | EBox val), y: V ref)", "let z = x~keep(y); true",
      "this method needs a ref receiver, but the receiver can be "
      "ERef val"},

    // The set of a consumed type parameter isn't split up.
    {"[S: (EBox #any | ERef #share)](x: S, y: V ref)", "(consume x).keep(y)",
      "this method needs a box receiver, but the receiver can be "
      "EBox #any^"},

    // Through a box, an ERef ref is an ERef box.
    {"[S: (ERef ref | EBox val)](x: Two[S, U8] box, y: V ref)",
      "x.pair._1.keep(y)",
      "this method needs a ref receiver, but the receiver can be "
      "ERef box"}
  };

  for(const auto& p : programs)
  {
    std::string src = with_eq_classes(p.params, p.body);
    size_t ref_eq = src.find("  fun ref eq(that: V val): Bool => true\n");
    src.insert(ref_eq, "  fun ref keep(y: V ref): Bool => true\n");
    size_t box_eq = src.find("  fun box eq(that: V val): Bool => true\n");
    src.insert(box_eq, "  fun box keep(y: V ref): Bool => true\n");
    DO(fails(src, "receiver type is not a subtype of target type"));
    SCOPED_TRACE(src);
    EXPECT_TRUE(has_info(p.detail)) << p.detail;
  }

  // The note about `!` is for the whole receiver.
  DO(fails(with_eq_classes("[A: (ERef ref | EBox val), B: Any #any]"
    "(h: Two[A, B] iso, y: V val)", "let q = (consume h).pair._1; q.eq(y)"),
    "receiver type is not a subtype of target type"));
  EXPECT_EQ((size_t)1, details("(iso^->A #read)! is an alias of a value of "
    "type iso^->A #read."));
  EXPECT_TRUE(has_info("this method needs a ref receiver, but the receiver can "
    "be (iso^->ERef ref)! (which becomes 'ERef box' in this context)"));

  // For a member behind `this->`, the error also says what it becomes.
  const char* src =
    "class ERef\n"
    "  fun ref m() => None\n"
    "class EBox\n"
    "  fun box m() => None\n"
    "class C\n"
    "  let x: (ERef ref | EBox val) = ERef\n"
    "  fun f() => x.m()\n";

  DO(fails(src, "receiver type is not a subtype of target type"));
  EXPECT_TRUE(has_info("this method needs a ref receiver, but the "
    "receiver can be this->ERef ref (which becomes 'ERef box' in this "
    "context)"));
}


// A program in which the eq of EBox has the parameters `params`, and the eq of
// ERef has the capability and the parameters `eref_eq`. P.u() can give an EBox.
static std::string eq_with_params(const char* eref_eq, const char* params,
  const char* u = "(ERef ref | EBox val)")
{
  return std::string("class V\n"
    "class ERef\n"
    "  fun ") + eref_eq + ": Bool => true\n"
    "class EBox\n"
    "  fun box eq(" + params + "): Bool => true\n"
    "primitive P\n"
    "  fun u(): " + u + " => recover EBox end\n"
    "  fun pick(b: Bool): V val => V\n";
}


TEST_F(UnionReceiverTest, PatternDoesntUseDefaultOfFirstParameterOfEq)
{
  const char* params[] =
  {
    "that: V val = P.pick(match V | P.u() => true else false end)",
    "that: V val = P.pick(match V | P.u() => true else false end), n: U8 = 0"
  };

  for(const char* p : params)
  {
    DO(compiles(eq_with_params("ref eq(that: V val)", p)));
    DO(compiles(eq_with_params("box eq(that: V val)", p)));
    DO(compiles(eq_with_params("ref eq(that: V val, n: U8 = 0)", p)));
    DO(compiles(eq_with_params("ref eq(that: V val)", p, "EBox val")));
  }
}


TEST_F(UnionReceiverTest, PatternUsesDefaultsOfLaterParametersOfEq)
{
  // Only one member has the second parameter, so the signature that the members
  // have in common doesn't have it.
  const char* params = "that: V val, "
    "b: Bool = match V | P.u() => true else false end";
  const char* error = "default argument of parameter 'b' of 'EBox.eq' uses "
    "itself through default arguments";

  DO(fails(eq_with_params("ref eq(that: V val)", params, "EBox val"), error));

  // The lookup on a union goes over its members again if it finds no method for
  // the whole union, and reports the error both times.
  DO(fails_twice(eq_with_params("ref eq(that: V val)", params), error));
  DO(fails_twice(eq_with_params("box eq(that: V val)", params), error));
}


TEST_F(UnionReceiverTest, PatternHintsToConsumeIfThatHelpsEachMember)
{
  const char* hint = "this would be possible if the subcap were more "
    "ephemeral. Perhaps you meant to consume this variable";

  // A consumed ERef iso can be a ref, but a consumed ERef val can't.
  struct { const char* params; bool hint; } patterns[] =
  {
    {"(x: ERef iso, y: V val)", true},
    {"(x: ERef val, y: V val)", false},
    {"(x: (ERef iso | EBox val), y: V val)", true},
    {"(x: (ERef iso | ERef val), y: V val)", false},
    {"[A: (ERef iso | EBox val)](x: A, y: V val)", true}
  };

  for(const auto& p : patterns)
  {
    DO(fails(match_on(p.params, "x"), "eq cannot be called on this pattern"));
    ASSERT_EQ(p.hint, has_info(hint));
  }
}
