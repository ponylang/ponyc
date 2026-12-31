#include <gtest/gtest.h>
#include <platform.h>
#include <cstring>
#include <string>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "verify"))

#define TEST_ERROR(src, err) \
  { const char* errs[] = {err, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }


// The places that need a value that is a Bool, and the error if it isn't one.
struct BoolSite
{
  const char* code;
  const char* error;
};

static const char* const condition_error = "condition must be a Bool";
static const char* const loop_error =
  "a for loop needs an iterator whose has_next returns a Bool";
static const char* const undecided_note =
  "ponyc can't tell whether every value of";

static const BoolSite sites[] =
{
  {"if x then None end", condition_error},
  {"while x do None end", condition_error},
  {"repeat None until x end", condition_error},
  {"match U8(0) | let n: U8 if x => None end",
    "guard must be a boolean expression"},
  {"for a in it do None end", loop_error},
  {"for (a, b) in (it, ok) do None end", loop_error},
  {"for (a, b) in (ok, it) do None end", loop_error},
  {"for (a, b, c) in (ok, it, ok) do None end", loop_error},
  {"match U8(0) | p => None end",
    "eq must return Bool when pattern matching"}
};

struct BoolCase
{
  const char* typeparams;
  const char* type;

  // The condition of an iftype around the code, or NULL.
  const char* narrowing;
};


class BoolValueTest : public PassTest
{
protected:
  static std::string program(const BoolCase& c, const BoolSite& site)
  {
    std::string type = c.type;
    std::string code = site.code;

    if(c.narrowing != NULL)
      code = std::string("iftype ") + c.narrowing + " then " + code + " end";

    return "trait val I\n"
      "interface It[R]\n"
      "  fun ref has_next(): R\n"
      "  fun ref next(): U8 ?\n"
      "interface val Pat[R]\n"
      "  fun eq(that: U8): R\n"
      "  fun ne(that: U8): R\n"
      "class C\n"
      "class Box[R]\n"
      "trait Tr[R]\n"
      "class OfA[R] is Tr[R]\n"
      "class val Flag\n"
      "  fun op_and(that: Bool): Bool => that\n"
      "class Wrap[R]\n"
      "interface Grow1[R]\n"
      "  fun f(): Grow1[Wrap[R]]\n"
      "interface Grow2[R]\n"
      "  fun f(): Grow2[Wrap[R]]\n"
      "class Impl\n"
      "  fun f(): Grow1[Wrap[U8]] => f()\n"
      "primitive P\n"
      "  fun f" + std::string(c.typeparams) + "(x: " + type + ", it: It[" +
      type + "],\n"
      "    ok: It[Bool], p: Pat[" + type + "])\n"
      "  =>\n"
      "    " + code + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
  }

  void restart()
  {
    TearDown();
    SetUp();
  }
};


TEST_F(BoolValueTest, Accepted)
{
  static const BoolCase cases[] =
  {
    {"", "Bool", NULL},
    {"", "Bool box", NULL},
    {"", "Bool tag", NULL},
    {"", "(Bool | Bool box)", NULL},
    {"", "(Bool ref | Bool val)", NULL},
    {"", "box->Bool box", NULL},
    {"[A: Bool box]", "A", NULL},
    {"[A: Bool #read]", "A", NULL},
    {"[A: (Any #read & Bool box)]", "A", NULL},
    {"[A: Bool, B: A]", "B", NULL},
    {"[A: Any val]", "A", "A <: Bool"},
    {"[A: Any val]", "(A | Bool box)", "A <: Bool"},

    // The constraints of other type parameters fix A.
    {"[A, B: Box[A]]", "A", "B <: Box[Bool]"},
    {"[A: Any val, K: Bool, B: (Box[A] & Box[K])]", "A", NULL},
    {"[A: Any val, K: Bool, B: (Box[K] & Box[A])]", "A", NULL},
    {"[K: Any val, A: K, B: (Box[K] & Box[Bool])]", "A", NULL},
    {"[K: Any val, A: (K & Any val), B: (Box[Bool] & Box[K])]", "A", NULL},
    {"[B: Box[A], A]", "A", "B <: Box[Bool]"},
    {"[A, B: (Box[A] & Box[Bool])]", "A", NULL},
    {"[A, B: (Box[Bool] & Box[A])]", "(A | Bool)", NULL},
    {"[A, B: (Box[A] & Box[Bool]), C1, D: (Box[C1] & Box[Bool])]", "(A | C1)",
      NULL},

    // No type arguments fit where the value is, so there is no value.
    {"[A: C val]", "A", "A <: U8"},
    {"[A: U8]", "A", "A <: Bool"},
    {"[A: C val]", "(A | U8)", "A <: U8"},
    {"[A, B: (Box[A] & Box[Box[A]])]", "A", NULL},
    {"[A: Any val, B: (Box[A] & Box[Bool]), K: Box[A]]", "A", "K <: Box[U8]"},

    // The constraints of equal type parameters can lead back to them.
    {"[A: Any val, D: A, E: D, B: (Box[A] & Box[E]), K: (Box[D] & Box[Bool])]",
      "A", NULL},
    {"[A: Any val, D: A, E: (D & Bool), B: (Box[A] & Box[E])]", "A", NULL},

    {"[A: Any #any, B: OfA[A], K: Tr[B], L: (OfA[A] & OfA[Bool])]", "A",
      "K <: B"},

    // A is a Bool if there is a value, although ponyc can't tell whether there
    // is a type argument for K.
    {"[A, K: Grow2[U8] val, B: Box[(A, K)]]", "A", "B <: Box[(Bool, Impl val)]"}
  };

  for(const BoolCase& c : cases)
  {
    for(const BoolSite& site : sites)
    {
      std::string src = program(c, site);
      SCOPED_TRACE(src);
      restart();
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(BoolValueTest, Rejected)
{
  static const BoolCase cases[] =
  {
    {"", "U8", NULL},
    {"", "(Bool | None)", NULL},
    {"", "(Bool, Bool)", NULL},
    {"", "Any tag", NULL},
    {"", "Flag", NULL},
    {"[A: Any val]", "A", NULL},
    {"[A: (Bool | None)]", "A", NULL},
    {"[A: Any val]", "A", "A <: (Bool | U8)"},
    {"[A: Bool]", "(A | None)", NULL},
    {"[A: Bool]", "(A, A)", NULL},
    {"[A, B: Box[A]]", "A", NULL},
    {"[A, B: Box[A]]", "A", "B <: Box[U8]"},
    {"[A: Any val, K: U8, B: (Box[K] & Box[A])]", "A", NULL},
    {"[A: Any val, K: Any val, B: (Box[K] & Box[A])]", "A", NULL},
    {"[A, K, B: (Box[A] & Box[K])]", "A", NULL},
    {"[A: Any val, D: A, E: D, B: (Box[A] & Box[E])]", "A", NULL},
    {"[A: I val, D: (A & I val), E: D, B: (Box[A] & Box[E])]", "A", NULL},
    {"[A, D: A, E: D]", "A", "A <: (Box[E] & Box[A])"},
    {"[A, K, B: (Box[A] & Box[K])]", "K", NULL},
    {"[A, K, L, B: (Box[A] & Box[K]), M: (Box[K] & Box[L])]", "(A | L)", NULL},
    {"[A: Any #any, B: OfA[A], K: Tr[B]]", "A", "K <: B"},
    {"[K: Any val, A: K, B: (Box[K] & Box[U8])]", "A", NULL},
    {"[A, B: (Box[A] & Box[Bool])]", "Box[A]", NULL},
    {"[A, B: (Box[A] & Box[Bool])]", "(A, A)", NULL},
    {"[A, B: (Box[A] & Box[Bool]), K]", "(A | K)", NULL}
  };

  for(const BoolCase& c : cases)
  {
    for(const BoolSite& site : sites)
    {
      std::string src = program(c, site);
      SCOPED_TRACE(src);
      restart();
      TEST_ERROR(src.c_str(), site.error);

      // It is clear that this isn't a Bool.
      for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
        f = f->frame)
        ASSERT_EQ(strstr(f->msg, undecided_note), nullptr) << f->msg;
    }
  }
}


TEST_F(BoolValueTest, UndecidedIsAnErrorThatSaysSo)
{
  static const BoolCase cases[] =
  {
    {"[A: Impl val]", "A", "A <: Grow2[U8] val"},
    {"[A: Impl val]", "(A | Bool)", "A <: Grow2[U8] val"},
    {"[A: Grow2[U8] val, B: (Box[A] & Box[Impl val])]", "A", NULL}
  };

  for(const BoolCase& c : cases)
  {
    for(const BoolSite& site : sites)
    {
      std::string src = program(c, site);
      SCOPED_TRACE(src);
      restart();
      TEST_ERROR(src.c_str(), site.error);
      DO(check_frame_contains(0, undecided_note));
    }
  }
}


TEST_F(BoolValueTest, LiteralIsNotABool)
{
  for(const char* code : {"if 1 then None end", "while 1 do None end",
    "repeat None until 1 end", "if (1, 2) then None end",
    "if (if true then 1 else true end) then None end"})
  {
    std::string src = std::string("primitive P\n"
      "  fun f() => ") + code + "\n";
    SCOPED_TRACE(src);
    restart();
    TEST_ERROR(src.c_str(), condition_error);
  }
}


TEST_F(BoolValueTest, ErrorIsAtTheIterator)
{
  struct
  {
    const char* iterators;
    size_t column;
  } cases[] =
  {
    {"a in bad", 14},
    {"(a, b) in (bad, ok)", 20},
    {"(a, b) in (ok, bad)", 24},
    {"(a, b, c) in (ok, bad, ok)", 27}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("interface It[R]\n"
      "  fun ref has_next(): R\n"
      "  fun ref next(): U8 ?\n"
      "primitive P\n"
      "  fun f(ok: It[Bool], bad: It[U8]) =>\n"
      "    for ") + c.iterators + " do None end\n";
    SCOPED_TRACE(src);
    restart();
    TEST_ERROR(src.c_str(), loop_error);
    DO(check_error_at(0, 6, c.column));
    DO(check_frame_contains(0, "has_next returns U8 val"));
  }
}


TEST_F(BoolValueTest, HasNextIsNamedInTheErrorWhateverItIs)
{
  for(const char* it : {
    "class It\n"
    "  let has_next: Next\n"
    "  new create(n: Next) => has_next = n\n"
    "  fun ref next(): U8 => 0\n",

    "actor It\n"
    "  be has_next() => None\n"
    "  be next() => None\n"})
  {
    std::string src = std::string("interface Next\n"
      "  fun apply(): U8\n") + it +
      "primitive P\n"
      "  fun f(it: It) =>\n"
      "    for a in it do None end\n";
    SCOPED_TRACE(src);
    restart();
    TEST_ERROR(src.c_str(), loop_error);
  }
}


TEST_F(BoolValueTest, WrittenCallOfHasNextIsNotALoop)
{
  for(const char* code : {"if it.has_next() then None end",
    "while it.has_next() do None end",
    "repeat None until it.has_next() end",
    "if for a in ok do a else U8(0) end then None end"})
  {
    std::string src = std::string("interface It[R]\n"
      "  fun ref has_next(): R\n"
      "  fun ref next(): U8\n"
      "primitive P\n"
      "  fun f(x: It[U8], ok: It[Bool]) =>\n"
      "    let it = x\n"
      "    ") + code + "\n";
    SCOPED_TRACE(src);
    restart();
    TEST_ERROR(src.c_str(), condition_error);
  }
}
