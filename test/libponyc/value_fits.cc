#include <gtest/gtest.h>
#include <platform.h>
#include <string>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "verify"))

#define TEST_ERROR(src, err) \
  { const char* errs[] = {err, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define TEST_COMPILE_IR(src) DO(test_compile(src, "ir"))


// A value fits a target if it does for each choice of type arguments. The
// constraints of one type parameter can say what another one is.

// The places where a value of type VALUE goes to a TARGET, and the error if it
// doesn't fit.
struct FitSite
{
  const char* code;
  const char* error;
};

static const char* const assign_error =
  "right side must be a subtype of left side";
static const char* const arg_error = "argument not assignable to parameter";
static const char* const body_error = "function body isn't the result type";

static const FitSite sites[] =
{
  {"fun fPARAMS(v: VALUE) =>\n    BEGIN let x: TARGET = consume v END",
    assign_error},
  {"fun fPARAMS(v: VALUE, w: TARGET) =>\n"
    "    BEGIN var x: TARGET = consume w; x = consume v END", assign_error},
  {"fun fPARAMS(v: VALUE, k: Take[TARGET]) =>\n"
    "    BEGIN k.take(consume v) END", arg_error},
  {"fun fPARAMS(v: VALUE, w: TARGET): TARGET =>\n"
    "    BEGIN consume v ELSE consume w END", body_error},
  {"fun fPARAMS(v: VALUE, w: TARGET, c: Bool): TARGET =>\n"
    "    if c then BEGIN return consume v END end; consume w",
    "returned value isn't the return type"},
  {"fun fPARAMS(v: VALUE, w: TARGET, c: Bool): TARGET =>\n"
    "    BEGIN if c then consume v else consume w end ELSE consume w END",
    body_error}
};

struct FitCase
{
  const char* typeparams;
  const char* value;
  const char* target;

  // The condition of an iftype around the code, or NULL.
  const char* narrowing;
};


class ValueFitsTest : public PassTest
{
protected:
  static void replace_all(std::string& text, const std::string& name,
    const std::string& with)
  {
    for(size_t at = 0; (at = text.find(name, at)) != std::string::npos;
      at += with.size())
      text.replace(at, name.size(), with);
  }

  static std::string program(const FitCase& c, const FitSite& site)
  {
    std::string code = site.code;
    bool narrowed = c.narrowing != NULL;
    std::string otherwise = " ELSE ";
    size_t at = code.find(otherwise);

    // Without an iftype, only the first branch is left.
    if(!narrowed && (at != std::string::npos))
      code.erase(at, code.find(" END", at) - at);

    replace_all(code, "BEGIN", narrowed ?
      std::string("iftype ") + c.narrowing + " then" : "");
    replace_all(code, "ELSE", "else");
    replace_all(code, " END", narrowed ? " end" : "");
    replace_all(code, "PARAMS", c.typeparams);
    replace_all(code, "VALUE", c.value);
    replace_all(code, "TARGET", c.target);

    return "trait T1\n"
      "  fun box t1() => None\n"
      "trait T2\n"
      "  fun box t2() => None\n"
      "class C is (T1 & T2)\n"
      "  new ref create() => None\n"
      "class D\n"
      "class Box[R]\n"
      "interface Take[R]\n"
      "  fun ref take(x: R)\n"
      "type Opt[R] is (R | None)\n"
      "type Both[R, S] is (R & S)\n"
      "trait Tr[R]\n"
      "class Wrap[R]\n"
      "interface Grow1[R]\n"
      "  fun g(): Grow1[Wrap[R]]\n"
      "interface Grow2[R]\n"
      "  fun g(): Grow2[Wrap[R]]\n"
      "class Impl\n"
      "  fun g(): Grow1[Wrap[U8]] => g()\n"
      "primitive P\n"
      "  " + code + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
  }

  void restart()
  {
    TearDown();
    SetUp();
  }
};


TEST_F(ValueFitsTest, Fits)
{
  static const FitCase cases[] =
  {
    // A union in a constraint leaves one case, or the value fits in each case.
    {"[A: Any val, K, B: (Box[(A, K)] & (Box[(U8, U8)] | Box[(U16, U16)])),\n"
      "    L: (Wrap[K] & (Wrap[U8] | Wrap[Bool]))]", "A", "U8", NULL},
    {"[A: Any val, K, B: (Box[(A, K)] & (Box[(U8, U8)] | Box[(U16, U16)])),\n"
      "    L: (Wrap[K] & (Wrap[U8] | Wrap[Bool]))]", "U8", "A", NULL},
    {"[A: Any val, B: (Box[A] & (Box[U8] | Box[U16]))]", "A", "(U8 | U16)",
      NULL},
    {"[A, B: ((Box[A] & Box[U8]) | (Wrap[A] & Wrap[U8]))]", "A", "U8", NULL},
    {"[A: Any val, B: Box[A]]", "A", "(U8 | U16)",
      "B <: (Box[U8] | Box[U16])"},

    // No case is left, so there is no value.
    {"[A: Any val, K, B: (Box[(A, K)] & (Box[(U8, U8)] | Box[(U16, U16)])),\n"
      "    L: (Wrap[K] & (Wrap[None] | Wrap[Bool]))]", "A", "D val", NULL},

    // K has to be a (U8 | U16), and its constraint doesn't allow a U8.
    {"[A: Any val, K: (A & (U16 | U32)), B: (Box[(U8 | U16)] & Box[K])]", "A",
      "D val", NULL},

    // Nothing connects A to L, and each one has its own cases.
    {"[A: Any val, L: Any val, B: (Box[A] & (Box[U8] | Box[U16])),\n"
      "    K: (Box[L] & (Box[Bool] | Box[None]))]", "(A, L)",
      "((U8 | U16), (Bool | None))", NULL},

    // The capabilities of both constraints leave only a val.
    {"[A: C #any, K: Any val, B: (Box[A] & Box[K])]", "A", "C val", NULL},

    // Y has to be the same as A, so the constraints lead back. X has to be the
    // same too.
    {"[A: Any val, X: (A & U8), Y: X, B: (Box[A] & Box[Y])]", "A", "U8", NULL},
    {"[X: (A & U8), A: Any val, Y: X, B: (Box[Y] & Box[A])]", "A", "U8", NULL},
    {"[A: Any val, X: A, Y: X, B: (Box[A] & Box[Y])]", "Box[X]", "Box[A]",
      NULL},
    {"[A: Any val, X: A, Y: X, B: (Box[Y] & Box[A])]", "Box[X]", "Box[A]",
      NULL},
    {"[Y: X, X: A, A: Any val, B: (Box[Y] & Box[A])]", "Box[X]", "Box[A]",
      NULL},
    {"[A: Any val, X: A, Y: X, Z: Y, Z2: Z, B: (Box[A] & Box[Z2])]", "Box[Y]",
      "Box[A]", NULL},

    // X has to be a U8 or a U16. It fits A in each case.
    {"[A: Any val, X: A, L: Any val, B: (Box[X] & (Box[U8] | Box[U16])),\n"
      "    K: (Box[L] & Box[U8])]", "(X, L)", "(A, U8)", NULL},
    {"[A: Any val, X: A, L: Any val, B: (Box[X] & Box[L] &\n"
      "    (Box[U16] | Box[U8]))]", "L", "A", NULL},
    {"[A: Any val, X: A, B: (Box[X] & Box[U8])]", "U8", "A", NULL},

    // X has to be a type that isn't a D, so it fits A.
    {"[X: (A | D val), A, B: (Box[X] & Box[U8])]", "X", "A", NULL},
    {"[X: (A | D val), A, B: (Box[X] & Box[(U8 | C iso)])]", "X", "A", NULL},
    {"[X: (A | D val), A, B: (Box[X] & (Box[U8] | Box[A]))]", "X", "A", NULL},
    {"[X: (A | D val), A, Y: X, B: (Box[X] & (Box[(U8 | C iso)] | Box[A])),\n"
      "    K: (Wrap[X] & (Wrap[Y] | Box[Y]))]", "Y", "A", NULL},

    // The constraint of X leads back through an alias and through a union.
    {"[A: Any val, X: Both[A, U8], Y: (X | None), B: (Box[A] & Box[Y])]", "A",
      "(U8 | None)", NULL},
    {"[A: Any val, X: ((A & U8) | (A & U16)), Y: (X | None),\n"
      "    B: (Box[A] & Box[Y])]", "A", "(U8 | U16 | None)", NULL},

    // A can be an iso. Its constraint leads back in each order.
    {"[X: A, A, Y: (X | None), B: (Box[A] & Box[Y])]", "A", "(X | None)",
      NULL},
    {"[A, X: A, Y: (X | None), B: (Box[A] & Box[Y])]", "A", "(X | None)",
      NULL},
    {"[X: A, Y: (X | None), A, B: (Box[Y] & Box[A])]", "A", "(X | None)",
      NULL},
    {"[Y: (X | None), X: A, A, B: (Box[A] & Box[Y])]", "A", "(X | None)",
      NULL},

    // X fits A, and A fits the constraint of W.
    {"[Z: A, A: Any val, X: A, Y: (X | None), W: (Z | Bool),\n"
      "    B: (Box[A] & Box[Y] & Box[W])]", "X", "(Z | Bool)", NULL},
    {"[A: Any val, Z: A, X: A, Y: (X | None), W: (Z | Bool),\n"
      "    B: (Box[A] & Box[Y] & Box[W])]", "X", "(Z | Bool)", NULL},

    // Y has to be a U8, and it isn't known whether that fits X. Z still fits a
    // U8.
    {"[X: Any val, Y: X, Z: Y, B: (Box[Y] & Box[U8])]", "Z", "U8", NULL},
    {"[Z: Y, Y: X, X: Any val, B: (Box[Y] & Box[U8])]", "Z", "U8", NULL},
    {"[X: Any val, Y: X, Z: (Y | None), B: (Box[Y] & Box[U8])]", "Z",
      "(U8 | None)", NULL},
    {"[X: Any val, Y: X, Z: Y, B: (Box[Y] & Box[(U8 | U16)])]", "Z",
      "(U8 | U16)", NULL},
    {"[X: Any val, Y: X, Z: Y, B: (Box[Y] & (Box[U8] | Box[U16]))]", "Z",
      "(U8 | U16)", NULL},
    {"[X: Any val, Y: X, Z: Y, K, B: (Box[Y] & Box[K]), L: (Box[K] & Box[U8])]",
      "Z", "U8", NULL},
    {"[X, Y: X, Z: Y, B: (Box[Y] & Box[C iso])]", "Z", "C iso", NULL},

    // X has to be a C, so a C fits A.
    {"[A, X: A, B: (Box[X] & Box[C ref])]", "C ref", "A", NULL},
    {"[A, X: A, B: (Box[X] & Box[C iso])]", "C iso", "A", NULL},
    {"[A, X: A, B: (Box[X] & Box[C val])]", "C val", "A", NULL},

    // X has to be a tuple that fits A, and its first element fits K.
    {"[A: Any val, X: A, K: Any val, E: K, B: (Box[X] & Box[(U8, U16)]),\n"
      "    L: (Box[E] & Box[U8])]", "X", "(K, U16)", NULL},

    // A fits the constraint of Y, in each order.
    {"[A: Any val, X: A, Y: (X | None), B: (Box[A] & Box[Y])]", "A",
      "(X | None)", NULL},
    {"[Y: (X | None), X: A, A: Any val, B: (Box[Y] & Box[A])]", "A",
      "(X | None)", NULL},
    {"[X: A, Y: (X | None), A: Any val, B: (Box[A] & Box[Y])]", "A",
      "(X | None)", NULL},
    {"[X: A, A: Any val, Y: (X | None), B: (Box[Y] & Box[A])]", "A",
      "(X | None)", NULL},

    // The type parameter has to be the target.
    {"[A, B: (Box[A] & Box[U8])]", "A", "U8", NULL},
    {"[A, B: (Box[U8] & Box[A])]", "A", "U8", NULL},
    {"[B: (Box[A] & Box[U8]), A]", "A", "U8", NULL},
    {"[A, B: Box[A]]", "A", "U8", "B <: Box[U8]"},
    {"[A, B: (Box[A] & Box[U8])]", "U8", "A", NULL},
    {"[A, B: (Box[A] & Box[C ref])]", "A", "C ref", NULL},
    {"[A, B: (Box[A] & Box[C ref])]", "A", "C box", NULL},
    {"[A, B: (Box[A] & Box[C iso])]", "A", "C val", NULL},
    {"[A, B: (Box[A] & Box[U8])]", "(A, A)", "(U8, U8)", NULL},
    {"[A, B: (Box[A] & Box[U8])]", "(A | None)", "(U8 | None)", NULL},
    {"[A, B: (Box[A] & Box[U8])]", "Opt[A]", "Opt[U8]", NULL},
    {"[A, B: (Box[A] & Box[U8])]", "Box[A]", "Box[U8]", NULL},
    {"[A, B: (Box[A] & Box[(U8 | None)])]", "U8", "A", NULL},
    {"[A, B: (Box[A] & Box[Box[U8] val])]", "A", "Box[U8] val", NULL},

    // Another one has the same type argument, and its bounds count too.
    {"[A, K, B: (Box[A] & Box[K])]", "A", "K", NULL},
    {"[A, K, B: (Box[K] & Box[A])]", "A", "K", NULL},
    {"[A, K, L, B: (Box[A] & Box[K]), M: (Box[L] & Box[K])]", "A", "L", NULL},
    {"[A: Any val, K: U8, B: (Box[A] & Box[K])]", "A", "U8", NULL},
    {"[A: Any val, K: U8, B: (Box[K] & Box[A])]", "A", "U8", NULL},
    {"[A: T1 val, K: T2 val, B: (Box[A] & Box[K])]", "A", "(T1 val & T2 val)",
      NULL},
    {"[A: T1 val, K: T2 val, B: (Box[K] & Box[A])]", "A", "(T1 val & T2 val)",
      NULL},
    {"[A: T1 val, K: T2 val, B: (Box[A] & Box[K])]", "(A | None)",
      "((T1 val & T2 val) | None)", NULL},

    // The target has the same type argument as one whose constraint says more.
    {"[A: Any val, K: C val, B: (Box[A] & Box[K])]", "C val", "A", NULL},
    {"[A: Any val, K: C val, B: (Box[K] & Box[A])]", "C val", "A", NULL},
    {"[A: Any val, K: C val, B: Box[K]]", "C val", "A", "B <: Box[A]"},
    {"[A: Any val, K: C val, B: (Box[K] & Box[A])]", "(C val, U8)",
      "((A, U8) | None)", NULL},

    // Each part of the type can have the same type parameter.
    {"[A: Any val, K: U8, B: (Box[A] & Box[K])]", "(A, A)", "(U8, U8)", NULL},
    {"[A: Any val, K: U8, B: (Box[A] & Box[K])]", "Opt[A]", "Opt[U8]", NULL},
    {"[A: Any val, K: C val, B: (Box[A] & Box[K])]", "this->A", "C val", NULL},

    // The constraint is a type parameter that has to be the target.
    {"[K: Any val, A: K, B: (Box[K] & Box[U8])]", "A", "U8", NULL},
    {"[K: Any val, A: (K & Any val), B: (Box[K] & Box[U8])]", "A", "U8", NULL},
    {"[K: Any val, L: K, A: L, B: (Box[U8] & Box[K])]", "A", "U8", NULL},

    // A bound that is a type alias.
    {"[A: Any val, K: Opt[U8], B: (Box[A] & Box[K])]", "A", "(U8 | None)",
      NULL},

    // Two type parameters that have nothing to do with each other.
    {"[A, K, B: (Box[A] & Box[U8]), E: (Box[K] & Box[C val])]", "(A | K)",
      "(U8 | C val)", NULL},

    // A viewpoint.
    {"[A, B: (Box[A] & Box[C val])]", "this->A", "this->C val", NULL},

    // An interface with a type parameter that has to be another type.
    {"[A, B: (Box[A] & Box[U8])]", "Take[A]", "Take[U8]", NULL},
    {"[Z: C #read, Y: Z]", "Take[Y]", "Take[Z]", NULL},
    {"[Z: C #read, Y: Z]", "Take[Z]", "Take[Y]", NULL},

    // The capability of the constraint isn't the one in the condition.
    {"[A: C ref]", "A", "D val", "A <: C box"},

    {"[K: Any val, L: U8, A: (K & Any val), B: (Box[K] & Box[L])]", "A", "U8",
      NULL},

    // No type arguments fit there, so there is no value.
    {"[A: C val]", "A", "D val", "A <: U8"},
    {"[A: C val]", "D val", "A", "A <: U8"},
    {"[A, B: (Box[A] & Box[U8] & Box[C ref])]", "A", "D val", NULL},
    {"[A, B: (Box[A] & Box[Box[A]])]", "A", "D val", NULL}
  };

  for(const FitCase& c : cases)
  {
    for(const FitSite& site : sites)
    {
      std::string src = program(c, site);
      SCOPED_TRACE(src);
      restart();
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(ValueFitsTest, DoesntFit)
{
  static const FitCase cases[] =
  {
    {"[A, B: Box[A]]", "A", "U8", NULL},
    {"[A, B: (Box[A] & Box[U16])]", "A", "U8", NULL},
    {"[A, B: Box[A]]", "A", "U8", "B <: Box[U16]"},

    // The capability has to fit too.
    {"[A, B: (Box[A] & Box[C ref])]", "A", "C val", NULL},
    {"[A, B: (Box[A] & Box[C box])]", "A", "C ref", NULL},
    {"[A, B: (Box[A] & Box[C val])]", "C ref", "A", NULL},

    // A Box isn't a subtype of one with another type argument.
    {"[A, K: A, B: (Box[A] & Box[(U8 | None)])]", "Box[K]", "Box[A]", NULL},

    // A type can be a Take of both.
    {"[A, B: (Take[A] & Take[U8])]", "A", "U8", NULL},

    // Only one of them has to be a U8.
    {"[A, K, B: (Box[A] & Box[U8])]", "(A | K)", "U8", NULL},
    {"[A, B: (Box[A] & Box[U8])]", "(A | None)", "U8", NULL},

    // K can be a D val.
    {"[A: Any val, K: (C val | D val), B: (Box[K] & Box[A])]", "C val", "A",
      NULL},
    {"[A: Any val, K: T1 val, B: (Box[K] & Box[A])]", "C val", "A", NULL},

    // One member of the constraint makes A a U16.
    {"[A, B: ((Box[A] & Box[U8]) | (Wrap[A] & Wrap[U16]))]", "A", "U8", NULL},

    // More than one case is left, and the value doesn't fit in each one.
    {"[A: Any val, B: (Box[A] & (Box[U8] | Box[U16]))]", "A", "U8", NULL},
    {"[A: Any val, B: (Box[A] & (Box[U8] | Box[U16]))]", "U8", "A", NULL},
    {"[A: Any val, K, B: (Box[(A, K)] & (Box[(U8, U8)] | Box[(U16, U16)])),\n"
      "    L: (Wrap[K] & (Wrap[U8] | Wrap[U16]))]", "A", "U8", NULL},

    // B can be a union, so the two elements can be different.
    {"[A: Any val, B: (A & (U8 | U16))]", "(B, B)",
      "((U8, U8) | (U16, U16))", NULL},
    {"[A: Any val, B: (A & (U8 | U16))]", "(Take[U8] & Take[U16])", "Take[B]",
      NULL},

    // Q can be a (C ref | C val), also without the D.
    {"[Q: (Any #read & (C #any | D iso)), R: Q]", "Q", "R", NULL},
    {"[Q: (Any #read & (C #any | D iso)), R: (Q & Any val)]", "Q", "R", NULL},

    // One type can be a Tr[A] and also a Tr[U8] or a Tr[U16].
    {"[A: Any val, B: (Tr[A] & (Tr[U8] | Tr[U16]))]", "A", "(U8 | U16)", NULL},

    // A can be a (U8 | None), and X a U8.
    {"[A: Any val, X: A, Y: (X | None), B: (Box[A] & Box[Y])]", "A", "X",
      NULL},

    // X can be a (U8 | U16).
    {"[X: Any val, Y: X, Z: Y, B: (Box[Y] & Box[U8])]", "X", "U8", NULL},

    // A can be a C ref, and it can be a (C iso | None).
    {"[A, X: A, B: (Box[X] & Box[C ref])]", "C val", "A", NULL},
    {"[A, X: A, B: (Box[X] & Box[C iso])]", "A", "C iso", NULL},

    // X can be a D.
    {"[X: (A | D val), A, B: (Box[X] & Box[(U8 | D val)])]", "X", "A", NULL},
    {"[X: (A | Tr[U8] val), A, B: (Box[X] & Box[Tr[U16] val])]", "X", "A",
      NULL},

    // L can be None.
    {"[A: Any val, L: Any val, B: (Box[A] & (Box[U8] | Box[U16])),\n"
      "    K: (Box[L] & (Box[Bool] | Box[None]))]", "(A, L)",
      "((U8 | U16), Bool)", NULL},

    // A constraint isn't what the type argument has to be.
    {"[A: U8, K, B: (Box[K] & Box[A])]", "K", "U16", NULL},

    // Neither the value nor the target names the type parameter.
    {"[A: C val]", "D val", "U8", "A <: U8"}
  };

  for(const FitCase& c : cases)
  {
    for(const FitSite& site : sites)
    {
      std::string src = program(c, site);
      SCOPED_TRACE(src);
      restart();
      TEST_ERROR(src.c_str(), site.error);
    }
  }
}


TEST_F(ValueFitsTest, UndecidedIsAnErrorThatSaysSo)
{
  FitCase c = {"[A: Impl val]", "A", "D val", "A <: Grow2[U8] val"};

  for(const FitSite& site : sites)
  {
    std::string src = program(c, site);
    SCOPED_TRACE(src);
    restart();

    // A value that leaves the iftype is checked against the declared type.
    const char* error = site.error;

    if(strstr(site.code, "ELSE") != NULL)
      error = "ponyc can't tell if this value fits the declared type";

    TEST_ERROR(src.c_str(), error);
    DO(check_frame_contains(0, "ponyc can't tell whether the constraints of"));
  }

  // The same without an iftype.
  FitCase outside = {"[A: (Impl val & Grow2[U8] val)]", "A", "D val", NULL};

  for(const FitSite& site : sites)
  {
    std::string src = program(outside, site);
    SCOPED_TRACE(src);
    restart();
    TEST_ERROR(src.c_str(), site.error);
    DO(check_frame_contains(0, "ponyc can't tell whether the constraints of"));
  }
}


// A value that leaves an iftype is checked with the type parameter outside of
// it. So the condition doesn't say which member of a union A is, whether or not
// there is another type parameter.
TEST_F(ValueFitsTest, ConditionDoesntChooseForAValueThatLeaves)
{
  for(const char* other : {"", ", K", ", K: A"})
  {
    for(const char* constraint : {"(U8 | U16)", "(Any val & (U8 | U16))",
      "(Same[A] val & (U8 | U16))"})
    {
      std::string src = std::string("interface Same[R]\n"
        "class val Box[R]\n"
        "primitive P\n"
        "  fun f[A: ") + constraint + other + "](d: Bool, b: A, v: U8): A =>\n"
        "    while d do iftype A <: U8 then break v else break b end else b "
        "end\n";
      SCOPED_TRACE(src);
      restart();
      TEST_ERROR(src.c_str(), body_error);
    }
  }

  // Here, the constraint of B says it, also outside of the iftype.
  const char* valid =
    "class val Box[R]\n"
    "primitive P\n"
    "  fun f[A: Any val, B: (Box[A] & (Box[U8] | Box[U16]))](d: Bool, a: A):\n"
    "    (U8 | U16)\n"
    "  =>\n"
    "    iftype A <: U8 then a else a end\n";
  restart();
  TEST_COMPILE(valid);
}


// Constraints that need more cases than the compiler looks at.
TEST_F(ValueFitsTest, TooManyCasesIsAnErrorThatSaysSo)
{
  // `count` members, which are Box[Wrap[U8]], Box[Wrap[Wrap[U8]]] and so on.
  auto choices = [](size_t count)
  {
    std::string type = "U8";
    std::string members;

    for(size_t i = 0; i < count; i++)
    {
      type = "Wrap[" + type + "] val";
      members += ((i > 0) ? " | Box[" : "Box[") + type + "]";
    }

    return "(" + members + ")";
  };

  // The value doesn't fit in any case.
  std::string one = "[A: Any val, B: (Box[A] & " + choices(65) + ")]";
  std::string two = "[A: Any val, L: Any val, B: (Box[A] & " + choices(40) +
    "),\n    K: (Box[L] & " + choices(40) + ")]";
  std::string few = "[A: Any val, B: (Box[A] & " + choices(10) + ")]";

  const FitCase too_many[] =
  {
    {one.c_str(), "A", "D val", NULL},
    {two.c_str(), "(A, L)", "(Any val, D val)", NULL}
  };

  for(const FitCase& c : too_many)
  {
    std::string src = program(c, sites[0]);
    SCOPED_TRACE(src);
    restart();
    TEST_ERROR(src.c_str(), sites[0].error);
    DO(check_frame_contains(0, "ponyc can't tell whether the constraints of"));
  }

  FitCase c = {few.c_str(), "A", "D val", NULL};
  std::string src = program(c, sites[0]);
  SCOPED_TRACE(src);
  restart();
  TEST_ERROR(src.c_str(), sites[0].error);
  DO(check_frame_contains(0, "is not a subtype of D val"));
}


TEST_F(ValueFitsTest, OtherPlaces)
{
  const char* src =
    "use @take[None](x: U8)\n"
    "class Box[R]\n"
    "class C\n"
    "  var n: U8 = 0\n"
    "class Hold[A: Any val, B: (Box[A] & Box[U8])]\n"
    "  var f: U8\n"
    "  new create(a: A) => f = a\n"
    "  fun ref set(a: A) => f = a\n"
    "  fun viewed(h: Has[A]): U8 => h.a\n"
    "class Has[A: Any val]\n"
    "  let a: A\n"
    "  new create(a': A) => a = a'\n"
    "primitive P\n"
    "  fun two(x: U8, y: U8): U8 => x + y\n"
    "  fun ffi[A: Any val, B: (Box[A] & Box[U8])](a: A) => @take(a)\n"
    "  fun default[A: Any val, B: (Box[A] & Box[U8])](a: A = U8(1)) => None\n"
    "  fun partial[A: Any val, B: (Box[A] & Box[U8])](a: A): U8 =>\n"
    "    let p = this~two(a)\n"
    "    p(1)\n"
    "  fun partial_in[A: Any val, B: Box[A]](a: A): U8 =>\n"
    "    iftype B <: Box[U8] then\n"
    "      let p = this~two(a)\n"
    "      p(1)\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun array[A: Any val, B: (Box[A] & Box[U8])](a: A): Array[U8] =>\n"
    "    [as U8: a; 2]\n"
    "  fun nested[A: Any val, B: Box[A]](a: A, c: Bool): U8 =>\n"
    "    if c then\n"
    "      iftype B <: Box[U8] then a else 0 end\n"
    "    else\n"
    "      1\n"
    "    end\n"
    "  fun arg_branch[A: Any val, B: Box[A]](a: A): U8 =>\n"
    "    two(iftype B <: Box[U8] then a else 0 end, 1)\n"
    "  fun ffi_branch[A: Any val, B: Box[A]](a: A) =>\n"
    "    @take(iftype B <: Box[U8] then a else U8(0) end)\n"
    "  fun guarded[A: Any val, B: Box[A]](a: A): (U8 | None) => None\n"
    "  fun guarded[A: Any val, B: Box[A]](a: A): U8 iftype B <: Box[U8] =>\n"
    "    a\n"
    "  fun partial_never[A: String](a: A): U8 =>\n"
    "    iftype A <: U8 then\n"
    "      let p = this~viewed(a)\n"
    "      p(1)\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun viewed(c: C val, x: U8): U8 => c.n + x\n"
    "  fun partial_branch[A: Any val, B: Box[A]](a: A): U8 =>\n"
    "    let x: U8 = iftype B <: Box[U8] then a else 0 end\n"
    "    let p = this~two(x)\n"
    "    p(1)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.arg_branch[U8, Box[U8]](1)\n"
    "    P.arg_branch[C val, Box[C val]](recover C end)\n"
    "    P.ffi_branch[U8, Box[U8]](1)\n"
    "    P.guarded[U8, Box[U8]](1)\n"
    "    P.guarded[C val, Box[C val]](recover C end)\n"
    "    P.partial_never[String](\"\")\n"
    "    P.partial_branch[U8, Box[U8]](1)\n"
    "    P.partial_branch[C val, Box[C val]](recover C end)\n"
    "    P.ffi[U8, Box[U8]](1)\n"
    "    P.default[U8, Box[U8]]()\n"
    "    P.partial[U8, Box[U8]](1)\n"
    "    P.partial_in[U8, Box[U8]](1)\n"
    "    P.partial_in[C val, Box[C val]](recover C end)\n"
    "    P.array[U8, Box[U8]](1)\n"
    "    P.nested[U8, Box[U8]](1, true)\n"
    "    Hold[U8, Box[U8]](1).>set(2).viewed(Has[U8](3))\n";

  TEST_COMPILE_IR(src);
}


TEST_F(ValueFitsTest, ConsumeIsSuggestedForATypeThatHasToBeAnIso)
{
  const char* cases[][2] =
  {
    {"let x: C val = a", assign_error},
    {"take(a)", arg_error},
    {"this~take(a)", arg_error},
    {"let x: C val = iftype D <: U8 then a else C end", assign_error},
    {"@take_c(a)", arg_error}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("use @take_c[None](x: C val)\n"
      "class C\n"
      "class Box[R]\n"
      "primitive P\n"
      "  fun take(x: C val) => None\n"
      "  fun f[A, B: (Box[A] & Box[C iso]), D](a: A) =>\n"
      "    ") + c[0] + "\n";
    SCOPED_TRACE(src);
    restart();
    TEST_ERROR(src.c_str(), c[1]);
    DO(check_frame_contains(0, "C iso is not a subtype of C val^"));
    DO(check_frame_contains(0, "Perhaps you meant to consume this variable"));
  }
}


// K says what A is, and the value is still an alias or seen through a box.
TEST_F(ValueFitsTest, BoundOfAnEqualTypeParameterKeepsAliasAndViewpoint)
{
  struct { const char* method; bool fits; } cases[] =
  {
    {"f[A: Any #any, K: C iso, B: (Box[A] & Box[K])](a: A) =>\n"
      "    let x: C iso = a\n", false},
    {"f[A: Any #any, K: C iso, B: (Box[A] & Box[K])](a: A) =>\n"
      "    let x: C iso = consume a\n", true},
    {"f[A: Any #any, K: C ref, B: (Box[A] & Box[K])](a: box->A) =>\n"
      "    let x: C ref = a\n", false},
    {"f[A: Any #any, K: C ref, B: (Box[A] & Box[K])](a: box->A) =>\n"
      "    let x: C box = a\n", true}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class C\n"
      "class Box[R]\n"
      "primitive P\n"
      "  fun ") + c.method;
    SCOPED_TRACE(src);
    restart();

    if(c.fits)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), assign_error);
    }
  }
}


// A consumed iso or trn fits a val, but one that is seen through a box doesn't.
TEST_F(ValueFitsTest, ViewpointIsMoreThanWhatItsTypeParameterFits)
{
  struct
  {
    const char* first;
    const char* second;
    const char* value;
    const char* target;
    bool fits;
  } cases[] =
  {
    {"C iso", "Any iso", "box->A", "C val", false},
    {"C iso", "Any iso", "this->A", "C val", false},
    {"C iso", "Any iso", "this->A", "this->C ref", false},
    {"C iso", "Any iso", "V->A", "C val", false},
    {"C iso", "Any iso", "V->A", "C tag", true},
    {"C iso", "Any iso", "box->(A, U8)", "(C val, U8)", false},
    {"C iso", "Any iso", "box->Opt[A]", "(C val | None)", false},
    {"C iso", "Any iso", "box->Opt[A]", "(C tag | None)", true},
    {"C trn", "Any trn", "box->A", "C val", false},
    {"C trn", "Any trn", "box->A", "C box", true},
    {"C ref", "Any ref", "box->A", "C val", false},
    {"C ref", "Any ref", "box->A", "C ref", false},
    {"C ref", "Any ref", "box->A", "C box", true},

    // The type parameter alone doesn't fit these.
    {"C ref", "Any ref", "val->A", "C val", true},
    {"C ref", "Any ref", "W->A", "C val", true},
    {"I1 ref", "I2 ref", "val->A", "(I1 val & I2 val)", true},
    {"C ref", "Any ref", "val->Opt[A]", "(C val | None)", true}
  };

  for(const auto& c : cases)
  {
    // Either type parameter has the constraint that says more, and either one
    // comes first.
    for(int i = 0; i < 4; i++)
    {
      std::string src = std::string("class C\n"
        "class D\n"
        "class Box[R]\n"
        "trait I1\n"
        "trait I2\n"
        "type Opt[R] is (R | None)\n"
        "class P\n"
        "  fun f[V: D #read, W: D val, A: ") +
        ((i & 1) ? c.first : c.second) + ", K: " +
        ((i & 1) ? c.second : c.first) + ", B: " +
        ((i & 2) ? "(Box[A] & Box[K])" : "(Box[K] & Box[A])") + "](v: " +
        c.value + "): " + c.target + " =>\n"
        "    consume v\n";
      SCOPED_TRACE(src);
      restart();

      if(c.fits)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERROR(src.c_str(), body_error);
      }
    }
  }
}


// The partial application stores the argument as what the parameter takes.
TEST_F(ValueFitsTest, PartialApplicationOfAnIso)
{
  struct { const char* body; const char* error; } cases[] =
  {
    {"let p = this~take_val(consume a); p(1)", NULL},
    {"let p = this~take_val(a); p(1)", arg_error},

    // The lambda can run more than once.
    {"let p = this~take_iso(consume a); p(1)", arg_error}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class C\n"
      "class Box[R]\n"
      "primitive P\n"
      "  fun take_val(x: C val, y: U8) => None\n"
      "  fun take_iso(x: C iso, y: U8) => None\n"
      "  fun f[A, B: (Box[A] & Box[C iso])](a: A) =>\n"
      "    ") + c.body + "\n";
    SCOPED_TRACE(src);
    restart();

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), c.error);
    }
  }
}


// A value fits, but A is still a type parameter with its own constraint.
TEST_F(ValueFitsTest, OtherUsesOnlyLookAtTheConstraint)
{
  const char* cases[][2] =
  {
    {"a + 1", "couldn't find 'add' in 'Any'"},
    {"let g = {(x: A): U8 => x}", body_error},
    {"let o = object fun get(x: A): U8 => x end", body_error}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class Box[R]\n"
      "primitive P\n"
      "  fun f[A: Any val, B: (Box[A] & Box[U8])](a: A) =>\n"
      "    ") + c[0] + "\n";
    SCOPED_TRACE(src);
    restart();
    TEST_ERROR(src.c_str(), c[1]);
  }
}


TEST_F(ValueFitsTest, ErrorNamesThePartThatDoesntFit)
{
  // The A fits, so only the string is wrong.
  const char* cases[][2] =
  {
    {"let x: U8 = if c then a else \"s\" end", "String val is not a subtype"},
    {"let x: (U8, U8) = (a, \"s\")", "String val is not a subtype"},
    {"let u: (A | String) = a; let x: U8 = u", "String val is not a subtype"},

    // The notes for an iftype are about its branches.
    {"let x: U8 = iftype D <: U8 then a else \"s\" end",
      "this branch's value has type String val"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class Box[R]\n"
      "primitive P\n"
      "  fun f[A: Any val, B: (Box[A] & Box[U8]), D: Any #any](a: A, c: Bool) =>\n"
      "    ") + c[0] + "\n";
    SCOPED_TRACE(src);
    restart();
    TEST_ERROR(src.c_str(), assign_error);
    DO(check_frame_contains(0, c[1]));
    DO(check_info_count(0, 2));
  }
}


// The error is about the types of all the type parameters, also if nothing
// connects them.
TEST_F(ValueFitsTest, ErrorHasTheTypesOfEachTypeParameter)
{
  const char* src =
    "class Box[R]\n"
    "primitive P\n"
    "  fun f[A: Any val, L: Any val, B: (Box[A] & Box[U8]),\n"
    "    K: (Box[L] & Box[Bool])](v: (A, L)) =>\n"
    "    let x: (U8, U16) = v\n";

  TEST_ERROR(src, assign_error);
  DO(check_frame_contains(0, "Bool val is not a subtype of U16 val"));
}


// A condition and an assignment find the same types.
TEST_F(ValueFitsTest, ConditionAndAssignmentAgree)
{
  struct { const char* typeparams; bool fits; } cases[] =
  {
    {"[A: Any val, B: (Box[A] & Box[Bool])]", true},
    {"[A: (Bool | C val), B: (Box[A] & Box[K]), K: (Bool | U8)]", true},
    {"[A: Any val, K: Bool, B: (Box[A] & Box[K])]", true},

    // K has to be a T val, which isn't known to have a constructor.
    {"[A: Any val, K: Make val, B: (Box[A] & Box[Bool]),\n"
      "    L: (Two[A, K] & Two[A, T val])]", true},

    {"[A: Any val, B: (Box[A] & (Box[Bool] | Box[U8])),\n"
      "    K: (Box[A] & (Box[Bool] | Box[U16]))]", true},

    {"[A: Any val, B: (Box[A] & Box[U8])]", false},
    {"[A: (Bool | C val), B: Box[A]]", false},
    {"[A: Any val, B: (Box[A] & (Box[Bool] | Box[U8]))]", false}
  };

  for(const auto& c : cases)
  {
    for(bool condition : {true, false})
    {
      std::string src = std::string("class C\n"
        "class Box[R]\n"
        "class Two[Q, R]\n"
        "trait T\n"
        "interface Make\n"
        "  new val create()\n"
        "primitive P\n"
        "  fun f") + c.typeparams + "(a: A) =>\n"
        "    " + (condition ? "if a then None end\n" : "let b: Bool = a\n");
      SCOPED_TRACE(src);
      restart();

      if(c.fits)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERROR(src.c_str(), condition ? "condition must be a Bool" :
          assign_error);
      }
    }
  }
}


// The type that A has to be names K, and the constraint of L says what K is.
TEST_F(ValueFitsTest, TypeThatNamesAnEqualTypeParameterInAnyOrder)
{
  for(const char* equal : {"(Box[L] & Box[K])", "(Box[K] & Box[L])"})
  {
    for(const char* name : {"K", "L"})
    {
      const std::string params[] =
      {
        std::string("K: Any val, L: Bool, B: ") + equal + ", M: (Box[A] & Box[(" +
          name + " | Bool)])",
        std::string("K: Any val, L: Bool, B: ") + equal + ", M: (Box[A] & Box[(" +
          name + ", U8)])"
      };
      const char* bodies[2][2] =
      {
        {"if a then None end", "let b: Bool = a"},
        {"let t: (Bool, U8) = a", "let t: ((Bool | None), U8) = a"}
      };

      for(int i = 0; i < 2; i++)
      {
        for(const char* body : bodies[i])
        {
          std::string src = std::string("class Box[R]\n"
            "primitive P\n"
            "  fun f[A: Any val, ") + params[i] + "](a: A) =>\n"
            "    " + body + "\n";
          SCOPED_TRACE(src);
          restart();
          TEST_COMPILE(src.c_str());
        }
      }
    }
  }
}


// Written out, the bounds of the last type parameter have more than a million
// parts.
TEST_F(ValueFitsTest, BoundsThatRepeatEachOther)
{
  std::string params = "A0: Any val, A1: Any val";

  for(int i = 2; i < 32; i++)
    params += ", A" + std::to_string(i) + ": (A" + std::to_string(i - 1) +
      " | A" + std::to_string(i - 2) + ")";

  std::string start = "class Box[R]\n"
    "primitive P\n"
    "  fun f[" + params + ", K: Bool, B: (Box[A0] & Box[K]),\n"
    "    M: (Box[A1] & Box[K])](a: A31) =>\n"
    "    ";

  for(const char* body : {"if a then None end\n", "let b: Bool = a\n"})
  {
    SCOPED_TRACE(body);
    restart();
    TEST_COMPILE((start + body).c_str());
  }

  restart();
  TEST_ERROR((start + "let b: U8 = a\n").c_str(), assign_error);
}


// Written out, the type has more than a million elements.
TEST_F(ValueFitsTest, AliasesThatRepeatEachOther)
{
  std::string aliases = "type T0[R] is (R, R)\n";

  for(int i = 1; i < 20; i++)
  {
    std::string inner = "T" + std::to_string(i - 1) + "[R]";
    aliases += "type T" + std::to_string(i) + "[R] is (" + inner + ", " +
      inner + ")\n";
  }

  const char* cases[][3] =
  {
    // The target, the value, and both with a type parameter.
    {"A", "(T19[U8] | U8)", NULL},
    {"T7[A]", "(T7[U8] | None)", NULL},
    {"T19[U8]", "(T19[A] | None)", NULL},

    // The type parameters only have to be the same.
    {"T19[L]", "(T19[M] | None)", NULL},
    {"T19[C val]", "(T19[M] | None)", NULL},
    {"T7[L]", "(T7[C val] | None)", NULL},
    {"T9[L]", "(T9[(M, M)] | None)", body_error},
    {"A", "(T19[U8] | U16)", body_error}
  };

  for(const auto& c : cases)
  {
    std::string src = aliases + "class C\n"
      "class Box[R]\n"
      "primitive P\n"
      "  fun f[A: Any val, K: U8, B: (Box[A] & Box[K]), L: C val, M: Any val,\n"
      "    N: (Box[M] & Box[L])](v: " + c[0] + "): " + c[1] + " =>\n"
      "    v\n";
    SCOPED_TRACE(c[0]);
    restart();

    if(c[2] == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), c[2]);
    }
  }
}


// Each condition is about one type parameter, and together they say what A is.
TEST_F(ValueFitsTest, ConditionsThatNameEachOther)
{
  const char* start =
    "class C\n"
    "class D\n"
    "primitive P\n"
    "  fun f[A: C #any, B: C #any](b: B) =>\n"
    "    iftype A <: B then\n"
    "      iftype B <: A then\n"
    "        iftype A <: C val then\n";
  const char* end =
    "        end\n"
    "      end\n"
    "    end\n";

  std::string fits = std::string(start) + "          let x: C val = b\n" + end;
  TEST_COMPILE(fits.c_str());

  restart();
  std::string wrong = std::string(start) + "          let x: D val = b\n" + end;
  TEST_ERROR(wrong.c_str(), assign_error);
}


// Assign it to a variable of the type that it has to be first.
TEST_F(ValueFitsTest, TupleIsntTakenApartThroughATypeParameter)
{
  const char* start =
    "class Box[R]\n"
    "primitive P\n"
    "  fun f[A: Any val, B: (Box[A] & Box[(U8, U16)])](a: A) =>\n";

  std::string direct = std::string(start) + "    (let x, let y) = a\n";
  TEST_ERROR(direct.c_str(), "could not infer type of local");

  restart();
  std::string assigned = std::string(start) +
    "    let t: (U8, U16) = a\n"
    "    (let x, let y) = t\n"
    "    let z: U16 = y\n";
  TEST_COMPILE(assigned.c_str());
}


TEST_F(ValueFitsTest, CastToATypeThatTheValueHasToBeIsStillACast)
{
  // The check for a cast that does nothing doesn't use the constraints.
  const char* src =
    "class Box[R]\n"
    "primitive P\n"
    "  fun f[A: Any val, B: (Box[A] & Box[U8])](a: A): U8 ? => a as U8\n";

  TEST_COMPILE(src);
}
