#include <gtest/gtest.h>
#include <platform.h>

#include <string.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "util.h"


// A check of the constraints on a type parameter can stop before it has an
// answer. If a viewpoint through `this` needs that answer to simplify, the
// program has an error wherever it uses the viewpoint's type.

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

// Comes right before each place in a source that has an error.
#define E "/*E*/"

#define UNDECIDED "can't determine whether 'this->' can be removed from the " \
  "type "

// The compiler can't tell whether Grow1[U8] and Grow2[U8] are the same type,
// because comparing their methods leads to larger and larger types. So it can't
// tell whether `T <: Boxed[Grow2[U8]] val` can hold for a T that is a
// Boxed[Grow1[U8]].
static const char* const prelude =
  "interface val Grow1[A]\n"
  "  fun f(): Grow1[Array[A]]\n"
  "interface val Grow2[A]\n"
  "  fun f(): Grow2[Array[A]]\n"
  "class Boxed[X]\n"
  "  let v: X\n"
  "  new create(v': X) => v = consume v'\n"
  "class Q[A: Any #read]\n"
  "  new create() => None\n";

// A constraint that the compiler can't decide on, even outside an iftype.
#define BOTH "(Boxed[Grow1[U8]] val & Boxed[Grow2[U8]] val)"

class UndecidedViewTest : public PassTest
{
protected:
  // `members` are those of a class with the type parameter T, and `body` is
  // code in the branch that the compiler can't decide on.
  static std::string in_branch(const std::string& body,
    const std::string& params = "", const std::string& members = "",
    const std::string& typeparams = "", const std::string& types = "")
  {
    return std::string(prelude) + types +
      "class C[T: Boxed[Grow1[U8]] #read" + typeparams + "]\n" + members +
      "  fun g(" + params + ") =>\n"
      "    iftype T <: Boxed[Grow2[U8]] val then\n"
      "      " + body + "\n"
      "      None\n"
      "    end\n";
  }

  // `src` has one error at each E, which starts with `message`, and no other.
  void errors_at_marks(const std::string& src, const char* message = UNDECIDED)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(src);

    std::vector<std::string> expected;
    size_t line = 1;
    size_t start = 0;

    for(size_t i = 0; i < src.size(); i++)
    {
      if(src[i] == '\n')
      {
        line++;
        start = i + 1;
      }
      else if(src.compare(i, strlen(E), E) == 0)
      {
        expected.push_back(std::to_string(line) + ":" +
          std::to_string(i + strlen(E) - start + 1));
      }
    }

    ASSERT_FALSE(expected.empty());
    DO(test_error(src.c_str(), "expr"));
    std::vector<std::string> found;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      EXPECT_EQ(0, strncmp(e->msg, message, strlen(message))) << e->msg;
      found.push_back(std::to_string(e->line) + ":" + std::to_string(e->pos));
    }

    std::sort(expected.begin(), expected.end());
    std::sort(found.begin(), found.end());
    EXPECT_EQ(expected, found);
  }

  void compiles(const std::string& src)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
};


TEST_F(UndecidedViewTest, Reads)
{
  // A parameter, a field, and an element of a tuple.
  DO(errors_at_marks(in_branch("let y: T = " E "x", "x: this->T")));
  DO(errors_at_marks(in_branch("let y = " E "x", "x: this->T")));
  DO(errors_at_marks(in_branch(E "x", "x: this->T")));
  DO(errors_at_marks(in_branch("let y: T = " E "_t", "",
    "  let _t: T\n  new create(t: T) => _t = t\n")));
  DO(errors_at_marks(in_branch(E "x._1", "x: (this->T, U8)")));
  DO(errors_at_marks(in_branch("consume " E "x", "x: this->T")));

  // Each read is an error.
  DO(errors_at_marks(in_branch(E "x\n      " E "x", "x: this->T")));
}


TEST_F(UndecidedViewTest, WrittenTypes)
{
  // One error for each written type, however many parts of it can't be decided,
  // and none for the variable that has it.
  DO(errors_at_marks(in_branch("let y: (this->T " E "| None) = None")));
  DO(errors_at_marks(in_branch(
    "let y: (this->T | Array[this->T] " E "| None) = None")));

  // The default type argument of D is a copy of the written one.
  DO(errors_at_marks(in_branch("let z: (D[this->T] " E "| None) = None", "", "",
    "", "class D[A: Any #read, B: Any #read = A]\n")));

  // An outer viewpoint around an undecided one.
  DO(errors_at_marks(in_branch("let a: (Y->this->T " E "| None) = None", "", "",
    ", Y: (Boxed[U8] val & HasF)", "interface val HasF\n  fun f2()\n")));
}


TEST_F(UndecidedViewTest, Message)
{
  TEST_ERRORS_1(in_branch("let y = x", "x: this->T").c_str(),
    UNDECIDED "this->T val");
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e->frame);
  EXPECT_STREQ("a check of the constraints on its type parameters stopped "
    "before it decided. If an iftype applies here, its condition is one of "
    "those constraints", e->frame->msg);
}


TEST_F(UndecidedViewTest, Conditions)
{
  // The compiler makes a constraint for U from the written type. That one has
  // no error of its own.
  const std::string start = std::string(prelude) +
    "class C[S: " BOTH ", U: Any #read]\n";
  DO(errors_at_marks(start +
    "  fun g() =>\n"
    "    iftype U <: " E "Boxed[this->S] val then None end\n"));
  DO(errors_at_marks(start +
    "  fun g() =>\n"
    "    iftype U <: String val then None\n"
    "    elseif U <: " E "Boxed[this->S] val then None end\n"));
  DO(errors_at_marks(start +
    "  fun g(): None => None\n"
    "  fun g(): None iftype U <: " E "Boxed[this->S] val => None\n"));
}


TEST_F(UndecidedViewTest, DeclarationsInAnAssignment)
{
  // Only the written types have an error, not the tuple of the variables.
  DO(errors_at_marks(in_branch("(let a: (this->T " E "| None)) = None")));
  DO(errors_at_marks(in_branch(
    "(let a: (this->T " E "| None), let b: U8) = (None, U8(1))")));
  DO(errors_at_marks(in_branch(
    "(var a: (this->T " E "| None), var b: (U8 | this->T " E
    "| None)) = (None, U8(1))")));
  DO(errors_at_marks(in_branch(
    "((let a: (this->T " E "| None), let b: U8), let c: U8) =\n"
    "        ((None, U8(1)), U8(2))")));
}


TEST_F(UndecidedViewTest, Aliases)
{
  // The viewpoint is in the body of the alias, and its parts are arguments.
  const char* tv = "type TV[A: Any #read, B] is A->B\n";
  DO(errors_at_marks(in_branch("let a: (TV[this->Y, T] " E "| None) = None", "",
    "", ", Y: Boxed[U8] #read", tv)));
  DO(errors_at_marks(in_branch("let a: T = " E "x", "x: TV[this->Y, T]", "",
    ", Y: Boxed[U8] #read", tv)));

  // Whether (this->X)->T is this->T depends on X, and that can't be decided.
  DO(errors_at_marks(std::string(prelude) +
    "type TW[A: Any #read, B: Any #any] is A->B\n"
    "class C[X: (Boxed[Grow1[U8]] ref & Boxed[Grow2[U8]] ref),\n"
    "  T: Boxed[U8] #read]\n"
    "  fun g(x: " E "TW[this->X, T]) => None\n"));
}


TEST_F(UndecidedViewTest, ViewpointInsideATypeArgumentOfAnAlias)
{
  // The result must not depend on whether another undecided viewpoint comes
  // before this one.
  const char* bv = "type BV[A: Any #read, B] is (Boxed[A->B] | None)\n";
  const char* y = ", Y: Boxed[U8] #read";
  DO(errors_at_marks(in_branch(E "x", "x: BV[this->Y, T]", "", y, bv)));
  DO(errors_at_marks(in_branch(E "x\n      " E "z",
    "x: BV[this->Y, T], z: this->T", "", y, bv)));
  DO(errors_at_marks(in_branch(E "z\n      " E "x",
    "x: BV[this->Y, T], z: this->T", "", y, bv)));

}


TEST_F(UndecidedViewTest, AliasesThatDoNotKeepTheViewpoint)
{
  // What these expand to has no `this->`, whatever the compiler finds for T.
  const char* types =
    "type TV[A: Any #read, B] is A->B\n"
    "type Ign[X] is (U8 | None)\n"
    "type Tag[X: Any #any] is X tag\n"
    "type IgnTV[A: Any #read, B] is Ign[TV[A, B]]\n";

  for(const char* type : {"Ign[this->T]", "Tag[this->T]", "IgnTV[this->Y, T]",
    "Array[Ign[this->T]]"})
  {
    DO(compiles(in_branch("x", std::string("x: ") + type, "",
      ", Y: Boxed[U8] #read", types)));
    DO(compiles(in_branch(std::string("let y: (") + type + " | None) = None",
      "", "", ", Y: Boxed[U8] #read", types)));
  }

  // These do keep it, below another alias.
  for(const char* opt : {"(Or[Boxed[X], U8] | None)",
    "(Array[Or[Boxed[X], U8]] | None)"})
  {
    DO(errors_at_marks(in_branch(E "x", "x: Opt[this->T]", "", "",
      (std::string("type Opt[X] is ") + opt +
      "\ntype Or[A, B] is (A | B)\n").c_str())));
  }

  // The argument is also outside the alias.
  DO(errors_at_marks(in_branch(E "x", "x: (Ign[this->T], this->T)", "", "",
    types)));
}


TEST_F(UndecidedViewTest, LargeAliasesCompile)
{
  // Unfolding all of P7 twice is too much for a walk of the aliases. That
  // doesn't matter if no viewpoint in them can be undecided.
  std::string types = "type P0[A: Any #any] is val->A\n";
  const char* args[] = {"U16", "I16", "U32", "I32", "U64", "I64", "U128",
    "I128", "I8", "F32", "F64", "USize", "ISize", "ULong"};

  for(int i = 1; i <= 7; i++)
  {
    std::string inner = "Boxed[P" + std::to_string(i - 1) + "[(A, ";
    types += "type P" + std::to_string(i) + "[A: Any #any] is (" + inner +
      args[(2 * i) - 2] + ")]], " + inner + args[(2 * i) - 1] + ")]])\n";
  }

  for(const char* arg : {"W", "this->W"})
  {
    // C has an undecided default that nothing uses.
    DO(compiles(in_branch("k[U8](1)", "",
      "  fun k[A: Any #read = this->T](a: A): None => None\n", "", types) +
      "class K[W: Any #read]\n"
      "  fun g(f: ((P7[(" + arg + ", U8)], P7[(" + arg + ", U16)], this->W)\n"
      "    | None))\n"
      "  =>\n"
      "    f\n"
      "    None\n"));

    // Nothing can meet these constraints, so `this->` stays.
    DO(compiles(prelude + types +
      "class K[W: (String val & U8)]\n"
      "  fun g(f: ((P7[(" + arg + ", U8)], P7[(" + arg + ", U16)], this->W)\n"
      "    | None))\n"
      "  =>\n"
      "    f\n"
      "    None\n"));
    DO(compiles(prelude + types +
      "class K[W: Any #read]\n"
      "  fun g(f: ((P7[(" + arg + ", U8)], P7[(" + arg + ", U16)], this->W)\n"
      "    | None))\n"
      "  =>\n"
      "    iftype W <: String val then\n"
      "      iftype W <: U8 then\n"
      "        f\n"
      "        None\n"
      "      end\n"
      "    end\n"));
  }

  // W can't be decided on, but no viewpoint through `this` uses it.
  DO(compiles(prelude + types +
    "class K[W: " BOTH ", U: Any #read]\n"
    "  fun g(f: ((P7[(W, U8)], P7[(W, U16)], this->U) | None)) =>\n"
    "    f\n"
    "    None\n"));

  // The type argument makes the type that `get` returns too large to unfold.
  std::string large = "U8";

  for(int i = 0; i < 80; i++)
    large += ", U8";

  DO(compiles(prelude + types +
    "class H[X: Any #any]\n"
    "  fun get(): (P7[(X, U8)] | None) => None\n"
    "class K[W: (String val & U8)]\n"
    "  fun g(h: H[(this->W, " + large + ")]) =>\n"
    "    h.get()\n"
    "    None\n"));
}


TEST_F(UndecidedViewTest, RecursiveAliasWithManyOrders)
{
  // R expands to itself with its arguments in every order.
  for(const char* leaf : {"Boxed[A]", "Boxed[A tag]", "Boxed[box->A]"})
  {
    // The compiler can go through 120 orders. U is decided, and W has no
    // `this->`.
    DO(compiles(prelude + std::string("type R[A: Any #any, B: Any #any, ") +
      "D: Any #any, E: Any #any, F: Any #any] is (" + leaf + " |\n"
      "  Array[R[B, D, E, F, A]] | Array[R[B, A, D, E, F]])\n"
      "class C[W: " BOTH ", U: Any #read]\n"
      "  fun g(x: (R[this->U, U8, U16, U32, U64] | W)) => None\n"));
  }

  // 40,320 orders are too many.
  DO(errors_at_marks(prelude + std::string(
    "type R[A, B, D, E, F, G, H, I] is (Boxed[A] |\n"
    "  Array[R[B, D, E, F, G, H, I, A]] |\n"
    "  Array[R[B, A, D, E, F, G, H, I]])\n"
    "class C[W: " BOTH ", U: Any #read]\n"
    "  fun g(x: (R[this->U, U8, U16, U32, U64, U128, USize, ULong] " E "| W))"
    " => None\n")));
}


TEST_F(UndecidedViewTest, Calls)
{
  const char* get = "  let _t: T\n  new create(t: T) => _t = t\n"
    "  fun get(): this->T => _t\n";
  const char* eat = "  fun eat(b: (Boxed[this->T] | None)): None => None\n";
  const char* con = "  fun h[A: Boxed[this->T] #read](): None => None\n";

  // The types in the signature of a method that a call uses.
  DO(errors_at_marks(in_branch("let y: T = " E "get()", "", get)));
  DO(errors_at_marks(in_branch(E "eat(None)", "", eat)));
  DO(errors_at_marks(in_branch(E "h[Boxed[T] ref]()", "", con)));
  DO(errors_at_marks(in_branch("let p = this" E "~eat()", "", eat)));

  // The inherited signature is undecided only because C gives its S to TT.
  DO(errors_at_marks(std::string(prelude) +
    "trait TT[S: Any #read]\n"
    "  fun i(x: this->S): None => None\n"
    "class C[S: " BOTH "] is TT[S]\n"
    "  fun g(s: S) => " E "i(s)\n"));
}


TEST_F(UndecidedViewTest, TypeArguments)
{
  const char* h = "  fun h[A: Any #read = this->T](): None => None\n";
  const char* k = "  fun k[A: Any #read = this->T](a: A): None => None\n";
  const char* hu = "  fun h[A: Any #read = this->T](u: U8): None => None\n";

  // A default counts only if the call uses it.
  DO(errors_at_marks(in_branch(E "h()", "", h)));
  DO(errors_at_marks(in_branch("let p = this" E "~h()", "", hu)));
  DO(errors_at_marks(in_branch(E "h()", "",
    "  fun h[A: Any #read = U8, B: Any #read = this->T](): None => None\n")));
  DO(compiles(in_branch("h[U8]()", "", h)));
  DO(compiles(in_branch("k(u)", "u: U8", k)));

  // A written one, in a call without arguments and in one with an argument.
  DO(errors_at_marks(in_branch("h[" E "this->T]()", "", h)));
  DO(errors_at_marks(in_branch("h[" E "this->T](U8(1))", "", hu)));

  // An argument with an error gives no type, so the call uses the default. That
  // has an error too.
  DO(errors_at_marks(in_branch(E "k(" E "x)", "x: this->T", k)));
}


TEST_F(UndecidedViewTest, InferenceDoesNotAvoidTheError)
{
  // X can be CC tag or CC val, and the default of Y is undecided. If inference
  // refused that default, the call would get other type arguments.
  DO(errors_at_marks(in_branch("let r: U8 = " E "f(CC, U8(1), O)", "",
    "  fun f[X: Any #share = CC val, Y: Any #any = (this->T | U8)](\n"
    "    x: X, y: Y, z: (E1[X] iso | E2[X] tag | Y)): Array[(X, Y)]\n"
    "  =>\n"
    "    Array[(X, Y)]\n", "",
    "class CC\n"
    "  new create() => None\n"
    "interface E1[T: Any #share]\n"
    "  fun box e1(t: T): None\n"
    "interface E2[T: Any #share]\n"
    "  fun tag e2(t: T): None\n"
    "class O\n"
    "  new iso create() => None\n"
    "  fun box e1(t: CC tag): None => None\n"
    "  fun tag e2(t: CC val): None => None\n")));
}


TEST_F(UndecidedViewTest, Lambdas)
{
  // The lambda gets its parameter type from the method of an interface.
  DO(errors_at_marks(std::string(prelude) +
    "class C[T: Boxed[Grow1[U8]] #read]\n"
    "  fun mk(): ({(this->T): None} val | None) =>\n"
    "    iftype T <: Boxed[Grow2[U8]] val then\n"
    "      " E "{(x) => None} val\n"
    "    else\n"
    "      None\n"
    "    end\n"));

  // The same for its second parameter, and for a method that is joined with
  // another one, in either order.
  const std::pair<const char*, const char*> cases[] = {
    {"({(U8, this->T): None} val | None)", "{(a, b) => None} val"},
    {"({(this->T): None} val | {(T): None} val | None)", "{(x) => None} val"},
    {"({(T): None} val | {(this->T): None} val | None)", "{(x) => None} val"},
    {"({(): (this->T | None)} val | {(): (T | None)} val | None)",
      "{() => None} val"},
    {"({(): (T | None)} val | {(): (this->T | None)} val | None)",
      "{() => None} val"}};

  for(const auto& c : cases)
  {
    DO(errors_at_marks(std::string(prelude) +
      "class C[T: Boxed[Grow1[U8]] #read]\n"
      "  fun mk(): " + c.first + " =>\n"
      "    iftype T <: Boxed[Grow2[U8]] val then\n"
      "      " E + c.second + "\n"
      "    else\n"
      "      None\n"
      "    end\n"));
  }

  // The same for its result.
  DO(errors_at_marks(std::string(prelude) +
    "class C[T: Boxed[Grow1[U8]] #read]\n"
    "  fun mk(): ({(): this->T} val | None) =>\n"
    "    iftype T <: Boxed[Grow2[U8]] val then\n"
    "      " E "{() => error} val\n"
    "    else\n"
    "      None\n"
    "    end\n"));

  // A capture is a read.
  DO(errors_at_marks(std::string(prelude) +
    "class C[T: (Boxed[Grow1[U8]] val & Boxed[Grow2[U8]] val)]\n"
    "  let _t: T\n"
    "  new create(t: T) => _t = t\n"
    "  fun g() =>\n"
    "    let f = {()(" E "_t): None => None}\n"));

  // A captured value leaves the iftype, because the lambda's class is outside.
  const char* leaves = "ponyc can't tell if a value can be both "
    "Boxed[Grow2[U8 val] val] val and Boxed[Grow1[U8 val] val] #read";
  DO(errors_at_marks(in_branch("let f = {()(" E "x): None => None}",
    "x: this->T"), leaves));
  DO(errors_at_marks(in_branch("let f = {()(" E "_t): None => None}", "",
    "  let _t: T\n  new create(t: T) => _t = t\n"), leaves));
}


TEST_F(UndecidedViewTest, LambdasThatDoNotUseTheUndecidedType)
{
  // The lambda writes the type itself, or the method that has it doesn't fit.
  const std::pair<const char*, const char*> cases[] = {
    {"({(this->T): None} val | None)", "{(x: Any box): None => None} val"},
    {"(One[this->T] | None)", "{val(x: Any tag): None => None} val"},
    {"({(U8): (this->T | None)} val | None)", "{(x: U8): None => None} val"},
    {"({(this->T): None} val | {(U8, U8): None} val | None)",
      "{(a: U8, b: U8): None => None} val"},
    {"({(this->T, U8): None} val | {(U8): None} val | None)",
      "{(x) => None} val"},
    {"({(this->T, U8): None} val | {(U8, String): None} val | None)",
      "{(x, y: String): None => None} val"},
    {"({(String, this->T): None} val | {(U8, U16): U16} val | None)",
      "{(x: U8, y): U16 => y} val"},
    {"({(U8): this->T} val | {(String): None} val | None)",
      "{(x: String) => None} val"},
    {"({(U8): this->T} val | {(U8): None} val | None)",
      "{(x: U8) => None} val"},
    {"({(U8): None} val | {(this->T, U8): None} val | None)",
      "{(x) => None} val"}};

  for(const auto& c : cases)
  {
    DO(compiles(std::string(prelude) +
      "interface val One[A]\n"
      "  fun val apply(x: A): None\n"
      "class C[T: Boxed[Grow1[U8]] #read]\n"
      "  fun mk(): " + c.first + " =>\n"
      "    iftype T <: Boxed[Grow2[U8]] val then\n"
      "      " + c.second + "\n"
      "    else\n"
      "      None\n"
      "    end\n"));
  }
}


TEST_F(UndecidedViewTest, LambdasWithSomeWrittenTypes)
{
  // ponyc can't tell whether any type argument takes the branch. So it also
  // can't tell whether the lambda can be the first type, and the type of y
  // depends on that.
  const char* ap = "  fun ap(f: ({(T, U8): U8} val | {(U8, U16): U16} val))"
    ": None => None\n";
  const char* errs[] = {
    "can't determine the types that this lambda gets from its context", NULL};
  DO(test_expected_errors(
    in_branch("ap({(x: this->T, y) => y })", "", ap).c_str(), "expr", errs));

  // With each type written, it doesn't matter.
  TearDown();
  SetUp();
  DO(compiles(in_branch("ap({(x: this->T, y: U8): U8 => y } val)", "", ap)));

  // The written type chooses the method that gives the type of y. An error in
  // it must not make the compiler report that y has no type.
  DO(errors_at_marks(std::string(prelude) +
    "class C[T: " BOTH "]\n" + ap +
    "  fun g() => ap({(x: " E "this->T, y) => y })\n"));

  // Outside the iftype, ponyc can tell what this->T is. So that type is valid,
  // and the error is about the lambda.
  TearDown();
  SetUp();
  std::string other_cap = std::string(prelude) +
    "class C[T: (Boxed[Grow1[U8]] #read & Boxed[Grow2[U8]] #read)]\n" + ap +
    "  fun g() =>\n"
    "    iftype T <: Boxed[Grow2[U8]] val then\n"
    "      ap({(x: this->T, y) => y })\n"
    "    end\n";
  DO(test_expected_errors(other_cap.c_str(), "expr", errs));

  // The same for a type inside a lambda type.
  DO(errors_at_marks(std::string(prelude) +
    "class C[T: " BOTH "]\n"
    "  fun ap(f: ({(({(T): None} val | None), U8): U8} val |\n"
    "    {(U8, U16): U16} val)): None => None\n"
    "  fun g() => ap({(x: (" E "{(this->T): None} val | None), y) => y })\n"));
  DO(errors_at_marks(std::string(prelude) +
    "class C[T: " BOTH "]\n"
    "  fun ap(f: ({({(T): None} val, U8): U8} val |\n"
    "    {(U8, U16): U16} val)): None => None\n"
    "  fun g() => ap({(x: " E "{(this->T): None} val, y) => y })\n"));
}


TEST_F(UndecidedViewTest, TwoErrorsForOneType)
{
  // Each has a written type and a value of that type.
  DO(errors_at_marks(in_branch("Q" E "[" E "this->T]")));
  DO(errors_at_marks(in_branch(E "[as " E "this->T:]")));
  DO(errors_at_marks(in_branch("let y: " E "Array[this->T] ref = " E "[t]",
    "t: T")));
  DO(errors_at_marks(in_branch("let f: " E "OneM[this->T] = " E
    "{(x) => None}", "", "", "",
    "interface box OneM[A]\n  fun box apply(x: A): None\n")));
  DO(errors_at_marks(std::string(prelude) +
    "interface val I\n"
    "  fun apply[S: " BOTH "](x: " E "this->S): None\n"
    "class C\n"
    "  fun g() =>\n"
    "    let f: I = " E "{[S: " BOTH "](x) => None}\n"));
}


TEST_F(UndecidedViewTest, OneErrorForAs)
{
  // An `as` becomes a match that has a copy of the type.
  DO(errors_at_marks(in_branch("try m as " E "this->T end", "m: Any val")));
  DO(errors_at_marks(in_branch("try m as (this->T" E ", U8) end",
    "m: Any val")));
  DO(errors_at_marks(in_branch("try m as (this->T" E ", this->T) end",
    "m: Any val")));
}


TEST_F(UndecidedViewTest, Patterns)
{
  const std::string m = "match m\n      | ";
  const std::string end = " => None\n      end";
  DO(errors_at_marks(in_branch(m + "let a: " E "this->T" + end, "m: Any val")));
  DO(errors_at_marks(in_branch(m + "let _: " E "this->T" + end, "m: Any val")));
  DO(errors_at_marks(in_branch(m + "(let a: " E "this->T, let b: U8)" + end,
    "m: Any val")));

  // The type of the operand is undecided, and the type of the pattern isn't.
  DO(errors_at_marks(in_branch("match " E "x\n      | let a: U8 => None\n"
    "      end", "x: (this->T | U8)")));
}


TEST_F(UndecidedViewTest, ValuePatterns)
{
  // A case passes the matched value to the pattern's eq. Only the case has the
  // type of that parameter, so the error comes from there.
  const char* eq = "  fun box eq(that: this->T): Bool => true\n";
  const std::string params = "m: Boxed[Grow1[U8]] val, n: Any val";
  const std::string end = " => None\n      end";
  DO(errors_at_marks(in_branch("match m\n      | " E "this" + end, params,
    eq)));
  DO(errors_at_marks(in_branch(
    "match (m, U8(1))\n      | (" E "this, let b: U8)" + end, params, eq)));
  DO(errors_at_marks(in_branch(
    "match (n, m)\n      | (let b: " E "this->T, " E "this)" + end, params,
    eq)));
  DO(errors_at_marks(in_branch("match (m, m)\n      | (" E "this, " E "this)" +
    end, params, eq)));
  DO(errors_at_marks(in_branch("this " E "== m", params, eq)));

  DO(compiles(in_branch("match (m, U8(1))\n      | (this, 3)" + end,
    params,
    "  fun box eq(that: Boxed[Grow1[U8]] box): Bool => true\n")));
}


TEST_F(UndecidedViewTest, GuardedMethods)
{
  // The types in the signature of a method with an undecided guard.
  DO(errors_at_marks(std::string(prelude) +
    "class C[T: Boxed[Grow1[U8]] #read]\n"
    "  fun gm(x: this->T): None => None\n"
    "  fun gm(x: " E "this->T): None iftype T <: Boxed[Grow2[U8]] val =>\n"
    "    None\n"));

  // One side of the `or` can't hold, so the guard depends on the other one.
  DO(errors_at_marks(std::string(prelude) +
    "class C[T: Boxed[Grow1[U8]] #read]\n"
    "  fun gm(x: this->T): this->T => x\n"
    "  fun gm(x: " E "this->T): " E "this->T\n"
    "    iftype T <: Boxed[Grow2[U8]] val or T <: U8\n"
    "  =>\n"
    "    " E "x\n"));

  // A type in the guard itself doesn't use the guard.
  DO(compiles(std::string(prelude) +
    "class C[T: Boxed[Grow1[U8]] #read]\n"
    "  fun s(): None => None\n"
    "  fun s(): None iftype T <: Boxed[Grow2[U8]] val and\n"
    "    T <: Boxed[this->T] val => None\n"));
}


TEST_F(UndecidedViewTest, OneCannotHoldAndOneIsUndecided)
{
  // The branch never runs if one of the conditions can't hold, whatever the
  // other one is. So `this->T` stays, in either order.
  const char* never = "T <: U8";
  const char* undecided = "T <: Boxed[Grow2[U8]] val";

  for(bool first : {true, false})
  {
    DO(compiles(std::string(prelude) +
      "class C[T: Boxed[Grow1[U8]] #read]\n"
      "  fun g(x: this->T) =>\n"
      "    iftype " + (first ? never : undecided) + " then\n"
      "      iftype " + (first ? undecided : never) + " then\n"
      "        x\n"
      "        None\n"
      "      end\n"
      "    end\n"));

    // Each condition is on its own type parameter.
    const char* never_u = "U <: U8";

    for(const char* type : {"(this->U->T | None)", "TW[this->U, T]"})
    {
      DO(compiles(std::string(prelude) +
        "type TW[A: Any #read, B: Any #read] is (A->B | None)\n"
        "class C[T: Boxed[Grow1[U8]] #read, U: Boxed[U8] #read]\n"
        "  fun g(x: " + type + ") =>\n"
        "    iftype " + (first ? never_u : undecided) + " then\n"
        "      iftype " + (first ? undecided : never_u) + " then\n"
        "        x\n"
        "        None\n"
        "      end\n"
        "    end\n"));
    }
  }
}


TEST_F(UndecidedViewTest, OneTypeParameterCannotHoldAndOneIsUndecided)
{
  // Nothing can be a (String val & U8), so `this->` stays whatever the compiler
  // finds for S. If U is a Boxed[U8], the result depends on S.
  const std::string start = std::string(prelude) +
    "class C\n"
    "  fun g[S: (Boxed[Grow1[U8]] val & Boxed[Grow2[U8]] val),\n"
    "    U: ";
  DO(compiles(start + "(String val & U8)](x: S->this->U) => None\n"));
  DO(compiles("type TV[A: Any #read, B: Any #any] is A->B\n" + start +
    "(String val & U8)](x: TV[this->U, S]) => None\n"));
  DO(errors_at_marks(start + "Boxed[U8] #read](x: " E
    "S->this->U) => None\n"));

  // Nothing can be a U, but another viewpoint uses only S.
  DO(errors_at_marks(start + "(String val & U8)](x: (this->U" E
    ", this->S)) => None\n"));
  DO(errors_at_marks("type TV[A: Any #read, B: Any #any] is (A->B | None)\n" +
    start + "(String val & U8), V: Boxed[U8] #read](x: (this->U" E
    ", TV[this->V, S])) => None\n"));
}


TEST_F(UndecidedViewTest, ViewpointThatStaysForEveryAnswer)
{
  // `this->` can't be removed from these, whether or not the constraints on T
  // can be met.
  struct { const char* t; const char* u; const char* type; } cases[] = {
    {"box", "#read", "this->T->U"}, {"box", "ref", "this->T->U"},
    {"box", "trn", "this->T->U"}, {"trn", "#read", "this->T->U"},
    {"trn", "ref", "this->T->U"}, {"iso", "#read", "this->T->U"},
    {"iso", "ref", "this->T->U"}, {"iso", "trn", "this->T->U"},
    {"ref", "box", "this->U->T"}, {"ref", "trn", "this->U->T"},
    {"trn", "box", "this->U->T"}, {"trn", "iso", "this->U->T"}};

  for(const auto& c : cases)
  {
    const std::string t = c.t;
    DO(compiles(std::string(prelude) +
      "class C[T: (Boxed[Grow1[U8]] " + t + " & Boxed[Grow2[U8]] " + t +
      "), U: Boxed[U8] " + c.u + "]\n"
      "  fun g(x: " + c.type + ") => None\n"));
  }

  // The same where an iftype gives T its capability.
  for(const char* u : {"#read", "ref", "trn"})
  {
    DO(compiles(std::string(prelude) +
      "class C[T: Boxed[Grow1[U8]] #read, U: Boxed[U8] " + u + "]\n"
      "  fun g(x: this->T->U) =>\n"
      "    iftype T <: Boxed[Grow2[U8]] box then\n"
      "      x\n"
      "      None\n"
      "    end\n"));
  }

  // `this->` can be removed from this one if the constraints on T can be met.
  DO(errors_at_marks(std::string(prelude) +
    "class C[T: (Boxed[Grow1[U8]] trn & Boxed[Grow2[U8]] trn),\n"
    "  U: Boxed[U8] trn]\n"
    "  fun g(x: " E "this->T->U) => None\n"));
}


TEST_F(UndecidedViewTest, TraitWithTwoChildren)
{
  // The error is in the trait, not in each type that provides it.
  DO(errors_at_marks(std::string(prelude) +
    "trait TT\n"
    "  fun g[S: (Boxed[Grow1[U8]] val & Boxed[Grow2[U8]] val)](\n"
    "    x: " E "this->S): None\n"
    "  =>\n"
    "    None\n"
    "class A1 is TT\n"
    "primitive A2 is TT\n"));
}


TEST_F(UndecidedViewTest, DecidedTypesCompile)
{
  // The same branch without `this`, and types that `this->` never changes.
  DO(compiles(in_branch("let y: T = x", "x: T")));
  DO(compiles(in_branch("let y: String val = x", "x: this->String val")));

  // The viewpoint doesn't use the type parameter that can't be decided on.
  DO(compiles(std::string(prelude) +
    "class C\n"
    "  fun g[W: " BOTH ", U: Any #read](f: (W, this->U)) => None\n"));

  // The other branch, and code outside the iftype.
  DO(compiles(std::string(prelude) +
    "class C[T: Boxed[Grow1[U8]] #read]\n"
    "  fun g(x: this->T): this->T =>\n"
    "    iftype T <: Boxed[Grow2[U8]] val then\n"
    "      None\n"
    "    else\n"
    "      x\n"
    "    end\n"
    "    x\n"));
}
