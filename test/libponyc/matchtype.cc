#include <gtest/gtest.h>
#include <string>
#include <cstring>
#include <algorithm>
#include <vector>
#include <platform.h>
#include <ast/astbuild.h>
#include <type/alias.h>
#include <type/matchtype.h>
#include <type/typealias.h>
#include <type/overlap.h>
#include <type/subtype.h>
#include <type/typeparam.h>
#include <type/viewpoint.h>
#include "util.h"
#include "ponyassert.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

// A match, and the start of the error that it gives, or "" for none.
typedef struct match_answer_t
{
  std::string params;
  std::string operand;
  std::vector<std::string> cases;
  std::string error;
  bool undecided; // The error says that the check stopped at a limit.
} match_answer_t;

class MatchTypeTest : public PassTest
{
protected:
  void check_matches(const std::string& defs,
    const std::vector<match_answer_t>& matches);

  virtual void TearDown()
  {
    overlap_set_work_limit(0);
    PassTest::TearDown();
  }
};


TEST_F(MatchTypeTest, SimpleTypes)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, i1: I1, i2: I2, t1: T1, t2: T2)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("c2"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c2"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("t1"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("t2"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("t2"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("i1"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("i1"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("i2"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("i2"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("t2"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("t2"), type_of("t1"), NULL, &opt));
}


// A pattern can bind a whole tuple as a type that the tuple matches through its
// elements, although the tuple isn't a subtype of that type.
TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)) =>\n"
    "    match x\n"
    "    | let p: ((U64, Bool) | (None, Bool)) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, BoxedTupleOfUnionsCapturedAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool) | String)) =>\n"
    "    match x\n"
    "    | let p: ((U64, Bool) | (None, Bool)) => None\n"
    "    | let s: String => None\n"
    "    end";

  TEST_COMPILE(src);
}

// The capture covers one combination of the tuple, and the last case the other
// one.
TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsPartOfItsCombinations)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U8 | String), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let p: ((U8, Bool) | F32) => None\n"
    "    | (let s: String, let b: Bool) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TupleOfUnionsCapturedWithNarrowerElementUnion)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U8 | String), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let p: (((U8 | I8), Bool) | F32) => None\n"
    "    else None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsNarrowerTuple)
{
  const char* src =
    "type Pair is (U64, Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)) =>\n"
    "    match x\n"
    "    | let p: Pair => None\n"
    "    else None\n"
    "    end";

  TEST_COMPILE(src);
}

// `let _: T` tests the type as a capture does.
TEST_F(MatchTypeTest, TupleOfUnionsMatchedByTypeAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U8 | String), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let _: ((U8, Bool) | F32) => None\n"
    "    else None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, NestedTupleOfUnionsCapturedAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool), U8)) =>\n"
    "    match x\n"
    "    | (let p: ((U64, Bool) | (None, Bool)), _) => None\n"
    "    end";

  TEST_COMPILE(src);
}

// `as` with a type that isn't a tuple is a match with one capture.
TEST_F(MatchTypeTest, TupleOfUnionsAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)) ? =>\n"
    "    x as ((U64, Bool) | String)";

  TEST_COMPILE(src);
}

// A capture type that the tuple is a subtype of is valid.
TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsItsSupertypes)
{
  const char* src =
    "type Wide is ((U64 | None | String), Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)) =>\n"
    "    match x\n"
    "    | let a: Wide => None\n"
    "    end\n"
    "    match x\n"
    "    | let b: (((U64 | None), Bool) | String) => None\n"
    "    end";

  DO(test_compile(src, "expr"));
}

// Tuple patterns that cover every combination of the element unions make the
// match exhaustive, though the tuple isn't a subtype of the union of tuples.
TEST_F(MatchTypeTest, TupleOfUnionsMatchedByElementsIsExhaustive)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)): U8 =>\n"
    "    match x\n"
    "    | (let u: U64, let b: Bool) => 1\n"
    "    | (None, let b: Bool) => 2\n"
    "    end";

  DO(test_compile(src, "expr"));
}

// A tuple of unions and the union of its combinations are different types
// with different layouts, so one can't stand in for the other as a type
// argument.
TEST_F(MatchTypeTest, GenericOfTupleOfUnionsIsNotGenericOfUnionOfTuples)
{
  const char* src =
    "class Cell[A: Any val]\n"
    "  var v: A\n"
    "  new create(v': A) => v = v'\n"
    "\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let c: Cell[((U8, Bool) | (None, Bool))] =\n"
    "      Cell[((U8 | None), Bool)]((U8(42), true))";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A value pattern binds the tuple as the parameter of its eq.
TEST_F(MatchTypeTest, TupleOfUnionsMatchedByValuePatternWithUnionOfTuplesEq)
{
  const char* src =
    "class val Probe\n"
    "  fun eq(that: ((U64, Bool) | (None, Bool))): Bool => true\n"
    "\n"
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool), k: Probe) =>\n"
    "    match x\n"
    "    | k => None\n"
    "    else None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TupleWithInterfaceElementCapturedAsNarrowerTuple)
{
  const char* src =
    "type Pair is (U64, Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: (Any val, Bool)) =>\n"
    "    match x\n"
    "    | let p: Pair => None\n"
    "    else None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TupleWithTypeParameterElementCapturedAsNarrowerTuple)
{
  const char* src =
    "type Pair is (U64, Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f[A: Any val](x: (A, Bool)) =>\n"
    "    match x\n"
    "    | let p: Pair => None\n"
    "    else None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, NestedTupleOfUnionsMatchedByTypeAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool), U8)) =>\n"
    "    match x\n"
    "    | (let _: ((U64, Bool) | (None, Bool)), _) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TupleOfUnionsAsNarrowerTuple)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)): (U64, Bool) ? =>\n"
    "    x as (U64, Bool)";

  DO(test_compile(src, "expr"));
}

TEST_F(MatchTypeTest, ConcreteTupleCapturedAsTypeParameter)
{
  const char* src =
    "class G[A: Any val]\n"
    "  fun f(x: (A | (U64, Bool))) =>\n"
    "    match x\n"
    "    | let a: A => None\n"
    "    | (let u: U64, let b: Bool) => None\n"
    "    end";

  DO(test_compile(src, "expr"));
}

TEST_F(MatchTypeTest, AliasedTupleOfUnionsMatchedByElementsIsExhaustive)
{
  const char* src =
    "type T is ((U64 | None), Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: (T | String)): U8 =>\n"
    "    match x\n"
    "    | (let u: U64, let b: Bool) => 1\n"
    "    | (None, let b: Bool) => 2\n"
    "    | let s: String => 3\n"
    "    end";

  DO(test_compile(src, "expr"));
}

TEST_F(MatchTypeTest, TupleOfUnionsMatchedByElementsWithMissingCombination)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool) | String)): U8 =>\n"
    "    match x\n"
    "    | (let u: U64, let b: Bool) => 1\n"
    "    | let s: String => 3\n"
    "    end";

  const char* errs[] = {
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

static const char* not_exhaustive = "match marked \\exhaustive\\ is not";
static const char* unreachable_case = "match contains unreachable cases";
static const char* unreachable_else = "match is exhaustive, the else clause is";

// Compiles all of `matches` in one program and compares the error of each one.
// At least one must give an error. The last case can be an else clause.
void MatchTypeTest::check_matches(const std::string& defs,
  const std::vector<match_answer_t>& matches)
{
  std::string src = defs + "class P\n";
  size_t line = std::count(src.begin(), src.end(), '\n');
  std::vector<size_t> ends;

  for(size_t i = 0; i < matches.size(); i++)
  {
    const match_answer_t& m = matches[i];
    std::string text = "  fun f" + std::to_string(i) + m.params + "(x: " +
      m.operand + "): U8 =>\n    match \\exhaustive\\ consume x\n";

    for(const std::string& c : m.cases)
      text += (c == "else") ? "    else 1\n" : ("    | " + c + " => 1\n");

    text += "    end\n";
    line += std::count(text.begin(), text.end(), '\n');
    ends.push_back(line);
    src += text;
  }

  DO(test_error(src.c_str(), "expr"));
  std::vector<std::string> found(matches.size());
  std::vector<bool> undecided(matches.size());

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
  {
    size_t i = std::lower_bound(ends.begin(), ends.end(), e->line) -
      ends.begin();
    ASSERT_LT(i, matches.size()) << e->msg;
    ASSERT_EQ("", found[i]) << e->msg;
    found[i] = e->msg;
    undecided[i] = (e->frame != NULL) &&
      (strstr(e->frame->msg, "the compiler can't tell if the cases") != NULL);
  }

  for(size_t i = 0; i < matches.size(); i++)
  {
    std::string text;

    for(const std::string& c : matches[i].cases)
      text += "\n  | " + c;

    SCOPED_TRACE(matches[i].params + " " + matches[i].operand + text);

    if(matches[i].error.empty())
      EXPECT_EQ("", found[i]);
    else
      EXPECT_EQ(0, (int)found[i].find(matches[i].error)) << found[i];

    EXPECT_EQ(matches[i].undecided, (bool)undecided[i]);
  }
}

// A tuple of `n` elements. The element at `at` is `one`, and the rest are
// `other`. The result is put in a pair, after `outer`, `nesting` times.
static std::string tuple_with(size_t n, size_t at, const std::string& one,
  const std::string& other, int nesting, const std::string& outer)
{
  std::string result = "(";

  for(size_t i = 0; i < n; i++)
    result += ((i == 0) ? "" : ", ") + ((i == at) ? one : other);

  result += ")";

  for(int i = 0; i < nesting; i++)
    result = "(" + outer + ", " + result + ")";

  return result;
}

static const char* cover_defs =
  "trait val Tr\n"
  "trait val Tr2\n"
  "class val A\n"
  "class val B is Tr\n"
  "class val D is (Tr & Tr2)\n"
  "primitive N1\n"
  "primitive N2\n"
  "primitive N3\n"
  "class val G[X: Any val]\n"
  "type E is (N1 | N2)\n"
  "type BA is (Bool | A)\n"
  "type Pairs is ((A, A) | (A, B) | (B, A) | (B, B))\n"
  "type AX is (A, (A | B))\n"
  "type M1 is (E, E, E, E, E, E, E, E, E, N1)\n";

// The number of combinations of the types in the elements doesn't matter when
// the cases only look at some of the elements.
TEST_F(MatchTypeTest, MatchOnLargeTupleIsExhaustive)
{
  struct
  {
    const char* element;
    std::vector<std::string> patterns;
    const char* part; // The last pattern, without some of its values.
  } const kinds[] = {
    {"(A | B | D)", {"let a: A", "let t: Tr"}, "let b: B"},
    {"E", {"N1", "N2"}, "N1"},
    {"Bool", {"true", "false"}, "true"},
    {"BA", {"let a: A", "true", "false"}, "true"},
    {"(E | (E, Bool))", {"(_, true)", "(_, false)", "let e: E"}, "let e: N1"}
  };

  std::vector<match_answer_t> matches;

  for(const auto& kind : kinds)
  {
    for(size_t n : {9, 12, 22})
    {
      for(size_t at : {(size_t)0, n / 2, n - 1})
      {
        for(int nesting = 0; nesting < 3; nesting++)
        {
          match_answer_t m = {"", tuple_with(n, at, kind.element, kind.element,
            nesting, "Bool"), {}, ""};

          for(const std::string& p : kind.patterns)
            m.cases.push_back(tuple_with(n, at, p, "_", nesting, "_"));

          matches.push_back(m);
          std::string all = tuple_with(n, at, "_", "_", nesting, "_");
          m.cases.push_back(all);
          m.error = unreachable_case;
          matches.push_back(m);
          m.cases.back() = "else";
          m.error = unreachable_else;
          matches.push_back(m);
          m.cases.resize(kind.patterns.size());
          m.cases.back() = tuple_with(n, at, kind.part, "_", nesting, "_");
          m.error = not_exhaustive;
          matches.push_back(m);
        }
      }
    }
  }

  DO(check_matches(cover_defs, matches));
}

// Each case takes a part of what the earlier ones leave.
TEST_F(MatchTypeTest, MatchOnLargeTupleOneElementAfterTheOther)
{
  for(size_t n : {9, 22})
  {
    std::vector<std::string> cases;

    for(size_t i = 0; i <= n; i++)
    {
      std::string pattern = "(";

      for(size_t j = 0; j < n; j++)
        pattern += std::string((j == 0) ? "" : ", ") +
          ((j < i) ? "false" : (j == i) ? "true" : "_");

      cases.push_back(pattern + ")");
    }

    std::string operand = tuple_with(n, 0, "Bool", "Bool", 0, "");
    std::vector<match_answer_t> matches = {{"", operand, cases, ""}};

    for(size_t missing : {(size_t)0, n / 2, n})
    {
      std::vector<std::string> some = cases;
      some.erase(some.begin() + missing);
      matches.push_back({"", operand, some, not_exhaustive});
    }

    DO(check_matches(cover_defs, matches));
    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, MatchOnLargeTupleWithTypeParametersIsExhaustive)
{
  const char* tr = "[T: ((A | B | D) & Tr), V: (N1 | N2)]";
  const char* two = "[T: ((A | B) & Tr), V: (N1 | N2)]";
  std::vector<match_answer_t> matches;

  for(size_t n : {8, 9, 22})
  {
    for(size_t at : {(size_t)0, n - 1})
    {
      for(int nesting = 0; nesting < 2; nesting++)
      {
        for(const char* t : {"T", "(T | None)", "(T, G[T])"})
        {
          std::string type = t;
          std::string before = (type == "(T, G[T])") ? "(" : "";
          std::string after = before.empty() ? "" : ", _)";
          match_answer_t m = {"[T: (U8 | A)]",
            tuple_with(n, at, t, t, nesting, "Bool"),
            {tuple_with(n, at, before + "let u: U8" + after, "_", nesting, "_"),
              tuple_with(n, at, before + "let a: A" + after, "_", nesting, "_")},
            ""};

          if(type == "(T | None)")
            m.cases.push_back(tuple_with(n, at, "None", "_", nesting, "_"));

          matches.push_back(m);
          m.cases.pop_back();
          m.error = not_exhaustive;
          matches.push_back(m);
        }
      }
    }
  }

  std::string operand = tuple_with(10, 9, "E", "T", 0, "");
  matches.insert(matches.end(), {
    // The cases have the whole constraint for most elements.
    {"[T: BA]", operand, {tuple_with(10, 9, "N1", "let _: BA", 0, ""),
      tuple_with(10, 9, "N2", "let _: BA", 0, "")}, ""},
    // A case names the type parameter.
    {"[T: (U8 | A)]", operand,
      {tuple_with(10, 9, "N1", "let _: T", 0, ""),
        tuple_with(10, 0, "let u: U8", "_", 0, ""),
        tuple_with(10, 0, "let a: A", "_", 0, "")}, ""},
    {"[T: (U8 | A), V: (U8 | A)]", "(T, V)", {"(let u: U8, let v: V)",
      "(let t: T, let v: U8)", "(let a: A, let b: A)"}, ""},
    {"[T: (U8 | A), V: (U8 | A)]", "(T, V)", {"(let a: A, let b: A)",
      "(let t: T, let v: U8)", "(let u: U8, let v: V)"}, ""},
    // A viewpoint of a type parameter.
    {"[T: (U8 | A)]", tuple_with(10, 9, "this->T", "E", 0, ""),
      {tuple_with(10, 9, "let u: U8", "_", 0, ""),
        tuple_with(10, 9, "let a: A", "_", 0, "")}, ""},
    {"[T: (U8 | A)]", tuple_with(10, 9, "this->T", "E", 0, ""),
      {tuple_with(10, 9, "let u: U8", "_", 0, "")}, not_exhaustive},
    // Tuples of different sizes.
    {"[T: Bool]", "(T, E)", {"(true, _)", "(false, _)"}, ""},
    {"[T: BA]", "(T, E)", {"(true, _)", "(false, _)", "(let a: A, _)"}, ""},
    {"[T: BA]", "(T, E)", {"(true, _)", "(let a: A, _)"}, not_exhaustive},
    {"[T: (U8 | A)]", "((T, E, E) | (T, E))", {"(let u: U8, _)",
      "(let a: A, _)", "(let u: U8, _, _)", "(let a: A, _, _)"}, ""},
    // The first case differs only in an element that can't be split.
    {"[T: (U8 | A)]", "((Tr, T), U8)", {"((let b: B, _), _)",
      "((_, let u: U8), _)", "((_, let a: A), _)"}, ""},
    // No value is both an A and a Tr, so no case has to take one, although
    // it's one of the alternatives of T. The order of the cases doesn't change
    // that.
    {tr, "(T, V)", {"(let c: B, _)", "(let c: D, _)"}, ""},
    {tr, "(T, V)", {"(let c: B, _)"}, not_exhaustive},
    {tr, "((T, N1) | (A, N2))", {"let p: ((A, N1) | (A, N2))", "(let c: B, _)",
      "(let c: D, _)"}, ""},
    {tr, "((T, N1) | (A, N2))", {"(let c: B, _)",
      "let p: ((A, N1) | (A, N2))", "(let c: D, _)"}, ""},
    {tr, "(T, V)", {"(let c: B, N1)", "(let c: B, N2)", "(let c: Tr, N1)",
      "(let c: Tr, N2)"}, ""},
    {tr, "((U8, T, U8), V)", {"((_, let c: B, _), N1)",
      "((_, let c: B, _), N2)", "((_, let c: Tr, _), N1)",
      "((_, let c: Tr, _), N2)"}, ""},
    // T has no values at all. The cases are still checked as for other types.
    {"[T: ((A | N1) & Tr)]", "(T, E)", {"(_, N1)", "(_, N2)"}, ""},
    {"[T: ((A | N1) & Tr)]", "(T, E)", {"(_, N1)"}, not_exhaustive},
    {"[T: ((A | N1) & Tr)]", "((T | B), E)", {"(let t: T, _)",
      "(let b: B, _)"}, ""},
    {"[T: ((A | N1) & Tr)]", "((T | B), E)", {"(let b: B, _)",
      "(let t: T, _)"}, ""},
    {"[T: ((A | N1) & Tr)]", "((((T, E) | B), E), E)",
      {"(((let t: T, _), _), _)", "((let b: B, _), _)"}, ""},
    {"[T: ((A | N1) & Tr)]", "(((T, E) | U8), E)", {"(let u: U8, _)",
      "((_, N1), _)", "((_, N2), _)"}, ""},
    // The first element matters only once the second one is split.
    {tr, "((V, T) | (V, A))", {"(_, let c: B)", "(_, let c: D)",
      "(N1, let c: A)", "(N2, let c: A)"}, ""},
    {"[T: ((A | B | D) & Tr)]", "((E, T) | (E, A))", {"(_, let c: B)",
      "(_, let c: D)", "(N1, let c: A)", "(N2, let c: A)"}, ""},
    // T is always a B here, so nothing is left for the last case.
    {two, "(T, V)", {"(let c: B, N1)", "(let c: B, N2)", "(_, _)"},
      unreachable_case},
    {two, "(V, T)", {"(N1, let c: B)", "(N2, let c: B)", "(_, _)"},
      unreachable_case}
  });

  DO(check_matches(cover_defs, matches));
}

TEST_F(MatchTypeTest, MatchOnTupleWithAliasPatternsIsExhaustive)
{
  std::vector<match_answer_t> matches = {
    {"", "((A | B), (A | B))", {"let p: (Pairs | N1)"}, ""},
    {"", "((A | B), (A | B))", {"let p: (AX | N1)", "(let b: B, _)"}, ""},
    {"", "((A | B), (A | B))", {"let p: (AX | N1)"}, not_exhaustive},
    {"", tuple_with(10, 0, "E", "E", 0, ""),
      {"let p: (M1 | N1)", tuple_with(10, 9, "N2", "_", 0, "")}, ""},
    {"", tuple_with(10, 0, "E", "E", 0, ""), {"let p: (M1 | N1)"},
      not_exhaustive}
  };

  DO(check_matches(cover_defs, matches));
}

// A table can have more combinations than the limit on pieces. Each combination
// has a case.
TEST_F(MatchTypeTest, MatchOnLargeTableIsExhaustive)
{
  std::string defs, types = "(", most = "(";

  for(int i = 0; i < 300; i++)
  {
    std::string name = "P" + std::to_string(i);
    defs += "primitive " + name + "\n";
    types += ((i == 0) ? "" : " | ") + name;

    if(i > 0)
      most += ((i == 1) ? "" : " | ") + name;
  }

  types += ")";
  most += ")";
  std::string traits = "(";
  std::vector<std::string> trait_cases;

  for(int i = 0; i < 300; i++)
  {
    std::string name = "Tr" + std::to_string(i);
    defs += "trait val " + name + "\n";
    traits += ((i == 0) ? "" : " | ") + name;
    trait_cases.push_back("(let t: " + name + ", _)");
  }

  traits += ")";
  std::string few = "(P0 | P1 | P2 | P3 | P4 | P5 | P6 | P7 | P8 | P9 | P10 | "
    "P11 | P12 | P13 | P14 | P15 | P16 | P17 | P18 | P19)";
  std::vector<std::string> table, sorted_by_second;

  for(int i = 0; i < 20; i++)
  {
    for(int j = 0; j < 20; j++)
    {
      table.push_back("(P" + std::to_string(i) + ", P" + std::to_string(j) +
        ")");
      sorted_by_second.push_back("(P" + std::to_string(j) + ", P" +
        std::to_string(i) + ")");
    }
  }

  std::vector<std::string> missing = table;
  missing.erase(missing.begin() + 210);
  std::string params = "[A: " + few + ", B: " + few + "]";

  DO(check_matches(defs, {
    {"", "(" + few + ", " + few + ")", table, ""},
    {"", "(" + few + ", " + few + ")", sorted_by_second, ""},
    {"", "(" + few + ", " + few + ")", missing, not_exhaustive},
    {params, "(A, B)", table, ""},
    {params, "(A, B)", sorted_by_second, ""},
    {params, "(A, B)", missing, not_exhaustive},
    {"", "(" + types + ", Bool)", {"(P0, _)", "(let p: " + most + ", _)"}, ""},
    {"", "(" + types + ", Bool)", {"(let p: " + most + ", _)"}, not_exhaustive},
    // The case takes a part of each of the types in `most`.
    {"", "(" + types + ", Bool)", {"(let p: " + most + ", true)",
      "(let p: " + most + ", false)", "(P0, _)"}, ""},
    {"", "(" + types + ", Bool)", {"(let p: " + most + ", true)",
      "(P0, _)"}, not_exhaustive},
    // Each of the two unions stays in few pieces. One piece for each type would
    // be too many.
    {"", "(" + types + ", " + types + ", Bool)", {"(let p: " + most +
      ", let q: " + most + ", true)", "(P0, _, _)", "(_, P0, _)",
      "(_, _, false)"}, ""},
    // A value can have more than one of these traits.
    {"", "(" + traits + ", Bool)", trait_cases, ""},
    {"", "(" + traits + ", Bool)", {trait_cases.begin(), trait_cases.end() - 1},
      not_exhaustive}
  }));
}

// Cases for a tuple of the type `own` and then `first` + `second` Bools. One
// case takes the values where all of the first Bools are false, and one those
// where all of the second ones are. Together they leave a piece for each pair
// of a first and a second Bool. Each of the other cases takes the values where
// one of the second Bools is true. With `largest_first`, those come first.
static std::vector<std::string> cases_with_pieces(const std::string& own,
  size_t first, size_t second, bool largest_first)
{
  size_t n = first + second;
  std::vector<std::string> narrow(2, "(" + own), wide;

  for(size_t i = 0; i < n; i++)
  {
    narrow[0] += (i < first) ? ", false" : ", _";
    narrow[1] += (i < first) ? ", _" : ", false";

    if(i >= first)
    {
      std::string one = "(" + own;

      for(size_t j = 0; j < n; j++)
        one += (j == i) ? ", true" : ", _";

      wide.push_back(one + ")");
    }
  }

  narrow[0] += ")";
  narrow[1] += ")";
  std::vector<std::string> result = largest_first ? wide : narrow;
  const std::vector<std::string>& last = largest_first ? narrow : wide;
  result.insert(result.end(), last.begin(), last.end());
  return result;
}

// The case takes all of the tuple, but only after the union in each element is
// split. That is too much work for 20 elements.
TEST_F(MatchTypeTest, ExhaustivenessLimitsTheWorkForACase)
{
  auto tuple = [](size_t n, const std::string& element) {
    return tuple_with(n, 0, element, element, 0, "");
  };

  const char* element = "((N1 | N2), N3)";
  const char* pattern = "let _: ((N1, N3) | (N2, N3))";

  DO(check_matches(cover_defs, {
    {"", tuple(10, element), {tuple(10, pattern)}, ""},
    {"", tuple(20, element), {tuple(20, pattern)}, not_exhaustive, true}
  }));
}

// Without the annotation, the match gets an implicit else None.
TEST_F(MatchTypeTest, ExhaustivenessOverTheLimitIsNotExhaustive)
{
  std::string src = "primitive N1\nprimitive P\n  fun f(x: (N1";

  for(size_t i = 0; i < 46; i++)
    src += ", Bool";

  src += ")): U8 =>\n    match x\n";

  for(const std::string& c : cases_with_pieces("N1", 19, 27, false))
    src += "    | " + c + " => 1\n";

  src += "    end";

  const char* errs[] = {
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
}

// Cases for a tuple of N1 and then 16 + 31 + 20 Bools. The first two leave 496
// pieces, one for each pair of a true Bool in the first and in the second group
// with only false ones before it. The third case takes a part of the piece for
// the pair `first` and `second`, and that leaves 20 pieces of it. The other
// cases take each piece.
static std::vector<std::string> cases_that_split_one_piece(size_t first,
  size_t second)
{
  auto repeat = [](const char* text, size_t n) {
    std::string result;

    while(n-- > 0)
      result += text;

    return result;
  };

  // `n` Bools: `at` false ones, a true one if there is space for it, and the
  // rest can be anything.
  auto group = [&](size_t n, size_t at) {
    return repeat(", false", at) +
      ((at < n) ? (", true" + repeat(", _", n - at - 1)) : "");
  };

  const std::string open = "(N1";
  const std::string any = repeat(", _", 20) + ")";
  std::vector<std::string> cases = {
    open + group(16, 16) + repeat(", _", 31) + any,
    open + repeat(", _", 16) + group(31, 31) + any,
    open + group(16, first) + group(31, second) + group(20, 20) + ")"
  };

  for(size_t i = 0; i < 16; i++)
  {
    for(size_t j = 0; j < 31; j++)
    {
      if((i != first) || (j != second))
        cases.push_back(open + group(16, i) + group(31, j) + any);
    }
  }

  for(size_t i = 0; i < 20; i++)
    cases.push_back(open + group(16, first) + group(31, second) +
      group(20, i) + ")");

  return cases;
}

// The cases can leave as many pieces of each tuple as the limit in match.c
// allows.
TEST_F(MatchTypeTest, ExhaustivenessLimitIsPerTuple)
{
  auto tuple = [](const std::string& own, size_t n) {
    std::string result = "(" + own;

    for(size_t i = 0; i < n; i++)
      result += ", Bool";

    return result + ")";
  };

  std::vector<std::string> both = cases_with_pieces("N1", 16, 32, false);
  std::vector<std::string> more = cases_with_pieces("N2", 16, 32, false);
  both.insert(both.end(), more.begin(), more.end());

  // 16 * 32 is the limit, and 19 * 27 is one more.
  std::vector<std::string> over = cases_with_pieces("N1", 19, 27, false);
  std::string all = "(N1";

  for(size_t i = 0; i < 46; i++)
    all += ", _";

  std::vector<std::string> over_then_all = over;
  over_then_all.push_back(all + ")");
  std::vector<std::string> over_then_else = over_then_all;
  over_then_else.push_back("else");

  std::vector<std::string> over_or_else = over;
  over_or_else.push_back("else");
  std::vector<std::string> one_more = cases_with_pieces("N1", 16, 32, false);
  std::string n3 = "(N3", params;

  for(size_t i = 0; i < 48; i++)
  {
    n3 += ", _";
    params += ", T";
  }

  one_more.push_back(n3 + ")");

  // The constraint of a type parameter with too many alternatives.
  std::string defs = cover_defs, x = "(X0", y = "(Y0";

  for(int i = 0; i < 33; i++)
  {
    std::string n = std::to_string(i);
    defs += "trait val X" + n + "\ntrait val Y" + n + "\n";
    x += (i == 0) ? "" : (" | X" + n);
    y += (i == 0) ? "" : (" | Y" + n);
  }

  DO(check_matches(defs, {
    {"[T: (" + x + ") & " + y + "))]", "(T, E)", {"(let t: X0, _)", "(_, N1)"},
      not_exhaustive, true},
    {"", "(" + tuple("N1", 48) + " | " + tuple("N2", 48) + ")", both, ""},
    {"", tuple("N1", 46), over, not_exhaustive, true},
    {"", tuple("N1", 46), over_or_else, ""},
    // The same as the first one with one more piece, for the N3.
    {"", tuple("(N1 | N3)", 48), one_more, not_exhaustive, true},
    // The two values of Bool are different types for a type parameter too.
    {"[T: Bool]", "(N1" + params + ")", cases_with_pieces("N1", 16, 32, false),
      ""},
    // The pieces that a case leaves as they are count too, in any order.
    {"", tuple("N1", 67), cases_that_split_one_piece(0, 0), not_exhaustive,
      true},
    {"", tuple("N1", 67), cases_that_split_one_piece(15, 14), not_exhaustive,
      true},
    // Another order needs fewer pieces.
    {"", tuple("N1", 46), cases_with_pieces("N1", 19, 27, true), ""},
    // A case can take all of the pieces that were too many.
    {"", tuple("N1", 46), over_then_all, ""},
    {"", tuple("N1", 46), over_then_else, unreachable_else},
    // Another member of the operand has no case, whatever the limit.
    {"", "(" + tuple("N1", 46) + " | N2)", over, not_exhaustive, false},
    {"", "(" + tuple("N1", 46) + " | (N2, N3))", over, not_exhaustive, false}
  }));
}

// In the last match, the guard of the first case gets the iso as a ref, and a
// later case can bind the same object as an iso. That's an error.
TEST_F(MatchTypeTest, MatchOnLargeTupleOfIsos)
{
  const char* defs =
    "class C\n"
    "class D\n"
    "primitive Keep\n"
    "  fun apply(c: C ref): Bool => true\n";
  std::string operand = tuple_with(9, 0, "(C iso | D iso)", "(C iso | D iso)", 0,
    "");
  std::string c = tuple_with(9, 0, "let c: C iso", "_", 0, "");
  std::string d = tuple_with(9, 0, "let d: D iso", "_", 0, "");
  std::string keep = tuple_with(9, 0, "let r: C ref", "_", 0, "") +
    " if Keep(r)";

  DO(check_matches(defs, {
    {"", operand, {c, d}, ""},
    {"", operand, {c}, not_exhaustive},
    {"", operand, {keep, c, d},
      "this case can bind an element of the match operand as C iso"}
  }));
}

// Compares the check with a list of all values. It tries every two cases, and
// every three cases whose elements are N3, _ or E.
TEST_F(MatchTypeTest, ExhaustivenessOfSmallTuplesAgreesWithAllValues)
{
  const char* patterns[] = {"N1", "N2", "N3", "_", "let _: E"};
  const int values[] = {1, 2, 4, 7, 3}; // A bit for each of N1, N2 and N3.
  const int count = 25; // The number of patterns for the two elements.
  std::vector<match_answer_t> matches;

  auto pattern = [&](int c, bool nested) {
    std::string first = patterns[c / 5];
    std::string second = patterns[c % 5];
    return nested ? "((" + first + ", _), " + second + ")" :
      "(" + first + ", " + second + ")";
  };

  // The values that a case takes, with a bit for each of the nine.
  auto takes = [&](int c) {
    int result = 0;

    for(int v = 0; v < 9; v++)
    {
      if(((values[c / 5] >> (v / 3)) & 1) && ((values[c % 5] >> (v % 3)) & 1))
        result |= 1 << v;
    }

    return result;
  };

  auto add = [&](const std::vector<int>& chosen, bool nested) {
    const char* element = "(N1 | N2 | N3)";
    match_answer_t m = {"", nested ?
      "((" + std::string(element) + ", " + element + "), " + element + ")" :
      "(" + std::string(element) + ", " + element + ")", {}, not_exhaustive};
    int taken = 0;

    for(size_t i = 0; i < chosen.size(); i++)
    {
      m.cases.push_back(pattern(chosen[i], nested));
      bool before = taken == 511;
      taken |= takes(chosen[i]);

      if(before)
        m.error = unreachable_case;
      else if(taken == 511)
        m.error = "";
    }

    matches.push_back(m);
  };

  // N3, _ and E.
  auto choice = [](int c) { return ((c / 3) + 2) * 5 + (c % 3) + 2; };

  for(int a = 0; a < count; a++)
  {
    for(int b = 0; b < count; b++)
    {
      add({a, b}, true);
      add({a, b}, false);
    }
  }

  for(int a = 0; a < 9; a++)
  {
    for(int b = 0; b < 9; b++)
    {
      for(int c = 0; c < 9; c++)
        add({choice(a), choice(b), choice(c)}, ((a + b + c) % 2) == 0);
    }
  }

  DO(check_matches(cover_defs, matches));
}

TEST_F(MatchTypeTest,
  NestedTupleOfUnionsMatchedByValuePatternWithUnionOfTuplesEq)
{
  const char* src =
    "class val Probe\n"
    "  fun eq(that: ((U64, Bool) | (None, Bool))): Bool => true\n"
    "\n"
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool), U8), k: Probe) =>\n"
    "    match x\n"
    "    | (k, _) => None\n"
    "    else None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsTupleWithTypeParameterElement)
{
  const char* src =
    "type Trio[A] is (A, A, String)\n"
    "\n"
    "primitive P\n"
    "  fun f[A: Any val](x: (((U8 | None), (U8 | None), String) | F32)) =>\n"
    "    match x\n"
    "    | let p: Trio[A] => None\n"
    "    else None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TupleOfUnionsInAnIntersectionIsAnErrorBeforeItsCapture)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool) & Any val)) =>\n"
    "    match x\n"
    "    | let p: ((U64, Bool) | (None, Bool)) => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "((U64 val | None val), Bool val) is a tuple type, so it can't be a "
      "member of an intersection type: only traits and interfaces can",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, TwoTuplesOfUnionsCapturedInOneTuplePattern)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool), ((U8 | None), Bool))) =>\n"
    "    match x\n"
    "    | (let p: ((U64, Bool) | (None, Bool)),\n"
    "      let q: ((U8, Bool) | (None, Bool))) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TupleWithAliasedConcreteElementCapturedAsTypeParameter)
{
  const char* src =
    "type Id is U64\n"
    "\n"
    "class G[A: Any val]\n"
    "  fun f(x: (A | (Id, Bool))) =>\n"
    "    match x\n"
    "    | let a: A => None\n"
    "    | (let u: U64, let b: Bool) => None\n"
    "    end";

  DO(test_compile(src, "expr"));
}

TEST_F(MatchTypeTest, Structs)
{
  const char* src =
    "struct S1\n"

    "interface Test\n"
    "  fun z(s1: S1, none: None)\n";

  TEST_COMPILE(src);

  // A program can't write a union with a struct member, but a method guard
  // with `or` can narrow a type parameter's bound to one. The type argument
  // then decides whether the value is the struct.
  ASSERT_EQ(
    MATCHTYPE_ACCEPT,
    is_matchtype(typeexpr_of(TK_UNIONTYPE, {"s1", "none"}), type_of("s1"),
      NULL, &opt)
  );
}


TEST_F(MatchTypeTest, CompoundOperand)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3\n"
    "  fun h()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "class C3 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, c3: C3, i1: I1, i2: I2, t1: T1, t2: T2, t3: T3,\n"
    "    c1or2: (C1 | C2), c1ort2: (C1 | T2), t1and2: (T1 & T2))";

  TEST_COMPILE(src);

  // (C1 | C2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1or2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1or2"), type_of("c2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1or2"), type_of("t1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1or2"), type_of("t2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1or2"), type_of("i1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1or2"), type_of("i2"), NULL, &opt));

  // (C1 | T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1ort2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1ort2"), type_of("c2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1ort2"), type_of("t1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1ort2"), type_of("t2"), NULL, &opt));

  // (T1 & T2)
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("t1and2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("t1and2"), type_of("c2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("c3"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("t1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("t2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("t3"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("i1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("i2"), NULL, &opt));
}


TEST_F(MatchTypeTest, CompoundPattern)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3\n"
    "  fun h()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "class C3 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, c3: C3, i1: I1, i2: I2, t1: T1, t2: T2, t3: T3,\n"
    "    c1or2: (C1 | C2), c1ort2: (C1 | T2), t1and2: (T1 & T2))";

  TEST_COMPILE(src);

  // (C1 | C2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c2"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("t2"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("i1"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("i2"), type_of("c1or2"), NULL, &opt));

  // (C1 | T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("c1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c2"), type_of("c1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("c1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t2"), type_of("c1ort2"), NULL, &opt));

  // (T1 & T2)
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c2"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c3"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t2"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t3"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("i1"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("i2"), type_of("t1and2"), NULL, &opt));
}


TEST_F(MatchTypeTest, BothCompound)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "class C3 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, c3: C3, i1: I1, i2: I2, t1: T1, t2: T2,\n"
    "    c1orc2: (C1 | C2), c1orc3: (C1 | C3), c3ort2: (C3 | T2),\n"
    "    t1ort2: (T1 | T2), t1andt2: (T1 & T2), i1andi2: (I1 & I2))";

  TEST_COMPILE(src);

  // (C1 | C2) vs (T1 | T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1orc2"), type_of("t1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1ort2"), type_of("c1orc2"), NULL, &opt));

  // (C1 | C2) vs (C3 | T2)
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1orc2"), type_of("c3ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c3ort2"), type_of("c1orc2"), NULL, &opt));

  // (C1 | C2) vs (T1 & T2)
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1orc2"), type_of("t1andt2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("t1andt2"), type_of("c1orc2"), NULL, &opt));

  // (C1 | C3) vs (T1 & T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1orc3"), type_of("t1andt2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1andt2"), type_of("c1orc3"), NULL, &opt));

  // (T1 & T2) vs (T1 | T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1andt2"), type_of("t1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1ort2"), type_of("t1andt2"), NULL, &opt));

  // (T1 & T2) vs (I1 & I2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1andt2"), type_of("i1andi2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT,
    is_matchtype(type_of("i1andi2"), type_of("t1andt2"), NULL, &opt));
}


TEST_F(MatchTypeTest, Tuples)
{
  const char* src =
    "interface I1\n"

    "interface I2\n"
    "  fun f()\n"

    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "class C3 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, c3: C3, t1: T1, t2: T2,\n"
    "    c1c1: (C1, C1), c1c2: (C1, C2), c1c3: (C1, C3),\n"
    "    c2i1: (C2, I1), c3i1tag: (C3, I1 tag),\n"
    "    t1t2: (T1, T2), i1: I1, i2: I2)";

  TEST_COMPILE(src);

  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("c1c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1c1"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1c2"), type_of("t1t2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1c3"), type_of("t1t2"), NULL, &opt));

  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("i1"), type_of("c1c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("i2"), type_of("c1c1"), NULL, &opt));

  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c2i1"), type_of("c3i1tag"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c3i1tag"), type_of("c2i1"), NULL, &opt));

  // We can't make types with don't cares in as the type of a parameter. Modify
  // t1t2 instead.
  ast_t* t1t2 = type_of("t1t2");
  AST_GET_CHILDREN(t1t2, elem1, elem2);
  pony_assert(ast_id(elem1) == TK_NOMINAL);
  pony_assert(ast_id(elem2) == TK_NOMINAL);

  REPLACE(&elem2, NODE(TK_DONTCARETYPE));

  // (T1, _)
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), t1t2, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1c2"), t1t2, NULL, &opt));

  REPLACE(&elem1, NODE(TK_DONTCARETYPE));

  // (_, _)
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), t1t2, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1c2"), t1t2, NULL, &opt));
}


TEST_F(MatchTypeTest, Capabilities)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, t1: T1, t2: T2,\n"
    "    c1iso: C1 iso,\n"
    "    c1ref: C1 ref, c1val: C1 val, c1box: C1 box,\n"
    "    c2ref: C2 ref,\n"
    "    c1refc2ref: (C1 ref, C2 ref),\n"
    "    c1refc2val: (C1 ref, C2 val),\n"
    "    c1valc2ref: (C1 val, C2 ref),\n"
    "    c1reforc2ref: (C1 ref | C2 ref),\n"
    "    c1reforc2val: (C1 ref | C2 val),\n"
    "    c1valorc2ref: (C1 val | C2 ref),\n"
    "    t1refort2ref: (T1 ref | T2 ref),\n"
    "    t1refort2val: (T1 ref | T2 val),\n"
    "    t1valort2ref: (T1 val | T2 ref),\n"
    "    t1valort2val: (T1 val | T2 val),\n"
    "    t1refandt2ref: (T1 ref & T2 ref),\n"
    "    t1boxandt2box: (T1 box & T2 box),\n"
    "    t1valandt2val: (T1 val & T2 val))";

  TEST_COMPILE(src);

  // Classes
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1ref"), type_of("c1ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1ref"), type_of("c1val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1ref"), type_of("c1box"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1val"), type_of("c1ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1val"), type_of("c1val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1val"), type_of("c1box"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1box"), type_of("c1ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1box"), type_of("c1val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1box"), type_of("c1box"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1box"), type_of("c2ref"), NULL, &opt));

  // Tuples
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1refc2ref"), type_of("c1refc2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1refc2ref"), type_of("c1valc2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1refc2ref"), type_of("c1refc2val"), NULL, &opt));

  // Unions
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1reforc2ref"), type_of("c1reforc2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1reforc2ref"), type_of("c1valorc2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1reforc2ref"), type_of("c1reforc2val"), NULL, &opt));

  // Intersect vs union. Every value of T1 ref & T2 ref matches both T1 ref and
  // T2 ref, so either of those members covers a val member.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1refort2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1valort2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1refort2val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1valort2val"), NULL, &opt));

  // Intersects
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1refandt2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1valandt2val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1boxandt2box"), NULL, &opt));

  // Ephemerality
  ast_t* c1iso_bang = alias(type_of("c1iso"), &opt);
  ast_t* c1iso_eph = consume_type(type_of("c1iso"), TK_NONE, false, NULL, &opt);
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1iso"), type_of("c1iso"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(c1iso_bang, type_of("c1iso"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1iso"), c1iso_eph, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(c1iso_eph, c1iso_eph, NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParams)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3[A: T3[A]]\n"
    "  fun h()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "interface Test\n"
    "  fun z[A1: C2 ref, A2: T1 ref, A3: T2 ref, A4: T2 box,\n"
    "    A5: (T1 ref | T2 ref), A6: (T3[A6] ref & (C1 ref | C2 ref))]\n"
    "    (c1: C1, c2: C2, t1: T1, t2: T2,\n"
    "    ac2: A1, at1: A2, at2: A3, at2box: A4, aunion: A5, aisect: A6)";

  TEST_COMPILE(src);

  // Ref constraints
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("ac2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("at2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("at1"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("at2"), type_of("t1"), NULL, &opt));

  // Box constraint
  ASSERT_EQ(
    MATCHTYPE_DENY_CAP, is_matchtype(type_of("at2box"), type_of("t1"), NULL, &opt));

  // Union constraint
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("aunion"), type_of("c1"), NULL, &opt));;

  // Intersection of generic trait and union constraint
  ASSERT_EQ(
    MATCHTYPE_ACCEPT,
    is_matchtype(type_of("aisect"), type_of("aisect"), NULL, &opt));}


TEST_F(MatchTypeTest, GenericCap)
{
  const char* src =
    "interface tag I\n"

    "interface Test\n"
    "  fun z[Read: I #read, Send: I #send, Share: I #share, Alias: I #alias,\n"
    "        AnyT: I #any]\n"
    "    (read: Read, send: Send, share: Share, alias: Alias, any: AnyT,\n"
    "     iso': I iso, trn': I trn, ref': I ref, val': I val, box': I box,\n"
    "     tag': I tag)";

  TEST_COMPILE(src);

  // Use ephemeral types for gencaps with unique caps in order to get unaliased
  // match operand types.
  ast_t* send_base = type_of("send");
  ast_t* any_base = type_of("any");

  ast_t* read = type_of("read");
  ast_t* send = consume_type(send_base, TK_NONE, true, NULL, &opt);
  ast_t* share = type_of("share");
  ast_t* alias = type_of("alias");
  ast_t* any = consume_type(any_base, TK_NONE, true, NULL, &opt);

  ast_t* iso = type_of("iso'");
  ast_t* trn = type_of("trn'");
  ast_t* ref = type_of("ref'");
  ast_t* val = type_of("val'");
  ast_t* box = type_of("box'");
  ast_t* tag = type_of("tag'");

  // #read {ref, val, box}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(read, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(read, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(read, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(read, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(read, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(read, tag, NULL, &opt));

  // #send {iso, val, tag}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(send, tag, NULL, &opt));

  // #share {val, tag}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(share, tag, NULL, &opt));

  // #alias {ref, val, box, tag}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(alias, tag, NULL, &opt));

  // #any {iso, trn, ref, val, box, tag}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(any, tag, NULL, &opt));

  if(send != send_base)
    ast_free_unattached(send);

  if(any != any_base)
    ast_free_unattached(any);
}


// Regression tests for ponylang/ponyc#723: a type parameter appearing inside
// a type argument was being rejected with "this pattern can never match"
// even though the parameter could reify to make the pair equal at runtime.
TEST_F(MatchTypeTest, TypeParamInTypeArgSameDef)
{
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val C2[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (c1_a: C1[A], c1_wrap_b: C1[Wrap[B] val], c1_u8: C1[U8],\n"
    "     c1_wrap_u8: C1[Wrap[U8] val], c1_wrap_a: C1[Wrap[A] val],\n"
    "     c1_wrap_wrap_b: C1[Wrap[Wrap[B] val] val],\n"
    "     c2_a: C2[A])";

  TEST_COMPILE(src);

  // C1[A] operand, C1[Wrap[B]] pattern — the #723 shape: A could reify to
  // Wrap[B], so this must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_b"), NULL, &opt));

  // Symmetric direction.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_wrap_b"), type_of("c1_a"), NULL, &opt));

  // One-level nested with a concrete inner: C1[Wrap[A]] operand vs
  // C1[Wrap[U8]] pattern. A could reify to U8, making the pair equal.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_wrap_a"), type_of("c1_wrap_u8"), NULL, &opt));

  // Recursive nesting: C1[Wrap[A]] operand vs C1[Wrap[Wrap[B]]] pattern.
  // A could reify to Wrap[B], making Wrap[A] equal to Wrap[Wrap[B]].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_wrap_a"), type_of("c1_wrap_wrap_b"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_u8"), type_of("c1_u8"), NULL, &opt));

  // Fully concrete mismatch stays a compile-time reject — keeps the
  // "this pattern can never match" diagnostic for statically impossible
  // matches.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_u8"), type_of("c1_wrap_u8"), NULL, &opt));

  // A concrete type against a type-parameter-bearing pattern where the
  // concrete side has nothing to substitute: U8 cannot become Wrap[B]
  // under any reification of B.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_u8"), type_of("c1_wrap_b"), NULL, &opt));

  // Different definitions never match, regardless of type-parameter presence.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c2_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTypeAlias)
{
  // A type alias reference in a type-argument position must be unfolded
  // before the pair comparison.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "type WrapAlias[X: Any #share] is Wrap[X] val\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (c1_a: C1[A], c1_wrap_alias_b: C1[WrapAlias[B]])";

  TEST_COMPILE(src);

  // C1[A] operand vs C1[WrapAlias[B]] pattern. WrapAlias[B] unfolds to
  // Wrap[B] val — the same shape as TypeParamInTypeArgSameDef's accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_alias_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnconstrained)
{
  // An unconstrained type parameter can be any type, so each of these pairs can
  // be one type.
  const char* src =
    "class val Cell[A]\n"

    "interface Test\n"
    "  fun z[A, B](cell_a: Cell[A], cell_b: Cell[B],\n"
    "              cell_u8: Cell[U8])";

  TEST_COMPILE(src);

  // Two unconstrained typeparams — any reification is possible.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_a"), type_of("cell_b"), NULL, &opt));

  // Unconstrained typeparam vs concrete — the concrete is a valid
  // reification.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_a"), type_of("cell_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgMultiArg)
{
  // With two type arguments, the result needs both pairs.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "struct SPair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share, U: U8, I: I32]\n"
    "    (p_a_u: Pair[A, U], p_u_i: Pair[U, I],\n"
    "     p_a_u8: Pair[A, U8], p_u_u8: Pair[U, U8],\n"
    "     sp_u8_a: SPair[U8, A], sp_u8_u8: SPair[U8, U8],\n"
    "     sp_u8_i32: SPair[U8, I32])";

  TEST_COMPILE(src);

  // First pair could unify (A could reify to U). In the second, no type
  // argument is both a U8 and an I32, but could_overlap doesn't prove that
  // for two type parameters, so the capability check decides, and it
  // accepts.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("p_a_u"), type_of("p_u_i"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_a_u"), type_of("p_u_i"), NULL, &opt));

  // Both pairs unify (A could reify to U, U8 concrete matches U8).
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_a_u8"), type_of("p_u_u8"), NULL, &opt));

  // Struct pairwise: the first pair is equal, and A could reify to U8.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("sp_u8_u8"), type_of("sp_u8_a"), NULL, &opt));

  // Neither type has a type parameter, and I32 is never U8.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("sp_u8_u8"), type_of("sp_u8_i32"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTypeParamPair)
{
  // Two distinct type parameters, one on each side of the type-argument
  // pair. When both constraints admit a common concrete type, the pair
  // could unify at runtime — accept. When no type satisfies both
  // constraints, could_overlap doesn't prove it, so the capability check
  // decides — accept.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share,\n"
    "        U: U8, I: I32]\n"
    "    (c1_a: C1[A], c1_b: C1[B],\n"
    "     c1_u: C1[U], c1_i: C1[I])";

  TEST_COMPILE(src);

  // C1[A] vs C1[B]: constraints are the same (Any #share), so a common
  // reification exists — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_b"), NULL, &opt));

  // C1[U] vs C1[I]: U is constrained to U8 and I to I32. could_overlap finds
  // no proof that the types share no value, so the capability check decides,
  // and it accepts.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_u"), type_of("c1_i"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_u"), type_of("c1_i"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintIncompatible)
{
  // Constraint-incompatible reification: the type parameter's constraint
  // does not admit the concrete pattern, so no reification could make the
  // pair equal — reject in either direction.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: I32 val]\n"
    "    (c1_a: C1[A], c1_string: C1[String val])";

  TEST_COMPILE(src);

  // A is constrained to I32; matching C1[A] against C1[String val] cannot
  // succeed under any reification — String is not a subtype of I32.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_string"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_string"), type_of("c1_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgOccurs)
{
  // Occurs check: when the same type parameter appears on one side of a
  // type-argument pair and inside the other, only a recursive type satisfies
  // A = f(A).
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val WrapTrait[A: Any #share]\n"

    "type WrapAlias[X: Any #share] is Wrap[X] val\n"

    "primitive P\n"
    "trait val P1\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share, X: (P1 & A)]\n"
    "    (c1_a: C1[A], c1_wrap_a: C1[Wrap[A] val],\n"
    "     c1_wrap_wrap_a: C1[Wrap[Wrap[A] val] val],\n"
    "     c1_wrap_alias_a: C1[WrapAlias[A]],\n"
    "     c1_wrap_wrap_alias_a: C1[Wrap[WrapAlias[A]] val],\n"
    "     c1_union_wrap_a: C1[(P | Wrap[A] val)],\n"
    "     c1_tuple_wrap_a: C1[(P, Wrap[A] val)],\n"
    "     c1_isect_wrap_a: C1[(P1 & WrapTrait[A] val)],\n"
    "     c1_union_direct_a: C1[(A | U8)],\n"
    "     c1_isect_direct_a: C1[X],\n"
    "     c1_wrap_b: C1[Wrap[B] val])";

  TEST_COMPILE(src);

  // could_overlap finds no proof that A can't equal a type that holds A, so
  // for each pair below the capability check decides, and it accepts.

  // Direct occurs: A on one side, Wrap[A] on the other.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_a"), NULL, &opt));

  // Reversed direction.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_wrap_a"), type_of("c1_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_wrap_a"), type_of("c1_a"), NULL, &opt));

  // Nested wrapping: A appears two levels deep.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_wrap_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_wrap_a"), NULL, &opt));

  // Alias on the pattern side: WrapAlias[A] unfolds to Wrap[A] val.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_wrap_alias_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_alias_a"), NULL, &opt));

  // The alias is inside another type here.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_wrap_wrap_alias_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_wrap_alias_a"), NULL, &opt));

  // Union arm carrying occurs through a wrapper: A appears inside Wrap in
  // one arm.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_union_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_union_wrap_a"), NULL, &opt));

  // Tuple element carrying occurs through a wrapper.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_tuple_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_tuple_wrap_a"), NULL, &opt));

  // Intersection arm carrying occurs through a wrapper.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_isect_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_isect_wrap_a"), NULL, &opt));

  // A appears directly as a union arm — not under any generative wrapper.
  // A can reify to (U8 | I32); the pattern reifies to ((U8 | I32) | U8),
  // which equals (U8 | I32) = A. Must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_union_direct_a"), NULL, &opt));

  // A appears directly as an intersection arm of a type parameter's
  // constraint — not under a generative wrapper. Must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_isect_direct_a"), NULL, &opt));

  // Regression: distinct type parameters, one wrapped in the other. Occurs
  // keys on parameter identity, not "any typeparam present" — this pair
  // must still accept because A can reify to Wrap[B].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStruct)
{
  // Each reification knows the struct's type arguments, so a type parameter in
  // them works as in a class's.
  const char* src =
    "struct SGen[A: Any #share]\n"
    "  let value: A\n"
    "  new create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share, I: I32 val]\n"
    "    (s_a: SGen[A], s_b: SGen[B], s_u8: SGen[U8], s_i32: SGen[I32],\n"
    "     s_i: SGen[I], s_string: SGen[String val])";

  TEST_COMPILE(src);

  // Same-def struct, both type parameters — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("s_a"), type_of("s_b"), NULL, &opt));

  // Same-def struct, one type parameter one concrete — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("s_a"), type_of("s_u8"), NULL, &opt));

  // Same-def struct, both concrete equal — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("s_u8"), type_of("s_u8"), NULL, &opt));

  // Same-def struct, both concrete unequal — reject: could_overlap proves that
  // the two differ, and in a tuple their descriptors do too.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("s_u8"), type_of("s_i32"), NULL, &opt));

  // Same-def struct, constraint-incompatible type parameter vs concrete —
  // reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("s_i"), type_of("s_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitProvides)
{
  // Class nominally provides a trait; pattern is the same trait with a
  // type parameter in its type argument. The type parameter on the
  // operand side could reify to make the pair equal at runtime — accept.
  // See #5859.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "trait val U[A: Any #share]\n"
    "  fun other(): A\n"

    "class val Cons[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], t_wrap_b: T[Wrap[B] val] val,\n"
    "     t_u8: T[U8] val, cons_u8: Cons[U8],\n"
    "     u_wrap_b: U[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // Cons[A] operand, T[Wrap[B]] pattern — Cons provides T[A]; A could
  // reify to Wrap[B], so this must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("t_wrap_b"), NULL, &opt));

  // Cons[U8] operand, T[U8] pattern — Cons provides T[U8].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_u8"), type_of("t_u8"), NULL, &opt));

  // Cons[U8] operand, T[Wrap[B]] pattern — Cons provides T[U8]; U8 is
  // concrete and cannot equal Wrap[B] under any reification of B. Reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_u8"), type_of("t_wrap_b"), NULL, &opt));

  // Cons[A] operand, U[Wrap[B]] pattern — Cons doesn't provide U at all.
  // No reification can add a provides declaration; reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("u_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitOccurs)
{
  // Occurs check on the trait-provides path: when the operand's provided
  // trait's type argument shares a type parameter with the pattern's type
  // argument such that the pattern's argument wraps that parameter, only a
  // recursive type satisfies the equality. could_overlap finds no proof.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class val Cons[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A], t_wrap_a: T[Wrap[A] val] val,\n"
    "     t_wrap_wrap_a: T[Wrap[Wrap[A] val] val] val)";

  TEST_COMPILE(src);

  // Cons[A] provides T[A]; matched against T[Wrap[A]], the pair is
  // A vs Wrap[A]. could_overlap finds no proof that A can't equal Wrap[A],
  // so the capability check decides, and it accepts.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("cons_a"), type_of("t_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("t_wrap_a"), NULL, &opt));

  // Nested wrapping on the trait path.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("cons_a"), type_of("t_wrap_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("t_wrap_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgInterfaceProvides)
{
  // Class nominally provides an interface; pattern is the same interface
  // with a type parameter in its type argument. See #5859.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface val I[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class val Cons[A: Any #share] is I[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_b: I[Wrap[B] val] val,\n"
    "     cons_u8: Cons[U8], i_wrap_u8: I[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  // Cons[A] operand, I[Wrap[B]] pattern — Cons provides I[A]; A could
  // reify to Wrap[B], so this must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_b"), NULL, &opt));

  // Cons[U8] operand, I[Wrap[U8]] pattern: Cons provides I[U8], and U8 is never
  // Wrap[U8].
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_u8"), type_of("i_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgInterfaceOccurs)
{
  // Occurs check on the interface-provides path.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface val I[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class val Cons[A: Any #share] is I[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_a: I[Wrap[A] val] val,\n"
    "     i_wrap_wrap_a: I[Wrap[Wrap[A] val] val] val)";

  TEST_COMPILE(src);

  // Cons[A] provides I[A]; matched against I[Wrap[A]], the pair is
  // A vs Wrap[A]. could_overlap finds no proof that A can't equal Wrap[A],
  // so the capability check decides, and it accepts.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("cons_a"), type_of("i_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_a"), NULL, &opt));

  // Nested wrapping on the interface path.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("cons_a"), type_of("i_wrap_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitTransitiveProvides)
{
  // The provides walk is transitive: Cons is Mid, Mid is Top, pattern is
  // Top with a type parameter in its type argument. The reified Mid[A]
  // yields Top[A] via Mid's own provides declaration; A could reify to
  // Wrap[B].
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val Top[A: Any #share]\n"
    "  fun top_value(): A\n"

    "trait val Mid[A: Any #share] is Top[A]\n"

    "class val Cons[A: Any #share] is Mid[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun top_value(): A => _v\n"

    "class val Other[A: Any #share] is Mid[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun top_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], top_wrap_b: Top[Wrap[B] val] val,\n"
    "     other_u8: Other[U8], top_wrap_u8: Top[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("top_wrap_b"), NULL, &opt));

  // Transitive walk with a concrete-only operand: Other[U8] provides
  // Mid[U8] provides Top[U8]; U8 can't equal Wrap[U8] at any layer.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("other_u8"), type_of("top_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgActorAndPrimitiveOperand)
{
  // The operand is an actor or a primitive here, and a class in the tests
  // above.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait tag T[A: Any #share]\n"
    "  be do_thing()\n"

    "trait val P[A: Any #share]\n"
    "  fun label(): U64\n"

    "actor ActorCons[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new create(v: A) => _v = v\n"
    "  be do_thing() => None\n"

    "primitive PrimCons[A: Any #share] is P[A]\n"
    "  fun label(): U64 => 0\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (actor_cons_a: ActorCons[A],\n"
    "     t_wrap_b: T[Wrap[B] val] tag,\n"
    "     prim_cons_a: PrimCons[A],\n"
    "     p_wrap_b: P[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // ActorCons[A] operand, T[Wrap[B]] pattern — A could reify to Wrap[B].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("actor_cons_a"), type_of("t_wrap_b"), NULL, &opt));

  // PrimCons[A] operand, P[Wrap[B]] pattern — same shape via primitive.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("prim_cons_a"), type_of("p_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitPatternCapDenies)
{
  // The types can match, but the capabilities don't fit.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class ref Cons[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new ref create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A] ref, t_wrap_b: T[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // A Cons[A] is a T[Wrap[B]] when A is Wrap[B], but a ref can't become a val.
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("cons_a"), type_of("t_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitProvidesTypeAlias)
{
  // A class provides via a type alias. The alias should resolve so the
  // walk finds the trait via the reified provides list.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val Base[A: Any #share]\n"
    "  fun get_value(): A\n"

    "type BaseAlias[X: Any #share] is Base[X] val\n"

    "class val Cons[A: Any #share] is BaseAlias[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], base_wrap_b: Base[Wrap[B] val] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("base_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitProvidesSiblings)
{
  // A class provides more than one trait via an intersection. The pass/
  // flatten step expands the intersection into sibling children in the
  // provides list; pin that the walk finds the matching sibling in
  // either position.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val Left[A: Any #share]\n"
    "  fun left_value(): A\n"

    "trait val Right[A: Any #share]\n"
    "  fun right_value(): A\n"

    "class val Cons[A: Any #share] is (Left[A] & Right[A])\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun left_value(): A => _v\n"
    "  fun right_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A],\n"
    "     left_wrap_b: Left[Wrap[B] val] val,\n"
    "     right_wrap_b: Right[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // Walk finds the first sibling.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("left_wrap_b"), NULL, &opt));

  // Walk continues past the first sibling to find the second.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("right_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitProvidesConstraintIncompatible)
{
  // The operand's type parameter's constraint doesn't admit the pattern's
  // concrete type argument — no reification could make the pair equal.
  const char* src =
    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class val Cons[A: I32 val] is T[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: I32 val]\n"
    "    (cons_a: Cons[A], t_string: T[String val] val)";

  TEST_COMPILE(src);

  // A is constrained to I32; the pattern's type argument is String.
  // No reification of A makes T[A] equal T[String].
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("t_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructOperandTraitRejects)
{
  // A struct is never a subtype of a trait or an interface, even of one in its
  // provides list. The walk of the provides list must not accept it.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "struct val S[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (s_a: S[A], t_wrap_b: T[Wrap[B] val] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("s_a"), type_of("t_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintOverlap)
{
  // Two type parameters whose constraints only overlap through a common
  // subtype. Both admit P2, so a reification A = B = P2 makes the pair
  // equal — accept.
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "primitive P4\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: (P1 | P2), B: (P2 | P3), D: (P3 | P4)]\n"
    "    (c1_a: C1[A], c1_b: C1[B], c1_d: C1[D])";

  TEST_COMPILE(src);

  // Constraints share P2 — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_b"), NULL, &opt));

  // Symmetric direction.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_b"), type_of("c1_a"), NULL, &opt));

  // (P1 | P2) and (P3 | P4) have no common member, so no type argument fits
  // both A and D. could_overlap doesn't prove that for two type parameters,
  // so the capability check decides, and it accepts.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_d"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_d"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintOverlapTrait)
{
  // A and B are constrained to two traits, and neither trait is a subtype of
  // the other. A type that provides both, such as `Both`, can be both type
  // arguments, so the match is accepted.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val Both is (Named & Aged)\n"
    "  fun name(): String => \"x\"\n"
    "  fun age(): U32 => 0\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Named val, B: Aged val]\n"
    "    (c1_a: C1[A], c1_b: C1[B])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintOverlapTraitNoImplementer)
{
  // As in TypeParamInTypeArgConstraintOverlapTrait, but no class here provides
  // both traits. The check doesn't look for one, so the match is accepted, and
  // the case never runs.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Named val, B: Aged val]\n"
    "    (c1_a: C1[A], c1_b: C1[B])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintDisjointConcrete)
{
  // Two type parameters constrained to different concrete entities. No type
  // argument meets both constraints, but could_overlap doesn't prove that for
  // two type parameters, so the capability check decides, and it accepts.
  // Covers class, primitive, and actor kinds pairwise.
  const char* src =
    "primitive P1\n"
    "actor A1\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[Ac: String val, Bp: U8, Cp: P1, Ea: A1 tag]\n"
    "    (c1_class_str: C1[Ac], c1_prim_u8: C1[Bp],\n"
    "     c1_prim_p1: C1[Cp], c1_actor: C1[Ea])";

  TEST_COMPILE(src);

  // class vs primitive
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_class_str"), type_of("c1_prim_u8"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_class_str"), type_of("c1_prim_u8"), NULL, &opt));

  // primitive vs primitive (different defs)
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_prim_u8"), type_of("c1_prim_p1"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_prim_u8"), type_of("c1_prim_p1"), NULL, &opt));

  // class vs actor
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_class_str"), type_of("c1_actor"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_class_str"), type_of("c1_actor"), NULL, &opt));

  // primitive vs actor
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_prim_p1"), type_of("c1_actor"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_prim_p1"), type_of("c1_actor"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArm)
{
  // Type argument is a union containing a type parameter. Distributing
  // over arms: A can reify to U8, making the two type arguments equal
  // as sets — accept.
  const char* src =
    "primitive P\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_a: C1[(P | A)], c1_p_u8: C1[(P | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_p_u8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_p_u8"), type_of("c1_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmDisjoint)
{
  // Union arms on both sides but no arm on the operand side can line up
  // with a pattern arm. No reification of A makes the pair equal —
  // reject.
  const char* src =
    "primitive Foo\n"
    "primitive Bar\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: U16]\n"
    "    (c1_left: C1[(Foo | A)], c1_right: C1[(Bar | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_left"), type_of("c1_right"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmConcreteMismatch)
{
  // Two different unions of primitives are never one type.
  // TypeParamInTypeArgUnionArmMismatchTyped has unions with type parameters.
  const char* src =
    "primitive P\n"
    "primitive Q\n"
    "primitive R\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z (c1_pq: C1[(P | Q)], c1_pqr: C1[(P | Q | R)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_pq"), type_of("c1_pqr"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_pqr"), type_of("c1_pq"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmMismatchTyped)
{
  // The pattern's union holds String. Neither `Ai`, which is an I32 or an I8,
  // nor `Au`, which is a U32 or a U8, can be String. So the two unions are
  // never one type.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[Ai: (I32 | I8), Au: (U32 | U8)]\n"
    "    (c1_ai_au: C1[(Ai | Au)],\n"
    "     c1_ai_au_string: C1[(Ai | Au | String val)])";

  TEST_COMPILE(src);

  // Neither Ai nor Au can be String.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_ai_au"), type_of("c1_ai_au_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmSameTypeParam)
{
  // `(P | A)` and `(Q | A)` with the same `A` can be one type: when A is `(P |
  // Q)`, both are `(P | Q)`.
  const char* src =
    "primitive P\n"
    "primitive Q\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_pa: C1[(P | A)], c1_qa: C1[(Q | A)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_pa"), type_of("c1_qa"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_qa"), type_of("c1_pa"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmOccurs)
{
  // A against `(P | Wrap[A])`: could_overlap finds no proof that A can't equal
  // `(P | Wrap[A])`, so the capability check decides, and it accepts.
  const char* src =
    "primitive P\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_a: C1[A], c1_union_wrap_a: C1[(P | Wrap[A] val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_union_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_union_wrap_a"), NULL, &opt));

  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_union_wrap_a"), type_of("c1_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_union_wrap_a"), type_of("c1_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTypeParamVsCompoundConstraintReject)
{
  // Bare typeparam on one side, union on the other. A's constraint (I32)
  // doesn't admit the union, so no reification of A makes the pair
  // equal — reject.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: I32]\n"
    "    (c1_a: C1[A], c1_string_u8: C1[(String val | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_string_u8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_string_u8"), type_of("c1_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionVsNominal)
{
  // A union can be the same type argument as a class only if every member of
  // the union is that class.
  const char* src =
    "primitive P\n"
    "primitive Q\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, Aq: (P | Q)]\n"
    "    (c1_p_a: C1[(P | A)], c1_p: C1[P],\n"
    "     c1_q_aq: C1[(Q | Aq)], c1_q: C1[Q])";

  TEST_COMPILE(src);

  // (P | A) vs P: P arm is P, A arm can reify to P. Reification A = P
  // collapses (P | P) to P. Accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_p_a"), type_of("c1_p"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_p"), type_of("c1_p_a"), NULL, &opt));

  // (Q | Aq) vs Q: Q arm is Q, Aq arm — its constraint is (P | Q), so it
  // can reify to Q. Accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_q_aq"), type_of("c1_q"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_q"), type_of("c1_q_aq"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionVsNominalDisjoint)
{
  // One member of the operand's union is never the pattern's type, whatever the
  // type parameter is. So the union is never that type.
  const char* src =
    "primitive P\n"
    "primitive Q\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share] (c1_qa: C1[(Q | A)], c1_p: C1[P])";

  TEST_COMPILE(src);

  // (Q | A) vs P: Q arm can never equal P. Reject even though A could
  // reify to P.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_qa"), type_of("c1_p"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmStruct)
{
  // A could reify to U8.
  const char* src =
    "primitive P\n"

    "struct val SGen[A: Any #share]\n"
    "  let value: A\n"
    "  new create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (s_p_a: SGen[(P | A)], s_p_u8: SGen[(P | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("s_p_a"), type_of("s_p_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgMixedCompoundArms)
{
  // One type argument is a union and the other one is an intersection. No proof
  // keeps them apart, so the capability check decides, and it accepts.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val Both is (Named & Aged)\n"
    "  fun name(): String => \"x\"\n"
    "  fun age(): U32 => 0\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_union: C1[(Both val | A)],\n"
    "     c1_isect: C1[(Named val & Aged val)])";

  TEST_COMPILE(src);

  // Both val is a subtype of (Named & Aged).
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_union"), type_of("c1_isect"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_isect"), type_of("c1_union"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgMixedCompoundArmsReject)
{
  // One type argument is a union and the other one is an intersection. `A` is
  // constrained to I32, and neither I32 nor a primitive of the union provides
  // Named and Aged. So the two are never one type.
  const char* src =
    "primitive P\n"
    "primitive Q\n"

    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: I32]\n"
    "    (c1_union: C1[(P | Q | A)],\n"
    "     c1_isect: C1[(Named val & Aged val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_union"), type_of("c1_isect"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_isect"), type_of("c1_union"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIsectVsIsect)
{
  // Two intersections can be the same type argument only if each is a subtype
  // of the other. `(Named & Aged & Both[A])` vs `(Named & Aged & Both[U8])`:
  // Both is a subtype of Named and of Aged, and A can reify to U8. B can't,
  // because its constraint is Named.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "trait val Both[T: Any #share] is (Named & Aged)\n"
    "  fun both(): T\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Named val]\n"
    "    (c1_left: C1[(Named val & Aged val & Both[A] val)],\n"
    "     c1_right: C1[(Named val & Aged val & Both[U8] val)],\n"
    "     c1_named: C1[(Named val & Aged val & Both[B] val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_left"), type_of("c1_right"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_right"), type_of("c1_left"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_named"), type_of("c1_right"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIsectVsNominal)
{
  // Both[T] is a subtype of `(Named & Aged)`, but never the same type. X,
  // constrained to `(Named & A)` where `A: Aged val`, can be Both[T] val.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val Both[T: Any #share] is (Named & Aged)\n"
    "  fun name(): String => \"x\"\n"
    "  fun age(): U32 => 0\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Aged val, X: (Named val & A), T: Any #share]\n"
    "    (c1_isect: C1[(Named val & Aged val)], c1_x: C1[X],\n"
    "     c1_both: C1[Both[T] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_isect"), type_of("c1_both"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_both"), type_of("c1_isect"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_x"), type_of("c1_both"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_both"), type_of("c1_x"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIsectVsNominalReject)
{
  // An intersection and a class are never the same type argument.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "trait val Tagged\n"
    "  fun tagged(): U32\n"

    "class val Both[T: Any #share] is (Named & Aged)\n"
    "  fun name(): String => \"x\"\n"
    "  fun age(): U32 => 0\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_isect: C1[(Named val & Tagged val)],\n"
    "     c1_both: C1[Both[A] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_isect"), type_of("c1_both"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmMissingArmAccepts)
{
  // Astr can only be a String, and no member of the pattern's union can be
  // one: Ai is an I32. could_overlap doesn't prove that for two type
  // parameters, and the capability check accepts.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[Astr: String val, Ai: I32]\n"
    "    (c1_left: C1[(Astr | U8)],\n"
    "     c1_right: C1[(Ai | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_left"), type_of("c1_right"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_left"), type_of("c1_right"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTuple)
{
  // When A is U8, the two tuple type arguments are equal, and so are the two
  // Cell types.
  const char* src =
    "primitive P\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_pa: C1[(P, A)], c1_pu8: C1[(P, U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_pa"), type_of("c1_pu8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_pu8"), type_of("c1_pa"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTupleDisjointElement)
{
  // Tuple element pair rejects: `A: I32` can't reify to `String`, so
  // the second element pair can never equal.
  const char* src =
    "primitive P\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: I32]\n"
    "    (c1_pa: C1[(P, A)], c1_pstring: C1[(P, String val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_pa"), type_of("c1_pstring"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTupleArityMismatch)
{
  // Tuples of different arities can never equal at runtime; the arity
  // is part of the tuple type's descriptor.
  const char* src =
    "primitive P\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_pair: C1[(P, A)], c1_triple: C1[(P, A, U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_pair"), type_of("c1_triple"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTupleOccurs)
{
  // A against `(P, Wrap[A])`: could_overlap finds no proof that A can't equal
  // `(P, Wrap[A])`, so the capability check decides, and it accepts.
  const char* src =
    "primitive P\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_a: C1[A], c1_tuple_wrap_a: C1[(P, Wrap[A] val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("c1_a"), type_of("c1_tuple_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_tuple_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionRepeatedParam)
{
  // The same type parameter appearing in more than one typearg position
  // must reify to the same type at every occurrence. `Pair[A, A]` vs
  // `Pair[String val, U8]` has no reification of A that is both String and
  // U8.
  //
  // The consistent-both-concrete case `Pair[A, A]` vs `Pair[String, String]`
  // must still accept — A = String satisfies both positions.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_string_u8: Pair[String val, U8],\n"
    "     p_string_string: Pair[String val, String val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_aa"), type_of("p_string_u8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_string_u8"), type_of("p_aa"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_aa"), type_of("p_string_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionDistinctParams)
{
  // A `Pair[A, B]` is a `Pair[String val, U8]` when A is String and B is U8.
  // The two type parameters don't have to be equal.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (p_ab: Pair[A, B],\n"
    "     p_string_u8: Pair[String val, U8])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_ab"), type_of("p_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionNested)
{
  // `Cell[Pair[A, A]]` is never `Cell[Pair[String val, U8]]`, because A can't
  // be both String and U8.
  const char* src =
    "class val Cell[X: Any #share]\n"
    "  let value: X\n"
    "  new val create(v: X) => value = v\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cell_pair_aa: Cell[Pair[A, A]],\n"
    "     cell_pair_string_u8: Cell[Pair[String val, U8]])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cell_pair_aa"),
      type_of("cell_pair_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionMixedPosition)
{
  // `Pair[A, A]` against `Pair[String val, B]` must be accepted: when A and B
  // are String, both are `Pair[String val, String val]`.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_string_b: Pair[String val, B])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_aa"), type_of("p_string_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionAlias)
{
  // `Pair[A, A]` is never `Pair[StringAlias, U8]`, because StringAlias is
  // String val, and A can't be both String and U8.
  const char* src =
    "type StringAlias is String val\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_alias_u8: Pair[StringAlias, U8])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_aa"), type_of("p_alias_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionRepeatedCompoundArg)
{
  // `Pair[A, A]` against `Pair[(U8 | I32), (U8 | I32)]` must be accepted,
  // because A can be `(U8 | I32)`.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_union_union: Pair[(U8 | I32), (U8 | I32)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_aa"), type_of("p_union_union"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionConstrainedTypeParam)
{
  // A is constrained to (U8 | String val). `Pair[A, A]` is never `Pair[U8,
  // String val]`, because A can't be both.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: (U8 | String val)]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_u8_string: Pair[U8, String val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_aa"), type_of("p_u8_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionTraitPath)
{
  // Cons[A] provides T[A, A]. The pattern T[String val, U8] can never be
  // reached from a Cons[A] operand because no reification of A is both String
  // and U8.
  const char* src =
    "trait val T[A: Any #share, B: Any #share]\n"
    "  fun first(): A\n"
    "  fun second(): B\n"

    "class val Cons[A: Any #share] is T[A, A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun first(): A => _v\n"
    "  fun second(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A],\n"
    "     t_string_u8: T[String val, U8] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("t_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionInterfacePath)
{
  // Interface-path parallel to the TraitPath test above. Cons[A] provides an
  // interface I that carries T[A, A]; for the pattern I[String val, U8], A
  // would have to be both String and U8. could_overlap doesn't prove that no
  // type argument is, and the capability check accepts.
  const char* src =
    "interface val I[A: Any #share, B: Any #share]\n"
    "  fun first(): A\n"
    "  fun second(): B\n"

    "class val Cons[A: Any #share] is I[A, A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun first(): A => _v\n"
    "  fun second(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A],\n"
    "     i_string_u8: I[String val, U8] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("cons_a"), type_of("i_string_u8"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionTupleElement)
{
  // `Cell[(A, A)]` is never `Cell[(String val, U8)]`, because A can't be both
  // String and U8.
  const char* src =
    "class val Cell[X: Any #share]\n"
    "  let value: X\n"
    "  new val create(v: X) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cell_tuple_aa: Cell[(A, A)],\n"
    "     cell_tuple_string_u8: Cell[(String val, U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cell_tuple_aa"),
      type_of("cell_tuple_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionMultipleRepeatedParams)
{
  // `Quad[A, A, B, B]` is never `Quad[String, U8, I32, I32]`, because A can't
  // be both String and U8. With String in place of U8, the two can be one type:
  // A is String and B is I32.
  const char* src =
    "class val Quad[A: Any #share, B: Any #share,\n"
    "               C: Any #share, D: Any #share]\n"
    "  let a: A\n"
    "  let b: B\n"
    "  let c: C\n"
    "  let d: D\n"
    "  new val create(a': A, b': B, c': C, d': D) =>\n"
    "    a = a'; b = b'; c = c'; d = d'\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (q_aabb: Quad[A, A, B, B],\n"
    "     q_reject: Quad[String val, U8, I32, I32],\n"
    "     q_accept: Quad[String val, String val, I32, I32])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("q_aabb"), type_of("q_reject"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("q_aabb"), type_of("q_accept"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionWithOccurs)
{
  // `Pair[A, Wrap[A]]` against `Pair[String val, Wrap[String val]]` must be
  // accepted, because A can be String. It is never `Pair[String val,
  // Wrap[U8]]`, because A can't be both String and U8.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_a_wrap_a: Pair[A, Wrap[A] val],\n"
    "     p_string_wrap_string: Pair[String val, Wrap[String val] val],\n"
    "     p_string_wrap_u8: Pair[String val, Wrap[U8] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_a_wrap_a"),
      type_of("p_string_wrap_string"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_a_wrap_a"),
      type_of("p_string_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionCompoundArg)
{
  // `Pair[A, (A | U8)]` is never `Pair[String val, (I32 | U8)]`: A must be
  // String for the first type argument, and `(String | U8)` isn't `(I32 | U8)`.
  //
  // The intersection variant has A inside a trait's type argument.
  //
  // TypeParamInTypeArgUnionArmSameTypeParam has two unions with the same A that
  // can be equal.
  const char* src =
    "primitive P\n"

    "trait val Tr[T: Any #share]\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_a_union_a_u8: Pair[A, (A | U8)],\n"
    "     p_string_union_i32_u8: Pair[String val, (I32 | U8)],\n"
    "     p_string_union_string_u8: Pair[String val, (String val | U8)],\n"
    "     p_a_isect_a_any: Pair[A, (Tr[A] val & Any val)],\n"
    "     p_string_isect_i32_any: Pair[String val, (Tr[I32] val & Any val)],\n"
    "     p_string_isect_string_any:\n"
    "       Pair[String val, (Tr[String val] val & Any val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_a_union_a_u8"),
      type_of("p_string_union_i32_u8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_string_union_i32_u8"),
      type_of("p_a_union_a_u8"), NULL, &opt));

  // A = String val makes (A | U8) = (String val | U8). Both positions
  // reify consistently — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_a_union_a_u8"),
      type_of("p_string_union_string_u8"), NULL, &opt));

  // Intersection variant of the same shape.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_a_isect_a_any"),
      type_of("p_string_isect_i32_any"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_a_isect_a_any"),
      type_of("p_string_isect_string_any"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionCompoundArgNested)
{
  // The types of TypeParamInTypeArgConsistentSubstitutionCompoundArg inside
  // another type.
  const char* src =
    "class val Cell[X: Any #share]\n"
    "  let value: X\n"
    "  new val create(v: X) => value = v\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cell_pair_a_union_a_u8:\n"
    "       Cell[Pair[A, (A | U8)] val],\n"
    "     cell_pair_string_union_i32_u8:\n"
    "       Cell[Pair[String val, (I32 | U8)] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cell_pair_a_union_a_u8"),
      type_of("cell_pair_string_union_i32_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionCompoundArgArmNominal)
{
  // `Pair[A, (Cell[A] val | U8)]` is never `Pair[String val, (Cell[I32] val |
  // U8)]`: A must be String for the first type argument, and Cell[String] isn't
  // Cell[I32].
  const char* src =
    "class val Cell[X: Any #share]\n"
    "  let value: X\n"
    "  new val create(v: X) => value = v\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_a_cell_a_u8:\n"
    "       Pair[A, (Cell[A] val | U8)],\n"
    "     p_string_cell_i32_u8:\n"
    "       Pair[String val, (Cell[I32] val | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_a_cell_a_u8"),
      type_of("p_string_cell_i32_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionCompoundArgTraitPath)
{
  // Cons[A] provides T[A, (A | U8)]. The pattern T[String val, (I32 | U8)]
  // requires A both String and (I32 | U8) — impossible.
  const char* src =
    "trait val T[A: Any #share, B: Any #share]\n"
    "  fun first(): A\n"
    "  fun second(): B\n"

    "class val Cons[A: Any #share] is T[A, (A | U8)]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun first(): A => _v\n"
    "  fun second(): (A | U8) => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A],\n"
    "     t_string_union_i32_u8: T[String val, (I32 | U8)] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"),
      type_of("t_string_union_i32_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionTwoTypeParams)
{
  // `Pair[A, A]` is never `Pair[String val, B]` with `B: I32`, because A would
  // have to be both String and I32. With `B: Any #share`, both A and B can be
  // String.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: I32, C: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_string_b: Pair[String val, B],\n"
    "     p_string_c: Pair[String val, C])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_aa"), type_of("p_string_b"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_aa"), type_of("p_string_c"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterface)
{
  // Class structurally satisfies an interface (no `is I` declaration);
  // pattern is that interface with a type parameter in its type argument.
  // The type parameter on the operand side could reify to make the
  // structural methods match at runtime — accept. See #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun value(): A\n"

    "class val Cons[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_b: I[Wrap[B] val] val,\n"
    "     cons_u8: Cons[U8], i_wrap_u8: I[Wrap[U8] val] val,\n"
    "     i_u8: I[U8] val)";

  TEST_COMPILE(src);

  // Cons[A] operand, I[Wrap[B]] pattern — Cons structurally satisfies
  // I[A]; A could reify to Wrap[B], so this must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_b"), NULL, &opt));

  // Cons[U8] operand, I[Wrap[U8]] pattern — Cons structurally satisfies
  // I[U8]; U8 is concrete and cannot equal Wrap[U8]. Reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_u8"), type_of("i_wrap_u8"), NULL, &opt));

  // Cons[A] operand, I[U8] pattern: A can be U8.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceOccurs)
{
  // Occurs check on the structural-interface path: only a recursive type
  // satisfies A = Wrap[A]. could_overlap finds no proof. See #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun value(): A\n"

    "class val Cons[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_a: I[Wrap[A] val] val)";

  TEST_COMPILE(src);

  // Cons[A] structurally satisfies I[A]; matched against I[Wrap[A]], the
  // reified method result pair is A vs Wrap[A]. could_overlap finds no proof
  // that A can't equal Wrap[A], so the capability check decides, and it
  // accepts.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("cons_a"), type_of("i_wrap_a"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceNoMethod)
{
  // The operand class is missing a method the interface requires. No
  // reification can add a method; reject. See #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun value(): A\n"
    "  fun other(): A\n"

    "class val Cons[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_b: I[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // Cons has `value()` but not `other()`. Reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceMultiMethod)
{
  // Both methods of the interface must fit for the same type arguments. See
  // #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun value(): A\n"
    "  fun display(): String val\n"

    "class val Cons[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun value(): A => _v\n"
    "  fun display(): String val => \"x\"\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_b: I[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // Cons has both value() and display(). Cons[A] structurally satisfies
  // I[A]; A could reify to Wrap[B] — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceMethodTypeParam)
{
  // The interface's method and the class's method each have a type parameter
  // of their own, and they are compared as if these were the same one. See
  // #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun get[X: Any #share](key: X): A\n"

    "class val Store[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get[X: Any #share](key: X): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (store_a: Store[A], i_wrap_b: I[Wrap[B] val] val,\n"
    "     store_u8: Store[U8], i_wrap_u8: I[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  // Store[A] structurally satisfies I[A]; A could reify to Wrap[B] —
  // accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("store_a"), type_of("i_wrap_b"), NULL, &opt));

  // Store[U8] structurally satisfies I[U8]; U8 is concrete and cannot
  // equal Wrap[U8] — reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("store_u8"), type_of("i_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceLambdaParam)
{
  // Lambda parameters desugar into unique anonymous interfaces per source
  // position. Two of them with the same methods can be one type, although
  // their definitions differ. See #5873.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val Mapper[A: Any #share]\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B\n"

    "class val Box[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B => f(_v)\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (box_a: Box[A], mapper_wrap_b: Mapper[Wrap[B] val] val,\n"
    "     box_u8: Box[U8], mapper_wrap_u8: Mapper[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  // Box[A] structurally satisfies Mapper[A]; A could reify to Wrap[B] —
  // accept despite lambda parameter types having different def pointers.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_a"), type_of("mapper_wrap_b"), NULL, &opt));

  // Box[U8] structurally satisfies Mapper[U8]; U8 is concrete and cannot
  // equal Wrap[U8] — reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_u8"), type_of("mapper_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceLambdaNoMethodTypeParam)
{
  // Lambda interfaces whose methods have no type parameters of their own.
  const char* src =
    "interface val Applier[A: Any #share]\n"
    "  fun apply_it(f: {(A): U8} val): U8\n"

    "class val Doer[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun apply_it(f: {(A): U8} val): U8 => f(_v)\n"

    "interface Test\n"
    "  fun z[X: Any #share]\n"
    "    (doer_x: Doer[X], applier_x: Applier[X] val)";

  TEST_COMPILE(src);

  // Doer[X] structurally satisfies Applier[X]; the lambda {(X): U8} has no
  // method-level type params — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("doer_x"), type_of("applier_x"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceLambdaThrowsMismatch)
{
  // A partial lambda ({(A): B ?} val) must not unify with a total lambda
  // ({(A): B} val) — throws annotations must match.
  const char* src =
    "interface val TotalMapper[A: Any #share]\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B\n"

    "class val PartialBox[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun map_it[B: Any #share](f: {(A): B ?} val): B ? => f(_v)?\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (pbox_a: PartialBox[A],\n"
    "     total_a: TotalMapper[A] val)";

  TEST_COMPILE(src);

  // PartialBox has a partial lambda param; TotalMapper has a total lambda
  // param — throws mismatch, reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("pbox_a"), type_of("total_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceLambdaBareMismatch)
{
  // A bare lambda (@{(A): B} val) must not unify with a non-bare lambda
  // ({(A): B} val) — bareness must match.
  const char* src =
    "interface val NonBareMapper[A: Any #share]\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B\n"

    "class val BareBox[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun map_it[B: Any #share](f: @{(A): B} val): B => f(_v)\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (bare_a: BareBox[A],\n"
    "     nonbare_a: NonBareMapper[A] val)";

  TEST_COMPILE(src);

  // BareBox has a bare lambda param; NonBareMapper has a non-bare lambda
  // param — bareness mismatch, reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("bare_a"), type_of("nonbare_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceUserDefinedVsLambda)
{
  // A user-defined single-method interface (MyFunc) and a lambda type
  // ({(A): B} val) are structurally equivalent but have different defs.
  const char* src =
    "interface val MyFunc[A: Any #share, B: Any #share]\n"
    "  fun apply(a: A): B\n"

    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"

    "interface val UserMapper[A: Any #share]\n"
    "  fun map_it[B: Any #share](f: MyFunc[A, B]): B\n"

    "class val Box[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B => f(_v)\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (box_a: Box[A], user_mapper_wrap_b: UserMapper[Wrap[B] val] val,\n"
    "     box_u8: Box[U8], user_mapper_wrap_u8: UserMapper[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  // Box[A] vs UserMapper[Wrap[B] val]: Box's lambda param {(A): B} and
  // UserMapper's MyFunc[A, B] are structurally identical single-method
  // interfaces — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_a"), type_of("user_mapper_wrap_b"), NULL, &opt));

  // Box[U8] vs UserMapper[Wrap[U8] val]: U8 cannot equal Wrap[U8] — reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_u8"), type_of("user_mapper_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowThisViewpoint)
{
  // A viewpoint-adapted type argument (this->A vs this->B) where both
  // sides share the same viewpoint. The right-hand sides are type
  // parameters that could reify to the same type. See #5867.
  const char* src =
    "class val Cell[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cell_this_a: Cell[this->A], cell_this_b: Cell[this->B])";

  TEST_COMPILE(src);

  // Cell[this->A] vs Cell[this->B] — A and B could both reify to U8.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_a"), type_of("cell_this_b"), NULL, &opt));

  // Symmetric.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_b"), type_of("cell_this_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowSameRefcapViewpoint)
{
  // A type argument whose viewpoint is a refcap (such as box->A vs box->B).
  // Both sides share the viewpoint, and A and B could both reify to U8. tag
  // is left out because the compiler rejects a tag->A type argument (#1810).
  // See #7934.
  const char* src =
    "class val Cell[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share, U: U8 val, S: String val]\n"
    "    (ref_u: Cell[ref->U], ref_s: Cell[ref->S],\n"
    "     box_u: Cell[box->U], box_s: Cell[box->S],\n"
    "     iso_a: Cell[iso->A], iso_b: Cell[iso->B],\n"
    "     trn_a: Cell[trn->A], trn_b: Cell[trn->B],\n"
    "     ref_a: Cell[ref->A], ref_b: Cell[ref->B],\n"
    "     val_a: Cell[val->A], val_b: Cell[val->B],\n"
    "     box_a: Cell[box->A], box_b: Cell[box->B])";

  TEST_COMPILE(src);

  const char* caps[] = {"iso", "trn", "ref", "val", "box"};

  for(const char* cap : caps)
  {
    std::string a = std::string(cap) + "_a";
    std::string b = std::string(cap) + "_b";
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype(type_of(a.c_str()), type_of(b.c_str()), NULL, &opt))
      << cap;

    // Symmetric.
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype(type_of(b.c_str()), type_of(a.c_str()), NULL, &opt))
      << cap;
  }

  ASSERT_EQ(TK_ARROW, ast_id(ast_child(ast_childidx(type_of("box_u"), 2))));
  ASSERT_EQ(TK_ARROW, ast_id(ast_child(ast_childidx(type_of("box_s"), 2))));

  // No type argument is both a U8 and a String, but could_overlap doesn't
  // prove that for two type parameters, so the capability check decides, and
  // it accepts.
  for(const char* prefix : {"ref", "box"})
  {
    std::string u = std::string(prefix) + "_u";
    std::string s = std::string(prefix) + "_s";
    ASSERT_EQ(OVERLAP_MAYBE,
      could_overlap(type_of(u.c_str()), type_of(s.c_str()), &opt))
      << prefix;
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype(type_of(u.c_str()), type_of(s.c_str()), NULL, &opt))
      << prefix;

    // Symmetric.
    ASSERT_EQ(OVERLAP_MAYBE,
      could_overlap(type_of(s.c_str()), type_of(u.c_str()), &opt))
      << prefix;
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype(type_of(s.c_str()), type_of(u.c_str()), NULL, &opt))
      << prefix;
  }
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowSameTagViewpoint)
{
  // Nothing can be read through a tag, also in a type argument.
  const char* src =
    "class Inner\n"
    "class Wrap[X]\n"
    "type Eph[X] is X^\n"

    "class Holder\n"
    "  fun box f[T: Inner #send](\n"
    "    x: Wrap[Eph[tag->T]] iso, v: Wrap[tag->T] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[tag->T] iso => None\n"
    "    end";

  const char* errs[] = {
    "a tag can't be a viewpoint",
    "a tag can't be a viewpoint",
    "a tag can't be a viewpoint",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowVsConcrete)
{
  // Arrow type argument vs concrete type argument. The arrow side reduces
  // to its viewpoint bound, and the type parameter inside could reify to
  // the concrete type. See #5867.
  const char* src =
    "class val Cell[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cell_this_a: Cell[this->A], cell_u8: Cell[U8])";

  TEST_COMPILE(src);

  // Cell[this->A] vs Cell[U8] — A could reify to U8, and this->U8 = U8
  // for any sendable receiver.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_a"), type_of("cell_u8"), NULL, &opt));

  // Symmetric.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_u8"), type_of("cell_this_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowNested)
{
  // Viewpoint-adapted type argument with a nested type constructor on
  // one side.
  const char* src =
    "class val Cell[C: Any #share]\n"
    "class val Wrap[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cell_this_a: Cell[this->A],\n"
    "     cell_this_wrap_b: Cell[this->Wrap[B] val])";

  TEST_COMPILE(src);

  // Cell[this->A] vs Cell[this->Wrap[B]] — same viewpoint, so recurse
  // on A vs Wrap[B]. A could reify to Wrap[B].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_a"), type_of("cell_this_wrap_b"),
      NULL, &opt));

  // Symmetric.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_wrap_b"), type_of("cell_this_a"),
      NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowConstraintReject)
{
  // Same viewpoint but the right-hand sides can never unify: A is
  // constrained to I32 so it cannot reify to Wrap[B].
  const char* src =
    "class val Cell[C: Any #share]\n"
    "class val Wrap[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: I32, B: Any #share]\n"
    "    (cell_this_a: Cell[this->A],\n"
    "     cell_this_wrap_b: Cell[this->Wrap[B] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cell_this_a"), type_of("cell_this_wrap_b"),
      NULL, &opt));
}


TEST_F(MatchTypeTest, CanCaptureRefcapArrowTypeArgFromEphemeralUnion)
{
  // The match compares the type arguments Eph[iso->T] and iso->T. See #7934.
  const char* src =
    "class Inner\n"
    "class Wrap[X: #any*]\n"
    "type Eph[X] is X^\n"

    "class Holder\n"
    "  fun box f[T: Inner #send](\n"
    "    x: Wrap[Eph[iso->T]] iso, v: Wrap[iso->T] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then consume x else consume v end)\n"
    "    | let y: this->Wrap[iso->T] iso => None\n"
    "    end";

  TEST_COMPILE(src);
  ASSERT_EQ(TK_ARROW, ast_id(ast_child(ast_childidx(type_of("v"), 2))));
}


TEST_F(MatchTypeTest, CanCastToTypeArgWithSameRefcapArrow)
{
  // An as expression compares box->A with box->B. See #7934.
  const char* src =
    "class Wrap[X]\n"

    "class Holder\n"
    "  fun f[A: Any val, B: Any val](x: (Wrap[box->A] | None)) ? =>\n"
    "    let y = x as Wrap[box->B]";

  TEST_COMPILE(src);
}


TEST_F(MatchTypeTest, CanMatchClassAgainstInterfaceWithRefcapArrowParam)
{
  // Matching Foo[A] against Eq[B] compares the parameter types of their eq
  // methods, box->A and box->B. Eq copies the constraint and the eq signature
  // of builtin's Equatable. See #7934.
  const char* src =
    "interface Eq[A: Eq[A] #read]\n"
    "  fun eq(that: box->A): Bool\n"

    "class val Foo[A: Eq[A] val]\n"
    "  fun eq(that: box->A): Bool => false\n"

    "class Holder\n"
    "  fun f[A: Eq[A] val, B: Eq[B] val](x: (Foo[A] | None)) =>\n"
    "    match x\n"
    "    | let y: Eq[B] val => None\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(MatchTypeTest, TupleWithNosupertypeElementRejectedFromTopType)
{
  // A tuple can come out of a top type only if each element can. A
  // \nosupertype\ type can't be a subtype of Any, so the tuple pattern can
  // never match.
  const char* src =
    "class \\nosupertype\\ N\n"
    "struct S\n"

    "interface Test\n"
    "  fun z(any: Any val, any_box: Any box, any_tag: Any tag,\n"
    "    n_u32: (N val, U32 val), s_u32: (String val, U32 val),\n"
    "    st_n: (S val, N val), n_st: (N val, S val),\n"
    "    rf_n: (String ref, N ref), n_rf: (N ref, String ref),\n"
    "    rf_n_val: (String ref, N val), n_val_rf: (N val, String ref))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("any"), type_of("n_u32"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("any"), type_of("s_u32"), NULL, &opt));

  // A struct can't be a subtype of Any either.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("any"), type_of("st_n"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("any"), type_of("n_st"), NULL, &opt));

  // A capability denial beats a rejecting element in either element order, so
  // a union pairing a top type with a \nosupertype\ tuple can't bypass
  // capability checks on the top-type arm.
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_tag"), type_of("rf_n"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_tag"), type_of("n_rf"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any"), type_of("rf_n_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any"), type_of("n_val_rf"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_box"), type_of("rf_n"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_box"), type_of("n_rf"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTupleTopType)
{
  // A tuple type argument could equal a type parameter constrained by a top
  // type only if each of its elements could be a subtype of that top type.
  const char* src =
    "class \\nosupertype\\ N\n"
    "class val Box[T]\n"

    "interface Test\n"
    "  fun z[X: Any val, Y: (Any val | None), A]\n"
    "    (box_x: Box[X], box_y: Box[Y], box_a_u32: Box[(A, U32)],\n"
    "     box_n_a: Box[(N val, A)], box_u32_a_u32: Box[(U32, (A, U32))])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_a_u32"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_x"), type_of("box_n_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_u32_a_u32"), NULL, &opt));

  // A union constraint that holds the top type.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_y"), type_of("box_a_u32"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_y"), type_of("box_n_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgNominalWithTypeParamVsInterface)
{
  // Whether Bar[A] provides an interface can depend on how A reifies, so it
  // could equal a type parameter constrained by that interface. No
  // reification of A makes Wrap[A] a subtype of the primitive constraint U32.
  const char* src =
    "interface HasM\n"
    "  fun m(): U32 ?\n"
    "class Bar[T]\n"
    "  fun m(): T ? => error\n"
    "class Wrap[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[X: HasM, Y: U32, A]\n"
    "    (box_x: Box[X], box_y: Box[Y], box_bar_a: Box[Bar[A]],\n"
    "     box_wrap_a: Box[Wrap[A]])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_y"), type_of("box_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgNominalWithTypeParamVsConstraint)
{
  // Bar[A] could be a subtype of a trait its class provides, of Bar with type
  // arguments A could unify with, and of an interface. A union constraint
  // needs one such member and an intersection needs every member.
  const char* src =
    "interface HasM\n"
    "  fun m(): U32 ?\n"
    "interface HasN\n"
    "  fun n(): U32 ?\n"
    "trait Tr[T]\n"
    "trait Tr2[T] is Tr[T]\n"
    "class Bar[T] is Tr2[T]\n"
    "  fun m(): T ? => error\n"
    "  fun n(): T ? => error\n"
    "class Bar2[T]\n"
    "class Swap[T, U] is Tr[U]\n"
    "class Wrap[T]\n"
    "class Box[T]\n"
    "type HM is HasM\n"
    "type WU is Wrap[U32]\n"

    "interface Test\n"
    "  fun z[Xt: Tr[U32], Xb: Bar[U32], Xi: (HasM & HasN), Xu: (HasM | HasN),\n"
    "    Xm: HasM, Xiw: (HasM & Wrap[U32]), Xuw: (Wrap[U32] | HasM),\n"
    "    Xua: (HM | U8), Xun: (Wrap[U32] | U8), Xwa: (WU | U8), Y: HasN,\n"
    "    Xy: (Y & HasM), Z, Xz: (Z | Wrap[U32]), W: Wrap[U32], Xw: (W | U8),\n"
    "    A]\n"
    "    (box_xt: Box[Xt], box_xb: Box[Xb], box_xi: Box[Xi], box_xu: Box[Xu],\n"
    "     box_xm: Box[Xm], box_xiw: Box[Xiw], box_xuw: Box[Xuw],\n"
    "     box_xun: Box[Xun], box_xwa: Box[Xwa], box_xy: Box[Xy],\n"
    "     box_xz: Box[Xz], box_xw: Box[Xw],\n"
    "     box_swap_wrap_u32: Box[Swap[Wrap[A], U32]],\n"
    "     box_swap_u32_wrap: Box[Swap[U32, Wrap[A]]],\n"
    "     box_xua: Box[Xua], box_bar_a: Box[Bar[A]],\n"
    "     box_wrap_a: Box[Wrap[A]], box_bar_wrap_a: Box[Bar[Wrap[A]]],\n"
    "     box_bar2_a: Box[Bar2[A]], box_tr_a: Box[Tr[A]],\n"
    "     box_tr_wrap_a: Box[Tr[Wrap[A]]])";

  TEST_COMPILE(src);

  // A trait the class provides through another trait, and one it doesn't.
  // Bar[Wrap[A]] provides only Tr[Wrap[A]], which can never be Tr[U32].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xt"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xt"), type_of("box_bar_wrap_a"), NULL, &opt));

  // Swap[T, U] provides Tr[U], so only its second type argument meets Tr's.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xt"), type_of("box_swap_wrap_u32"), NULL,
      &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xt"), type_of("box_swap_u32_wrap"), NULL,
      &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xt"), type_of("box_wrap_a"), NULL, &opt));

  // The same trait or class, with type arguments that could and couldn't
  // unify, and a different class.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xt"), type_of("box_tr_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xt"), type_of("box_tr_wrap_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xb"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xb"), type_of("box_bar_wrap_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xb"), type_of("box_wrap_a"), NULL, &opt));

  // Intersections need every member; unions need one.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xi"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xiw"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xu"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xuw"), type_of("box_bar_a"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xun"), type_of("box_bar_a"), NULL, &opt));

  // A type alias inside a union constraint.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xua"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xwa"), type_of("box_bar_a"), NULL, &opt));

  // A type parameter inside the constraint is replaced by its own
  // constraint.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xy"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xz"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xw"), type_of("box_bar_a"), NULL, &opt));

  // Bar2 doesn't have the method of the interface.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xm"), type_of("box_bar2_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIntersectionConstraint)
{
  // Each type argument is a type parameter with an `&` in its constraint. It
  // admits only what every part of the constraint does.
  const char* src =
    "interface Empty\n"
    "class C\n"
    "class D\n"
    "class Box[T]\n"

    "interface HasM\n"
    "  fun m(): U32 ?\n"
    "class Bar[T]\n"
    "  fun m(): T ? => error\n"

    "interface Test\n"
    "  fun z[A, B: D, X: HasM, T, BEmpty: (B & Empty),\n"
    "    AHasM: (A & HasM), XEmpty: (X & Empty)]\n"
    "    (box_c: Box[C], box_b_empty: Box[BEmpty],\n"
    "     box_a_hasm: Box[AHasM], box_bar_t: Box[Bar[T]],\n"
    "     box_x_empty: Box[XEmpty])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_c"), type_of("box_b_empty"), NULL, &opt));

  // A could be C, but C isn't a HasM.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_c"), type_of("box_a_hasm"), NULL, &opt));

  // Bar[T] could be a subtype of HasM.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_bar_t"), type_of("box_x_empty"), NULL, &opt));
}

// A could be C, which is an Empty, so X could be C too. See #7096.
TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintNamesTypeParam)
{
  const char* src =
    "interface Empty\n"
    "class C\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A, X: (A & Empty)](box_c: Box[C], box_x: Box[X])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_c"), type_of("box_x"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIntersectionArmVsTypeParamOperand)
{
  // With B = U32 and A = Bar[U32], Bar[B] satisfies X's constraint,
  // (A & Tr[U32]).
  const char* src =
    "trait Tr[T]\n"
    "class Bar[T] is Tr[T]\n"
    "class Wrap[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A, B, X: (A & Tr[U32])]\n"
    "    (box_bar_b: Box[Bar[B]], box_wrap_b: Box[Wrap[B]],\n"
    "     box_a_tr: Box[X])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_bar_b"), type_of("box_a_tr"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_wrap_b"), type_of("box_a_tr"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgOccursThroughBinding)
{
  // A binds to Bar[B] and then B to Bar[A], which only recursive types satisfy.
  // could_overlap finds no proof, so the capability check decides, and it
  // accepts. The second pair has no such cycle and is accepted.
  const char* src =
    "class Bar[T]\n"
    "class Foo[P, Q, R]\n"

    "interface Test\n"
    "  fun z[A, B, C]\n"
    "    (operand: Foo[Bar[B], Bar[A], B], pattern: Foo[A, B, A],\n"
    "     ok_operand: Foo[U8, Bar[B], Bar[U8]], ok_pattern: Foo[B, A, A],\n"
    "     union_operand: Foo[(B | U8), (A | U8), Bar[A]],\n"
    "     union_pattern: Foo[A, B, C],\n"
    "     union_operand2: Foo[(B | U8), (A | U8), U16])";

  TEST_COMPILE(src);

  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("operand"), type_of("pattern"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("operand"), type_of("pattern"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("ok_operand"), type_of("ok_pattern"), NULL, &opt));

  // The first pair makes A and B contain each other through a union. The second
  // makes A equal to (B | U8), which is never U16.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("union_operand"), type_of("union_pattern"), NULL,
      &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("union_operand2"), type_of("pattern"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgSelfReferentialConstraint)
{
  // The constraints refer to themselves: comparing Node[Y] with X's constraint
  // compares Node[X] with Y's constraint, and so on. The check must end. It
  // finds no proof, so the match is accepted.
  const char* src =
    "class Node[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[X: Node[Node[X]], Y: Node[Node[Y]]]\n"
    "    (box_x: Box[X], box_node_y: Box[Node[Y]])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_node_y"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgSelfReferentialIntersectionConstraint)
{
  // With an intersection, each comparison of the constraints above leads to
  // several others. The check must end soon all the same.
  const char* src =
    "class Node[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[\n"
    "    X: (Node[Node[X]] & Node[Node[X]] & Node[Node[X]]),\n"
    "    Y: (Node[Node[Y]] & Node[Node[Y]] & Node[Node[Y]])]\n"
    "    (box_x: Box[X], box_node_y: Box[Node[Y]])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_node_y"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgOccursThroughSharedBindings)
{
  // Each Ai binds to (A(i-1) | Bar[A(i-1), A(i-1), A(i-1)]), so the bindings
  // share their type parameters, and the walk reaches each one both inside
  // and outside a nominal. The occurs check walks each binding once. Without
  // that, the walk at position n visits about 3^n nodes and this test
  // doesn't finish.
  const size_t n = 100;
  std::string params;
  std::string pattern = "U8";

  for(size_t i = 1; i <= n; i++)
  {
    if(i > 1)
    {
      params += ", ";
      std::string prev = "A" + std::to_string(i - 1);
      pattern += ", (" + prev + " | Bar[" + prev + ", " + prev + ", " + prev +
        "])";
    }

    params += "A" + std::to_string(i);
  }

  std::string src =
    "class Bar[Q0, Q1, Q2]\n"
    "class Foo[" + params + "]\n"

    "interface Test\n"
    "  fun z[" + params + "]\n"
    "    (operand: Foo[" + params + "], pattern: Foo[" + pattern + "])";

  TEST_COMPILE(src.c_str());

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("operand"), type_of("pattern"), NULL, &opt));
}


TEST_F(MatchTypeTest, ExtractableThroughIntersectionMember)
{
  // A value of an intersection has every member's type. Code can assign it to
  // an accepting member and match on that, provided no member rules out the
  // pattern type.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class D is T1\n"
    "type P is (T1 iso & T2 iso)\n"
    "type TagIsect1 is (T1 tag & T2 tag)\n"
    "type TagIsect2 is (T2 tag & T1 tag)\n"

    "interface Test\n"
    "  fun z(p: P, s: C iso, ds: D iso, x: (T1 iso & T2 iso),\n"
    "    xt: ((T1 iso & T2 iso), U8), st: (C iso, U8), dst: (D iso, U8),\n"
    "    st3: (C iso, U8, U8), dn1: (TagIsect1 | D iso),\n"
    "    dn2: (TagIsect2 | D iso), u8: U8, none: None,\n"
    "    u: (T1 iso | Any tag), r: C ref, b: (T1 box & T2 box),\n"
    "    t1_iso: T1 iso, t2_tag: T2 tag)";

  TEST_COMPILE(src);

  for(bool reversed : {false, true})
  {
    ast_t* mixed = typeexpr_of(TK_ISECTTYPE,
      {reversed ? "t2_tag" : "t1_iso", reversed ? "t1_iso" : "t2_tag"});

    EXPECT_EQ(MATCHTYPE_DENY_CAP,
      is_matchtype(mixed, type_of("s"), NULL, &opt));
    EXPECT_EQ(MATCHTYPE_ACCEPT,
      is_extractable(mixed, type_of("s"), NULL, &opt));
    EXPECT_EQ(MATCHTYPE_ACCEPT,
      is_extractable_subtype_only(mixed, type_of("s"), &opt));

    // Under a tuple and a union, is_matchtype denies via T2 tag while
    // is_extractable accepts through T1 iso.
    ast_t* mixed_tuple = ast_from(mixed, TK_TUPLETYPE);
    ast_append(mixed_tuple, ast_dup(mixed));
    ast_append(mixed_tuple, ast_dup(type_of("u8")));
    EXPECT_EQ(MATCHTYPE_DENY_CAP,
      is_matchtype(mixed_tuple, type_of("st"), NULL, &opt));
    EXPECT_EQ(MATCHTYPE_ACCEPT,
      is_extractable(mixed_tuple, type_of("st"), NULL, &opt));
    EXPECT_EQ(MATCHTYPE_REJECT,
      is_extractable(mixed_tuple, type_of("st3"), NULL, &opt));
    ast_free_unattached(mixed_tuple);

    ast_t* mixed_union = ast_from(mixed, TK_UNIONTYPE);
    ast_append(mixed_union, ast_dup(mixed));
    ast_append(mixed_union, ast_dup(type_of("none")));
    EXPECT_EQ(MATCHTYPE_DENY_CAP,
      is_matchtype(mixed_union, type_of("s"), NULL, &opt));
    EXPECT_EQ(MATCHTYPE_ACCEPT,
      is_extractable(mixed_union, type_of("s"), NULL, &opt));
    ast_free_unattached(mixed_union);

    EXPECT_EQ(MATCHTYPE_REJECT,
      is_matchtype(mixed, type_of("ds"), NULL, &opt));
    EXPECT_EQ(MATCHTYPE_REJECT,
      is_extractable(mixed, type_of("ds"), NULL, &opt));
    EXPECT_EQ(MATCHTYPE_REJECT,
      is_extractable_subtype_only(mixed, type_of("ds"), &opt));
  }

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("x"), type_of("ds"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("x"), type_of("ds"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("xt"), type_of("dst"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("p"), type_of("ds"), NULL, &opt));

  for(const char* dn : {"dn1", "dn2"})
  {
    EXPECT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype(type_of(dn), type_of("ds"), NULL, &opt)) << dn;
    EXPECT_EQ(MATCHTYPE_ACCEPT,
      is_extractable(type_of(dn), type_of("ds"), NULL, &opt)) << dn;
    EXPECT_EQ(MATCHTYPE_ACCEPT,
      is_extractable_subtype_only(type_of(dn), type_of("ds"), &opt)) << dn;
  }

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("p"), type_of("s"), NULL, &opt));

  // A value of a union has one member's type, so a member that denies denies
  // for the union.
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("u"), type_of("s"), NULL, &opt));

  // When no member accepts, a member's denial is the intersection's.
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("b"), type_of("r"), NULL, &opt));

  // A tuple of another size is rejected.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("xt"), type_of("st3"), NULL, &opt));
}

// An empty interface that can be a tag can hold a tuple. Code can only take the
// tuple's elements out as tags.

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

TEST_F(MatchTypeTest, MatchTupleOfTagsOutOfEmptyInterfaceThatCanBeTag)
{
  const char* defs =
    "interface EmptyA\n"
    "interface EmptyB\n"
    "type Opaque is Any tag\n"
    "class C\n"
    "class Eq\n"
    "  fun tag eq(that: Any tag): Bool => true\n"
    "class Holder[T: Any #any]\n"
    "  let held: T\n"
    "  new create(held': T) => held = consume held'\n"
    "class \\nosupertype\\ NoSup\n"
    "struct S\n"
    "primitive P\n"
    "  fun f";

  // The signature, what it matches, and a pattern.
  const char* cases[][3] = {
    {"(x: Any tag)", "x", "(let c: C tag, let d: C tag)"},
    {"(x: Any tag)", "x", "(let c: C tag, _)"},
    {"(x: Any tag)", "x", "(_, _)"},
    {"(x: Any tag)", "x", "(let c: Any tag, let d: Any tag)"},
    {"(x: Any tag)", "x", "((let c: C tag, let d: C tag), let e: C tag)"},
    {"(x: Any tag)", "x", "(let c: (C box | C tag), let d: C tag)"},
    {"(x: Any tag, e: Eq tag)", "x", "(e, let d: C tag)"},
    {"(x: Opaque)", "x", "(let c: C tag, let d: C tag)"},
    {"(x: (EmptyA tag & EmptyB tag))", "x", "(let c: C tag, let d: C tag)"},
    {"(x: ((Any tag, U32) | None))", "x",
      "((let c: C tag, let d: C tag), let n: U32)"},
    {"[A: Any #share](x: A)", "x", "(let c: C tag, let d: C tag)"},
    {"[A: Any #send](x: A)", "x", "(let c: C tag, let d: C tag)"},
    {"[A: Any #any](x: A)", "x", "(let c: C tag, let d: C tag)"},
    {"[A: Any #alias](x: A)", "x", "(let c: C tag, let d: C tag)"},
    {"[A: Any iso](x: A!)", "x", "(let c: C tag, let d: C tag)"},
    {"[A: Any #send](x: A!)", "x", "(let c: C tag, let d: C tag)"},
    {"(x: Holder[Any iso] box)", "x.held", "(let c: C tag, let d: C tag)"},
    {"[A: Any #any](x: Holder[A] box)", "x.held",
      "(let c: C tag, let d: C tag)"},
    {"(x: (Any tag | (NoSup, U32)))", "x", "(let n: NoSup, _)"},
    {"(x: (Any tag | (U32, NoSup)))", "x", "(_, let n: NoSup)"},
    {"(x: (Any tag | (S, NoSup)))", "x", "(let s: S, let n: NoSup)"},
    {"(x: (Any tag | (NoSup, S)))", "x", "(let n: NoSup, let s: S)"},
    {"(x: (Any iso! | (NoSup iso, NoSup ref)))", "consume x",
      "(let n: NoSup iso, let m: NoSup ref)"},
    // No type argument is an iso or a trn, so the elements don't have to be
    // alias-compatible with each other.
    {"[A: Any #share](x: (A | (NoSup ref, NoSup val)))", "x",
      "(let n: NoSup ref, let m: NoSup val)"},
    {"[A: Any #alias](x: (A | (NoSup ref, NoSup val)))", "x",
      "(let n: NoSup ref, let m: NoSup val)"}
  };

  for(auto& c : cases)
  {
    std::string src = std::string(defs) + c[0] + " =>\n    match " + c[1] +
      "\n    | " + c[2] + " => None\n    end\n";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, CantMatchReadableElementOutOfAnyTag)
{
  const char* defs =
    "interface EmptyA\n"
    "interface EmptyB\n"
    "type Opaque is Any tag\n"
    "class C\n"
    "class Eq\n"
    "  fun tag eq(that: Any box): Bool => true\n"
    "class Holder[T: Any #any]\n"
    "  let held: T\n"
    "  new create(held': T) => held = consume held'\n"
    "class \\nosupertype\\ NoSup\n"
    "struct S\n"
    "primitive P\n"
    "  fun f";

  // The signature, what it matches, and a pattern.
  const char* cases[][3] = {
    {"(x: Any tag)", "x", "(let c: C box, let d: C tag)"},
    {"(x: Any tag)", "x", "(let c: C tag, let d: C val)"},
    {"(x: Any tag)", "x", "(_, let d: C iso)"},
    {"(x: Any tag)", "x", "(let c: U8, let d: U8)"},
    {"(x: Any tag)", "x", "(let c: None, let d: None)"},
    {"(x: Any tag)", "x", "((let c: C val, let d: C tag), let e: C tag)"},
    // The struct never matches, but the other element is still checked.
    {"(x: Any tag)", "x", "(let c: C ref, let s: S)"},
    {"(x: Any tag, e: Eq tag)", "x", "(e, let d: C tag)"},
    {"(x: Opaque)", "x", "(let c: C tag, let d: C box)"},
    {"(x: (EmptyA tag & EmptyB tag))", "x", "(let c: C tag, let d: C box)"},
    {"(x: ((Any tag, U32) | None))", "x",
      "((let c: C tag, let d: C box), let n: U32)"},
    {"[A: Any #share](x: A)", "x", "(let c: C tag, let d: C val)"},
    {"[A: Any #send](x: A)", "consume x", "(let c: C iso, let d: C tag)"},
    {"[A: Any #any](x: A)", "x", "(let c: C tag, let d: C box)"},
    {"[A: Any #alias](x: A)", "x", "(let c: C tag, let d: C box)"},
    {"[A: Any iso](x: A!)", "x", "(let c: C tag, let d: C box)"},
    {"[A: Any #send](x: A!)", "x", "(let c: C tag, let d: C val)"},
    {"(x: Holder[Any iso] box)", "x.held", "(let c: C tag, let d: C box)"},
    {"[A: Any #any](x: Holder[A] box)", "x.held",
      "(let c: C tag, let d: C val)"},
    {"(x: (Any tag | (NoSup, U32)))", "x", "(let n: NoSup, let u: U32)"},
    {"(x: (Any tag | (U32, NoSup)))", "x", "(let u: U32, let n: NoSup)"},
    {"(x: (Any tag | (NoSup, C box)))", "x", "(let n: NoSup, let c: C box)"}
  };

  for(auto& c : cases)
  {
    std::string src = std::string(defs) + c[0] + " =>\n    match " + c[1] +
      "\n    | " + c[2] + " => None\n    end\n";
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, CantMatchTwoReferencesToOneObjectOutOfCapSet)
{
  // A #send or #any operand can be an iso, and then the two elements can be one
  // object.
  const char* cases[][2] = {
    {"#send", "(NoSup iso, NoSup iso)"},
    {"#send", "(NoSup ref, NoSup val)"},
    {"#any", "(NoSup iso, NoSup iso)"},
    {"#any", "(NoSup ref, NoSup val)"}
  };

  for(auto& c : cases)
  {
    std::string src = std::string("class \\nosupertype\\ NoSup\n"
      "primitive P\n"
      "  fun f[A: Any ") + c[0] + "](x: (A | " + c[1] + ")): " + c[1] +
      " ? =>\n    (consume x) as " + c[1] + "\n";
    SCOPED_TRACE(src);
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "this capture violates capabilities", "two elements of a tuple held as"));
    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, CastTupleOfTagsOutOfAnyTag)
{
  const char* src =
    "class C\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: Any tag): (C tag, C tag) ? =>\n"
    "    x as (C tag, C tag)\n"
    "  fun with_nosup(x: (Any tag | (C tag, NoSup))): (C tag, NoSup) ? =>\n"
    "    x as (C tag, NoSup)\n"
    "  fun generic[A: Any tag](x: Any tag): A ? =>\n"
    "    x as A\n"
    "  fun use_generic(x: Any tag): (C tag, C tag) ? =>\n"
    "    generic[(C tag, C tag)](x)?\n";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCastReadableElementOutOfAnyTag)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any tag): (C tag, C val) ? =>\n"
    "    x as (C tag, C val)\n";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastAnyTagToTypeParamThatCanBeReadable)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #share](x: Any tag): A ? =>\n"
    "    x as A\n";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

// Two elements of a tuple held as iso or trn can be the same object, so every
// two references a pattern takes out of it must be able to refer to one object
// (#7068).

TEST_F(MatchTypeTest, CantSplitAnyIsoIntoIsoAndVal)
{
  // The elements behind an iso can be one object, and iso and val can't
  // alias it.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let b: C val) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: (C iso, C val)",
    "Any iso^ can't be matched against (C iso^, C val^): two elements of a "
    "tuple held as Any iso^ can be the same object, so every C iso^ must be "
    "able to refer to the same object as every C val^",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CantSplitAnyIsoIntoTwoIso)
{
  // Two iso references can't alias one object.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let b: C iso) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantSplitAnyTrnIntoTrnAndRef)
{
  // trn and ref can't alias one object.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any trn) =>\n"
    "    match consume x\n"
    "    | (let a: C trn, let b: C ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantSplitAnyIsoIntoNestedIsoAndBox)
{
  // iso and tag inside the nested tuple can refer to one object, and so can
  // tag and box, but the iso inside and the box outside can't.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | ((let a: C iso, let t: C tag), let b: C box) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanSplitAnyIsoIntoNestedIsoAndTags)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | ((let a: C iso, let t: C tag), let b: C tag) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanSplitAnyIsoIntoIsoAndTag)
{
  // tag can alias an iso.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let b: C tag) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanSplitAnyTrnIntoTrnAndBox)
{
  // box can alias a trn.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any trn) =>\n"
    "    match consume x\n"
    "    | (let a: C trn, let b: C box) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanTakeIsoNextToDontCareOutOfAnyIso)
{
  // An untyped _ takes nothing out.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, _) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchTwoRefOutOfAnyRef)
{
  // ref and ref can refer to one object.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any ref) =>\n"
    "    match consume x\n"
    "    | (let a: C ref, let b: C ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantSplitAnyIsoIntoRefAndVal)
{
  // Neither element is iso, but ref and val still can't refer to one object.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C ref, let b: C val) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: (C ref, C val)",
    "Any iso^ can't be matched against (C ref^, C val^): two elements of a "
    "tuple held as Any iso^ can be the same object, so every C ref^ must be "
    "able to refer to the same object as every C val^",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CanTakeAliasOfTagsNextToIsoOutOfAnyIso)
{
  // The alias unfolds to two tags, which can refer to the iso's object.
  const char* src =
    "class C\n"
    "type TT is (C tag, C tag)\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let t: TT) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanTakeUnionWithTupleOutOfAnyIso)
{
  // One value of the union holds either the tuple or None, and every val can
  // refer to the same object as another val.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: ((C val, C val) | None), let b: C val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionOfTupleAndAnyIsoOutOfAnyIso)
{
  // Any iso^ is already a subtype of the Any iso member, so the tuple member's
  // rules don't apply: a value bound through Any iso is checked when code
  // later takes a tuple out of it.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | let t: ((C iso, C iso) | Any iso) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanTakeUnionOfTupleAndAnyIsoNextToTagOutOfAnyIso)
{
  // The same exemption holds for a union in an element position.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: ((C iso, C iso) | Any iso), let b: C tag) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantTakeUnionWithIsoTupleNextToValOutOfAnyIso)
{
  // The union's tuple can hold an iso, which can't refer to the same object
  // as the val.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: ((C iso, C tag) | None), let b: C val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantTakeAliasOfValTupleNextToIsoOutOfAnyIso)
{
  // The alias unfolds to a tuple holding a val, which can't refer to the
  // same object as the iso.
  const char* src =
    "class C\n"
    "type TV is (C val, C tag)\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let t: TV) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanTakeUnionOfTupleAndAnyValNextToValOutOfAnyIso)
{
  // Any iso^ is a subtype of the Any val member, so the tuple member is left
  // out of the comparison with C val.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: ((C iso, C tag) | Any val), let b: C val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

// A type parameter that can be bound to a tuple follows the same rule for each
// tuple that its constraint allows (#7657).

struct typeparam_tuple_case_t
{
  const char* sig;
  const char* operand;
  const char* pattern;
};

static std::string typeparam_tuple_program(const typeparam_tuple_case_t& c,
  bool is_as)
{
  std::string src =
    "class C\n"
    "class D\n"
    "class \\nosupertype\\ NoSup\n"
    "class Eq[X]\n"
    "  fun eq(x: X): Bool => true\n"
    "interface Empty\n"
    "interface Named\n"
    "  fun name(): U8\n"
    "interface Constructed\n"
    "  new create()\n"
    "trait Item\n"
    "type OrU8[X] is (X | U8)\n"
    "type RefOrVal is (Any ref | Any val)\n"
    "type IsoOrD is (Any iso | D ref)\n"
    "type OrD[X] is (X | D iso)\n"
    "class P\n"
    "  fun box f";
  src += c.sig;
  src += "(x: ";
  src += c.operand;

  if(is_as)
    return src + ") ? =>\n    (consume x) as " + c.pattern;

  return src + ") =>\n    match consume x\n    | let y: " + c.pattern +
    " => None\n    end";
}

TEST_F(MatchTypeTest, CantTakeTypeParameterThatCanBeUnsafeTupleOutOfAnyIso)
{
  static const typeparam_tuple_case_t cases[] =
  {
    // Each constraint allows two elements that can't refer to one object.
    {"[T: Any iso]", "Any iso", "T"},
    {"[T: Any trn]", "Any iso", "T"},
    {"[T: Any #read]", "Any iso", "T"},
    {"[T: Any #send]", "Any iso", "T"},
    {"[T: Any #alias]", "Any iso", "T"},
    {"[T: Any #any]", "Any iso", "T"},
    {"[T: Any trn]", "Any trn", "T"},
    {"[T: Any #read]", "Any trn", "T"},
    {"[T: Any #alias]", "Any trn", "T"},

    // Other forms of the pattern.
    {"[T: Any #read]", "Any iso", "(T | U8)"},
    {"[T: Any #read]", "Any iso", "OrU8[T]"},
    {"[T: Any iso]", "Any iso", "ref->T"},
    {"[T: Any iso]", "Any iso", "this->T"},
    {"[T: Any #read]", "Any iso", "ref->T"},
    {"[T: Any #read]", "Any trn", "this->T"},
    {"[T: Any #alias]", "Any iso", "(ref->T | U8)"},
    {"[T: Any iso]", "Any iso", "(this->T | U8)"},
    {"[T: Any ref]", "Any iso", "iso->T"},
    {"[T: Any #read]", "Any iso", "ref->ref->T"},
    {"[T: Any #read]", "Any iso", "T!"},

    // Other forms of the constraint.
    {"[T: Empty #read]", "Empty iso", "T"},
    {"[T: (Any iso | D ref)]", "Any iso", "T"},
    {"[T: IsoOrD]", "Any iso", "T"},
    {"[T: (Any #read & Empty #read)]", "Any iso", "T"},
    {"[S: Any #read, T: S]", "Any iso", "T"},
    {"[S: Any #read, T: (S | None)]", "Any iso", "T"},
    {"[S: ((Any #read | C #read) & Empty #read), T: (S | None)]", "Any iso",
      "T"},
    {"[S: ((Any #read | C #read) & Empty #read), T: (S | None)]", "Any iso",
      "ref->T"},
    {"[S: ((Any #read | C #read) & Empty #read), T: (S | None)]", "Any iso",
      "(ref->T | U8)"},

    // Other forms of the operand.
    {"[T: Any #read]", "(Any iso | D iso)", "T"},
    {"[T: Any #read]", "(Any iso | D iso)", "(T | U8)"},
    {"[T: Any #read]", "(Any iso | NoSup iso)", "(T | U8)"},
    {"[T: Any #read]", "(Any iso & Empty iso)", "T"},
    {"[T: Any #read]", "(Any iso & Empty iso)", "(T | U8)"},
    {"[S: Any iso, T: Any #read]", "S", "T"},
    {"[S: Any iso, T: Any #read]", "S", "(T | U8)"},
    {"[S: Any trn, T: Any #read]", "S", "T"},
    {"[S: Any iso, T: Any #read]", "(S | U8)", "(T | U8)"},
    {"[S: Any iso, T: Any #read]", "iso->S", "T"},
    {"[S: Any iso, T: S]", "S", "T"},
    {"[S: Any iso, T: (S | None)]", "S", "T"},
    {"[R: Any iso, S: R, T: Any #read]", "S", "T"},

    // Each type argument for T fits S, but not the other way round.
    {"[S: Any iso, T: S]", "(S | D iso)", "T"},

    // S excludes no tuple that fits the other member.
    {"[S, T: (S & Any iso)]", "Any iso", "T"},
    {"[S: #send, T: (S & Any #send)]", "Any iso", "T"},
    {"[S, T: ((S | U8) & Any iso)]", "Any iso", "T"},

    // An element of a tuple can hold a tuple.
    {"[T: Any iso]", "(Any iso, D iso)", "T"},
    {"[T: Any iso]", "(T, D iso)", "T"},

    // U doesn't limit what an S can be.
    {"[U, T: Any iso, S: (Any iso & U)]", "S", "T"},
    {"[U: #send, T: Any iso, S: (Any iso & U)]", "S", "T"},
    {"[U, T: Any iso, S: (Any iso & (U | D iso))]", "S", "T"},
    {"[U, V: (U | D iso), T: Any iso, S: (Any iso & V)]", "S", "T"},
    {"[U, T: Any #read, S: (Any iso & U)]", "iso->S", "T"},
    {"[U, V, T: Any iso, S: (Any iso & ((U & V) | D iso))]", "S", "T"},
    {"[U, V, T: Any #read, S: (Any iso & ((U & V) | D iso))]", "iso->S", "T"},

    // The part of S that isn't T can hold a tuple.
    {"[T: Any iso, S: (T | Any iso)]", "S", "T"},
    {"[R: Any iso, T: Any iso, S: (R | D iso)]", "S", "T"},

    // Unconstrained and bare capability-set bounds can be unsafe tuples
    // (ponylang/ponyc#7068).
    {"[T]", "Any iso", "T"},
    {"[T]", "Any trn", "T"},
    {"[T]", "Any iso", "ref->T"},
    {"[T]", "Any iso", "T!"},
    {"[T: #send]", "Any iso", "T"},
    {"[T: #send]", "Any iso", "ref->T"},
    {"[T: #read]", "Any iso", "T"},
    {"[T: #read]", "Any trn", "T"},
    {"[T: #alias]", "Any iso", "T"},
    {"[T: #any*]", "Any iso", "T!"},
    {"[A, T: (A | None)]", "Any iso", "T"},
    {"[A: B, B: A]", "Any iso", "A"},
    {"[A: #send, T: (A! | A)]", "Any iso", "T"}
  };

  for(auto& c : cases)
  {
    for(bool is_as : {false, true})
    {
      std::string src = typeparam_tuple_program(c, is_as);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
    }
  }
}

TEST_F(MatchTypeTest, TypeParameterInTwoElementsOfTuplePattern)
{
  struct Case
  {
    const char* typeparams;
    const char* operand;
    const char* pattern;
    const char* condition;
    bool ok;
  };

  static const Case cases[] =
  {
    // T can be (C ref | C val), so one element can be a C ref and the other one
    // a C val.
    {"T: (C ref | C val)", "Any iso", "(let a: T, let b: T)", "", false},
    {"T: Named #read", "Any iso", "(let a: T, let b: T)", "", false},
    {"T: Named #read", "Any trn", "(let a: T, let b: T)", "", false},
    {"T: Named #alias", "Any iso", "(let a: T, let b: T)", "", false},
    {"T: Named #any", "Any iso", "(let a: T!, let b: T!)", "", false},
    {"T: (Named #read & Other #read)", "Any iso", "(let a: T, let b: T)", "",
      false},
    {"T: C #read, U: (T | None)", "Any iso", "(let a: U, let b: U)", "",
      false},
    {"T: Named #read", "Any iso", "let a: Two[T]", "", false},
    {"T: Named #read", "Any iso", "(let a: this->T, let b: this->T)", "",
      false},
    {"T: C #read, U: Named #read", "Any iso", "(let a: T->U, let b: T->U)", "",
      false},

    // A union has no constructor, so T can only be one type here.
    {"T: C #read", "Any iso", "(let a: T, let b: T)", "", true},
    {"T: Make #read", "Any iso", "(let a: T, let b: T)", "", true},
    {"T: (Named #read & Make #read)", "Any iso", "(let a: T, let b: T)", "",
      true},
    {"T: C #read, U: T", "Any iso", "(let a: T, let b: U)", "", true},
    {"T: C #read", "Any iso", "(let a: this->T, let b: this->T)", "", true},
    {"T: C #read", "Any iso", "(let a: T->Named, let b: T)", "", true},

    // `this` has one capability.
    {"T", "Any iso", "(let a: this->C, let b: this->C)", "", true},

    // Two of these capabilities can always refer to the same object.
    {"T: Named #share", "Any iso", "(let a: T, let b: T)", "", true},
    {"T: Named ref", "Any iso", "(let a: T, let b: T)", "", true},
    {"T: (C ref | C box)", "Any iso", "(let a: T, let b: T)", "", true},
    {"T: Named #read", "Any iso", "(let a: T, let b: C tag)", "", true},
    {"T: Named #read", "Any iso", "(let a: T, _)", "", true},

    // T can still be a union in a branch that knows more about it.
    {"T: Any #read", "Any iso", "(let a: T, let b: T)", "T <: C #read", false},
    {"T: Named #read", "Any iso", "(let a: T, let b: T)", "T <: C val", true},
    {"T: Named #read", "Any iso", "(let a: T, let b: T)", "T <: Named #share",
      true},
    {"T: C #any", "Any iso", "(let a: T, let b: T)", "T <: C #read", true},

    // T has the capability of U in these branches, and U can only be one type.
    {"T: Named #read, U: C #read", "Any iso", "(let a: T, let b: T)", "T <: U",
      true},
    {"T: Named #read, U: C #read", "Any iso", "(let a: T, let b: T)",
      "T <: (U & Other #read)", true},
    {"T: Named #read, U: C #read", "Any iso", "(let a: T, let b: T)",
      "T <: Id[U]", true},
    {"T: Named #read, U: C #read, V: Named #read", "Any iso",
      "(let a: T, let b: T)", "(T, V) <: (V, U)", true},

    // Both can be the same union.
    {"T: Named #read, U: Named #read", "Any iso", "(let a: T, let b: T)",
      "T <: U", false},
    {"T: Named #read, U: Named #read", "Any iso", "(let a: T, let b: T)",
      "(T, U) <: (U, T)", false},
    {"T: Named #read, U: C #read", "Any iso", "(let a: T, let b: T)",
      "T <: (U | C ref)", false}
  };

  for(const auto& c : cases)
  {
    std::string match = std::string("match consume x | ") + c.pattern +
      " => None end";

    if(c.condition[0] != '\0')
      match = std::string("iftype ") + c.condition + " then " + match + " end";

    std::string src =
      "interface Named\n"
      "  fun box name(): U8\n"
      "interface Other\n"
      "  fun box other(): U8\n"
      "trait Make\n"
      "  new create()\n"
      "class C is Make\n"
      "  new create() => None\n"
      "  fun name(): U8 => 0\n"
      "  fun other(): U8 => 0\n"
      "type Two[X: Any #any] is (X, X)\n"
      "type Id[X: Any #any] is X\n"
      "class P\n"
      "  fun f[" + std::string(c.typeparams) + "](x: " + c.operand + ") =>\n"
      "    " + match + "\n"
      "actor Main\n"
      "  new create(env: Env) => None";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
    }
  }
}

TEST_F(MatchTypeTest, CanTakeTypeParameterThatCanOnlyBeSafeTupleOutOfAnyIso)
{
  static const typeparam_tuple_case_t cases[] =
  {
    // Two elements can both have each of these capabilities.
    {"[T: Any ref]", "Any iso", "T"},
    {"[T: Any val]", "Any iso", "T"},
    {"[T: Any box]", "Any iso", "T"},
    {"[T: Any tag]", "Any iso", "T"},
    {"[T: Any #share]", "Any iso", "T"},
    {"[T: Any ref]", "Any trn", "T"},
    {"[T: Any val]", "Any trn", "T"},
    {"[T: Any box]", "Any trn", "T"},
    {"[T: Any #share]", "Any trn", "T"},
    {"[T: Any val]", "Any iso", "(T | U8)"},
    {"[T: Any iso]", "Any iso", "box->T"},
    {"[T: Any iso]", "Any iso", "ref->box->T"},
    {"[T: Any iso]", "Any iso", "T!"},
    {"[T: Any #read]", "Any iso", "ref->box->T"},
    {"[T: Any iso]", "Any iso", "this->box->T"},
    {"[S: Any iso, T: Any val]", "S", "T"},
    {"[T: Any val]", "(Any iso & Empty iso)", "T"},

    // The members of a union are for different type arguments.
    {"[T: (Any ref | Any val)]", "Any iso", "T"},
    {"[T: RefOrVal]", "Any iso", "T"},

    // A tuple doesn't fit these.
    {"[T: (C ref | C val)]", "Any iso", "T"},
    {"[T: Named #read]", "Any iso", "T"},
    {"[T: (Any #read & Named #read)]", "Any iso", "T"},
    {"[T: (Named #read & Any #read)]", "Any iso", "T"},
    {"[T: Constructed #read]", "Any iso", "T"},
    {"[T: Item #send]", "Any iso", "T"},
    {"[T: (Any #read & Item #read)]", "Any iso", "T"},

    // An element of a tuple has to be a val to fit both.
    {"[T: (Any #read & Empty #send)]", "Any iso", "T"},

    // S limits each element of a tuple to a val or a tag.
    {"[S: #share, T: (S & Any #any)]", "Any iso", "T"},

    // The operand can't hold a tuple.
    {"[T: Any #read]", "Named iso", "T"},
    {"[T: Any #read]", "C iso", "T"},
    {"[A, T: (A | C iso)]", "C iso", "T"},

    // Unconstrained and bare capability-set bounds that only admit safe
    // tuples (ponylang/ponyc#7068).
    {"[T: #share]", "Any iso", "T"},
    {"[T: #share]", "Any trn", "T"},
    {"[T]", "Any iso", "box->T"},
    {"[T: #send]", "Any iso", "box->T"},
    {"[T: #send]", "Any iso", "T!"},
    {"[A, T: (A & C iso)]", "Any iso", "T"},
    {"[A: #send, B: #any, T: (B & A!)]", "Any iso", "T"},
    {"[A: B, B: A]", "Any iso", "box->A"},

    // Each part of the operand is a T or can't hold a tuple.
    {"[T: Any iso, S: T]", "OrD[S]", "T"},
    {"[A: Any #any]", "(A | NoSup)", "A"},

    // `box->T` is safe for each tuple and covers T.
    {"[T: Any #read]", "Any iso", "(T | box->T)"},
    {"[T: Any #any]", "Any iso", "(T | box->T)"},
    {"[T: Any #send]", "Any iso", "(T | box->T)"}
  };

  for(auto& c : cases)
  {
    for(bool is_as : {false, true})
    {
      std::string src = typeparam_tuple_program(c, is_as);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(MatchTypeTest, TypeParameterThatCanBeUnsafeTupleInOtherPatterns)
{
  struct
  {
    const char* method;
    bool ok;
  } static const cases[] =
  {
    // An element of a tuple pattern.
    {"[T: Any #read](x: Any iso) =>\n"
      "    match consume x\n"
      "    | (let a: T, _) => None\n"
      "    end", false},
    // `as` casts allow #any*, #send*, and explicit ^ targets; unsafe tuples
    // must still be rejected while safe #share / box-> targets remain accepted.
    {"[T: #any*](x: Any iso) ? =>\n"
      "    (consume x) as T", false},
    {"[T: #send*](x: Any iso) ? =>\n"
      "    (consume x) as T", false},
    {"[T: Any iso](x: Any iso) ? =>\n"
      "    (consume x) as T^", false},
    {"[T: Any trn](x: Any trn) ? =>\n"
      "    (consume x) as T^", false},
    {"[T: #send](x: Any iso) ? =>\n"
      "    (consume x) as T^", false},
    {"[T: #share](x: Any iso) ? =>\n"
      "    (consume x) as T^", true},
    {"[T](x: Any iso) ? =>\n"
      "    (consume x) as ref->T^", false},
    {"[T](x: Any iso) ? =>\n"
      "    (consume x) as box->T^", true},
    {"[T: #send](x: Any iso) =>\n"
      "    match consume x\n"
      "    | let y: ref->T! => None\n"
      "    end", true},
    {"[T](x: Any iso) =>\n"
      "    match consume x\n"
      "    | let y: ref->T! => None\n"
      "    end", false},
    // An intersection of empty interfaces can hold a unique tuple too.
    {"[T](x: (Any iso & Empty iso)) =>\n"
      "    match consume x\n"
      "    | let y: T => None\n"
      "    end", false},
    // The operand isn't unique, so two elements of a tuple can alias if each
    // one can have its capability. An unconstrained T can be a val, which an
    // Any ref or an Any box doesn't give.
    {"[T: Any ref](x: Any ref) ? =>\n"
      "    x as T", true},
    {"[T](x: Any ref) ? =>\n"
      "    x as T", false},
    {"[T: Any ref](x: MyAnyRef) ? =>\n"
      "    x as T", true},
    {"[T](x: MyAnyRef) ? =>\n"
      "    x as T", false},
    {"[A: Any ref, T: Any ref](x: A) ? =>\n"
      "    x as T", true},
    {"[A: Any ref, T](x: A) ? =>\n"
      "    x as T", false},
    {"[T: Any box](x: this->Any box) ? =>\n"
      "    x as T", true},
    {"[T](x: this->Any box) ? =>\n"
      "    x as T", false},
    {"[T: Any val](x: Any iso) =>\n"
      "    match consume x\n"
      "    | (let a: T, let b: U8) => None\n"
      "    end", true},
    {"[T: Any #read](x: (U8, Any iso)) =>\n"
      "    match consume x\n"
      "    | (let a: U8, let b: T) => None\n"
      "    end", false},

    // `let _` checks the type as any other capture does.
    {"[T: Any #read](x: Any iso) =>\n"
      "    match consume x\n"
      "    | let _: T => None\n"
      "    end", false},

    // The parameter of the `eq` of a value pattern.
    {"[T: Any #read](x: Any iso, v: Eq[T]) =>\n"
      "    match consume x\n"
      "    | v => None\n"
      "    end", false},
    {"[T: Any val](x: Any iso, v: Eq[T]) =>\n"
      "    match consume x\n"
      "    | v => None\n"
      "    end", true},

    // Another member of the pattern takes each tuple as one reference.
    {"[T: Any #read](x: Any iso) =>\n"
      "    match consume x\n"
      "    | let a: (T | Any tag) => None\n"
      "    end", true},

    // Each tuple that fits the constraint is a tuple of tags.
    {"[T: Any tag](x: Any tag) =>\n"
      "    match x\n"
      "    | let a: T => None\n"
      "    end", true},

    // The two sides are the same type argument, so a tuple isn't held as an
    // empty interface.
    {"[T: Any iso](x: T) =>\n"
      "    match consume x\n"
      "    | let a: T => None\n"
      "    end", true},
    {"[T: Any #send](x: T) =>\n"
      "    match consume x\n"
      "    | let a: box->T => None\n"
      "    end", true},

    // Each value of the operand has the type of the pattern.
    {"[T: Any iso, S: T](x: S) =>\n"
      "    match consume x\n"
      "    | let a: T => None\n"
      "    end", true},
    {"[T: Any iso, S: T](x: (S | D iso)) =>\n"
      "    match consume x\n"
      "    | let a: T => None\n"
      "    end", true},
    {"[T: Any iso, S: (T | D iso)](x: S) =>\n"
      "    match consume x\n"
      "    | let a: (T | D iso) => None\n"
      "    end", true},
    {"[T: Any iso, S: (T | D iso)](x: S) =>\n"
      "    match consume x\n"
      "    | let a: T => None\n"
      "    end", true},
    {"[T: Any iso, S: (T | D iso)](x: S) =>\n"
      "    iftype S <: Any iso then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", true},
    {"[S: Any iso, T: Any iso](x: S) =>\n"
      "    iftype S <: (T | D iso) then\n"
      "      match consume x\n"
      "      | let a: (T | D iso) => None\n"
      "      end\n"
      "    end", true},
    {"[S: Any iso, T: Any iso](x: S) =>\n"
      "    iftype S <: (T | Any iso) then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", false},
    {"[U, S: Any iso, T: Any #read](x: S) =>\n"
      "    iftype S <: U then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", false},
    {"[U, V, S: Any iso, T: Any #read](x: S) =>\n"
      "    iftype S <: (U & V) then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", false},
    {"[U, V, S: (U & V), T: Any #read](x: S) =>\n"
      "    iftype S <: Any iso then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", false},
    {"[T: Any iso, R: (T | D iso), S: (R | C iso)](x: S) =>\n"
      "    match consume x\n"
      "    | let a: (T | D iso) => None\n"
      "    end", true},
    {"[T: Any #any, S: Any iso](x: S) =>\n"
      "    iftype S <: T then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", true},

    // The iftype gives T a constraint that allows an unsafe tuple. S alone
    // allows any type.
    {"[S, T: S](x: Any iso) =>\n"
      "    iftype T <: Any #read then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", false},
    {"[S, T: S](x: Any iso) =>\n"
      "    iftype T <: Any #read then\n"
      "      match consume x\n"
      "      | let a: ref->T => None\n"
      "      end\n"
      "    end", false},
    {"[S, T: S](x: Any iso) =>\n"
      "    iftype T <: Any #read then\n"
      "      match consume x\n"
      "      | let a: (T | U8) => None\n"
      "      end\n"
      "    end", false},
    {"[S: #send, T: S](x: Any iso) =>\n"
      "    iftype T <: Any #send then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", false},
    {"[S, T: (S | None)](x: Any iso) =>\n"
      "    iftype T <: Any #read then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", false},

    // Two val elements can refer to one object.
    {"[S, T: S](x: Any iso) =>\n"
      "    iftype T <: Any val then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", true},

    // The capability of S limits the elements of a tuple.
    {"[S: #share, T: S](x: Any iso) =>\n"
      "    iftype T <: Any #read then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", true},

    // A tuple fits the constraint of T, but not what the iftype tests.
    {"[S: Any #read, T: S](x: Any iso) =>\n"
      "    iftype T <: Named #read then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", true},
    {"[S: Any #read, T: S](x: Any iso) =>\n"
      "    iftype T <: Named #read then\n"
      "      match consume x\n"
      "      | let a: ref->T => None\n"
      "      end\n"
      "    end", true},
    {"[S: Any #read, T: S](x: Any iso) =>\n"
      "    iftype T <: Named #read then\n"
      "      match consume x\n"
      "      | let a: (T | U8) => None\n"
      "      end\n"
      "    end", true},

    // Each S is a T or a D trn.
    {"[T: Any iso, S: (T | D trn)](x: S) =>\n"
      "    match consume x\n"
      "    | let a: (T | D trn) => None\n"
      "    end", true},

    // A type parameter that iftype narrows.
    {"[T: Any #any](x: Any iso) =>\n"
      "    iftype T <: Any #read then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", false},
    {"[T: Any #any](x: Any iso) =>\n"
      "    iftype T <: Any val then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", true},
    {"[S: Any #any, T: Any #read](x: S) =>\n"
      "    iftype S <: Any iso then\n"
      "      match consume x\n"
      "      | let a: T => None\n"
      "      end\n"
      "    end", false}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.method);
    TearDown();
    SetUp();
    std::string src = std::string("class C\n"
      "class D\n"
      "class Eq[X]\n"
      "  fun eq(x: X): Bool => true\n"
      "interface Empty\n"
      "type MyAnyRef is Any ref\n"
      "interface Named\n"
      "  fun name(): U8\n"
      "primitive P\n"
      "  fun f") + c.method;

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
    }
  }
}

// A match or an `as` in a generic method is checked for every type argument
// that the constraints allow, also when nothing uses the method. See
// ponylang/ponyc#3952 and ponylang/ponyc#3956.
TEST_F(MatchTypeTest, CaseUnsafeForSomeTypeArgumentIsErrorAtDefinition)
{
  struct
  {
    const char* method;
    std::vector<std::pair<size_t, size_t>> errors;
  } const cases[] =
  {
    // An A can be a tuple whose elements have other capabilities than another
    // member of A. With A as ((C val, C tag) | C val), the C tag would be taken
    // as an A, which can be a C val.
    {"[A: Any #share](x: box->A) =>\n"
      "    match x\n"
      "    | (_, let b: A) => None\n"
      "    end", {{8, 9}}},
    {"[A: Any #share](x: val->A) =>\n"
      "    match x\n"
      "    | (let b: A, _) => None\n"
      "    end", {{8, 16}}},
    {"[A: Any #share](x: trn->A) =>\n"
      "    match consume x\n"
      "    | (_, let b: A) => None\n"
      "    end", {{8, 9}}},
    {"[A: Any #share](x: iso->A) =>\n"
      "    match consume x\n"
      "    | (_, let b: A) => None\n"
      "    end", {{8, 9}}},
    {"[A: #read](x: trn->A) =>\n"
      "    match consume x\n"
      "    | (let a: A, let b: A) => None\n"
      "    end", {{8, 16}}},
    {"[A: Any #share](x: box->A) =>\n"
      "    match x\n"
      "    | ((_, let b: A), _) => None\n"
      "    end", {{8, 21}}},
    {"[A: Any #share](x: box->A): (None, A) ? =>\n"
      "    x as (None, A)", {{7, 15}}},
    {"[A: Any #share](x: box->A): (Pr[A] | U8) ? =>\n"
      "    x as Pr[A]", {{7, 10}}},
    {"[A: Any #share](x: box->A): ((None, A) | U8) ? =>\n"
      "    x as ((None, A) | U8)", {{7, 21}}},
    {"[A: Any #share](x: box->A, e: E[A]) =>\n"
      "    match x\n"
      "    | (_, e) => None\n"
      "    end", {{8, 9}}},
    {"[A: Any #share](x: (None, A)) =>\n"
      "    match x\n"
      "    | let y: box->A => None\n"
      "    end", {{8, 7}}},
    {"[A: Any #share](x: box->A) =>\n"
      "    match x\n"
      "    | (_, let b: Any tag) => None\n"
      "    end", {}},
    {"[A: Any #share](x: box->A) =>\n"
      "    match x\n"
      "    | let b: A => None\n"
      "    end", {}},
    {"[A: Any val](x: box->A) =>\n"
      "    match x\n"
      "    | (_, let b: A) => None\n"
      "    end", {}},

    // (C box, C box) covers (C ref, C box) for an A that it matches. It doesn't
    // match a (C box, D box), and the C box is then taken as a C ref.
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C ref, C box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A: Any box](x: A) ? =>\n"
      "    x as ((C box, C box) | (C ref, C box))", {{7, 26}}},
    {"[A: Any box](x: box->A) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C ref, C box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A: Any box](x: (C box, A)) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C ref, C box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A: Any box](x: (A | U8)) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C ref, C box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: (((C box, C box), U8) | ((C ref, C box), U8)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A](x: (C box, D box)) =>\n"
      "    match x\n"
      "    | let y: (A | box->A) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},

    // An N isn't an Any, so an A can have an element that Any box doesn't
    // match.
    {"[A: #read](x: A) =>\n"
      "    match x\n"
      "    | let y: (Any box | (C ref, Any box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A: #read](x: (A | C ref)) =>\n"
      "    match x\n"
      "    | let y: (Any box | (C ref, D box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},

    // The member of the inner union that matches each A doesn't cover the
    // other tuple.
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: ((((D box, Any box) | (C box, C box)), Any box)\n"
      "      | ((C ref, C box), Any box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: ((((Any box, Any box, Any box) | (C box, C box)),\n"
      "      Any box) | ((C ref, C box), Any box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: ((((D box, D box) | (C box, Any box)), Any box)\n"
      "      | ((C ref, C box), Any box)) => None\n"
      "    else None\n"
      "    end", {}},

    // Aliases.
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: ((CB, CB) | (CR, CB)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: ((TB, Any box) | (TR, Any box)) => None\n"
      "    else None\n"
      "    end", {}},
    {"[A: Any box](x: Id[A]) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C ref, C box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},

    // Each member of the operand is checked by itself.
    {"[A: Any box](x: (A | (C box, C box))) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C ref, C box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A](x: (A | (C val, U8))) =>\n"
      "    match x\n"
      "    | let y: (A | box->A) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},

    // A type parameter in a type argument decides whether an element matches.
    {"[A](x: (C box, E[A] box)) =>\n"
      "    match x\n"
      "    | let y: ((C box, E[U8] box) | (C ref, E[U8] box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A](x: (C box, E[U8] box)) =>\n"
      "    match x\n"
      "    | let y: ((C box, E[A] box) | (C ref, E[A] box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A](x: (C box, E[A] box)) =>\n"
      "    match x\n"
      "    | let y: ((C box, E[A] box) | (C ref, E[A] box)) => None\n"
      "    end", {}},
    {"[A](x: (E[A] box, C box)) =>\n"
      "    match x\n"
      "    | let y: ((E[U8] box, C box) | (E[U8] box, C ref)) => None\n"
      "    else None\n"
      "    end", {}},

    // An Any box can't hold an N.
    {"[A: #read](x: A) =>\n"
      "    match x\n"
      "    | let y: ((N box, C val) | (N box, C box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[A: Any #read](x: A) =>\n"
      "    match x\n"
      "    | let y: ((D box, C val) | (D box, C box)) => None\n"
      "    else None\n"
      "    end", {}},

    // A union that has a tuple as a member is taken apart.
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: (((C ref | (D box, D box)), Any box)\n"
      "      | ((C box | (D box, D box)), Any box)) => None\n"
      "    else None\n"
      "    end", {}},

    // The bound has a member that is denied.
    {"[A: (C box | D box)](x: (C box, A)) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C ref, C box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},

    // The covering member matches each A that the other one is denied for.
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C box, C ref)) => None\n"
      "    else None\n"
      "    end", {}},
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: ((C box, Any box) | (C ref, D box)) => None\n"
      "    else None\n"
      "    end", {}},
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: (Any box | (C ref, C box)) => None\n"
      "    end", {}},
    {"[A: #read](x: A) =>\n"
      "    match x\n"
      "    | let y: (Any box | (C box, C ref)) => None\n"
      "    else None\n"
      "    end", {}},
    {"[A: Any box](x: A) =>\n"
      "    match x\n"
      "    | let y: (C box | C ref) => None\n"
      "    else None\n"
      "    end", {}},
    {"(x: Any box) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C ref, C box)) => None\n"
      "    else None\n"
      "    end", {}},
    {"(x: (C box, D box)) =>\n"
      "    match x\n"
      "    | let y: ((C box, C box) | (C ref, C box)) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},

    // A B is an A, but an A isn't always a B.
    {"[A, B: A](x: B) =>\n"
      "    match consume x\n"
      "    | let y: A => None\n"
      "    end", {}},
    {"[A, B: A](x: B) =>\n"
      "    match x\n"
      "    | let y: A! => None\n"
      "    end", {}},
    {"[A, B: (A | None)](x: B) =>\n"
      "    match consume x\n"
      "    | let y: (A | None) => None\n"
      "    end", {}},
    {"[A, B: A](x: B) =>\n"
      "    match x\n"
      "    | let y: A => None\n"
      "    end", {{8, 7}}},
    {"[A, B: A](x: A) =>\n"
      "    match consume x\n"
      "    | let y: B => None\n"
      "    end", {{8, 7}}},
    {"[A, B: A](x: (B | None)) =>\n"
      "    match consume x\n"
      "    | let y: A => None\n"
      "    else None\n"
      "    end", {{8, 7}}},

    // Each B is an A, but not always a T.
    {"[A: Any #read, B: A, T: A](x: B) =>\n"
      "    match x\n"
      "    | let y: T => None\n"
      "    end", {{8, 7}}},
    {"[A: Any #read, B: A, T: (A | None)](x: B) =>\n"
      "    match x\n"
      "    | let y: (T | U8) => None\n"
      "    end", {{8, 7}}},
    {"[A: Any #read, B: A, T: (A | None)](x: box->B) =>\n"
      "    match x\n"
      "    | let y: T => None\n"
      "    end", {{8, 7}}},

    // C tag and D tag take each value that B can take.
    {"[A, B: (C ref | D ref)](x: A) =>\n"
      "    match consume x\n"
      "    | let y: (B | C tag | D tag) => None\n"
      "    else None\n"
      "    end", {}},
    {"[A, B: (C ref | D ref)](x: A) ? =>\n"
      "    x as (B | C tag | D tag)", {}},
    {"[A, B: (C ref | D ref)](x: A) =>\n"
      "    match consume x\n"
      "    | let y: (B | C tag) => None\n"
      "    else None\n"
      "    end", {{8, 7}}},

    // With X as C ref and Y as C val, no case can tell the two apart.
    {"[X, Y](x: (X | Y)) =>\n"
      "    match x\n"
      "    | let y: Y => None\n"
      "    | let z: X => None\n"
      "    end", {{8, 7}, {9, 7}}},
    {"[X, Y: Any val](x: (X | Y)) =>\n"
      "    match x\n"
      "    | let y: Y => None\n"
      "    | let z: X => None\n"
      "    end", {{8, 7}, {9, 7}}},
    {"[X: Any val, Y: Any val](x: (X | Y)) =>\n"
      "    match x\n"
      "    | let y: Y => None\n"
      "    | let z: X => None\n"
      "    end", {}},

    // T can be C ref.
    {"[T](x: (C val | T)) =>\n"
      "    match x\n"
      "    | let c: C val => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[T: Any val](x: (C val | T)) =>\n"
      "    match x\n"
      "    | let c: C val => None\n"
      "    else None\n"
      "    end", {}},
    {"[T](x: (C val | T)) =>\n"
      "    match x\n"
      "    | let c: C tag => None\n"
      "    else None\n"
      "    end", {}},
    {"[T](x: (T | C val)): T ? =>\n"
      "    (consume x) as T", {{7, 20}}},
    {"[T: Any val](x: (T | C val)): T ? =>\n"
      "    (consume x) as T", {}},

    // T can be C val.
    {"[T](x: T): C tag ? =>\n"
      "    (consume x) as C iso", {{7, 20}}},
    {"[T: (C iso | D iso)](x: T): C tag ? =>\n"
      "    (consume x) as C iso", {}},

    // T can be C ref, and the Any val can hold a (C val, U32).
    {"[T](x: Any val): T ? =>\n"
      "    (x as (T, U32))._1", {{7, 13}}},
    {"[T: Any val](x: Any val): T ? =>\n"
      "    (x as (T, U32))._1", {}},

    // T can be S val.
    {"[T](x: T) =>\n"
      "    match x\n"
      "    | let s: S ref => None\n"
      "    else None\n"
      "    end", {{8, 7}}},
    {"[T](x: T) =>\n"
      "    match x\n"
      "    | let s: S tag => None\n"
      "    else None\n"
      "    end", {}},

    // With A as (C iso | C val) and B as C val, a C iso would be captured as a
    // C val.
    {"[A: (C iso | C val), B: (A | None)](x: A!) =>\n"
      "    match x\n"
      "    | let y: B! => None\n"
      "    end", {{8, 7}}},
    {"[A, B: (A | None)](x: box->A!) =>\n"
      "    match x\n"
      "    | let y: B! => None\n"
      "    end", {{8, 7}}},
    {"[A: C val, B: (A | None)](x: A!) =>\n"
      "    match x\n"
      "    | let y: B! => None\n"
      "    end", {}},
    {"[A: Any val, B: (A | None)](x: box->A!) =>\n"
      "    match x\n"
      "    | let y: B! => None\n"
      "    end", {}},

    // T can be (C iso, C iso), and one object can be both elements.
    {"[T](x: Any iso) =>\n"
      "    match consume x\n"
      "    | let y: T => None\n"
      "    end", {{8, 7}}},
    {"[T: #send](x: Any iso) =>\n"
      "    match consume x\n"
      "    | let y: T => None\n"
      "    end", {{8, 7}}},
    {"[T: #share](x: Any iso) =>\n"
      "    match consume x\n"
      "    | let y: T => None\n"
      "    end", {}},

    // T can be None ref for the capture, and None tag for the value pattern.
    {"[T](x: (T | None)) =>\n"
      "    match x\n"
      "    | let y: T => None\n"
      "    end", {{8, 7}}},
    {"[T: #share](x: (T | None)) =>\n"
      "    match x\n"
      "    | let y: T => None\n"
      "    end", {}},
    {"[T](x: (T | None)) =>\n"
      "    match x\n"
      "    | None => None\n"
      "    end", {{8, 7}}},
    {"[T](x: (T | None)) =>\n"
      "    match x\n"
      "    | let _: None tag => None\n"
      "    end", {}},

    // No T is an N.
    {"[T: Any #any](x: (T | N)) =>\n"
      "    match consume x\n"
      "    | N => None\n"
      "    | let y: T => None\n"
      "    end", {}}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class C\n"
      "class D\n"
      "struct S\n"
      "primitive \\nosupertype\\ N\n"
      "primitive P\n"
      "  fun f") + c.method + "\n"
      "type Pr[X] is (None, X)\n"
      "type Id[X: Any box] is X\n"
      "type CB is C box\n"
      "type CR is C ref\n"
      "type TB is (C box, Any box)\n"
      "type TR is (C ref, C box)\n"
      "class E[A]\n"
      "  fun eq(o: A): Bool => true";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.errors.empty())
    {
      TEST_COMPILE(src.c_str());
      continue;
    }

    std::vector<const char*> errs(c.errors.size(),
      "this capture violates capabilities");
    errs.push_back(NULL);
    DO(test_expected_errors(src.c_str(), "expr", errs.data()));

    for(size_t i = 0; i < c.errors.size(); i++)
      DO(check_error_at(i, c.errors[i].first, c.errors[i].second));
  }
}

TEST_F(MatchTypeTest, ErrorFrameNamesTupleThatTypeParameterCanBe)
{
  const char* src =
    "primitive P\n"
    "  fun f[T: Any #read](x: Any iso) =>\n"
    "    match consume x\n"
    "    | let y: T => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: T #read",
    "T #read ^ can be a tuple of two elements that each fit Any #read",
    "Any iso^ can't be matched against (Any #read, Any #read): two elements "
    "of a tuple held as Any iso^ can be the same object",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, ErrorFrameNamesOperandTypeParameterThatHoldsTuple)
{
  const char* src =
    "class P[A: Any iso, B: Any iso]\n"
    "  fun f(x: (A | B)) =>\n"
    "    match consume x\n"
    "    | let a: A => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: A iso",
    "A iso ^ can be a tuple of two elements that each fit Any iso^",
    "Any iso^ can't be matched against (Any iso^, Any iso^): two elements of a "
    "tuple held as Any iso^ can be the same object",
    "B iso ^ can be Any iso^",
    "matching (A iso ^ | B iso ^) with A iso ^ could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CanCoverTypeParameterWithAnotherViewOfIt)
{
  // Each type argument has the same runtime types however it is seen.
  static const typeparam_tuple_case_t cases[] =
  {
    {"[T: (C ref | D ref)]", "Any ref", "(this->T | T)"},
    {"[T: (C ref | D ref)]", "Any ref", "(T | this->T)"},
    {"[T: Any iso]", "Any iso", "(T | box->T)"},
    {"[T: Any iso]", "Any iso", "((T | U8) | box->T)"}
  };

  for(auto& c : cases)
  {
    for(bool is_as : {false, true})
    {
      std::string src = typeparam_tuple_program(c, is_as);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(MatchTypeTest, CantCoverTypeParameterThatCanBeOtherTuples)
{
  static const typeparam_tuple_case_t cases[] =
  {
    // T can be a tuple of three.
    {"[T: Any iso]", "Any iso", "(T | (Any tag, Any tag))"},

    // Two type parameters can have different type arguments.
    {"[S: Any iso, T: Any iso]", "Any iso", "(T | box->S)"},

    // The other view of T is unsafe too.
    {"[T: Any iso]", "Any iso", "(T | ref->T)"},

    // T can have an element that isn't an Any. Then no view of T matches.
    {"[T]", "Any iso", "(T | box->T)"},
    {"[T: #send]", "Any iso", "(T | box->T)"}
  };

  for(auto& c : cases)
  {
    for(bool is_as : {false, true})
    {
      std::string src = typeparam_tuple_program(c, is_as);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
    }
  }
}

TEST_F(MatchTypeTest, CanMatchUnionOfOneClassWithDifferentCaps)
{
  // Every String matches String ref, which the operand can match, so String
  // ref covers the String val member.
  const char* src =
    "primitive P\n"
    "  fun f(s: String ref) =>\n"
    "    match s\n"
    "    | let x: (String ref | String val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanCastToUnionOfOneClassWithDifferentCaps)
{
  const char* src =
    "primitive P\n"
    "  fun f(s: (String ref | U8)): (String ref | String val) ? =>\n"
    "    s as (String ref | String val)";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTraitMemberCoversClass)
{
  // Every C is a T1, and C ref can match T1 box.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun f(c: C ref) =>\n"
    "    match c\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenMemberCoversOverlap)
{
  // Not every Any ref is a Named, but every Foo is.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "class Foo\n"
    "  fun name(): String => \"foo\"\n"
    "primitive P\n"
    "  fun f(a: Any ref) =>\n"
    "    match a\n"
    "    | let x: (Foo val | Named ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTraitCoversClassMember)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (C val | T2 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionCoveringEachOperandMember)
{
  // T1 box covers T2 val for C ref, and U8 can't match T2 val. Neither member
  // covers T2 val for the whole operand union.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun f(c: (C ref | U8)) =>\n"
    "    match c\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchElementUnionCoveredInTuple)
{
  const char* src =
    "primitive P\n"
    "  fun f(t: (String ref, U8)) =>\n"
    "    match t\n"
    "    | (let a: (String ref | String val), let b: U8) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTupleMemberCoversTupleMember)
{
  // Two elements of a tuple held as iso can be the same object, so
  // (E iso, E iso) can't be taken out of Any iso, but every tuple that matches
  // it also matches (E val, E val), which can.
  const char* src =
    "class E\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | let t: ((E iso, E iso) | (E val, E val)) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchUnionWhenOtherMemberDoesNotCover)
{
  // Any box can match U8 box, but a String isn't a U8.
  const char* src =
    "primitive P\n"
    "  fun f(a: Any box) =>\n"
    "    match a\n"
    "    | let x: (String val | U8 box) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchUnionWhenOtherMemberIsDenied)
{
  // Each member covers the other, but String ref can match neither.
  const char* src =
    "primitive P\n"
    "  fun f(s: String ref) =>\n"
    "    match s\n"
    "    | let x: (String val | String iso) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchUnionWhenOtherMemberMissesARuntimeType)
{
  // A D is a T1 but not a T2, so T2 ref doesn't cover D val.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class D is T1\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (D val | T2 ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantTakeValOutOfCoveredUnionBinding)
{
  // x has type (Foo val | Named ref), so the inner match checks Named ref
  // against Foo val, though x holds a Foo ref.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "class Foo\n"
    "  fun name(): String => \"foo\"\n"
    "primitive P\n"
    "  fun f(s: Foo ref) =>\n"
    "    match s\n"
    "    | let x: (Foo val | Named ref) =>\n"
    "      match x\n"
    "      | let v: Foo val => None\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanMatchUnionWhoseMembersCoverEachOther)
{
  // For a String ref, String ref covers String val; for a String val, String
  // val covers String ref.
  const char* src =
    "primitive P\n"
    "  fun f(x: (String ref | String val)) =>\n"
    "    match x\n"
    "    | let y: (String ref | String val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenMembersCoverDifferentOperandMembers)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class D is T1\n"
    "primitive P\n"
    "  fun f(x: (C ref | D val)) =>\n"
    "    match x\n"
    "    | let y: (T1 val | T1 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverWithTypeParameter)
{
  // T can be Bar ref, which a Foo never matches, so T ref doesn't cover
  // Foo val, though Foo is a T1.
  const char* src =
    "trait T1\n"
    "class Foo is T1\n"
    "class Bar is T1\n"
    "primitive P\n"
    "  fun f[T: T1 ref](x: Foo ref) =>\n"
    "    match x\n"
    "    | let y: (Foo val | T ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverWithTypeParameterInTuple)
{
  const char* src =
    "trait T1\n"
    "class Foo is T1\n"
    "class Bar is T1\n"
    "primitive P\n"
    "  fun f[T: T1 ref](x: (Foo ref, U8)) =>\n"
    "    match x\n"
    "    | (let y: (Foo val | T ref), let n: U8) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanCoverTupleThatHasLeafAnyCantMatch)
{
  // A tuple held as Any box has an Any box in each element, never a NoSup, so
  // only (Foo ref, Any box) needs covering, and (Foo box, Any box) covers it.
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, NoSup) | NoSup)) ? =>\n"
    "    x as ((Foo box, Any box) | (Foo ref, NoSup))";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverTupleWithClass)
{
  // An Any box can be a (Foo ref, Any box) tuple, which isn't a Foo.
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, NoSup) | NoSup)) ? =>\n"
    "    x as (Foo box | (Foo ref, NoSup))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchElementUnionOutOfTypeParam)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any ref](a: A) =>\n"
    "    match a\n"
    "    | (let x: (Foo val | U8), let y: U8) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchElementUnionOutOfThisArrow)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(a: this->Any ref) =>\n"
    "    match a\n"
    "    | (let x: (Foo val | U8), let y: U8) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchTupleOfManyElementUnions)
{
  // The operand's tuple stands for 2^16 tuples without unions, far past the
  // budget. The first one is denied, and the check stops there.
  std::string elems = "(String ref | U8)";
  std::string vals = "String val";

  for(int i = 1; i < 16; i++)
  {
    elems += ", (String ref | U8)";
    vals += ", String val";
  }

  std::string src =
    "primitive P\n"
    "  fun f(t: (" + elems + ")) =>\n"
    "    match t\n"
    "    | let x: ((" + vals + ") | None) => None\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
}

TEST_F(MatchTypeTest, UnionCoverageSplitsTupleOperandInAtMost256Steps)
{
  // MAX_CHECK_STEPS is 256. For each tuple without unions that the
  // operand stands for, the first or the third member covers the second. The
  // elements are split in order, and a tuple is denied as a whole until its
  // last element is split. op256 stands for 256 such tuples, which are each
  // checked. In op257 one element is an alias, which counts as one more, and
  // the denial for the whole operand stands. The members of a union that isn't
  // in a tuple don't count: op_union has 256 tuples and one more.
  std::string operand;
  std::string extra;
  std::string covering;
  std::string covered;

  for(int i = 1; i < 8; i++)
  {
    operand += "(C ref | E ref), ";
    extra += "C ref, ";
    covering += "T1 box, ";
    covered += "T2 val, ";
  }

  std::string pattern = "(" + covering + "T1 box) | (" + covered +
    "T2 val) | (" + covering + "U8)";
  operand += "(C ref | U8)";
  extra += "E2 ref";
  std::string aliased = "CE" + operand.substr(strlen("(C ref | E ref)"));

  std::string src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is (T1 & T2)\n"
    "class E2 is (T1 & T2)\n"
    "type CE is (C ref | E ref)\n"
    "interface Test\n"
    "  fun z(\n"
    "    op256: (" + operand + "),\n"
    "    op257: (" + aliased + "),\n"
    "    op_union: ((" + operand + ") | (" + extra + ")),\n"
    "    pat: (" + pattern + "))";

  TEST_COMPILE(src.c_str());

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op256"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("op257"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op_union"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CanCoverWithRecursiveAliasTypeArgument)
{
  // The check must finish when a member's type argument is a recursive
  // alias.
  const char* src =
    "class Cons[A]\n"
    "type L is (None | Cons[L] ref)\n"
    "primitive P\n"
    "  fun f(a: L) =>\n"
    "    match a\n"
    "    | let x: (Cons[L] val | Cons[L] ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchRecursiveAliasTypeArgumentAgainstOther)
{
  const char* src =
    "class Cons[A]\n"
    "type L is (None | Cons[L] ref)\n"
    "primitive P\n"
    "  fun f(a: Cons[L] ref) =>\n"
    "    match a\n"
    "    | let x: Cons[None] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CantMatchTypeArgumentThroughUnusedAliasParameter)
{
  // A0[T] expands to T2 val, so the operand's type argument holds no
  // type parameter, and S, a Tr, can never be (T1 val & T2 val).
  const char* src =
    "class Bar[A]\n"
    "trait Tr\n"
    "trait T1\n"
    "trait T2\n"
    "type A0[X] is T2 val\n"
    "class G[T: Any val, S: Tr val]\n"
    "  fun f(a: Bar[(T1 val & A0[T])] ref) =>\n"
    "    match a\n"
    "    | let x: Bar[S] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CantMatchStructTypeArgumentThroughUnusedAliasParameter)
{
  const char* src =
    "struct Bar[A]\n"
    "type A0[X] is U8\n"
    "class G[T: Any val]\n"
    "  fun f(a: Bar[U16] ref) =>\n"
    "    match a\n"
    "    | let x: Bar[A0[T]] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CantMatchGenericRecursiveAliasTypeArgumentAgainstOther)
{
  // The expansion of L[T] repeats L[T] without end and never holds T.
  const char* src =
    "class Cons[A]\n"
    "type L[X] is (None | Cons[L[X]] ref)\n"
    "class G[T: Any val]\n"
    "  fun f(a: Cons[L[T]] ref) =>\n"
    "    match a\n"
    "    | let x: Cons[None] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CanCoverWithGenericRecursiveAliasTypeArgument)
{
  const char* src =
    "class Cons[A]\n"
    "type L[X] is (None | Cons[L[X]] ref)\n"
    "class G[T: Any val]\n"
    "  fun f(a: L[T]) =>\n"
    "    match a\n"
    "    | let x: (Cons[L[T]] val | Cons[L[T]] ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanCoverWithTypeParameterReachedThroughAliasCycle)
{
  // B1[T] expands to (Cons[A1[T]] ref | Box2[T] ref), which holds T, and
  // A1[T] refers back to B1[T]. T is only in type arguments, so it doesn't
  // change what the members match.
  const char* src =
    "class Cons[A]\n"
    "class Box2[A]\n"
    "type A1[X] is (None | Cons[B1[X]] ref)\n"
    "type B1[X] is (Cons[A1[X]] ref | Box2[X] ref)\n"
    "class G[T: Any val]\n"
    "  fun f(a: Any ref) =>\n"
    "    match a\n"
    "    | let x: (Cons[B1[T]] val | Cons[B1[T]] ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanCoverWithMutuallyRecursiveAliasTypeArgument)
{
  const char* src =
    "class Cons[A]\n"
    "type A1[X] is (None | Cons[B1[X]] ref)\n"
    "type B1[X] is (Cons[A1[X]] ref | U8)\n"
    "class G[T: Any val]\n"
    "  fun f(a: Any ref) =>\n"
    "    match a\n"
    "    | let x: (Cons[B1[T]] val | Cons[B1[T]] ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchTypeArgumentThroughAliasArrowOnTypeParameter)
{
  // A0[T] expands to T->T2 val, which is T2 val, so the operand's type
  // argument holds no type parameter.
  const char* src =
    "class Bar[A]\n"
    "trait Tr\n"
    "trait T1\n"
    "trait T2\n"
    "type A0[X] is X->T2 val\n"
    "class G[T: Con val, S: Tr val]\n"
    "  fun f(a: Bar[(T1 val & A0[T])] ref) =>\n"
    "    match a\n"
    "    | let x: Bar[S] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CantMatchTypeArgumentThroughAliasArrowUnderCap)
{
  // The val on A0[T] reaches the right side of the arrow, so A0[T] val
  // expands to T2 val.
  const char* src =
    "class Bar[A]\n"
    "trait Tr\n"
    "trait T1\n"
    "trait T2\n"
    "type A0[X] is X->T2 ref\n"
    "class G[T: Con box, S: Tr val]\n"
    "  fun f(a: Bar[(T1 val & A0[T] val)] ref) =>\n"
    "    match a\n"
    "    | let x: Bar[S] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CanMatchTupleMemberCoveredByAliasMember)
{
  // Every (C, C) that matches (C iso, C iso) also matches the alias's
  // (C val, C val) member.
  const char* src =
    "class Cons[A]\n"
    "class C\n"
    "type L is ((C val, C val) | Cons[L] val)\n"
    "primitive P\n"
    "  fun f(a: Any iso) =>\n"
    "    match consume a\n"
    "    | let x: ((C iso, C iso) | L) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantTakeIsoOutOfTupleMemberCoveredByAliasMember)
{
  const char* src =
    "class Cons[A]\n"
    "class C\n"
    "type L is ((C val, C val) | Cons[L] val)\n"
    "primitive P\n"
    "  fun f(a: Any iso) =>\n"
    "    match consume a\n"
    "    | let x: ((C iso, C iso) | L) =>\n"
    "      match consume x\n"
    "      | (let p: C iso, let q: C iso) => None\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, ExtractableThroughCoveringUnionMember)
{
  const char* src =
    "interface Test\n"
    "  fun z(s: String ref, covered: (String ref | String val),\n"
    "    uncovered: (String val | String iso))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("s"), type_of("covered"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("s"), type_of("covered"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("s"), type_of("uncovered"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("s"), type_of("uncovered"), NULL, &opt));
}

TEST_F(MatchTypeTest, ExtractableThroughCoverageForEachOperandMember)
{
  // T1 box covers T2 val for C ref, and U8 matches neither member.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "interface Test\n"
    "  fun z(each: (C ref | U8), pat: (T1 box | T2 val))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("each"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("each"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTraitMemberCoversTraitMember)
{
  // A T1 ref can be a C, which is a T2, and every T2 matches T2 ref.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (T2 val | T2 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTraitMemberCoversInterfaceMember)
{
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "trait T2\n"
    "primitive P\n"
    "  fun f(n: Named ref) =>\n"
    "    match n\n"
    "    | let x: (T2 val | T2 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchUnionWhenTraitMemberMissesARuntimeType)
{
  // A T2 that isn't a T3 matches T2 val and not T3 ref.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "class C is (T1 & T2 & T3)\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (T2 val | T3 ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanMatchAliasedUnionCoveringEachOperandMember)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "type AU is (C ref | U8)\n"
    "primitive P\n"
    "  fun a(c: AU) =>\n"
    "    match c\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end\n"
    "  fun b(c: (AU | String ref)) =>\n"
    "    match c\n"
    "    | let x: (T1 box | T2 val | String box) => None\n"
    "    end\n"
    "  fun d(t: (AU, U8)) =>\n"
    "    match t\n"
    "    | (let x: (T1 box | T2 val), let y: U8) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CoveringMemberExcusesTupleWithStruct)
{
  // The C box can't be taken out of the tag, but the value can go to the
  // Any tag in the pattern.
  const char* src =
    "struct S\n"
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any tag) =>\n"
    "    match x\n"
    "    | let t: ((S tag, C box) | Any tag) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantOmitTupleMemberCoveredOnlyByTupleMember)
{
  // Each tuple member covers the other, but only a member that isn't a tuple
  // lets the pairwise alias check skip a tuple member, so the check still
  // compares E val with E iso.
  const char* src =
    "class E\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let t: ((E val, E tag) | (E tag, E val)), let e: E iso) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanCoverTupleThatHasLeafAnyCantMatchInsideUnion)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, (NoSup | U8)) | NoSup)) ? =>\n"
    "    x as ((Foo box, Any box) | (Foo ref, (NoSup | U8)))";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanCoverTupleThatHasLeafAnyCantMatchInsideTuple)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, (Foo ref, NoSup)) | NoSup)) ? =>\n"
    "    x as ((Foo box, (Foo box, Any box)) | (Foo ref, (Foo ref, NoSup)))";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CoveredMemberIsLeftOutOfErrorFrames)
{
  // String ref covers String val, so only Array[U8] val is reported.
  const char* src =
    "primitive P\n"
    "  fun f(a: Any ref) =>\n"
    "    match a\n"
    "    | let x: (String ref | String val | Array[U8] val) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: (String ref | String val | Array[U8 val] val)",
    "matching Any ref with Array[U8 val] val^ could violate capabilities",
    "matching Any ref with (String ref^ | String val^ | Array[U8 val] val^) "
    "could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, ErrorFramesNameTheDeniedOperandMember)
{
  // T1 box covers T2 val for C ref, so only E ref is reported.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "primitive P\n"
    "  fun f(v: (C ref | E ref)) =>\n"
    "    match v\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: (T1 box | T2 val)",
    "matching E ref with T2 val^ could violate capabilities",
    "matching (C ref | E ref) with (T1 box^ | T2 val^) could violate "
    "capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CanMatchTupleMemberCoveredByTupleMemberOutOfTuple)
{
  // Every (T2, U8) matches (T2 ref, U8), which a (T1 ref, U8) can match.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "interface Test\n"
    "  fun z(t: (T1 ref, U8), pat: ((T2 val, U8) | (T2 ref, U8)))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CoversElementsOfTupleOutOfTuple)
{
  // Each T1 that is held as a T2 is an instance of both, so the first member
  // covers the second one for a T2, but not for an Any.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class Foo\n"
    "interface Test\n"
    "  fun z(first: (T2 ref, U8), second: (Any val, T2 ref),\n"
    "    any: (Any val, Any ref),\n"
    "    in_first: (((T1 box & T2 box), U8) | (T1 val, U8)),\n"
    "    in_second: ((Foo val, (T1 box & T2 box)) | (Foo ref, T1 val)))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("first"), type_of("in_first"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("second"), type_of("in_second"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any"), type_of("in_second"), NULL, &opt));
}

TEST_F(MatchTypeTest, CanCoverAliasedTupleThatHasLeafAnyCantMatch)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "type TA is (Foo ref, (NoSup | U8))\n"
    "primitive P\n"
    "  fun f(x: (Any box | TA | NoSup)) ? =>\n"
    "    x as ((Foo box, Any box) | TA)";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverAliasedTupleWithClass)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "type TA is (Foo ref, (NoSup | U8))\n"
    "primitive P\n"
    "  fun f(x: (Any box | TA | NoSup)) ? =>\n"
    "    x as (Foo box | TA)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanCoverAliasedUnionThatHasLeafAnyCantMatch)
{
  // A tuple held as Any box never holds a NoSup, so the values of L that need
  // covering are (C ref, Any box) and Cons[L] ref, and M's (C box, Any box)
  // and Cons[L] box cover them.
  const char* src =
    "class C\n"
    "class Cons[A]\n"
    "class \\nosupertype\\ NoSup\n"
    "type L is ((C ref, NoSup) | Cons[L] ref)\n"
    "type M is ((C box, Any box) | Cons[L] box)\n"
    "primitive P\n"
    "  fun f(a: Any box) =>\n"
    "    match a\n"
    "    | let x: (L | M) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CoverageSplitsTupleOperandThroughAliasAndNestedTuple)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "type AU is (C ref | U8)\n"
    "type AE is (C ref | E ref)\n"
    "interface Test\n"
    "  fun z(\n"
    "    aliased: (AU, U8),\n"
    "    denied: (AE, U8),\n"
    "    pat: ((T1 box, U8) | (T2 val, U8)),\n"
    "    nested: (((C ref | U8), U8), U8),\n"
    "    nested_pat: (((T1 box, U8), U8) | ((T2 val, U8), U8)))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("aliased"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("denied"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("nested"), type_of("nested_pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CoverageSplitsTupleOperandWithTypeParameterElement)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "interface Test\n"
    "  fun z[T: (C ref | U8), S: (C ref | E ref)](\n"
    "    param: (T, U8),\n"
    "    view: (this->T, U8),\n"
    "    nested: ((T, U8), U8),\n"
    "    denied: (S, U8),\n"
    "    denied_view: (this->S, U8),\n"
    "    pat: ((T1 box, U8) | (T2 val, U8)),\n"
    "    nested_pat: (((T1 box, U8), U8) | ((T2 val, U8), U8)))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("param"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("view"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("nested"), type_of("nested_pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("denied"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("denied_view"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CanMatchTupleWithTypeParametersThatStandForManyTuples)
{
  // With T bound to (U8 | U16), the tuple stands for 2^8 tuples, and with the
  // other members the operand has more alternatives than the check splits. The
  // tuple matches as a whole, so it isn't split.
  const char* src =
    "class G[T: Any val]\n"
    "  fun f(x: (String ref | String val | None |\n"
    "    (U8, T, T, T, T, T, T, T, T))) =>\n"
    "    match x\n"
    "    | let y: (String ref | String val |\n"
    "      (U8, Any val, Any val, Any val, Any val, Any val, Any val,\n"
    "        Any val, Any val)) => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[(U8 | U16)].f(None)";

  DO(test_compile(src, "ir"));
}

TEST_F(MatchTypeTest, CantCoverTupleWithTupleThatMissesLeafAnyCanHold)
{
  // The check reads (Foo ref, NoSup val) as (Foo ref, Any box), since a tuple
  // held as Any box never holds a NoSup. Such a tuple can be a (Foo ref, U8),
  // which matches (Foo ref, Any box) and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: Any box) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleWithTupleThatMissesLeafAnyInUnionCanHold)
{
  // The NoSup member of the operand doesn't change what its Any box member
  // can hold.
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | NoSup)) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CoverageUnfoldsTupleElementAliasOnce)
{
  // The operand stands for 3^5 = 243 tuples. Each element alias is unfolded
  // once, so the unfolds and the alternatives together stay within the
  // budget.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is (T1 & T2)\n"
    "class F is (T1 & T2)\n"
    "type U3 is (C ref | E ref | F ref)\n"
    "primitive P\n"
    "  fun f(t: ((U3, U3, U3, U3, U3) | None)) =>\n"
    "    match t\n"
    "    | let x: ((T1 box, T1 box, T1 box, T1 box, T1 box) |\n"
    "      (T2 val, T2 val, T2 val, T2 val, T2 val) | None) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverTupleThroughOperandThatMayBeAnyTypeParameter)
{
  // T may be bound to Any box. A tuple held as Any box can be a
  // (Foo ref, U8), which matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "class G[T: Any box]\n"
    "  fun f(x: T) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleThroughOperandThatMayBeAnyArrowOnTypeParameter)
{
  // this->T may be Any box once T is bound. A tuple held as Any box can be a
  // (Foo ref, U8), which matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "class G[T: Any box]\n"
    "  fun f(x: this->T) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleThroughOperandThatMayBeAnyIntersectionWithTypeParameter)
{
  // X may be Any box once T is bound. A tuple held as Any box
  // can be a (Foo ref, U8), which matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "class G[T: Any box, X: (Any box & T)]\n"
    "  fun f(x: X) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleThroughOperandThatMayBeAnyAlias)
{
  // AA is (Any box | NoSup), which holds Any box. A tuple held as Any box
  // can be a (Foo ref, U8), which matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "type AA is (Any box | NoSup)\n"
    "primitive G\n"
    "  fun f(x: AA) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, SplitSkipsAlternativeWithStruct)
{
  // The C ref alternative is accepted. In the tuple alternative, no Any tag is
  // an S, so it doesn't match.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "struct S\n"
    "primitive P\n"
    "  fun f(x: (C ref | (Any tag, C tag))) =>\n"
    "    match x\n"
    "    | let y: (T2 val | T1 box | (S tag, C tag)) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TupleSplitSkipsAlternativeWithStruct)
{
  // The (C ref, U8) alternative is accepted. In the other one, no Any tag is an
  // S, so it doesn't match.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "struct S\n"
    "interface Test\n"
    "  fun z(\n"
    "    op: ((C ref | (Any tag, C tag)), U8),\n"
    "    pat: ((T2 val, U8) | (T1 box, U8) | ((S tag, C tag), U8)))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, SplitStopsAtDeniedAlternativeBeforeAcceptedOne)
{
  // E ref is denied and comes before C ref, which is accepted.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "primitive P\n"
    "  fun f(v: (E ref | C ref)) =>\n"
    "    match v\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end\n"
    "  fun g(v: ((E ref | C ref), U8)) =>\n"
    "    match v\n"
    "    | (let x: (T1 box | T2 val), let n: U8) => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CanCoverWithTypeParameterThatIsTheOperand)
{
  // Every value of T matches T, whatever T is bound to.
  const char* src =
    "trait T1\n"
    "class Foo is T1\n"
    "primitive P\n"
    "  fun f[T: T1 ref](x: T) =>\n"
    "    match x\n"
    "    | let y: (Foo val | T) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantOmitNonTupleMemberFromAliasCheck)
{
  // E iso and E box both come out of the same Any iso, and the pairwise alias
  // check leaves out only tuple members.
  const char* src =
    "class E\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let t: (E iso | Any box), let e: E box) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantOmitTupleElementFromAliasCheck)
{
  // The inner tuple is an element, not a union member, so Any tag beside it
  // doesn't excuse it, and C iso and C box both come out of the same Any iso.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (((let p: C iso, let q: C tag), let r: Any tag), let b: C box) =>\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverWithThisViewpoint)
{
  // In a val receiver, this->Foo ref is Foo val, and a Foo ref can't be
  // matched as a Foo val, so this->Foo ref doesn't cover Foo val.
  const char* src =
    "class Foo\n"
    "class Holder\n"
    "  fun box u(x: Foo ref) =>\n"
    "    match x\n"
    "    | let y: (this->Foo ref | Foo val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleThroughTupleOperandThatHoldsAny)
{
  // The (Any box, U8) alternative holds Any box, which can hold a
  // (Foo ref, U8). That matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: ((Any box, U8) | None)) =>\n"
    "    match x\n"
    "    | let y: (((Foo box, (NoSup ref | Bar box)), U8) |\n"
    "      ((Foo ref, NoSup val), U8) | None) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanCoverAliasedUnionMember)
{
  // Every C and every D is a T2, so T2 ref covers both members of CD.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class D is (T1 & T2)\n"
    "type CD is (C val | D val)\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (CD | T2 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanCoverTypeParameterMemberOutOfAny)
{
  // T can be bound to an alias of (Foo ref | NoSup). FN covers the Foo ref, and
  // an Any val never holds a NoSup.
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "type FN is (Foo val | NoSup)\n"
    "primitive P\n"
    "  fun f[T: (Foo ref | NoSup)](x: Any val) =>\n"
    "    match x\n"
    "    | let a: (T | FN) => None\n"
    "    end\n"
    "type FR is (Foo ref | NoSup)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[FR](U8(1))\n"
    "    P.f[(Foo ref | NoSup)](U8(1))";

  DO(test_compile(src, "ir"));
}

TEST_F(MatchTypeTest, CantCoverWithinTypeParameterConstraint)
{
  // T can be bound to String val, which a String ref can't match as. The
  // members of T's constraint are the types T can be bound to, so String ref
  // doesn't cover String val.
  const char* src =
    "primitive F[T: (String ref | String val)]\n"
    "  fun f(s: String ref) =>\n"
    "    match s\n"
    "    | let y: T => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverWithinViewpointOnTypeParameterConstraint)
{
  const char* src =
    "class H\n"
    "  fun f[T: (String ref | String val)](s: String ref) =>\n"
    "    match s\n"
    "    | let y: box->T => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

// A capture of `pattern`, or an `as` to it, of a value of type `operand` in a
// method P.f with the type parameters `params`. `call`, if it isn't NULL, is a
// call of P.f in Main.
typedef struct coverage_case_t
{
  const char* params;
  const char* operand;
  const char* pattern;
  bool is_as;
  const char* call;
} coverage_case_t;

static std::string coverage_program(const coverage_case_t& c)
{
  std::string src =
    "trait T1\n"
    "trait T2\n"
    "trait T3[A]\n"
    "class C is (T1 & T2)\n"
    "class E is (T1 & T2)\n"
    "class C3[A] is (T1 & T3[A])\n"
    "class K[A] is (T1 & T2)\n"
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "type FN is (Foo val | NoSup)\n"
    "type AN is (NoSup | U8)\n"
    "type CU is (C ref | U8)\n"
    "type OrU16[X] is (X | U16)\n"
    "type CI is (C iso | U8)\n"
    "type CIE is (C iso^ | U8)\n"
    "type FI is (Foo iso | Bar iso)\n"
    "type FT is (Foo ref, NoSup)\n"
    "type AU is (Any val | U8)\n"
    "type NR is (NoSup ref | U8)\n"
    "type NB is (NoSup box | U8 box)\n"
    "type NT is (NoSup tag | U8 box)\n"
    "type BB is (Bar box | U8 box)\n"
    "type BT is (Bar tag | U8 box)\n"
    "class DA is T1\n"
    "class DB is T2\n"
    "type XA is (DA val | T2 ref)\n"
    "type XB is (DB val | T1 ref)\n"
    "type TT is (T1 box | T2 val)\n"
    "primitive EqP\n"
    "  fun eq(o: (T1 box | T2 iso)): Bool => true\n";

  if(c.call != NULL)
  {
    std::string call = c.call;
    src +=
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    " + (c.is_as ? "try " + call + "? end" : call) + "\n";
  }

  src +=
    "primitive P\n"
    "  fun f";
  src += c.params;
  src += "(x: ";
  src += c.operand;

  if(c.is_as)
    return src + ") ? =>\n    x as " + c.pattern;

  return src + ") =>\n    match x\n    | let y: " + c.pattern +
    " => None\n    end";
}

TEST_F(MatchTypeTest, CanCoverUnionMembers)
{
  // A row with a call is compiled through code generation, which checks the
  // match again with the type arguments.
  const coverage_case_t cases[] = {
    // The operand holds a type parameter.
    {"[T: Any val]", "(C ref | T)", "(T2 val | T1 box)", false,
      "P.f[(U8 | U16)](C)"},
    {"[T: Any val]", "(C ref | T)", "(T1 box | T2 val)", true,
      "P.f[(C val, U8)](C)"},
    {"[A]", "(K[A] ref | U8)", "(T1 box | T2 val)", false, "P.f[U8](U8(1))"},
    {"[A]", "(K[A] ref | U8)", "(T2 val | T1 box)", true, "P.f[C](U8(1))"},
    {"[T: Any #read]", "(C ref | T)", "(T1 box | T2 val | T)", false,
      "P.f[Foo val](C)"},
    {"[T: #read]", "(C ref | T)", "(T1 box | T2 val | T)", false,
      "P.f[NoSup val](C)"},
    // No member matches a tuple.
    {"[T]", "(C ref | (T, U8))", "(T1 box | T2 val)", false,
      "P.f[Foo val](C)"},
    {"[T: Any #any]", "(C ref | (T, U8))", "(T1 box | T2 val)", false,
      "P.f[Foo val](C)"},

    // The bound of U is another type parameter.
    {"[T: (C ref | U8), U: T]", "(U | None)", "(T1 box | T2 val)", false,
      "P.f[C ref, C ref](C)"},

    // Seen through a box, a Foo val is still a Foo val, which A takes. No C is
    // a Foo.
    {"[A: Foo val, B: (C iso | A)]", "box->A", "B", false,
      "P.f[Foo val, Foo val](recover val Foo end)"},
    // Seen through a box, a T1 ref is a T1 box, and C box covers U for it.
    {"[T: T1 ref, U: C iso]", "box->T", "(C box | U)", false,
      "P.f[C ref, C iso](C)"},

    // The bound is an intersection that holds a union.
    {"[T: ((C ref | U8) & Any #read)]", "T", "(T1 box | T2 val)", false,
      "P.f[C ref](C)"},
    {"[T: ((C ref | U8) & Any #read)]", "T", "(T1 box | T2 iso)", false,
      "P.f[(C ref | U8)](C)"},
    {"[T: (Any #alias & (C #read | U8))]", "box->T", "(T1 box | T2 iso)", false,
      "P.f[C val](C)"},
    {"[T: ((C ref | U8) & Any #read), U: T]", "U", "(T1 box | T2 iso)", false,
      "P.f[C ref, C ref](C)"},
    {"[S: (C ref | U8), T: ((S | E ref) & Any #read)]", "T",
      "(T1 box | T2 iso)", false, "P.f[C ref, C ref](C)"},
    {"[A: ((Foo val | Bar val) & Any #read), B: (C iso | A)]", "A", "B", false,
      "P.f[Foo val, Foo val](recover val Foo end)"},
    {"[T: ((Foo ref | Bar ref) & Any #read)]", "Any val",
      "((Foo val, (Foo val | Bar val)) | (Foo ref, box->T))", true,
      "P.f[Foo ref](U8(1))"},
    {"[T: ((Foo ref | Bar ref) & #any)]", "Any val",
      "((Foo val, (Foo val | Bar val)) | (Foo ref, T))", true, NULL},

    // Each alias is denied as a whole, and each holds the type that covers a
    // type of the other.
    {"", "Any ref", "(XA | XB)", true, NULL},
    {"", "Any ref", "(XA | XB)", false, NULL},

    // The second elements are the same types with different capabilities.
    {"", "Any box", "((Foo box, BB) | (Foo ref, BT))", true, NULL},
    {"[T: Foo ref]", "Any box", "((Foo box, BB) | (T, this->BT))", true, NULL},

    // T1 box covers T2 val for a C ref. A T is a T as a whole, but a Foo ref
    // isn't always a T.
    {"[T: (Foo ref | Foo val)]", "(T | C ref)", "(T | T1 box | T2 val)", false,
      "P.f[Foo val](C)"},

    // Each Foo ref is an S, for each type that S can be.
    {"[S: Foo box]", "Any val", "(S | OrU16[Foo ref])", false,
      "P.f[Foo box](Foo)"},
    {"[S: Foo box]", "Any val", "(S | OrU16[Foo ref])", true,
      "P.f[Foo box](Foo)"},
    {"[S: Foo tag]", "Any val", "(S | OrU16[Foo ref])", false, NULL},

    // No member covers another for each type in the bound of T, so those types
    // are checked one by one.
    {"[T: (C ref | U8)]", "T", "(T1 box | T2 val)", false, "P.f[C ref](C)"},
    {"[T: (C ref | U8)]", "(T | None)", "(T1 box | T2 val)", false,
      "P.f[(C ref | U8)](C)"},
    {"[S: (C ref | U8), T: (S | Foo ref)]", "T", "(T1 box | T2 val)", false,
      "P.f[C ref, C ref](C)"},
    {"[S: (C ref | U8), T: (S | Foo ref)]", "(T | None)", "(T1 box | T2 val)",
      false, "P.f[C ref, Foo ref](Foo)"},
    {"[T: CU]", "(T | None)", "(T1 box | T2 val)", true, "P.f[C ref](C)"},

    // A tuple element is an alias, and the operand is an empty interface.
    {"", "Any val", "((Foo box, Any box) | (Foo ref, AN))", true, NULL},
    {"", "Any val", "((Foo ref, AN) | (Foo box, Any box))", true,
      "P.f(U8(1))"},
    {"", "Any val", "((Foo val, Any val) | (Foo ref, (AN, AN, U8)))", true,
      NULL},
    {"", "Any val", "((U8, (Foo val, Any val)) | (U8, FT))", true,
      "P.f(U8(1))"},
    {"", "Any val",
      "((U8, ((Foo val, Any val) | U16)) | (U8, (FT | U16)))", true, NULL},

    // The covered member is a type parameter.
    {"[T: Foo ref]", "Any val", "(T | Foo val)", false, "P.f[Foo ref](U8(1))"},
    {"[T: Foo ref]", "Any val", "(Foo val | T)", true, NULL},
    {"[T: (Foo ref | Bar box)]", "Any val", "(T | Foo val)", false,
      "P.f[(Foo ref | Bar box)](U8(1))"},
    {"[T: (Foo ref | NoSup), U: T]", "Any val", "(U | FN)", false,
      "P.f[(Foo ref | NoSup), Foo ref](U8(1))"},
    {"[T: (Foo ref | Bar ref)]", "Any val",
      "((Foo val, (Foo val | Bar val)) | (Foo ref, T))", true,
      "P.f[Bar ref](U8(1))"},
    {"[T: ((C val | E val) & #share)]", "T1 ref", "(T | T2 ref)", false,
      "P.f[C val](C)"},

    // The operand is or holds a type parameter that isn't related to the
    // covered one.
    {"[A: Any val, T: (Foo ref | Bar ref)]", "A", "(T | Foo val | Bar val)",
      false, "P.f[Foo val, Foo ref](recover val Foo end)"},
    {"[A: Any val, T: (Foo ref | Bar ref)]", "A", "(T | Foo val | Bar val)",
      true, "P.f[(U8, U8), (Foo ref | Bar ref)]((1, 1))"},
    {"[A: Any val, T: (Foo ref | Bar ref)]", "(A | None)",
      "(Foo val | T | Bar val)", true, "P.f[Foo val, Bar ref](None)"},
    {"[A: Any val, T: (Foo ref | Bar ref), U: T]", "A",
      "(U | Foo val | Bar val)", false, "P.f[U8, Foo ref, Foo ref](1)"},
    {"[A: Any val, T: (Foo ref | Bar ref)]", "A",
      "(OrU16[T] | Foo val | Bar val)", false, "P.f[U8, Foo ref](1)"},
    {"[A: Any val, T: ((Foo ref | Bar ref) & Any #read)]", "A",
      "(T | Foo val | Bar val)", false, "P.f[U8, Foo ref](1)"},
    {"[A: Any val, T: (Foo iso | Bar iso)]", "A", "(T | Foo val | Bar val)",
      false, "P.f[Foo val, Foo iso](recover val Foo end)"},
    {"[A: Any val, T: (Foo ref | Bar ref)]", "(A, U8)",
      "((T | Foo val | Bar val), U8)", true, "P.f[U8, Foo ref]((1, 1))"},

    // The bound of the covered type parameter names one that the operand holds.
    // That one is a val, so each part of it can be captured.
    {"[A: Any val, B: (A | Foo ref)]", "A", "(B | Foo val)", false,
      "P.f[Foo val, Foo ref](recover val Foo end)"},
    {"[A: Any val, B: (A | Foo ref)]", "(A | None)", "(Foo val | B)", true,
      "P.f[U8, Foo ref](1)"},
    {"[A: Any val, X: Foo val, T: (X | Foo ref | Bar ref)]", "(A | X)",
      "(T | Foo val | Bar val)", false, "P.f[U8, Foo val, Foo ref](1)"},

    // A can be any type, but it is only in the type arguments of a class.
    {"[A, S: Any val, T: (K[A] ref | Bar ref)]", "(K[A] val | S)",
      "(T | K[A] val | Bar val)", false, "P.f[U8, U8, K[U8] ref](1)"},

    // The covering member has a type parameter in its type arguments.
    {"[A]", "T1 ref", "(C3[A] val | T3[A] ref)", false, "P.f[U8](C)"},
    {"[A]", "T1 ref", "(T3[A] ref | C3[A] val)", true, "P.f[U8](C)"},

    // The covered member needs an ephemeral operand.
    {"", "T1 val", "(Any val | T1 iso)", false, NULL},
    {"", "(C ref | U8)", "(T1 box | T2 iso)", false, "P.f(C)"},
    {"", "(C ref | U8)", "(T2 iso | T1 box)", false, NULL},
    {"", "(C box | U8)", "(T1 box | T2 trn)", false, NULL},
    {"", "CU", "(T1 box | T2 iso)", false, NULL},
    {"", "(C ref | U8)", "(T1 box | T2 iso^)", true, NULL},

    // A tuple held as Any val.
    {"", "Any val", "((Foo val, U8) | (Foo iso, U8) | None)", false,
      "P.f(U8(1))"},
    {"", "Any val", "(((Foo val | Foo iso), U8) | None)", false, "P.f(U8(1))"},

    // Another member covers T1 iso for each class in the tuple.
    {"", "((C ref | E ref), U8)",
      "((T1 iso, U8) | (C box, U8) | (E box, U8))", false, "P.f((C, 1))"},
    {"", "((C ref | E ref), U8)",
      "((T1 trn, U8) | (C box, U8) | (E box, U8))", false, NULL},
    {"", "(((C ref | E ref), U8), U16)",
      "(((T1 iso, U8), U16) | ((C box, U8), U16) | ((E box, U8), U16))", false,
      NULL},
    {"[T: Foo ref]", "T", "(Foo box | Foo iso)", false, "P.f[Foo ref](Foo)"},

    // The member that needs an ephemeral operand is written out, in an alias,
    // or in the bound of a type parameter.
    {"", "T1 ref", "(C iso | U8 | T2 ref)", false, NULL},
    {"", "T1 ref", "(CI | T2 ref)", false, "P.f(C)"},
    {"", "T1 ref", "(T2 ref | CI)", false, NULL},
    {"", "T1 ref", "(CIE | T2 ref)", true, "P.f(C)"},
    {"", "Any val", "(Foo val | Bar val | FI)", false, "P.f(U8(1))"},
    {"[T: (C iso | U8)]", "T1 ref", "(T | T2 ref)", false, "P.f[C iso](C)"},
    {"[T: Foo iso]", "Any val", "(T | Foo val)", false, "P.f[Foo iso](U8(1))"},
    {"[T: Foo #send]", "Any val", "(T | Foo val)", false,
      "P.f[Foo iso](U8(1))"},

    // The operand is a type parameter, and another member covers the one that
    // needs an ephemeral operand only for the types in its bound.
    {"[T: (C ref | U8)]", "T", "(T1 box | T2 iso)", false, "P.f[C ref](C)"},
    {"[T: (C ref | U8)]", "T", "(T2 iso^ | T1 box)", true,
      "P.f[(C ref | U8)](C)"},
    {"[S: (C ref | U8), T: S]", "T", "(T1 box | T2 iso)", false,
      "P.f[C ref, C ref](C)"},
    {"[A: T1 ref, B: C iso]", "A", "(C box | B)", false,
      "P.f[E ref, C iso](E)"},

    // The bound of B is split. An A never matches C iso.
    {"[A: Foo val, B: (C iso | A)]", "A", "B", false,
      "P.f[Foo val, Foo val](recover val Foo end)"},
    {"[A: Foo #read, B: (A | C iso)]", "A", "B", false,
      "P.f[Foo ref, C iso](Foo)"},

    // T can be a Foo ref or a Bar ref, and another member covers each one.
    {"[T: (Foo ref | Bar ref)]", "Any val", "(T | Foo val | Bar val)", false,
      "P.f[Foo ref](U8(1))"},

    // One tuple covers the other element by element.
    {"[T: Foo ref]", "Any val", "((Foo val, Any val) | (Foo ref, box->T))",
      false, "P.f[Foo ref](U8(1))"},
    {"[T: (Foo ref | Bar ref)]", "Any val",
      "((Foo val, (Foo val | Bar val)) | (Foo ref, box->T))", false,
      "P.f[Bar ref](U8(1))"},
    {"[T: Any #read]", "Any val", "((T, box->T) | (Any val, val->T))", false,
      "P.f[(Foo ref | Bar val)](U8(1))"},
    {"[T: Any #read]", "Any val",
      "((U8, (T, Foo ref)) | (U8, (val->T, (Any val | U8))))", true,
      "P.f[Foo ref](U8(1))"},
    {"[T: Foo ref]", "Any val", "((Foo ref, T) | (Foo val, OrU16[val->T]))",
      false, "P.f[Foo ref](U8(1))"},

    // T can be a tuple that holds an empty interface, such as
    // (Any val, Bar val).
    {"[T: (Any val | U8)]", "T", "((Foo val, Any val) | (Foo ref, Bar box))",
      true,
      "P.f[(Any val, Bar val)]((U8(1), recover Bar end))"},
    {"[T: Any val]", "(T | None)",
      "((Foo val, Any val) | (Foo ref, Bar box))", true,
      "P.f[(Any val, Bar val)](None)"},
    {"[T: AU]", "(T | None)", "((Foo val, Any val) | (Foo ref, Bar box))",
      true, NULL},
    {"[T: AU, U: T]", "(U | None)",
      "((Foo val, Any val) | (Foo ref, Bar box))", true, NULL},
    {"[T: (AU | Foo ref)]", "(T | None)",
      "((Foo val, Any val) | (Foo ref, Bar box))", true,
      "P.f[Foo ref](None)"},
    {"[T: Any val, U: (T | U8)]", "(U | None)",
      "((Foo val, Any val) | (Foo ref, Bar box))", true, NULL},

    // Each T1 that is held as a T2 is an instance of both.
    {"", "T2 ref", "((T1 box & T2 box) | T1 val)", false, "P.f(C)"},
    {"", "(T2 ref | None)", "(None | T1 val | (T1 box & T2 box))", true,
      "P.f(C)"},
    {"", "(T2 ref & T3[U8] ref)", "((T1 box & T2 box & T3[U8] box) | T1 val)",
      false, NULL}
  };

  for(const coverage_case_t& c : cases)
  {
    std::string src = coverage_program(c);
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), (c.call != NULL) ? "ir" : "expr"));
  }
}

TEST_F(MatchTypeTest, TupleFitsEachMemberOfIntersectionConstraint)
{
  // A T that is a tuple fits both halves, so its elements have only the
  // capabilities that both halves allow. Two elements of a tuple held as an
  // Any iso can be the same object, which can't be both a ref and a val, or
  // twice an iso.
  struct
  {
    bool compiles;
    const char* first;
    const char* second;
  } cases[] = {
    {true, "#read", "#send"},
    {true, "#read", "iso"},
    {true, "#alias", "#send"},
    {true, "#alias", "#share"},
    {true, "ref", "#any"},
    {false, "#read", "#any"},
    {false, "#read", "#alias"},
    {false, "#send", "iso"},
    {false, "#any", "trn"}
  };

  for(const auto& c : cases)
  {
    for(bool swapped : {false, true})
    {
      std::string first = "(Any " + std::string(c.first) + " | C iso)";
      std::string second = "(Any " + std::string(c.second) + " | C ref)";
      std::string src =
        "class C\n"
        "primitive P\n"
        "  fun f[T: (" + (swapped ? second : first) + " & " +
        (swapped ? first : second) + ")](x: Any iso) =>\n"
        "    match consume x\n"
        "    | let y: T => None\n"
        "    end";
      SCOPED_TRACE(src);

      if(c.compiles)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
        errors_free(opt.check.errors);
        opt.check.errors = errors_alloc();
      }
    }
  }
}

TEST_F(MatchTypeTest, TupleFitsEachMemberOfNestedIntersectionConstraint)
{
  // As in TupleFitsEachMemberOfIntersectionConstraint. A half can allow more
  // than one empty interface, name another type parameter, or have no type.
  struct
  {
    bool compiles;
    const char* params;
  } cases[] = {
    {true, "T: ((Any val | Any ref) & (Any #any | C ref))"},
    {false, "T: ((Any val | Any trn) & (Any #any | C ref))"},
    {false, "T: ((Any trn | Any val) & (C ref | Any #any))"},
    {true, "S: (Any #send | C ref), T: ((Any #read | C iso) & S)"},
    {false, "S: (Any #alias | C ref), T: ((Any #read | C iso) & S)"},
    {true, "T: ((Any #read | C iso) & (Any #send | C ref) & #any)"},
    {false, "T: ((Any #read | C iso) & (Any #any | C ref) & #any)"},
    {false, "T: (Any #read & #any)"},
    {false, "S, T: (Any iso & S)"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class C\n"
      "primitive P\n"
      "  fun f[" + std::string(c.params) + "](x: Any iso) =>\n"
      "    match consume x\n"
      "    | let y: T => None\n"
      "    end";
    SCOPED_TRACE(src);

    if(c.compiles)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
      errors_free(opt.check.errors);
      opt.check.errors = errors_alloc();
    }
  }
}

TEST_F(MatchTypeTest, AliasOfUnionGivesTheResultOfItsMembers)
{
  // Each alias is denied as a whole. C ref covers the other C, and D ref the
  // other D, whether they are in the alias or outside it. Without a D ref,
  // nothing covers the other D.
  struct
  {
    bool compiles;
    const char* patterns[2];
  } cases[] = {
    {true, {"(A1 | D ref)", "(C val | C ref | D val | D ref)"}},
    {true, {"(C val | A2 | D ref)", "(C val | C ref | D val | D ref)"}},
    {true, {"(A3 | D ref)", "(C iso | C ref | D iso | D ref)"}},
    {true, {"(C iso | A4 | D ref)", "(C iso | C ref | D iso | D ref)"}},
    {false, {"(A2 | U8)", "(C ref | D val | U8)"}},
    {false, {"(A4 | U8)", "(C ref | D iso | U8)"}}
  };

  for(int i = 0; i < 12; i++)
  {
    const auto& c = cases[i / 2];
    bool is_as = (i % 2) == 1;

    for(const char* pattern : c.patterns)
    {
      std::string src =
        "trait T1\n"
        "class C is T1\n"
        "class D is T1\n"
        "type A1 is (C val | C ref | D val)\n"
        "type A2 is (C ref | D val)\n"
        "type A3 is (C iso | C ref | D iso)\n"
        "type A4 is (C ref | D iso)\n"
        "primitive P\n"
        "  fun f(x: T1 ref)";
      src += is_as ? " ? =>\n    x as " + std::string(pattern) :
        " =>\n    match x\n    | let y: " + std::string(pattern) +
        " => None\n    end";
      SCOPED_TRACE(src);

      if(c.compiles)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
        errors_free(opt.check.errors);
        opt.check.errors = errors_alloc();
      }
    }
  }
}

TEST_F(MatchTypeTest, CanCoverTupleOfManyTypeParametersWithUnionBounds)
{
  // The check opens T once for each element. If it opened T again for each
  // member of the union in the first tuple, it would stop at its limit.
  std::string covering;
  std::string covered;

  for(int i = 0; i < 100; i++)
  {
    covering += ", (Foo val | Bar val | C val)";
    covered += ", box->T";
  }

  std::string tuples = "((Foo val" + covering + ") | (Foo ref" + covered + "))";
  const coverage_case_t c = {"[T: (Foo ref | Bar ref | C ref)]", "Any val",
    tuples.c_str(), true, NULL};
  TEST_COMPILE(coverage_program(c).c_str());
}

TEST_F(MatchTypeTest, EachCoveringMemberHasItsOwnLimitOfTheCoverageCheck)
{
  // The check of the first tuple uses most of its limit before it gets to the
  // element that doesn't fit. The second tuple covers the third one.
  std::string covering;
  std::string covered;

  for(int i = 0; i < 100; i++)
  {
    covering += ", OrU16[val->T]";
    covered += ", OrU16[T]";
  }

  std::string tuples = "(((Foo val | Bar val)" + covering + ", Bar val) | " +
    "(Foo val" + covering + ", Any val) | (Foo ref" + covered + ", Any val))";
  const coverage_case_t c =
    {"[T: Foo ref]", "Any val", tuples.c_str(), true, NULL};
  TEST_COMPILE(coverage_program(c).c_str());
}

TEST_F(MatchTypeTest, ViewpointOnTypeParamWithUnionInIntersectionConstraint)
{
  // Seen through a box, a T2 val stays a val and a D ref is a D box. The two
  // have different capabilities, so neither can stand for the whole constraint.
  const char* types =
    "trait T1\n"
    "trait T2\n"
    "class C is T2\n"
    "class D is T1\n";

  const char* errors[] = {
    // An A can be a T2 val, which isn't captured as a T2 ref.
    "class Box1[A: ((T2 val | D ref) & Any #read)]\n"
    "  let v: A\n"
    "  new create(x: A) => v = consume x\n"
    "primitive P[A: ((T2 val | D ref) & Any #read)]\n"
    "  fun f(b: Box1[A] box) =>\n"
    "    match b.v | let y: (D box | T2 ref) => None end",
    "primitive P[A: ((T2 val | D ref) & Any #any)]\n"
    "  fun f(x: box->A) =>\n"
    "    match x | let y: (D box | T2 ref) => None end",
    "primitive P[A: ((T2 val | D ref) & Any #read), B: (D ref | A)]\n"
    "  fun f(x: box->B) =>\n"
    "    match x | let y: (D box | T2 ref) => None end",
    "primitive P[A: ((T2 val | D ref) & Any #read)]\n"
    "  fun f(x: (box->A | U8)) =>\n"
    "    match x | let y: (D box | T2 ref) => None end",
    // An A can be a D ref, which is a D box here.
    "primitive P[A: ((D ref | C tag) & Any #any)]\n"
    "  fun f(x: box->A) =>\n"
    "    match x | let y: (C tag | A) => None end"
  };

  for(const char* error : errors)
  {
    std::string src = std::string(types) + error;
    SCOPED_TRACE(error);
    TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
  }

  // A U8 is in both constraints.
  std::string src = std::string(types) +
    "primitive P[A: ((C ref | U8) & Any #read), B: (A & Any #send)]\n"
    "  fun f(x: box->A) =>\n"
    "    match x | let y: (B | None) => None end\n"
    "actor Main\n"
    "  new create(env: Env) => P[U8, U8].f(1)";
  DO(test_compile(src.c_str(), "ir"));
}

TEST_F(MatchTypeTest, IntersectionConstraintOpensToLimitedNumberOfTypes)
{
  // The operand is checked for each of the 256 types that T can be, but not for
  // 257. The same goes for a U, which can be a T, and for a T in a tuple that
  // another one covers.
  for(int count : {256, 257})
  {
    std::string classes;
    std::string bound = "((C ref";
    std::string covering = "C val";

    for(int i = 1; i < count; i++)
    {
      std::string name = "Q" + std::to_string(i);
      classes += "class " + name + "\n";
      bound += " | " + name + " ref";
      covering += " | " + name + " val";
    }

    bound += ") & Any #read)";
    std::string params = "[T: " + bound + ", U: (T | U8)]";

    for(const char* operand : {"T", "U"})
    {
      for(const char* pattern : {"(T1 box | T2 val)", "(T1 box | T2 iso)"})
      {
        const coverage_case_t c =
          {params.c_str(), operand, pattern, false, NULL};
        std::string src = classes + coverage_program(c);
        SCOPED_TRACE(std::to_string(count) + operand + pattern);

        if(count == 256)
        {
          TEST_COMPILE(src.c_str());
        } else {
          DO(test_expected_error_with_frame(src.c_str(), "expr",
            "this capture violates capabilities", "stopped at its limit"));
          errors_free(opt.check.errors);
          opt.check.errors = errors_alloc();
        }
      }
    }

    std::string tuples = "((Foo val, (" + covering + ")) | (Foo ref, box->T))";
    const coverage_case_t c =
      {params.c_str(), "Any val", tuples.c_str(), false, NULL};
    std::string src = classes + coverage_program(c);
    SCOPED_TRACE(count);

    if(count == 256)
    {
      TEST_COMPILE(src.c_str());
    } else {
      DO(test_expected_error_with_frame(src.c_str(), "expr",
        "this capture violates capabilities", "stopped before it decided"));
      errors_free(opt.check.errors);
      opt.check.errors = errors_alloc();
    }
  }
}

TEST_F(MatchTypeTest, CantCoverUnionMembers)
{
  const coverage_case_t cases[] = {
    // The bound is an intersection that holds a union. A T can be a T2 that
    // isn't a T1, an iso that nothing else covers, or a C, which the second
    // element of the first tuple doesn't match.
    {"[T: ((C ref | T2 ref) & Any #read)]", "T", "(T1 box | T2 iso)", false,
      NULL},
    {"[T: ((C iso | U8) & Any #any)]", "T", "(T1 box | T2 iso)", false, NULL},
    {"[T: ((Foo ref | C ref) & Any #read)]", "Any val",
      "((Foo val, (Foo val | Bar val)) | (Foo ref, box->T))", true, NULL},

    // Seen through a box, a Foo ref is a Foo box, which isn't an A.
    {"[A: Foo ref, B: (C iso | A)]", "box->A", "B", false, NULL},

    // The operand holds a type parameter, and no member covers T2 val.
    {"[T: Any val]", "(C ref | T)", "(Foo box | T2 val)", false, NULL},
    {"[A]", "(K[A] ref | U8)", "(Foo box | T2 val)", false, NULL},
    // T1 box covers T2 val for a C, but not for a T2.
    {"[T: (C ref | T2 box)]", "(T | None)", "(T1 box | T2 val)", false, NULL},

    // With another type for S, a Foo ref isn't an S.
    {"[S: Foo #read]", "Any val", "(S | OrU16[Foo ref])", true, NULL},
    {"[S: T1 box]", "Any val", "(S | OrU16[C ref])", true, NULL},

    // The empty interface in the bound of S makes T one that can be a tuple.
    {"[S: Any val, T: (S | C ref)]", "(T | None)",
      "((U8, C val) | T1 box | T2 val)", false, NULL},
    {"[T: (AU | C ref)]", "(T | None)", "((U8, C val) | T1 box | T2 val)",
      false, NULL},

    // A part of the operand can be any type.
    {"[T]", "(C ref | T)", "(T1 box | T2 val)", false, NULL},
    {"[T]", "(C ref | OrU16[T])", "(T1 box | T2 val)", false, NULL},
    {"[T]", "(C ref | this->T)", "(T1 box | T2 val)", false, NULL},

    // U16 isn't within U8.
    {"", "Any val", "((Foo box, U8) | (Foo ref, OrU16[U8]))", true, NULL},
    // An Any val never holds a NoSup, so the second element is checked as if it
    // could be anything.
    {"", "Any val", "((Foo val, AN) | (Foo ref, this->AN))", true, NULL},
    {"", "Any val", "((Foo val, AN) | (Foo ref, AN))", true, NULL},
    {"", "Any val", "((Foo val, box->AN) | (Foo ref, box->AN))", true, NULL},
    {"", "Any box", "((Foo box, NB) | (Foo ref, NT))", true, NULL},
    {"", "Any val", "((Foo ref, NR) | (Foo val, (NoSup val | U8)))", true,
      NULL},
    {"", "Any val",
      "((Foo ref, (NoSup ref | U8)) | (Foo val, (NoSup val | U8)))", true,
      NULL},
    {"[T: Foo ref]", "Any box", "((Foo box, NB) | (T, this->NT))", true, NULL},

    // The first element can match, so the second one counts.
    {"", "((Any ref, Foo val) | None)", "(((XA | XB), Foo ref) | None)", true,
      NULL},

    // T can be bound to a type that no other member covers.
    {"[T: Foo #read]", "Any val", "(T | Bar val)", false, NULL},
    {"[T: (Foo ref | Bar ref)]", "Any val", "(T | Foo val)", false, NULL},
    {"[T: (Foo iso | Bar iso)]", "Any val", "(T | Foo val)", false, NULL},
    {"[T: (Foo ref | Foo val)]", "Any ref", "(T | U8 box)", false, NULL},

    // T can be a NoSup, which an Any val never holds. The constraint is an
    // intersection with a union in it.
    {"[T: ((Foo ref | NoSup) & #any)]", "Any val",
      "((Foo val, (Foo val | NoSup)) | (Foo ref, T))", false, NULL},
    {"[T: ((NoSup | Foo ref) & #any)]", "Any val",
      "((Foo val, (Foo val | NoSup)) | (Foo ref, T))", false, NULL},
    {"[T: ((Foo ref | NoSup) & #any)]", "Any val",
      "((Foo val, (Foo val | NoSup)) | (Foo ref, box->T))", false, NULL},
    {"[T: (Bar ref | ((Foo ref | NoSup) & #any))]", "Any val",
      "((Foo val, (Foo val | Bar val | NoSup)) | (Foo ref, T))", false, NULL},

    // A NoSup is never an Any, so it would be captured as a NoSup val.
    {"[T: ((Foo ref | NoSup ref) & #any)]", "T", "(Any ref | NoSup val)", false,
      NULL},
    {"[T: ((Foo ref | NoSup ref) & #read)]", "(T | None)",
      "(Any ref | NoSup val | None)", false, NULL},
    {"[T: ((Foo ref | NoSup ref) & (Foo ref | NoSup ref))]", "T",
      "(Any ref | NoSup val)", false, NULL},

    // No member covers the Bar ref in the bound of T.
    {"[A: Any val, T: (Foo ref | Bar ref)]", "A", "(T | Foo val)", false, NULL},
    // T can be a tuple of Any ref elements, so its bound isn't used. No member
    // covers the Any ref either.
    {"[A: Any val, T: (Any ref | Bar ref)]", "A", "(T | Foo val | Bar val)",
      false, NULL},

    // B can be A or a type that A holds. If A is (Foo val | Foo ref) and B is
    // Foo ref, a Foo val would be captured as a Foo ref.
    {"[A: (Foo val | Foo ref), B: (A | Bar val)]", "A", "(B | None)", false,
      NULL},
    {"[A: (Foo val | Foo ref), B: (A | Bar val), S: (B | U8)]", "A",
      "(S | None)", false, NULL},
    {"[A: (Foo val | Foo ref), B: (A | Bar val)]", "A", "(OrU16[B] | None)",
      false, NULL},
    {"[A: (Foo val | Foo ref), B: (A & Any #read)]", "A", "(B | None)", false,
      NULL},
    {"[A: (Foo val | Foo ref), B: ((A | Bar val) & Any #read)]", "A",
      "(B | None)", false, NULL},
    {"[S: (Foo val | Foo ref), A: S, B: (S | Bar val)]", "A", "(B | None)",
      false, NULL},
    {"[S: (Foo val | Foo ref), A: S, B: (S | Bar val)]", "(A, U8)",
      "((B | None), U8)", true, NULL},
    {"[S: (Foo val | Foo ref), A: OrU16[S], B: (S | Bar val)]", "A",
      "(B | None)", false, NULL},

    // Seen through a box, a B that is a Foo val is still a Foo val, and a Foo
    // ref would be captured as one.
    {"[A: (Foo val | Foo ref), B: (A | Bar val)]", "A", "(box->B | None)",
      false, NULL},

    // U can be any type. If U is Foo val and T is Foo ref, a Foo val would be
    // captured as a Foo ref.
    {"[U, T: (C val | Foo ref)]", "(C ref | U)", "(T | C box)", false, NULL},
    {"[U: #share, T: (C val | Foo ref)]", "(C ref | U)", "(C box | T)", true,
      NULL},
    {"[U, T: (C val | Foo ref)]", "(C ref | U)", "(OrU16[T] | C box)", false,
      NULL},

    // It takes both of the first two tuples to cover the last one.
    {"", "Any val",
      "((Foo val, U8) | (Bar val, U8) | ((Foo ref | Bar ref), U8))", true,
      NULL},

    // T can be bound to T2 val, whether TT is written out or not.
    {"[T: (T1 box | T2 val | Foo ref)]", "C ref", "(T | Foo box)", false, NULL},
    {"[T: (TT | Foo ref)]", "C ref", "(T | Foo box)", false, NULL},
    {"[T: (TT | Foo ref)]", "(C ref | U8)", "T", false, NULL},
    {"[T: (TT | Foo ref)]", "C ref", "box->T", false, NULL},
    {"[T: (OrU16[TT] | Foo ref)]", "C ref", "T", false, NULL},

    // The type arguments of a class are compared exactly, so a K[T] isn't
    // always a K[Any val].
    {"[T: Any val]", "Any val", "(K[T] ref | K[Any val] val)", false, NULL},

    // T can be a type that a C isn't.
    {"[T: Any val]", "Any val", "((OrU16[T], U8) | (C ref, U8))", false, NULL},

    // Every member needs an ephemeral operand. The capabilities don't fit
    // either, and that check comes first.
    {"", "C ref", "(T1 iso | T2 iso)", false, NULL},
    // No member covers Foo iso for a Foo val.
    {"", "Any val", "(((Bar val | Foo iso), U8) | None)", false, NULL},
    // No member covers T1 iso for an E.
    {"", "((C ref | E ref), U8)", "((T1 iso, U8) | (C box, U8))", false, NULL},
    // T1 box covers T2 iso for a C, but not for a T2.
    {"", "(C ref | T2 val)", "(T1 box | T2 iso)", false, NULL},
    // A box can't be captured as the covering member.
    {"", "C box", "(T1 ref | T2 iso)", false, NULL},

    // T can be a C tag, which no member can take.
    {"[S, T: S]", "(C ref | T)", "(T1 box | T2 val)", false, NULL},
    {"[T: #share]", "(C ref | T)", "(T1 box | T2 val)", false, NULL},

    // The tuples have different numbers of elements.
    {"[T: Foo ref]", "Any val", "((Foo val, Any val, Any val) | (Foo ref, T))",
      false, NULL},
    {"[T: Foo ref]", "Any val", "((Foo val, Any val) | (Foo ref, T, U8))",
      false, NULL},

    // For a T2 val or a C ref in the bound of T, no member covers the iso.
    {"[T: (C ref | T2 val)]", "T", "(T1 box | T2 iso)", false, NULL},
    {"[T: (C ref | U8)]", "T", "(T1 iso | U8)", false, NULL},
    // A T1 val can be a C, and B can be a C iso.
    {"[A: T1 val, B: (A | C iso)]", "A", "B", false, NULL},

    // No tuple covers the other for each type that T can be.
    {"[T: Foo ref]", "Any val", "((Foo val, Bar val) | (Foo ref, box->T))",
      false, NULL},
    {"[T: (Foo ref | Bar ref)]", "Any val",
      "((Foo val, Foo val) | (Foo ref, box->T))", false, NULL},
    {"[T: (Foo ref | NoSup ref)]", "Any val",
      "((Foo val, Foo val) | (Foo ref, box->T))", false, NULL},
    {"[T: Any ref]", "Any val", "((Foo val, Foo val) | (Foo ref, box->T))",
      false, NULL},
    // T can be a NoSup, which an Any val never holds.
    {"[T]", "Any val", "((Foo val, val->T) | (Foo ref, T))", false, NULL},
    {"[T: NoSup ref]", "Any val", "((Foo val, val->T) | (Foo ref, T))", false,
      NULL},

    // A T1 that is a T2 isn't always a T3[U8].
    {"", "T2 ref", "((T1 box & T2 box & T3[U8] box) | T1 val)", false, NULL},
    {"", "T3[U8] ref", "((T1 box & T2 box) | T1 val)", false, NULL},
    {"", "(T2 ref | T3[U8] ref)", "((T1 box & T2 box) | T1 val)", false, NULL},
    // The intersection fails itself.
    {"", "T2 ref", "((T1 val & T2 val) | T1 val)", false, NULL},

    // With A bound to (E val | E ref), B can be E ref, and an E val would then
    // be captured as an E ref.
    {"[A: (T1 val | T1 ref), B: (A | C val)]", "A", "(B | C box)", false,
      NULL}
  };

  for(const coverage_case_t& c : cases)
  {
    std::string src = coverage_program(c);
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");

    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
  }
}

// In a method of a class, `this` can be a ref. In one of a primitive, as in
// coverage_program, it can't.
// `call`, if it isn't NULL, is the type arguments and arguments for a call of
// H.f on a ref and on a val in Main.
static std::string viewpoint_program(const char* const* c, bool is_as,
  const char* call)
{
  std::string src;

  if(call != NULL)
  {
    std::string f = std::string(".f") + call + (is_as ? "?" : "");
    src = "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let r: H ref = H\n"
      "    let v: H val = H\n"
      "    try\n"
      "      r" + f + "\n"
      "      v" + f + "\n"
      "      error\n"
      "    end\n";
  }

  src +=
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "class Foo\n"
    "class Bar\n"
    "type CU is (C ref | U8)\n"
    "type FB is (Foo ref | Bar ref)\n"
    "class H\n"
    "  fun box f";
  src += c[0];
  src += "(x: ";
  src += c[1];

  if(is_as)
    return src + ") ? =>\n    x as " + c[2];

  return src + ") =>\n    match x\n    | let y: " + c[2] +
    " => None\n    end";
}

TEST_F(MatchTypeTest, CanCoverUnionMembersThroughViewpoint)
{
  // Code generation checks the match again with the type arguments and the
  // receiver of each call.
  const char* cases[][4] = {
    // The value is seen through a viewpoint.
    {"[T: (C ref | U8)]", "this->T", "(T1 box | T2 val)",
      "[(C ref | U8)](C)"},
    {"[T: (C ref | U8)]", "(this->T | None)", "(T1 box | T2 val)",
      "[C ref](None)"},
    {"[T: (C ref | U8)]", "(box->T | None)", "(T1 box | T2 val)",
      "[(C ref | U8)](C)"},
    {"[T: CU]", "(this->T | None)", "(T1 box | T2 val)", "[CU](None)"},
    {"[S: (C ref | U8), T: S]", "(this->T | None)", "(T1 box | T2 val)",
      "[CU, C ref](None)"},
    {"[S: (C ref | U8), T: (S | Foo ref)]", "(this->T | None)",
      "(T1 box | T2 val)", "[C ref, (C ref | Foo ref)](None)"},
    {"[U: Foo #read, T: (C ref | U8)]", "(U->T | None)", "(T1 box | T2 val)",
      "[Foo val, C ref](None)"},
    {"[T: (C ref | U8)]", "(box->this->T | None)", "(T1 box | T2 val)",
      "[(C ref | U8)](None)"},

    // The pattern is seen through a viewpoint.
    {"[T: Foo ref]", "Any val", "(this->T | Foo val)", "[Foo ref](U8(1))"},
    {"[T: Foo #read]", "Any val", "(this->T | Foo val)", "[Foo ref](U8(1))"},
    {"[T: (Foo ref | Bar ref)]", "Any val", "(this->T | Foo val | Bar val)",
      "[(Foo ref | Bar ref)](U8(1))"},
    {"[T: (Foo iso | Bar iso)]", "Any val", "(this->T | Foo val | Bar val)",
      "[Foo iso](U8(1))"},
    {"[T: FB]", "Any box", "(this->T | Foo box | Bar box)", "[FB](Foo)"},
    {"[T: (FB | U8)]", "Any val", "(this->T | Foo val | Bar val)",
      "[(FB | U8)](U8(1))"},
    {"[T: (Foo ref | Bar ref)]", "Any val",
      "(box->this->T | Foo val | Bar val)", "[Bar ref](U8(1))"},
    {"[U: Foo #read, T: (Foo ref | Bar ref)]", "Any val",
      "(U->T | Foo val | Bar val)", "[Foo box, Bar ref](U8(1))"},
    {"[T: Any #read]", "Any val",
      "(this->box->T | (this->T, box->this->T) | (Any val, val->T))",
      "[Foo val](U8(1))"},

    // The value has a type parameter too.
    {"[A: Any val, T: (Foo ref | Bar ref)]", "A",
      "(this->T | Foo val | Bar val)",
      "[Foo val, Foo ref](recover val Foo end)"},
    {"[A: Any val, T: (Foo ref | Bar ref)]", "this->A",
      "(this->T | Foo val | Bar val)",
      "[Foo val, Foo ref](recover val Foo end)"}
  };

  for(const char* const* c : cases)
  {
    for(bool is_as : {false, true})
    {
      std::string src = viewpoint_program(c, is_as, c[3]);
      SCOPED_TRACE(src);
      DO(test_compile(src.c_str(), "ir"));
    }
  }
}

TEST_F(MatchTypeTest, CantCoverUnionMembersThroughViewpoint)
{
  const char* cases[][3] = {
    // For a ref receiver, an E ref can match T2 val, and T1 box doesn't cover
    // it.
    {"[T: (C ref | E ref)]", "(this->T | None)", "(T1 box | T2 val)"},

    // For a box receiver, a C box can match T1 ref.
    {"[T: (C ref | U8)]", "(this->T | None)", "(T1 ref | T2 val)"},

    // A T can be a tuple.
    {"[T: (Any val | C ref)]", "(this->T | None)",
      "((U8, C val) | T1 box | T2 val)"},
    {"[S: Any val, T: (S | C ref)]", "(this->T | None)",
      "((U8, C val) | T1 box | T2 val)"},

    // An E ref can match a T that is seen as a val.
    {"[T: T2 box]", "E ref", "(box->val->T | T1 box)"},
    {"[T: T2 box]", "E ref", "(ref->val->T | T1 box)"},
    {"[T: T2 box]", "E ref", "(box->this->T | T1 box)"},

    // No member covers a Bar ref.
    {"[T: (Foo ref | Bar ref)]", "Any val", "(this->T | Foo val)"},

    // The covering members fail themselves.
    {"[T: (Foo ref | Bar ref)]", "Any box", "(this->T | Foo val | Bar val)"},
    // Foo val covers the Foo ref in the bound of T, but nothing covers the
    // Any ref.
    {"[T: (Any ref | Foo ref)]", "Any val", "(this->T | Foo val)"},

    // B can be a part of A.
    {"[A: (Foo val | Foo ref), B: (A | Bar val)]", "this->A",
      "(this->B | None)"}
  };

  for(const char* const* c : cases)
  {
    for(bool is_as : {false, true})
    {
      std::string src = viewpoint_program(c, is_as, NULL);
      SCOPED_TRACE(src);
      TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");

      errors_free(opt.check.errors);
      opt.check.errors = errors_alloc();
    }
  }
}

// When the operand is (C ref | U8), T1 box covers T2 iso for each value. When
// it is (C ref | T2 val), T1 box doesn't cover T2 iso for the T2 val.
TEST_F(MatchTypeTest, CoversMemberThatNeedsEphemeralOperandInOtherPatterns)
{
  const char* cases[][3] = {
    {"((%s), U8)", "(let a: (T1 box | T2 iso), let b: U8)", "U8"},
    {"(%s)", "EqP", "U8"},
    {"((%s), U8)", "(let a: (T1 box | T2 iso), let b: U8)", "T2 val"},
    {"(%s)", "EqP", "T2 val"}
  };

  for(const char** c : cases)
  {
    std::string operand = c[0];
    operand.replace(operand.find("%s"), 2, "C ref | " + std::string(c[2]));
    std::string src = coverage_program({"", "None", "None", false, NULL}) +
      "\n  fun g(x: " + operand + ") =>\n"
      "    match x\n"
      "    | " + c[1] + " => None\n"
      "    end";
    SCOPED_TRACE(src);

    if(strcmp(c[2], "U8") == 0)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
      errors_free(opt.check.errors);
      opt.check.errors = errors_alloc();
    }
  }
}

TEST_F(MatchTypeTest, ErrorFramesNameTheUncoveredTypeInBoundOrAlias)
{
  // Foo val covers Foo ref, so only Bar ref is at fault.
  const coverage_case_t cases[] = {
    {"[T: (Foo ref | Bar ref)]", "Any val", "(T | Foo val)", false, NULL},
    {"[T: (Bar ref | Foo ref)]", "Any val", "(T | Foo val)", false, NULL},
    {"", "Any val", "(FBR | Foo val)", true, NULL}
  };

  for(const coverage_case_t& c : cases)
  {
    std::string src = "type FBR is (Foo ref | Bar ref)\n" +
      coverage_program(c);
    SCOPED_TRACE(c.pattern);
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "this capture violates capabilities",
      "matching Any val with Bar ref"));
    DO(check_no_frame_contains(0, "with Foo ref"));
    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
  }

  // The operand is a type parameter: T1 box covers T2 val for a C ref, but not
  // for a T2 box.
  const coverage_case_t operand =
    {"[T: (C ref | T2 box)]", "(T | None)", "(T1 box | T2 val)", false, NULL};
  std::string src = coverage_program(operand);
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this capture violates capabilities", "matching T2 box with T2 val^"));
  DO(check_no_frame_contains(0, "matching C ref"));
}

TEST_F(MatchTypeTest, ErrorFrameNamesTheUncoveredMemberThatNeedsEphemeral)
{
  // With A and B as C iso^, B! is a C iso, and an A isn't ephemeral here. B can
  // be None, so the tuple isn't always one of the pattern's either.
  const char* params = "[A: C #any*, B: (A | None)]";
  const coverage_case_t cases[] = {
    {params, "(A, U8)", "(U16 | (B!, U8) | U32)", false, NULL},
    {params, "(A, U8)", "OrU16[(B!, U8)]", false, NULL},
    {params, "((A, U8) | None)", "((E box, U8) | (B!, U8))", false, NULL}
  };

  for(const coverage_case_t& c : cases)
  {
    std::string src = coverage_program(c);
    SCOPED_TRACE(src);
    const char* errs[] = {"this capture is unsound", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    DO(check_frame_exact(0, "(B #any* !, U8 val) needs an ephemeral operand, "
      "and no other type in the union covers it"));
    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
  }
}

TEST_F(MatchTypeTest, CanGenerateMatchWhenCheckOfWholeAliasStops)
{
  // AL is denied as a whole, and the check of whether a G[U8] is a HasNext
  // stops. Neither matters: a CG is a HasNext, so HasNext box covers G[U8] val
  // for it.
  const char* src =
    "class val W[X]\n"
    "interface HasNext\n"
    "  fun next(): HasNext box\n"
    "trait G[X]\n"
    "  fun next(): G[W[X]] box\n"
    "class CG[X] is (HasNext & G[X])\n"
    "  new create() => None\n"
    "  fun next(): CG[W[X]] box => recover CG[W[X]] end\n"
    "type AL is (CG[U8] ref | U16)\n"
    "primitive P\n"
    "  fun f(x: (AL | None)): U8 =>\n"
    "    match x\n"
    "    | let y: (HasNext box | G[U8] val) => 1\n"
    "    else 0\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(U16(1))";

  DO(test_compile(src, "ir"));
}

TEST_F(MatchTypeTest, CodegenCoverageOfAliasElementsReachesLimit)
{
  // The check at the definition doesn't open T. For the type argument W, the
  // check of whether the first tuple covers the second one opens an alias for
  // each element and reaches its limit. Code generation then can't show that
  // the capabilities fit.
  const char* prefix =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "type AN is (NoSup | U8)\n"
    "type W is U8\n"
    "primitive P\n"
    "  fun f";
  auto method = [](const char* params, const std::string& element)
  {
    std::string elements;

    for(int i = 0; i < 300; i++)
      elements += ", " + element;

    return std::string(params) + "(x: Any val): U8 =>\n"
      "    match x\n"
      "    | let y: ((Foo val, Any val" + elements + ") | (Foo ref, AN" +
      elements + ")) => 1\n"
      "    else 2\n"
      "    end\n";
  };

  std::string src = prefix + method("[T: Any val]", "T") +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[W](U8(1))";
  DO(test_compile(src.c_str(), "expr"));
  TearDown();
  SetUp();
  DO(test_error(src.c_str(), "ir"));
  ASSERT_NE(nullptr, strstr(errors_get_first(opt.check.errors)->msg,
    "this pattern is unsafe in this method for some type arguments"));

  TearDown();
  SetUp();

  src = prefix + method("", "W");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this capture violates capabilities",
    "the check of whether another member of the pattern covers this one "
    "stopped before it decided"));
}

TEST_F(MatchTypeTest, CanCoverTupleWithMoreAliasElementsThanTheLimit)
{
  std::string aliases;
  std::string elements;

  for(int i = 0; i < 300; i++)
  {
    std::string name = "W" + std::to_string(i);
    aliases += "type " + name + " is U8\n";
    elements += ", " + name;
  }

  std::string src =
    "class Foo\n" + aliases +
    "primitive P\n"
    "  fun f(x: Any val) ? =>\n"
    "    x as ((Foo val" + elements + ") | (Foo ref" + elements + "))";

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchTypeTest, CanCoverForTypeArgumentWithManyMembers)
{
  // The check at the definition has 257 types to match. The one for this type
  // argument has 456.
  std::string classes;
  std::string argument;
  std::string operand = "(C ref | T";

  for(int i = 0; i < 255; i++)
  {
    std::string name = "Y" + std::to_string(i);
    classes += "class " + name + "\n";
    operand += " | " + name + " val";
  }

  for(int i = 0; i < 200; i++)
  {
    std::string name = "X" + std::to_string(i);
    classes += "class " + name + "\n";
    argument += (i > 0 ? " | " : "") + name + " val";
  }

  operand += ")";
  std::string call = "P.f[(" + argument + ")](C)";
  const coverage_case_t c = {"[T: Any val]", operand.c_str(),
    "(T1 box | T2 val)", false, call.c_str()};
  std::string src = classes + coverage_program(c);

  DO(test_compile(src.c_str(), "ir"));
}

TEST_F(MatchTypeTest, CanCoverMemberBesideLargeAlias)
{
  std::string classes;
  std::string members;

  for(int i = 0; i < 300; i++)
  {
    std::string name = "E" + std::to_string(i);
    classes += "class " + name + "\n";
    members += (i > 0 ? " | " : "") + name + " val";
  }

  classes += "type Big is (" + members + ")\n"
    "type BigCI is (Big | C iso | U8)\n";
  const coverage_case_t cases[] = {
    {"", "T1 ref", "(Big | CIE | T2 ref)", true, NULL},
    {"", "T1 ref", "(Big | CI | T2 ref)", false, NULL},
    {"", "T1 ref", "(BigCI | T2 ref)", false, NULL}
  };

  for(const coverage_case_t& c : cases)
  {
    std::string src = classes + coverage_program(c);
    SCOPED_TRACE(c.pattern);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(MatchTypeTest, CoverageDecidesWhenTheCheckOfAMemberStops)
{
  // The check of whether a CG[U8] can be a GI[U8] stops. HN box covers it, so
  // that doesn't matter.
  const char* prefix =
    "class val W[X]\n"
    "interface GI[X]\n"
    "  fun next(): GI[W[X]] box\n"
    "trait HN\n"
    "class CG[X] is HN\n"
    "  new create() => None\n"
    "  fun next(): CG[W[X]] box => recover CG[W[X]] end\n";
  coverage_case_t c = {"[T: (CG[U8] val | Foo ref)]", "GI[U8] ref",
    "(T | HN box)", false, NULL};
  std::string src = prefix + coverage_program(c);
  TEST_COMPILE(src.c_str());

  c.pattern = "(T | Bar box)";
  src = prefix + coverage_program(c);
  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
  errors_free(opt.check.errors);
  opt.check.errors = errors_alloc();

  // HM ref covers DG val. The capabilities of CG[U8] ref fit, but no member
  // covers it, so code generation couldn't decide this match.
  src = prefix + std::string(
    "trait HM\n"
    "class DG is HM\n"
    "  fun next(): GI[W[U8]] box => next()\n");
  std::string classes = src;
  c.params = "[T: (CG[U8] ref | DG val)]";
  c.pattern = "(T | HM ref)";
  src = classes + coverage_program(c);
  const char* note = "the check of whether another member of the pattern "
    "covers this one stopped before it decided";
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this capture violates capabilities", note));

  // Nothing covers DG val, so the match is denied whatever the check that
  // stopped would give, in either order.
  c.pattern = "(T | Bar box)";

  for(const char* params :
    {"[T: (CG[U8] ref | DG val)]", "[T: (DG val | CG[U8] ref)]"})
  {
    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
    c.params = params;
    src = classes + coverage_program(c);
    SCOPED_TRACE(params);
    TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
    DO(check_no_frame_contains(0, note));
  }
}

TEST_F(MatchTypeTest, CanGenerateCastWhenCheckOfWholeAliasMemberStops)
{
  // No member covers AL as a whole, and the check of whether IK[P1] val does
  // stops. That doesn't matter: HN val and T2 val cover what AL stands for.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface IK[X]\n"
    "  fun f(): IK[W[X]]\n"
    "trait T1\n"
    "trait T2\n"
    "trait HN\n"
    "class QK[X] is (T1 & HN)\n"
    "  fun f(): QK[W[X]] => QK[W[X]]\n"
    "class C is (T1 & T2)\n"
    "  fun f(): IK[W[P1]] => f()\n"
    "type AL is (QK[P1] ref | C ref)\n"
    "primitive P\n"
    "  fun f(x: T1 val) ? =>\n"
    "    x as (AL | HN val | IK[P1] val | T2 val)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.f(recover val C end)? end";

  DO(test_compile(src, "ir"));
}

TEST_F(MatchTypeTest, CantCoverMemberThatNeedsEphemeralOperand)
{
  struct
  {
    coverage_case_t program;
    const char* frame;
  } const cases[] = {
    // A T can be a Foo tag, and then no member could take the value.
    {{"[T]", "T", "(Foo box | Foo iso)", false, NULL},
      "matching T #any with (Foo box^ | Foo iso^) could violate capabilities"},
    {{"[T]", "(None | T)", "(Foo box | Foo iso)", false, NULL},
      "matching (None val | T #any) with (Foo box^ | Foo iso^) could violate "
      "capabilities"},
    {{"[T]", "OrU16[T]", "(Foo box | Foo iso)", false, NULL},
      "matching OrU16[T #any] with (Foo box^ | Foo iso^) could violate "
      "capabilities"},

    // T needs an ephemeral operand itself, so it doesn't cover itself.
    {{"[T]", "Foo iso", "(T | U8)", false, NULL},
      "matching Foo iso with #any^ could violate capabilities: iso isn't a "
      "subcap of #any^"},

    // In a primitive method, `this` is never ref, so `this->T` is never a
    // Foo iso.
    {{"[T]", "this->T", "(Foo box | Foo iso)", false, NULL},
      "matching val->T #any with (Foo box^ | Foo iso^) could violate "
      "capabilities"}
  };

  for(const auto& c : cases)
  {
    std::string src = coverage_program(c.program);
    SCOPED_TRACE(src);
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "this capture violates capabilities", c.frame));

    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
  }

  // In a class method, `this` can be ref, and `this->T` is then a T.
  const char* class_this[3] = {"[T]", "this->T", "(Foo box | Foo iso)"};
  std::string src = viewpoint_program(class_this, false, NULL);
  SCOPED_TRACE(src);
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this capture violates capabilities",
    "matching T #any with (Foo box^ | Foo iso^) could violate capabilities"));
}

TEST_F(MatchTypeTest, CanCaptureDeeplyNestedAliases)
{
  // Each level holds a member that needs an ephemeral operand. A check that
  // visits a level twice for each visit of the level above doesn't finish.
  std::string aliases =
    "type J0 is (T2 iso | U8)\n"
    "type N0 is (Foo iso | Bar iso)\n";
  std::string operand = "Foo val";

  for(int i = 1; i <= 30; i++)
  {
    std::string prev = std::to_string(i - 1);
    std::string cur = std::to_string(i);
    std::string other = (i % 2) ? "U32" : "U64";
    aliases += "primitive Z" + cur + "\n"
      "type J" + cur + " is (J" + prev + " | Z" + cur + ")\n"
      "type N" + cur + " is ((N" + prev + ", U8) | (U16, " + other + "))\n";
    operand = "(" + operand + ", U8)";
  }

  const coverage_case_t cases[] = {
    {"", "(C ref | None)", "(T1 box | J30)", false, NULL},
    {"", operand.c_str(), "(N30 | Any val)", false, NULL}
  };

  for(const coverage_case_t& c : cases)
  {
    std::string src = aliases + coverage_program(c);
    SCOPED_TRACE(c.pattern);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(MatchTypeTest, CanCaptureTypeParameterBesideNoneWithUnion)
{
  // No A is a NoSup in G, or a None or a C in H, so only an A^ is captured as
  // an A. In g, T2 iso also needs an ephemeral operand, and only T2 box covers
  // it for a C ref.
  const char* src =
    "trait T2\n"
    "class C is T2\n"
    "class Foo\n"
    "primitive \\nosupertype\\ NoSup\n"
    "class G[A: Any #any]\n"
    "  var x: (A | NoSup) = NoSup\n"
    "  fun ref f() =>\n"
    "    match x = NoSup\n"
    "    | let y: (A | U8) => None\n"
    "    end\n"
    "class H[A: Foo #any]\n"
    "  var x: (A | None) = None\n"
    "  var z: (A | None | C ref) = None\n"
    "  fun ref f() =>\n"
    "    match x = None\n"
    "    | let y: (A | U8) => None\n"
    "    end\n"
    "  fun ref g() =>\n"
    "    match z = None\n"
    "    | let y: (A | T2 box | T2 iso) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, ErrorFramesNameTheLimitOfTheOperandSplit)
{
  // The first or the third member covers the second one for each of the 2^10
  // tuples that the operand stands for.
  std::string operand;
  std::string covering;
  std::string covered;

  for(int i = 0; i < 9; i++)
  {
    operand += "(C ref | E ref), ";
    covering += "T1 box, ";
    covered += "T2 val, ";
  }

  operand = "(" + operand + "(C ref | U8))";
  std::string pattern = "((" + covering + "T1 box) | (" + covered +
    "T2 val) | (" + covering + "U8))";
  const coverage_case_t c = {"", operand.c_str(), pattern.c_str(), false, NULL};
  std::string src = coverage_program(c);

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this capture violates capabilities",
    " stands for stopped at its limit, which counts combinations"));
}

TEST_F(MatchTypeTest, CaptureCheckOfManyTupleCombinations)
{
  // C box or E box covers T1 iso for each of the 2^n tuples that the operand
  // stands for. Only the first element decides which one.
  for(int n = 8; n <= 9; n++)
  {
    std::string operand = "((C ref | E ref)";
    std::string rest;

    for(int i = 1; i < n; i++)
    {
      operand += ", (C ref | E ref)";
      rest += ", T1 box";
    }

    operand += ")";
    std::string pattern = "((T1 iso" + rest + ") | (C box" + rest +
      ") | (E box" + rest + "))";
    std::string src = coverage_program(
      {"", operand.c_str(), pattern.c_str(), false, NULL});
    SCOPED_TRACE(n);

    TEST_COMPILE(src.c_str());
  }
}

// Only one element decides which member of the pattern covers T2 iso. The
// others don't count toward the limit on the combinations, wherever that
// element is, also if it's a union in a nested tuple.
TEST_F(MatchTypeTest, CaptureOfLargeTupleSplitsTheElementThatMatters)
{
  for(int n : {9, 30})
  {
    for(int at : {0, n / 2, n - 1})
    {
      for(int variant = 0; variant < 16; variant++)
      {
        bool covered = (variant & 1) == 0;
        bool nested = (variant & 2) != 0;
        bool inner = (variant & 4) != 0;
        bool alias = (variant & 8) != 0;
        std::string operand, cover, unique;

        auto element = [&](const char* type) {
          return nested ? ("(U16, " + std::string(type) + ")") : type;
        };

        for(int i = 0; i < n; i++)
        {
          std::string sep = (i == 0) ? "(" : ", ";
          operand += sep +
            ((i != at) ? "(C ref | U8)" : element("(C ref | U8)"));
          cover += sep +
            ((i != at) ? "Any box" : element(covered ? "T1 box" : "U8"));
          unique += sep + ((i != at) ? "Any box" : element("T2 iso"));
        }

        std::string src = "trait T1\ntrait T2\nclass C is (T1 & T2)\n";

        // The large tuple can be an element of another one, an alias, or both.
        for(auto& t : {std::make_pair(&operand, "Operand"),
          std::make_pair(&cover, "Cover"), std::make_pair(&unique, "Unique")})
        {
          *t.first += ")";

          if(alias)
          {
            src += "type " + std::string(t.second) + " is " + *t.first + "\n";
            *t.first = t.second;
          }

          if(inner)
            *t.first = "(((U32 | U64), " + *t.first + "), U16)";
        }

        src +=
          "primitive P\n"
          "  fun f(x: " + operand + ") =>\n"
          "    match x\n"
          "    | let y: (" + cover + " | " + unique + " | U8) => None\n"
          "    end";
        SCOPED_TRACE(src);

        if(covered)
        {
          TEST_COMPILE(src.c_str());
        } else {
          TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
        }

        TearDown();
        SetUp();
      }
    }
  }
}

// The first member differs from the operand only in an element that can't be
// split. The element that matters is one that the other members differ in.
TEST_F(MatchTypeTest, CaptureOfNestedTupleLooksAtEachMember)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "class C is (T1 & T2)\n"
    "class D is T3\n"
    "type E is (C ref | U8)\n"
    "primitive P\n"
    "  fun f(x: (((T3 box, E, E, E, E, E, E, E, E, E), U8) | None)) =>\n"
    "    match x\n"
    "    | let y: (\n"
    "      ((D box, Any box, Any box, Any box, Any box, Any box, Any box,\n"
    "        Any box, Any box, Any box), U8) |\n"
    "      ((Any box, Any box, Any box, Any box, Any box, Any box, Any box,\n"
    "        Any box, Any box, T1 box), U8) |\n"
    "      ((Any box, Any box, Any box, Any box, Any box, Any box, Any box,\n"
    "        Any box, Any box, T2 iso), U8) | U8) => None\n"
    "    end";

  TEST_COMPILE(src);
}

// The target of an `as` can have an alias of a union with tuples of different
// sizes.
TEST_F(MatchTypeTest, AsWithAliasOfTuplesOfDifferentSizes)
{
  const char* defs =
    "class A\n"
    "class B\n"
    "class C\n"
    "class D\n"
    "class E\n"
    "class F\n"
    "type Pairs is ((C, C) | (A box, C, B) | (A box, C, C))\n"
    "type Pair is (C, C)\n"
    "primitive P\n";

  std::string valid = std::string(defs) +
    "  fun f(x: ((A box, C, (B | C)) | (C, C) | None)) ? =>\n"
    "    x as ((A ref, C, (B | C)) | Pairs)\n";
  TEST_COMPILE(valid.c_str());
  TearDown();
  SetUp();

  // No member of the target can match the first tuple.
  std::string invalid = std::string(defs) +
    "  fun f(x: ((A box, C, (E | F)) | (C, C))) ? =>\n"
    "    x as ((A ref, D, (E | F)) | Pair)\n";
  TEST_ERRORS_1(invalid.c_str(), "this capture violates capabilities");
}

// One split isn't enough here: T1 box covers T2 iso only for each type of the
// second element.
TEST_F(MatchTypeTest, CaptureOfTupleSplitsMoreThanOneElement)
{
  struct
  {
    const char* operand;
    const char* before;
    const char* after;
  } const cases[] = {
    {"(CU, CU)", "", ""},
    {"((CU, CU), U8)", "(", ", U8)"},
    // A member of the element's union is an alias.
    {"((CU | U16), (CU | U16))", "", ""}
  };

  for(const auto& c : cases)
  {
    for(bool covered : {true, false})
    {
      auto member = [&](const char* type) {
        return c.before + std::string(type) + c.after;
      };

      std::string src =
        "trait T1\ntrait T2\nclass C is (T1 & T2)\n"
        "type CU is (C ref | U8)\n"
        "primitive P\n"
        "  fun f(x: " + std::string(c.operand) + ") =>\n"
        "    match x\n"
        "    | let y: (" + member("(T1 box, T1 box)") + " | " +
        (covered ? (member("(T1 box, U8)") + " | " +
          member("(T1 box, U16)") + " | ") : "") +
        member("(U8, Any box)") + " | " + member("(U16, Any box)") + " | " +
        member("(T2 iso, Any box)") + ") => None\n"
        "    end";
      SCOPED_TRACE(src);

      if(covered)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
      }

      TearDown();
      SetUp();
    }
  }
}

// In a tuple, a type parameter counts as the types in its constraint.
TEST_F(MatchTypeTest, CaptureOfTupleWithTypeParameterSplitsItsConstraint)
{
  struct
  {
    const char* method;
    // The other member of the pattern is the same with T2 iso in place of @.
    const char* pattern;
  } const cases[] = {
    {"f[T: (C ref | U8)](x: (T, U8))", "(@, U8)"},
    {"f[T: (C ref | U8)](x: ((U16, (T, U8)), U8))", "((U16, (@, U8)), U8)"},
    {"f[S: (C ref | U8), T: S](x: (T, U8))", "(@, U8)"},
    {"f[T: Members](x: (T, U8))", "(@, U8)"},
    {"f[T: (C ref | U8)](h: Holder[T] box, x: None = None)", "(@, U8)"}
  };

  for(const auto& c : cases)
  {
    for(const char* cover : {"T1 box", "U8"})
    {
      auto with = [&](const char* type) {
        std::string r = c.pattern;
        return r.replace(r.find('@'), 1, type);
      };

      bool in_field = strstr(c.method, "Holder") != NULL;
      std::string src = "trait T1\ntrait T2\nclass C is (T1 & T2)\n"
        "type Members is (C ref | U8)\n"
        "class Holder[A]\n"
        "  let pair: (A, U8)\n"
        "  new create(a: A) => pair = (consume a, 1)\n"
        "primitive P\n"
        "  fun " + std::string(c.method) + " =>\n"
        "    match " + (in_field ? "h.pair" : "x") + "\n"
        "    | let y: (" + with(cover) + " | " + with("T2 iso") + ") => None\n"
        "    end";
      SCOPED_TRACE(src);

      if(strcmp(cover, "T1 box") == 0)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
      }

      TearDown();
      SetUp();
    }
  }
}

// Each kind of pattern that takes a tuple in another layout reaches code
// generation.
TEST_F(MatchTypeTest, WholeTupleInAnotherLayoutCompiles)
{
  struct
  {
    const char* operand;
    const char* value;
    const char* cases;
  } const cases[] = {
    {"((U64 | None), Bool)", "(U64(1), true)", "let p: Combos => 1"},
    {"((U64 | None), Bool)", "(None, true)", "let _: Combos => 1"},
    {"((U64 | None), Bool)", "(U64(1), true)", "let p: Pair => 1 else 2"},
    {"((U64 | None), Bool)", "(U64(1), true)", "Probe => 1 else 2"},
    {"(((U64 | None), Bool) | String)", "(U64(1), true)",
      "let p: Combos => 1 | let s: String => 2"},
    {"(((U64 | None), Bool) | F32)", "F32(1)",
      "let p: PairOrF32 => 1 | (None, let b: Bool) => 2"},
    {"(((U64 | None), Bool), U8)", "((U64(1), true), 1)",
      "(let p: Combos, _) => 1"},
    {"(((U64 | None), Bool), U8)", "((U64(1), true), 1)",
      "(Probe, _) => 1 else 2"},
    {"(Any val, Bool)", "(U64(1), true)", "let p: Pair => 1 else 2"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "type Pair is (U64, Bool)\n"
      "type Combos is ((U64, Bool) | (None, Bool))\n"
      "type PairOrF32 is (Pair | F32)\n"
      "class val Probe\n"
      "  new val create() => None\n"
      "  fun eq(that: Combos): Bool => true\n"
      "primitive P\n"
      "  fun f(x: " + std::string(c.operand) + "): U8 =>\n"
      "    match x | " + c.cases + " end\n"
      "actor Main\n"
      "  new create(env: Env) => P.f(" + c.value + ")\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "ir"));
  }
}

// A ((U8 | NoSup), Bool) isn't an Any, but its values with a U8 are.
TEST_F(MatchTypeTest, EmptyInterfaceTakesTheTuplesWithinIt)
{
  const std::string head =
    "class \\nosupertype\\ val NoSup\n"
    "  new val create() => None\n"
    "interface val E1\n"
    "interface val E2\n"
    "type S is ((U8 | NoSup), Bool)\n"
    "type AnyOrPair is (Any val | (NoSup, Bool))\n"
    "primitive P\n"
    "  fun f(x: S): U8 =>\n"
    "    match \\exhaustive\\ x\n";
  const std::string tail =
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f((U8(1), true)); P.f((NoSup, true))\n";

  for(const char* cases : {
    "    | let a: Any val => 1\n    | (let n: NoSup, _) => 2\n",
    "    | (let n: NoSup, _) => 2\n    | let a: Any val => 1\n",
    "    | (let n: NoSup, _) => 2\n    | let a: (E1 & E2) => 1\n",
    "    | let a: AnyOrPair => 1\n"})
  {
    SCOPED_TRACE(cases);
    DO(test_compile((head + cases + tail).c_str(), "ir"));
  }

  const char* errs[] = {"match marked \\exhaustive\\ is not exhaustive", NULL};
  DO(test_expected_errors(
    (head + "    | let a: Any val => 1\n" + tail).c_str(), "expr", errs));
}

TEST_F(MatchTypeTest, SplitOpensTypeParametersInAtMost256Steps)
{
  // From V2 on, the bound of each type parameter names the two before it, so
  // the number of types to open grows exponentially.
  std::string prefix =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class Foo\n"
    "class P[V0: C ref, V1: C ref";

  for(int i = 2; i < 16; i++)
  {
    prefix += ", V" + std::to_string(i) + ": (V" + std::to_string(i - 1) +
      " | V" + std::to_string(i - 2) + " | Foo ref)";
  }

  prefix += "]\n  fun f(x: ";
  std::string suffix =
    ") =>\n"
    "    match x\n"
    "    | let y: (T1 box | T2 val) => None\n"
    "    end";
  std::string src = prefix + "V8" + suffix;
  TEST_COMPILE(src.c_str());

  src = prefix + "V15" + suffix;
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this capture violates capabilities",
    " stands for stopped at its limit, which counts combinations"));
}

TEST_F(MatchTypeTest, ErrorFramesNameTheLimitOfTheCoverageCheck)
{
  std::string types;
  std::string leaves;
  std::string covering;
  std::string covered;

  for(int i = 0; i < 300; i++)
  {
    std::string name = std::to_string(i);
    types += "type W" + name + " is U8\n";
    leaves += ", W" + name;
    covering += ", OrU16[val->T]";
    covered += ", OrU16[T]";
  }

  // From V2 on, the bound of each type parameter names the two before it, so
  // the number of bounds to check grows as the Fibonacci numbers do. T2 ref
  // covers one half of the classes, and T3[U8] ref the other half, so each one
  // is checked.
  std::string params = "[V0: X0 val, V1: X1 val";

  for(int i = 0; i < 24; i++)
  {
    std::string name = std::to_string(i);
    types += "class X" + name + " is (T1 & " + ((i % 2) ? "T2" : "T3[U8]") +
      ")\n";

    if(i > 1)
      params += ", V" + name + ": (V" + std::to_string(i - 1) + " | V" +
        std::to_string(i - 2) + " | X" + name + " val)";
  }

  params += "]";
  const coverage_case_t within =
    {params.c_str(), "T1 ref", "(V8 | T2 ref | T3[U8] ref)", false, NULL};
  std::string src = types + coverage_program(within);
  TEST_COMPILE(src.c_str());

  // The first member covers the second one, but only a check of each element
  // shows it, and that opens the aliases.
  std::string tuples = "((Foo val, Any val" + leaves + ") | (Foo ref, AN" +
    leaves + "))";
  std::string generic_tuples = "((Foo val" + covering + ") | (Foo ref" +
    covered + "))";
  const coverage_case_t cases[] = {
    {params.c_str(), "T1 ref", "(V23 | T2 ref | T3[U8] ref)", false, NULL},
    {"", "Any val", tuples.c_str(), true, NULL},
    {"[T: Foo ref]", "Any val", generic_tuples.c_str(), true, NULL}
  };

  for(const coverage_case_t& c : cases)
  {
    src = types + coverage_program(c);
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "this capture violates capabilities",
      "the check of whether another member of the pattern covers this one "
      "stopped before it decided"));

    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
  }

  // The check of a member that needs an ephemeral operand has the same limit.
  std::string iso_tuples = "((Foo val, Any val" + leaves + ") | (Foo iso, AN" +
    leaves + "))";
  const coverage_case_t iso = {"", "Any val", iso_tuples.c_str(), false, NULL};
  src = types + coverage_program(iso);
  TEST_ERRORS_1(src.c_str(), "this capture may be unsound");
}

// Aliases O0..O<depth> and P0..P<depth>. O<i> is (O<i-1>, S), a tuple whose
// last element is the union S. P<i> is the union of (P<i-1>, String ref) and
// (P<i-1>, String val). With `generic`, P0 also holds the type parameter T,
// and the P aliases take it as a type argument.
static std::string nested_union_aliases(int depth, bool generic)
{
  std::string tp = generic ? "[T]" : "";
  std::string src = "type S is (String ref | String val)\n"
    "type O0 is S\n";
  src += "type P0" + tp + " is (String ref | String val" +
    (generic ? " | T" : "") + ")\n";

  for(int i = 1; i <= depth; i++)
  {
    std::string prev = std::to_string(i - 1);
    std::string cur = std::to_string(i);
    src += "type O" + cur + " is (O" + prev + ", S)\n";
    src += "type P" + cur + tp + " is ((P" + prev + tp +
      ", String ref) | (P" + prev + tp + ", String val))\n";
  }

  return src;
}

// P<depth> of nested_union_aliases, written without aliases.
static std::string nested_union_pattern(int depth)
{
  std::string pattern = "(String ref | String val)";

  for(int i = 1; i <= depth; i++)
    pattern = "((" + pattern + ", String ref) | (" + pattern +
      ", String val))";

  return pattern;
}

// A match of O6 splits it into 128 alternatives, and each alternative shares
// its first element with another alternative. When those elements' results
// are reused, the count of computed matches stays within a small multiple of
// 128. Without that reuse, each alternative's elements are matched again
// against each level of the pattern, and the count is far above each bound.

TEST_F(MatchTypeTest, SplitReusesMatchesOfSharedElements)
{
  // The nested unions are nodes of the pattern that the match starts with.
  // The two copies of each nested union are separate nodes that don't share
  // results, so this match computes more than a match with P6.
  std::string src = nested_union_aliases(6, false) +
    "interface Test\n"
    "  fun z(op: O6, pat: " + nested_union_pattern(6) + ")";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(16 * 128));
}

TEST_F(MatchTypeTest, NestedSplitsOfDeniedOperandShareOneLimit)
{
  // Each level nests a tuple in a tuple. No member of a pattern covers another
  // for a C1 ref, so each split fails at each level. With a limit for each
  // split, the number of matches multiplies with each level.
  std::string types =
    "type A0 is (C2 val | C1 ref)\n"
    "type P0 is (C1 val | C2 val)\n";
  const int depth = 8;

  for(int i = 1; i <= depth; i++)
  {
    std::string prev = std::to_string(i - 1);
    std::string cur = std::to_string(i);
    types += "type A" + cur + " is ((A" + prev + ", A" + prev +
      ") | C2 val | C1 ref)\n"
      "type P" + cur + " is ((P" + prev + ", P" + prev +
      ") | C1 val | C2 val)\n";
  }

  std::string src =
    "class C1\n"
    "class C2\n" + types +
    "interface Test\n"
    "  fun z(op: A8, pat: P8)";

  TEST_COMPILE(src.c_str());
  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(depth * 1024));
}

TEST_F(MatchTypeTest, SplitMatchesMembersOfNestedAliasesOnce)
{
  // Each alias adds a class to the one before it. T2 val denies each alias as a
  // whole, so the operand is split. If each alias were matched as a whole
  // first, each match would unfold the aliases before it again, and each class
  // would be matched once for each alias that holds it.
  const int depth = 40;
  std::string types;
  std::string pattern = "(T2 val";

  for(int i = 0; i < depth; i++)
  {
    std::string cur = std::to_string(i);
    std::string prev = (i > 0) ? "O" + std::to_string(i - 1) : "U8";
    types += "trait S" + cur + "\n"
      "class C" + cur + " is (S" + cur + " & T2)\n"
      "type O" + cur + " is (" + prev + " | C" + cur + " ref)\n";
    pattern += " | S" + cur + " box";
  }

  std::string src =
    "trait T2\n" + types +
    "interface Test\n"
    "  fun z(op: (O" + std::to_string(depth - 1) + " | None), pat: " + pattern +
    "))";

  TEST_COMPILE(src.c_str());
  size_t before = typealias_unfold_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(typealias_unfold_count() - before, (size_t)(2 * depth * depth));
}

TEST_F(MatchTypeTest, SplitReusesMatchesOfSharedElementsInPatternAlias)
{
  // The nested unions are unfolded from aliases during the match.
  std::string src = nested_union_aliases(6, false) +
    "interface Test\n"
    "  fun z(op: O6, pat: P6)";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(4 * 128));
}

TEST_F(MatchTypeTest, SplitReusesMatchesOfSharedElementsWithTypeParameter)
{
  // The unfolded patterns hold a type parameter, which is compared by its
  // definition.
  std::string src = nested_union_aliases(6, true) +
    "class C[T: U8 val]\n"
    "  fun z(op: O6, pat: P6[T]) => None";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(4 * 128));
}

TEST_F(MatchTypeTest, ExtractableReusesMatchesOfSharedElements)
{
  // As SplitReusesMatchesOfSharedElements, for the match that code
  // generation uses when it traces a value.
  std::string src = nested_union_aliases(6, false) +
    "interface Test\n"
    "  fun z(op: O6, pat: " + nested_union_pattern(6) + ")";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(16 * 128));
}

TEST_F(MatchTypeTest, ExtractableReusesMatchesOfSharedElementsInPatternAlias)
{
  std::string src = nested_union_aliases(6, false) +
    "interface Test\n"
    "  fun z(op: O6, pat: P6)";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(4 * 128));
}

TEST_F(MatchTypeTest, ExtractableKeepsResultForEachUnfoldedPattern)
{
  // As UnionMatchKeepsResultForEachUnfoldedPattern, for the match that code
  // generation uses when it traces a value.
  const char* src =
    "type A1 is (String ref | String val)\n"
    "type A2 is (U8 | U16)\n"
    "interface Test\n"
    "  fun z(\n"
    "    op: ((String ref | String val), (String ref | String val)),\n"
    "    pat: ((A1, A2) | U32))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("op"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, UnionMatchKeepsResultForEachNestedPattern)
{
  // Operand elements written the same way are matched against both nested
  // unions. They match the first and not the second.
  const char* src =
    "interface Test\n"
    "  fun z(\n"
    "    op: ((String ref | String val), (String ref | String val)),\n"
    "    pat: (((String ref | String val), (U8 | U16)) | U32))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, UnionMatchKeepsResultForEachUnfoldedPattern)
{
  const char* src =
    "type A1 is (String ref | String val)\n"
    "type A2 is (U8 | U16)\n"
    "interface Test\n"
    "  fun z(\n"
    "    op: ((String ref | String val), (String ref | String val)),\n"
    "    pat: ((A1, A2) | U32))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, UnionMatchKeepsResultForEachOperand)
{
  // Both operand elements are matched against Q. The first matches it and
  // the second doesn't.
  const char* src =
    "type Q is (String ref | String val)\n"
    "interface Test\n"
    "  fun z(\n"
    "    op: ((String ref | String val), (U8 | U16)),\n"
    "    pat: ((Q, Q) | U32))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, ErrorFramesNameTheDeniedMemberOfNestedOperandUnion)
{
  // The error frames name the denied member, E ref, of the second element.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "class G[A: Any #read]\n"
    "  fun f(v: (A, (C ref | E ref))) =>\n"
    "    match v\n"
    "    | let x: ((A, (T1 box | T2 val)) | U32) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: ((A #read, (T1 box | T2 val)) | U32 val)",
    "matching E ref with T2 val^ could violate capabilities",
    "matching E ref with (T1 box^ | T2 val^) could violate capabilities",
    "matching (A #read, E ref) with (A #read ^, (T1 box^ | T2 val^)) "
    "could violate capabilities",
    "matching (A #read, (C ref | E ref)) with "
    "((A #read ^, (T1 box^ | T2 val^)) | U32 val^) could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, UnionMatchDoesNotReuseResultsOfEarlierMatch)
{
  // If results outlived a match, a later match would reuse them and compute
  // fewer matches.
  std::string src = nested_union_aliases(3, false) +
    "interface Test\n"
    "  fun z(op: O3, pat: P3)";

  TEST_COMPILE(src.c_str());

  size_t counts[3];

  for(size_t i = 0; i < 3; i++)
  {
    size_t before = matchtype_union_match_count();
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
    counts[i] = matchtype_union_match_count() - before;
  }

  ASSERT_GT(counts[0], (size_t)0);
  ASSERT_EQ(counts[0], counts[1]);
  ASSERT_EQ(counts[0], counts[2]);
}

TEST_F(MatchTypeTest, ExtractableDoesNotReuseResultsOfEarlierMatch)
{
  // As UnionMatchDoesNotReuseResultsOfEarlierMatch, for the match that code
  // generation uses when it traces a value. The nested unions are nodes of the
  // pattern, so they are the same nodes in each match.
  std::string src = nested_union_aliases(3, false) +
    "interface Test\n"
    "  fun z(op: O3, pat: " + nested_union_pattern(3) + ")";

  TEST_COMPILE(src.c_str());

  size_t counts[3];

  for(size_t i = 0; i < 3; i++)
  {
    size_t before = matchtype_union_match_count();
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_extractable(type_of("op"), type_of("pat"), NULL, &opt));
    counts[i] = matchtype_union_match_count() - before;
  }

  ASSERT_GT(counts[0], (size_t)0);
  ASSERT_EQ(counts[0], counts[1]);
  ASSERT_EQ(counts[0], counts[2]);
}

TEST_F(MatchTypeTest, CantUnfoldNestedTupleAliasesPastBudget)
{
  // A12 unfolds to nested tuples with 2^12 U8 leaves. The check stops
  // unfolding it past the budget, and the denial for the whole operand
  // stands.
  std::string aliases = "type A0 is U8\n";

  for(int i = 1; i <= 12; i++)
  {
    aliases += "type A" + std::to_string(i) + " is (A" +
      std::to_string(i - 1) + ", A" + std::to_string(i - 1) + ")\n";
  }

  std::string src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n" + aliases +
    "primitive P\n"
    "  fun f(v: ((A12, (C ref | U8)) | None)) =>\n"
    "    match v\n"
    "    | let x: ((Any val, T1 box) | (Any val, T2 val)) => None\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanMatchTupleOutOfAnyVal)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: Any val) =>\n"
    "    match x\n"
    "    | (let m: U8, let n: U8) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchTupleOutOfAnyBox)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any box) =>\n"
    "    match x\n"
    "    | (let c: C box, let d: C box) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchTupleOutOfReadTypeParam)
{
  // Any #read is ref, val or box, never tag.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #read](x: A) =>\n"
    "    match x\n"
    "    | (let m: Any box, let n: Any box) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchAliasedTypeParamAsItself)
{
  // T! is tag when T is iso, and U! is box when U is trn, so neither match can
  // give a T or a U.
  const char* src =
    "interface Test\n"
    "  fun z[T: Any #send, U: Any trn](op: T!, pat: T, trn_op: U!,\n"
    "    trn_pat: U)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("trn_op"), type_of("trn_pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, MatchTypeParamAsItselfWhenAliasingKeepsItsCap)
{
  // S! is S when S is #share, and an unaliased T matches T.
  const char* src =
    "interface Test\n"
    "  fun z[T: Any #send, S: Any #share](plain: T, pat: T, share_op: S!,\n"
    "    share_pat: S)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("plain"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("share_op"), type_of("share_pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CantUnaliasSendTypeParamWithAs)
{
  // With T = A iso, x can hold an A val, and the result would be an A iso.
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun unalias[T: A #send](x: (T! | None)): T ? =>\n"
    "    consume x as T";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantUnaliasSendTypeParamWithMatch)
{
  // With T = A iso, x can hold an A val, and y would be an A iso.
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun unalias[T: A #send](x: (T! | None)): T ? =>\n"
    "    match consume x\n"
    "    | let y: T => consume y\n"
    "    else error end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, TupleWithStructNeverMatchesAnyTag)
{
  // A struct has no supertype, so no value of an Any tag is this tuple.
  const char* src =
    "struct S\n"
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any tag) =>\n"
    "    match x\n"
    "    | (let s: S tag, let c: C tag) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CantBypassAnyBoxCapWithNosupertypeValuePattern)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "  var v: U32 = 0\n"
    "primitive MutEq\n"
    "  fun eq(that: Foo ref): Bool =>\n"
    "    that.v = 99\n"
    "    true\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, NoSup))) =>\n"
    "    match x\n"
    "    | (MutEq, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyBoxCapWithNosupertypeCapture)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, NoSup))) =>\n"
    "    match x\n"
    "    | (let foo: Foo ref, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyBoxCapWithNosupertypeFirst)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "  var v: U32 = 0\n"
    "primitive MutEq\n"
    "  fun eq(that: Foo ref): Bool =>\n"
    "    that.v = 99\n"
    "    true\n"
    "primitive P\n"
    "  fun f(x: (Any box | (NoSup, Foo ref))) =>\n"
    "    match x\n"
    "    | (let n: NoSup, MutEq) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyIsoAliasCompatWithNosupertype)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo iso, Foo iso, NoSup))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo iso, let b: Foo iso, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyIsoFlatRefValAliasWithNosupertypeVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo ref, Foo val, NoSup val))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo ref, let b: Foo val, let n: NoSup val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyIsoCrossNestedAliasWithNosupertypeVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo ref, (Foo val, NoSup val)))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo ref, (let b: Foo val, let n: NoSup val)) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyIsoAliasWithNosupertypeLeaf)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo iso, NoSup ref))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo iso, let n: NoSup ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyTrnAliasCompatWithNosupertype)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any trn | (Foo trn, Foo ref, NoSup))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo trn, let b: Foo ref, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, StructTupleBesideAnyBox)
{
  // No value of Any has a struct in it. The tuple can only come from the other
  // member of the union.
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "struct PairStruct\n"
    "primitive P\n"
    "  fun f(x: (Any box | (PairStruct, NoSup))) =>\n"
    "    match x\n"
    "    | (let s: PairStruct, let n: NoSup) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, StructTupleBesideAnyBoxStructLast)
{
  // No value of Any has a struct in it. The tuple can only come from the other
  // member of the union.
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "struct PairStruct\n"
    "primitive P\n"
    "  fun f(x: (Any box | (NoSup, PairStruct))) =>\n"
    "    match x\n"
    "    | (let n: NoSup, let s: PairStruct) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCastAnyIsoEphemeralTupleWithNosupertype)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo iso, Foo iso, NoSup))) ? =>\n"
    "    (consume x) as (Foo iso^, Foo iso^, NoSup)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastAnyIsoRefValTupleWithNosupertypeVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo ref, Foo val, NoSup val))) ? =>\n"
    "    (consume x) as (Foo ref, Foo val, NoSup val)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, StandaloneAnyValNosupertypeTupleReportsRejectFrame)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: Any val) =>\n"
    "    match x\n"
    "    | (let u: U32, let n: NoSup val) => None\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  const char* frame0[] = {
    "match type: Any val",
    "pattern type: (U32 val, NoSup val)",
    "Any val cannot match (U32 val^, NoSup val^): the element NoSup val^ is "
    "not a subtype of Any val",
    "Any val cannot match NoSup val^: NoSup isn't a subtype of Any",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CanMatchCompatibleNosupertypeTupleFromAnyUnion)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f1(x: (Any val | (U32, NoSup val))) =>\n"
    "    match x\n"
    "    | (let u: U32, let n: NoSup val) => None\n"
    "    end\n"
    "  fun f2(x: (Any box | (Foo box, NoSup))) =>\n"
    "    match x\n"
    "    | (let f: Foo box, let n: NoSup) => None\n"
    "    end\n"
    "  fun f3(x: (Any iso | (Foo val, NoSup val))) =>\n"
    "    match consume x\n"
    "    | (let f: Foo val, let n: NoSup val) => None\n"
    "    end\n"
    "  fun f4(x: (Any iso | (Foo iso, NoSup tag))) =>\n"
    "    match consume x\n"
    "    | (let f: Foo iso, let n: NoSup tag) => None\n"
    "    end\n"
    "  fun f5(x: (Any box | (Foo ref, NoSup))) =>\n"
    "    match x\n"
    "    | (_, let n: NoSup) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantSplitAliasedAnyTrnIntoRefAndValInterfaces)
{
  const char* src =
    "primitive P\n"
    "  fun f(a: Any trn) =>\n"
    "    let y = a\n"
    "    match y\n"
    "    | (let r: Any ref, let v: Any val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, PatternUnionWithStructTupleCapFirst)
{
  // No value of Any has a struct in it, so a value goes to the Any box in the
  // pattern.
  const char* src =
    "struct PairStruct\n"
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | NoSup)) =>\n"
    "    match x\n"
    "    | let y: (Any box | (Foo ref, PairStruct)) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, PatternUnionWithStructTupleStructFirst)
{
  // No value of Any has a struct in it, so a value goes to the Any box in the
  // pattern.
  const char* src =
    "struct PairStruct\n"
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | NoSup)) =>\n"
    "    match x\n"
    "    | let y: (Any box | (PairStruct, Foo ref)) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, ExtractablePreservesDiscriminatedNosupertypeTracing)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "struct S\n"
    "interface Test\n"
    "  fun z(\n"
    "    any_tag: Any tag,\n"
    "    any_box: Any box,\n"
    "    any_iso: Any iso,\n"
    "    disc_u: ((U32, Any tag) | (String, (U32, NoSup iso))),\n"
    "    val_u: (Any val | (Foo iso, NoSup val)),\n"
    "    iso_u: (Any iso | (Foo iso, NoSup val)),\n"
    "    dc_nosup: (U32, NoSup val),\n"
    "    dc_foo_tag: (U32, Foo tag),\n"
    "    nested_dc_nosup: (U32, (U32, NoSup val)),\n"
    "    nested_dc_nosup_iso: (U32, (U32, NoSup iso)),\n"
    "    st_nosup: (S val, NoSup val),\n"
    "    rf_nosup: (Foo ref, NoSup val),\n"
    "    foo_dc: (Foo iso, U32),\n"
    "    foo_foo: (Foo iso, Foo iso),\n"
    "    foo_nosup: (Foo iso, NoSup ref))";

  TEST_COMPILE(src);

  ast_t* dc_nosup = type_of("dc_nosup");
  ast_t* dc_nosup_0 = ast_child(dc_nosup);
  REPLACE(&dc_nosup_0, NODE(TK_DONTCARETYPE));

  ast_t* dc_foo_tag = type_of("dc_foo_tag");
  ast_t* dc_foo_tag_0 = ast_child(dc_foo_tag);
  REPLACE(&dc_foo_tag_0, NODE(TK_DONTCARETYPE));

  ast_t* nested_dc_nosup = type_of("nested_dc_nosup");
  ast_t* nested_0 = ast_child(nested_dc_nosup);
  ast_t* nested_1_0 = ast_child(ast_sibling(nested_0));
  REPLACE(&nested_0, NODE(TK_DONTCARETYPE));
  REPLACE(&nested_1_0, NODE(TK_DONTCARETYPE));

  ast_t* nested_dc_nosup_iso = type_of("nested_dc_nosup_iso");
  ast_t* nested_iso_0 = ast_child(nested_dc_nosup_iso);
  ast_t* nested_iso_1_0 = ast_child(ast_sibling(nested_iso_0));
  REPLACE(&nested_iso_0, NODE(TK_DONTCARETYPE));
  REPLACE(&nested_iso_1_0, NODE(TK_DONTCARETYPE));

  ast_t* foo_dc = type_of("foo_dc");
  ast_t* foo_dc_1 = ast_childidx(foo_dc, 1);
  REPLACE(&foo_dc_1, NODE(TK_DONTCARETYPE));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("any_tag"), dc_nosup, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("any_tag"), nested_dc_nosup, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("any_tag"), dc_foo_tag, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("any_tag"), type_of("rf_nosup"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("any_iso"), foo_dc, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_iso"), type_of("foo_foo"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("any_iso"), type_of("foo_foo"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_iso"), type_of("foo_nosup"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("any_iso"), type_of("foo_nosup"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("any_tag"), type_of("st_nosup"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("any_box"), type_of("rf_nosup"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("disc_u"), nested_dc_nosup_iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("val_u"), dc_nosup, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("iso_u"), foo_dc, NULL, &opt));
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "  var n: U64 = 1\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastRefTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)): Any val ? =>\n"
    "    x as Any val";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantValueMatchRefTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive CheckAnyVal\n"
    "  fun eq(that: Any val): Bool => true\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | CheckAnyVal => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureBoxTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo box, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureBoxTupleInUnionAsAnyRef)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo box, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureTagTupleInUnionAsAnyBox)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo tag, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any box => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureValTupleInUnionAsAnyRef)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo val, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureNestedRefTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (((Foo ref, U32), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureTupleOfUnionWithRefInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (((U32 | Foo ref), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsEmptyInterface)
{
  const char* src =
    "class Foo\n"
    "interface Empty\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Empty val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsEmptyInterfaceIsect)
{
  const char* src =
    "class Foo\n"
    "interface EmptyA\n"
    "interface EmptyB\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: (EmptyA val & EmptyB val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsTopAlias)
{
  const char* src =
    "class Foo\n"
    "type TopVal is Any val\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: TopVal => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsThisArrowAnyVal)
{
  const char* src =
    "class Foo\n"
    "class P\n"
    "  fun box f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: this->Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsAnyValTypeParam)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any val](x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: A => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, StandaloneRefTupleVsAnyValReportsCapDenial)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Foo ref, Bool)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureTupleIsectWithAnyBoxAsAnyVal)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U8, Bool) & Any box)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  const char* errs[] = {
    "(U8 val, Bool val) is a tuple type, so it can't be a member of an "
      "intersection type: only traits and interfaces can",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, DirectTupleVsNonEmptyInterfaceReportsRejectHint)
{
  const char* src =
    "interface HasX\n"
    "  fun x(): U8\n"
    "primitive P\n"
    "  fun f(t: (U8, Bool)) =>\n"
    "    match t\n"
    "    | let a: HasX val => None\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_tuple_msg = false;
  bool saw_hint = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "the match type is a tuple") != NULL)
      saw_tuple_msg = true;
    if(strstr(f->msg, "pattern type were an empty interface") != NULL)
      saw_hint = true;
  }

  ASSERT_TRUE(saw_tuple_msg);
  ASSERT_TRUE(saw_hint);
}

TEST_F(MatchTypeTest, CantCaptureNonEphemeralIsoTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(u: ((Foo iso, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastNonEphemeralIsoTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(u: ((Foo iso, Bool) | F32)): Any val ? =>\n"
    "    u as Any val";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureNonEphemeralTrnTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(u: ((Foo trn, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastNonEphemeralTrnTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(u: ((Foo trn, Bool) | F32)): Any val ? =>\n"
    "    u as Any val";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureAliasedIsoTupleDirectlyAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(a: Foo iso) =>\n"
    "    match (true, a)\n"
    "    | let x: Any val => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_eph_hint = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "subcap were more ephemeral") != NULL)
      saw_eph_hint = true;
  }

  ASSERT_TRUE(saw_eph_hint);
}

TEST_F(MatchTypeTest, CantCaptureNonLastIsoTupleElementAsAnyValHasEphHint)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(a: Foo iso) =>\n"
    "    match (a, true)\n"
    "    | let x: Any val => None\n"
    "    end";

  DO(test_expected_error_with_frame(src, "expr",
    "this capture violates capabilities", "subcap were more ephemeral"));
}

TEST_F(MatchTypeTest, ViewpointOperandErrorNamesTheCaseAConsumeDoesNotFix)
{
  // `w` can be an iso, which a consume fixes, or a val, which it doesn't.
  const char* src =
    "class C\n"
    "class Holder\n"
    "  fun box f(w: this->C iso) =>\n"
    "    match w\n"
    "    | let y: C iso => None\n"
    "    end";

  DO(test_expected_error_with_frame(src, "expr",
    "this capture violates capabilities",
    "matching C val with C iso^ could violate capabilities"));
}

TEST_F(MatchTypeTest, CantCastAliasedIsoTupleDirectlyAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(a: Foo iso): Any val ? =>\n"
    "    (true, a) as Any val";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantValueMatchAliasedIsoTupleDirectlyAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive CheckAnyVal\n"
    "  fun eq(that: Any val): Bool => true\n"
    "primitive P\n"
    "  fun f(a: Foo iso) =>\n"
    "    match (true, a)\n"
    "    | CheckAnyVal => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureMixedEphemeralIsoTupleAsAnyIso)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "primitive P\n"
    "  fun f(a: Foo iso, b: Bar iso) =>\n"
    "    match (consume b, a)\n"
    "    | let x: Any iso => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureMixedEphemeralTrnTupleAsAnyTrn)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "primitive P\n"
    "  fun f(a: Foo trn, b: Bar trn) =>\n"
    "    match (consume b, a)\n"
    "    | let x: Any trn => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureMixedEphemeralIsoTupleInUnionAsAnyIso)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "primitive P\n"
    "  fun f(cond: Bool, a: Foo iso, b: Bar iso, c: Foo iso) =>\n"
    "    match if cond then (consume b, a) else consume c end\n"
    "    | let x: Any iso => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantAsCastAnyIsoToPairwiseIncompatibleTuple)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: Any iso): (Foo iso^, Foo iso^) ? =>\n"
    "    (consume x) as (Foo iso, Foo iso)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantAsCastAnyIsoToRefValTuple)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: Any iso): (Foo ref, Foo val) ? =>\n"
    "    (consume x) as (Foo ref, Foo val)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantAsCastAnyTrnToTwoTrnTuple)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: Any trn): (Foo trn^, Foo trn^) ? =>\n"
    "    (consume x) as (Foo trn, Foo trn)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, BareLambdaRejectedAgainstAnyValInMatchType)
{
  const char* src =
    "class Foo\n"
    "interface Test\n"
    "  fun z(\n"
    "    bare_fn: @{(): None},\n"
    "    bare_tup: (@{(): None}, Bool),\n"
    "    bare_ref_tup: (Foo ref, @{(): None}),\n"
    "    bare_union: ((@{(): None}, Bool) | F32),\n"
    "    bare_ref_union: ((Foo ref, @{(): None}) | F32),\n"
    "    any_val: Any val)";

  TEST_COMPILE(src);

  errorframe_t errf = NULL;
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("bare_fn"), type_of("any_val"), &errf, &opt));
  ASSERT_NE(errf, nullptr);
  errorframe_discard(&errf);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("any_val"), type_of("bare_fn"), NULL, &opt));

  errf = NULL;
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("bare_tup"), type_of("any_val"), &errf, &opt));
  ASSERT_NE(errf, nullptr);
  errorframe_discard(&errf);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("bare_ref_tup"), type_of("any_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("bare_union"), type_of("any_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("bare_ref_union"), type_of("any_val"), NULL, &opt));
}

TEST_F(MatchTypeTest, BareLambdaInTuplePatternForTypeParameter)
{
  // A tuple with a bare lambda in it can be the type argument of a type
  // parameter that has no type in its constraint. The bare lambda itself can't
  // be, outside of some builtin types.
  const char* never = "this pattern can never match";
  const char* unsafe = "this capture violates capabilities";

  struct
  {
    const char* typeparam;
    const char* operand;
    const char* pattern;
    const char* error;
  } cases[] =
  {
    {"A", "A!", "(let f: F, let x: Any tag)", NULL},
    {"A: #any", "A!", "(let f: F, let x: Any tag)", NULL},
    {"A: #read", "A", "(let f: F, let x: Any box)", NULL},
    {"A: #share", "A", "(let f: F, let x: U8 tag)", NULL},
    {"A: #send", "A!", "(let f: F, let x: Any tag)", NULL},
    {"A: #alias", "A", "(let f: F, let x: Any tag)", NULL},
    {"A: #any*", "A!", "(let f: F, let x: Any tag)", NULL},
    {"A: #send*", "A!", "(let f: F, let x: Any tag)", NULL},
    {"A: #share", "A", "((let f: F, let x: U8 tag), let y: U8 tag)", NULL},
    {"A: #share", "A", "(let f: F, let g: F)", NULL},
    {"A: #share", "(A | None)", "(let f: F, let x: U8 tag)", NULL},
    {"A: #share", "(A, U8)", "((let f: F, let x: U8 tag), let y: U8)", NULL},
    {"A: #share", "A", "(let f: @{(U8): U8}, let x: U8 tag)", NULL},
    {"A: #read", "this->A", "(let f: F, let x: C box)", NULL},
    {"A: B, B: #share", "A", "(let f: F, let x: U8 tag)", NULL},

    // The second tuple has the bare lambda, so the first one, which can't,
    // doesn't decide it.
    {"A: #share", "((A, U8) | (F, U8))", "(let f: F, let x: U8)", NULL},

    // The other element decides it.
    {"A: #share", "A", "(let f: F, let x: C ref)", unsafe},
    {"A: #read", "A", "(let f: F, let x: C val)", unsafe},
    {"A: #share", "A", "((let f: F, let x: C ref), let y: U8 tag)", unsafe},

    // No type argument has a bare lambda there.
    {"A: #share", "(A, U8)", "(let f: F, let x: U8)", never},
    {"A: Any val", "A", "(let f: F, let x: U8)", never},
    {"A: (#share & Any)", "A", "(let f: F, let x: U8 tag)", never},
    {"A: Any #any", "A!", "(let f: F, let x: Any tag)", never},
    {"A: #share", "Any val", "(let f: F, let x: U8)", never}
  };

  for(auto& c : cases)
  {
    for(bool is_as : {false, true})
    {
      std::string pattern = c.pattern;

      if(is_as)
      {
        // Leave out each `let` and name, so that the captures become a type.
        for(const char* capture : {"let f: ", "let g: ", "let x: ", "let y: "})
        {
          size_t at = pattern.find(capture);

          if(at != std::string::npos)
            pattern.erase(at, strlen(capture));
        }
      }

      std::string src = "type F is @{(U8): U8}\nclass C\nclass K[" +
        std::string(c.typeparam) + "]\n  fun m(v: " + c.operand + ") ? =>\n" +
        (is_as ? ("    v as " + pattern + "\n    error\n") :
        ("    match v\n    | " + pattern + " => None\n    else error end\n"));
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }
}

TEST_F(MatchTypeTest, CanMatchCapabilitySafeTuplesAgainstEmptyInterfaces)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "struct PairStruct\n"
    "trait EmptyTrait\n"
    "class ImplEmptyTrait is EmptyTrait\n"
    "trait SomeTrait\n"
    "  fun m()\n"
    "interface SomeInterface\n"
    "  fun m()\n"
    "interface Empty\n"
    "interface EmptyA\n"
    "interface EmptyB\n"
    "type MyAnyRef is Any ref\n"
    "type MyAnyIsoAliased is MyAnyRef iso!\n"
    "type AliasedT[T] is T!\n"
    "type PairMixed[T] is (T!, Foo iso^)\n"
    "type NestedPairMixed[T] is PairMixed[T]\n"
    "primitive CheckAnyVal\n"
    "  fun eq(that: Any val): Bool => true\n"
    "trait OtherTrait\n"
    "  fun other()\n"
    "class SendGenericHolder[T: SomeTrait iso, X: (T & OtherTrait iso)]\n"
    "  fun as_aliased_tp_isect(x: (X! | NoSup)): X! ? =>\n"
    "    x as X!\n"
    "  fun as_aliased_isect(\n"
    "    x: ((SomeTrait iso! & OtherTrait iso!) | NoSup))\n"
    "    : (SomeTrait tag & OtherTrait tag) ?\n"
    "  =>\n"
    "    x as (SomeTrait iso! & OtherTrait iso!)\n"
    "class SelfAliasGenericHolder[T: SomeTrait ref]\n"
    "  fun as_self_aliased_tp(x: (T! | NoSup)): T ? =>\n"
    "    x as T!\n"
    "class DualGenericHolder[T: SomeTrait iso, U: OtherTrait tag]\n"
    "  fun as_mixed_tp_eph(x: (T! | U | NoSup)): (T! | U^) ? =>\n"
    "    (consume x) as (T! | U^)\n"
    "class GenericHolder[T: SomeTrait #any]\n"
    "  fun as_aliased_tp(x: (T! | NoSup)): T! ? =>\n"
    "    x as T!\n"
    "  fun as_aliased_tp_alias(x: (T! | NoSup)): T! ? =>\n"
    "    x as AliasedT[T]\n"
    "  fun as_aliased_tp_union(x: (T! | U32 | NoSup)): (T! | U32) ? =>\n"
    "    x as (T! | U32)\n"
    "  fun box as_this_aliased_tp(x: (this->T! | NoSup)): this->T! ? =>\n"
    "    x as this->T!\n"
    "  fun as_mixed_union_iso(x: (T! | Foo iso | NoSup)): (T! | Foo iso) ? =>\n"
    "    (consume x) as (T! | Foo iso)\n"
    "  fun as_mixed_union_iso_eph(x: (T! | Foo iso | NoSup))\n"
    "    : (T! | Foo iso^) ?\n"
    "  =>\n"
    "    (consume x) as (T! | Foo iso^)\n"
    "  fun as_mixed_pair_alias(x: ((T!, Foo iso) | NoSup))\n"
    "    : (T!, Foo iso^) ?\n"
    "  =>\n"
    "    (consume x) as NestedPairMixed[T]\n"
    "class ValGenericHolder[T: Any val]\n"
    "  fun match_val_tp_tuple(u: ((T, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "class IsoGenericHolder[T: Any iso]\n"
    "  fun match_eph_tp_tuple(t: T) =>\n"
    "    match (consume t, true)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "class BoxView\n"
    "  fun box consumed_tuple_this_iso(a: Foo iso, b: Bar iso)\n"
    "    : (this->Any iso^ | None)\n"
    "  =>\n"
    "    match (consume a, consume b)\n"
    "    | let x: this->Any iso => consume x\n"
    "    end\n"
    "  fun box consumed_tuple_this_trn(a: Foo trn, b: Bar trn)\n"
    "    : (this->Any trn^ | None)\n"
    "  =>\n"
    "    match (consume a, consume b)\n"
    "    | let x: this->Any trn => consume x\n"
    "    end\n"
    "  fun box cast_this_aliased_any_iso(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : this->Any tag ?\n"
    "  =>\n"
    "    x as this->Any iso!\n"
    "primitive P\n"
    "  fun direct_val(t: (U8, Bool)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun direct_bool(b: Bool): Any val =>\n"
    "    match \\exhaustive\\ b\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun direct_bool_isect(b: Bool): (EmptyA val & EmptyB val) =>\n"
    "    match \\exhaustive\\ b\n"
    "    | let a: (EmptyA val & EmptyB val) => a\n"
    "    end\n"
    "  fun direct_tuple_bool_isect(t: (U8, Bool))\n"
    "    : (EmptyA val & EmptyB val)\n"
    "  =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: (EmptyA val & EmptyB val) => a\n"
    "    end\n"
    "  fun direct_empty(t: (U8, Bool)): Empty val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Empty val => a\n"
    "    end\n"
    "  fun direct_box(t: (Foo ref, Bar val)): Any box =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any box => a\n"
    "    end\n"
    "  fun direct_tag(t: (Foo ref, Bar val)): Any tag =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any tag => a\n"
    "    end\n"
    "  fun consumed_iso_as_val(a: Foo iso) =>\n"
    "    match (consume a, true)\n"
    "    | let x: Any val => None\n"
    "    end\n"
    "  fun consumed_trait_iso_as_val(a: SomeTrait iso) =>\n"
    "    match (consume a, true)\n"
    "    | let x: Any val => None\n"
    "    end\n"
    "  fun trait_val_tuple_as_val(t: (SomeTrait val, Bool)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let x: Any val => x\n"
    "    end\n"
    "  fun consumed_iface_trn_as_val(a: SomeInterface trn) =>\n"
    "    match (consume a, true)\n"
    "    | let x: Any val => None\n"
    "    end\n"
    "  fun aliased_trn_as_box(a: Foo trn) =>\n"
    "    match (a, true)\n"
    "    | let x: Any box => None\n"
    "    end\n"
    "  fun aliased_iso_as_tag(a: Foo iso) =>\n"
    "    match (a, true)\n"
    "    | let x: Any tag => None\n"
    "    end\n"
    "  fun consumed_iso_tuple(a: Foo iso, b: Bar iso): Any iso^ =>\n"
    "    match \\exhaustive\\ (consume a, consume b)\n"
    "    | let x: Any iso => consume x\n"
    "    end\n"
    "  fun consumed_trn_tuple(a: Foo trn, b: Bar trn): Any trn^ =>\n"
    "    match \\exhaustive\\ (consume a, consume b)\n"
    "    | let x: Any trn => consume x\n"
    "    end\n"
    "  fun nested_val(t: ((U8, Bool), String)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun tuple_of_union(t: ((U8 | String), Bool)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun empty_isect(t: (Empty val & Any val)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun union_with_nosup(x: ((U8, Bool) | NoSup val)): (Any val | None) =>\n"
    "    match x\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun cast_union_with_nosup(x: ((U8, Bool) | NoSup val)): Any val ? =>\n"
    "    x as Any val\n"
    "  fun cast_aliased_any_iso(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : Any tag ?\n"
    "  =>\n"
    "    x as Any iso!\n"
    "  fun cast_aliased_any_trn(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : Any box ?\n"
    "  =>\n"
    "    x as Any trn!\n"
    "  fun cast_cap_override_alias(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : Any tag ?\n"
    "  =>\n"
    "    x as MyAnyIsoAliased\n"
    "  fun cast_union_backfill(x: ((Foo ref, Bool) | F32 | NoSup val))\n"
    "    : (F32 | Any tag) ?\n"
    "  =>\n"
    "    x as (F32 | Any iso!)\n"
    "  fun cast_union_trailing(x: ((Foo ref, Bool) | F32 | NoSup val))\n"
    "    : (Any tag | F32) ?\n"
    "  =>\n"
    "    x as (Any iso! | F32)\n"
    "  fun cast_isect_aliased(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : (EmptyA tag & EmptyB tag) ?\n"
    "  =>\n"
    "    x as (EmptyA tag & EmptyB iso!)\n"
    "  fun cast_tuple_in_union_aliased(x: ((Foo trn, Foo val) | NoSup val))\n"
    "    : ((Foo box, Foo val) | None) ?\n"
    "  =>\n"
    "    x as ((Foo trn!, Foo val) | None)\n"
    "  fun empty_trait_rejects_ref_tuple(\n"
    "    x: ((Foo ref, Bool) | ImplEmptyTrait val))\n"
    "  =>\n"
    "    match x\n"
    "    | let a: EmptyTrait val => None\n"
    "    end\n"
    "  fun value_pat_direct(t: (U8, Bool)) =>\n"
    "    match t\n"
    "    | CheckAnyVal => None\n"
    "    end\n"
    "  fun nosup_tuple_in_union(x: ((Foo ref, NoSup ref) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun struct_tuple_in_union(x: ((Foo ref, PairStruct ref) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun as_tuple_with_any(x: ((Foo ref, Any val) | None))\n"
    "    : (Foo ref, Any val) ?\n"
    "  =>\n"
    "    x as (Foo ref, Any val)\n"
    "  fun as_tuple_widening_to_any(x: ((Foo ref, U8) | None))\n"
    "    : (Foo ref, Any val) ?\n"
    "  =>\n"
    "    x as (Foo ref, Any val)\n"
    "  fun as_any_iso_compat_iso_tag(x: Any iso): (Foo iso^, Bar tag) ? =>\n"
    "    (consume x) as (Foo iso^, Bar tag)\n"
    "  fun as_any_iso_compat_val_val(x: Any iso): (Foo val, Bar val) ? =>\n"
    "    (consume x) as (Foo val, Bar val)\n"
    "  fun as_any_iso_compat_dontcare(x: Any iso): Foo iso^ ? =>\n"
    "    (consume x) as (Foo iso^, _)\n"
    "  fun as_any_trn_compat_ref_ref(x: Any trn): (Foo ref, Bar ref) ? =>\n"
    "    (consume x) as (Foo ref, Bar ref)\n"
    "  fun non_ephemeral_val_and_consumed_iso(u: U8, a: Foo iso) =>\n"
    "    match (u, consume a)\n"
    "    | let x: Any val => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCaptureNonEphemeralTraitTupleAsAnyVal)
{
  const char* src =
    "trait SomeTrait\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f(a: SomeTrait iso) =>\n"
    "    match (true, a)\n"
    "    | let x: Any val => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_eph_hint = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "subcap were more ephemeral") != NULL)
      saw_eph_hint = true;
  }

  ASSERT_TRUE(saw_eph_hint);
}

TEST_F(MatchTypeTest, CantCaptureNonEphemeralInterfaceTrnTupleAsAnyVal)
{
  const char* src =
    "interface SomeInterface\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f(u: ((SomeInterface trn, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let x: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureInterfaceRefTupleInUnionAsAnyVal)
{
  const char* src =
    "interface SomeInterface\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f(u: ((SomeInterface ref, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let x: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureMixedEphemeralTraitIsoTupleAsAnyIso)
{
  const char* src =
    "trait SomeTrait\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f(a: SomeTrait iso, b: SomeTrait iso) =>\n"
    "    match (consume b, a)\n"
    "    | let x: Any iso => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureNestedTupleFollowedByNonEphemeralIsoAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(a: Foo iso) =>\n"
    "    match ((U8(1), true), a)\n"
    "    | let x: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, StandaloneNosupTupleVsAnyValReportsElementRejectFrame)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(t: (Foo ref, NoSup ref)) =>\n"
    "    match t\n"
    "    | let a: Any val => None\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_elem_reject = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "the element NoSup ref cannot match Any val") != NULL)
      saw_elem_reject = true;
  }

  ASSERT_TRUE(saw_elem_reject);
}

TEST_F(MatchTypeTest, CantAsCastAnyTagToTupleWithStruct)
{
  const char* src =
    "class Foo\n"
    "struct PairStruct\n"
    "primitive P\n"
    "  fun f(x: Any tag): (Foo ref, PairStruct ref) ? =>\n"
    "    x as (Foo ref, PairStruct ref)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, AsErrorsNameTheTypesTheWayMatchDoes)
{
  // The match type is the type of the expression, and the pattern type is the
  // type that it's cast to.
  const char* cap_src =
    "class A\n"
    "primitive P\n"
    "  fun f(x: (A ref | None)): A val ? =>\n"
    "    x as A val\n";

  const char* cap_errs[] = {"this capture violates capabilities", NULL};
  const char* cap_frame[] = {
    "match type: (A ref | None val)",
    "pattern type: A val",
    "matching A ref with A val could violate capabilities",
    "matching (A ref | None val) with A val could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL
  };
  const char** cap_frames[] = {cap_frame, NULL};
  DO(test_expected_error_frames(cap_src, "expr", cap_errs, cap_frames));
}

// A view of a view can be a box, so it can't be captured as a val.
TEST_F(MatchTypeTest, ViewOfViewCapturedAsVal)
{
  const char* ok_src =
    "class C\n"
    "class Foo\n"
    "  fun box method[A: Con #read](x: this->(A->C box)) =>\n"
    "    match x\n"
    "    | let v: C box => None\n"
    "    end";

  TEST_COMPILE(ok_src);

  const char* src =
    "class C\n"
    "class Foo[B: Con #read]\n"
    "  fun box method[A: Con #read](x: this->(A->C box)) =>\n"
    "    match x\n"
    "    | let v: C val => None\n"
    "    end\n"
    "  fun box in_tuple[A: Con #read](x: (this->(A->C box), U8)) =>\n"
    "    match x\n"
    "    | (let v: C val, let n: U8) => None\n"
    "    end\n"
    "  fun box class_param(x: this->(B->C ref)): C ref ? =>\n"
    "    x as C ref";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL};
  const char* method_frame[] = {
    "match type: this->A #read->C box",
    "pattern type: C val",
    "could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char* tuple_frame[] = {
    "match type: (this->A #read->C box, U8 val)",
    "pattern type: (C val, U8 val)",
    "could violate capabilities",
    "could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char* class_frame[] = {
    "match type: this->B #read->C ref",
    "pattern type: C ref",
    "could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {method_frame, tuple_frame, class_frame, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CantCapturePartiallyEphemeralTupleAsThisArrowAnyIso)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class Box\n"
    "  fun box steal_ref(a: Foo ref, b: Bar iso): (this->Any iso^ | None) =>\n"
    "    match (a, consume b)\n"
    "    | let x: this->Any iso => consume x\n"
    "    end\n"
    "  fun box steal_iso(a: Foo iso, b: Bar iso): (this->Any iso^ | None) =>\n"
    "    match (consume b, a)\n"
    "    | let x: this->Any iso => consume x\n"
    "    end\n"
    "  fun box steal_nested(a: Foo iso, b: Bar iso, c: Bar iso)\n"
    "    : (this->Any iso^ | None)\n"
    "  =>\n"
    "    match (consume c, (consume b, a))\n"
    "    | let x: this->Any iso => consume x\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantCapturePartiallyEphemeralTupleAsThisArrowAnyTrn)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class Box\n"
    "  fun box steal(a: Foo trn, b: Bar trn): (this->Any trn^ | None) =>\n"
    "    match (consume b, a)\n"
    "    | let x: this->Any trn => consume x\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantAsCastAliasedAnyIsoToForgeAnyVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun via_iso(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as Any iso!\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_trn(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as Any trn!\n"
    "    | let a: Any val => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantAsCastAliasedTupleToForgeIncompatibleRefs)
{
  const char* src =
    "trait Mut\n"
    "  fun ref m()\n"
    "class Foo is Mut\n"
    "  fun ref m() => None\n"
    "primitive P\n"
    "  fun via_trn(a: Any iso) ? =>\n"
    "    match (consume a) as (Foo trn!, Foo val)\n"
    "    | (let m: Mut ref, let v: Foo val) => None\n"
    "    end\n"
    "  fun via_iso(a: Any iso) ? =>\n"
    "    match (consume a) as (Foo iso!, Foo iso!)\n"
    "    | (let m: Mut ref, let v: Foo val) => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantAsCastTypeAliasOfAnyIsoAliasedToForgeAnyVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "type AliasedAnyIso is Any iso!\n"
    "primitive P\n"
    "  fun f(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as AliasedAnyIso\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantAsCastAliasedTypeParamToUnaliased)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "trait SomeTrait\n"
    "  fun m()\n"
    "trait OtherTrait\n"
    "  fun other()\n"
    "type AliasedT[T] is T!\n"
    "class SendC[T: SomeTrait iso, X: (T & OtherTrait iso)]\n"
    "  fun forge_isect(x: (X! | NoSup)): X ? =>\n"
    "    x as X!\n"
    "class TrnC[T: SomeTrait trn]\n"
    "  fun forge_trn(x: (T! | NoSup)): T ? =>\n"
    "    x as T!\n"
    "class SendCapC[T: SomeTrait #send]\n"
    "  fun forge_send(x: (T! | NoSup)): T ? =>\n"
    "    x as T!\n"
    "class C[T: SomeTrait #any]\n"
    "  fun forge(x: (T! | NoSup)): T ? =>\n"
    "    x as T!\n"
    "  fun forge_alias(x: (T! | NoSup)): T ? =>\n"
    "    x as AliasedT[T]\n"
    "  fun forge_union(x: (T! | U32 | NoSup)): (T | U32) ? =>\n"
    "    x as (T! | U32)\n"
    "  fun box forge_arrow(x: (this->T! | NoSup)): this->T ? =>\n"
    "    x as this->T!";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantAsCastCompoundAliasedNominalsToForgeAnyVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "interface EmptyA\n"
    "interface EmptyB\n"
    "type MyAnyRef is Any ref\n"
    "type MyAnyIsoAliased is MyAnyRef iso!\n"
    "class Box\n"
    "  fun box via_arrow(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as this->Any iso!\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "primitive P\n"
    "  fun via_union_backfill(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as (F32 | Any iso!)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_union_trailing(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as (Any iso! | F32)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_isect(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as (EmptyA tag & EmptyB iso!)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_cap_override_alias(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as MyAnyIsoAliased\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_tuple_in_union(u: ((Foo trn, Foo val) | NoSup val)) ? =>\n"
    "    match u as ((Foo trn!, Foo val) | None)\n"
    "    | (let m: Foo ref, let v: Foo val) => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantCaptureUnconstrainedGenericUnionWithTupleAsT)
{
  const char* src =
    "class Container[T: Any #any]\n"
    "  fun pick(): (T^ | (T^, U32)) ? => error\n"
    "  fun take() ? =>\n"
    "    match pick()?\n"
    "    | let v: T => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureNonNominalTupleElementsInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "trait Tr\n"
    "type RefFoo is Foo ref\n"
    "class ReadHolder[T: Any #read]\n"
    "  fun f(u: ((T, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "class IsoHolder[T: Any iso]\n"
    "  fun f(t: T) =>\n"
    "    match (t, true)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "class BoxHolder\n"
    "  fun box f(u: ((this->Foo, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "primitive P\n"
    "  fun via_alias(u: ((RefFoo, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_isect(u: (((Tr ref & Any ref), Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, ExhaustiveBoolAgainstNonSupertypeFails)
{
  const char* src =
    "interface EmptyA\n"
    "interface HasX\n"
    "  fun x(): U8\n"
    "class Foo is HasX\n"
    "  fun x(): U8 => 0\n"
    "primitive P\n"
    "  fun against_iface(x: (Bool | Foo val)) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | let a: HasX val => None\n"
    "    end\n"
    "  fun against_isect(x: (Bool | Foo val)) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | let a: (EmptyA val & HasX val) => None\n"
    "    end";

  const char* errs[] = {
    "match marked \\exhaustive\\ is not exhaustive",
    "match marked \\exhaustive\\ is not exhaustive",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, DirectTupleVsEmptyTraitReportsRejectHint)
{
  const char* src =
    "trait EmptyTrait\n"
    "primitive P\n"
    "  fun f(t: (U8, Bool)) =>\n"
    "    match t\n"
    "    | let a: EmptyTrait val => None\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_hint = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "pattern type were an empty interface") != NULL)
      saw_hint = true;
  }

  ASSERT_TRUE(saw_hint);
}

TEST_F(MatchTypeTest, TupleOfUnionWithNosupCapturedAsAnyVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(t: ((U8 | NoSup val), Bool)) =>\n"
    "    match t\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, ExtractableIgnoresWeakerTupleNextToAnyUnionMember)
{
  const char* src =
    "class Foo\n"
    "interface Test\n"
    "  fun z(\n"
    "    top_u: ((Foo tag, Bool) | Any val),\n"
    "    any_val: Any val,\n"
    "    nested_u: (((Foo tag, Bool), U8) | (Any val, U8)),\n"
    "    any_val_dc: (Any val, U8))";

  TEST_COMPILE(src);

  ast_t* any_val_dc = type_of("any_val_dc");
  ast_t* dc_slot = ast_childidx(any_val_dc, 1);
  REPLACE(&dc_slot, NODE(TK_DONTCARETYPE));

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("top_u"), type_of("any_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("top_u"), type_of("any_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("nested_u"), any_val_dc, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("nested_u"), any_val_dc, NULL, &opt));
}

// A pattern type that is iso^ or trn^ for some type arguments is rejected, as
// the reified iso^ or trn^ pattern type is.
TEST_F(MatchTypeTest, EphemeralCaptureOfSendTypeParam)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  const char* frame[] = {
    "match type: T #send ^",
    "pattern type: T #send ^",
    "the pattern type, or an element of it, is iso^ or trn^ for some type "
    "arguments or receiver, and a pattern can't have such a type",
    NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// A pattern type that is iso^ or trn^ itself gets no note about type
// arguments.
TEST_F(MatchTypeTest, EphemeralCaptureOfIsoHasNoTypeParamNote)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f(x: Inner iso): String =>\n"
    "    match consume x\n"
    "    | let y: Inner iso^ => \"matched\"\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  const char* frame[] = {
    "match type: Inner iso^",
    "pattern type: Inner iso^",
    NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, EphemeralCaptureMaybeUniqueForms)
{
  const char* src =
    "class Inner\n"
    "type Eph[X] is X^\n"
    "class C[A: Inner #send]\n"
    "  fun box this_arrow(x: A): String =>\n"
    "    match consume x\n"
    "    | let y: this->A^ => \"matched\"\n"
    "    end\n"
    "primitive P\n"
    "  fun any[T: Inner #any](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun tuple[T: Inner #send](x: (T, U8)): String =>\n"
    "    match consume x\n"
    "    | (let y: T^, let z: U8) => \"matched\"\n"
    "    end\n"
    "  fun union[T: Inner #send](x: (T | None)): String =>\n"
    "    match consume x\n"
    "    | let y: (T^ | None) => \"matched\"\n"
    "    end\n"
    "  fun alias[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: Eph[T] => \"matched\"\n"
    "    end\n"
    "  fun dontcare[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let _: T^ => \"matched\"\n"
    "    end\n"
    "  fun bound[A: Inner #send, T: A](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: ref->T^ => \"matched\"\n"
    "    end\n"
    "  fun iso_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: iso->T^ => \"matched\"\n"
    "    end\n"
    "  fun trn_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: trn->T^ => \"matched\"\n"
    "    end\n"
    "  fun alias_left[B: Con iso, T: Inner #send](x: (T | None))\n"
    "  : String =>\n"
    "    match consume x\n"
    "    | let y: (B->T^ | None) => \"matched\"\n"
    "    end\n"
    "  fun narrowed[T: Inner #any](x: T): String =>\n"
    "    iftype T <: Inner #send then\n"
    "      match consume x\n"
    "      | let y: T^ => \"matched\"\n"
    "      end\n"
    "    else \"no\" end";

  const char* msg = "this pattern can never match";
  const char* errs[] =
    {msg, msg, msg, msg, msg, msg, msg, msg, msg, msg, msg, msg, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A value pattern's type is the type of its eq() parameter.
TEST_F(MatchTypeTest, EphemeralValuePatternOfSendTypeParam)
{
  const char* src =
    "class Inner\n"
    "class Matcher[A: Inner #send]\n"
    "  fun eq(that: A^): Bool => true\n"
    "primitive P\n"
    "  fun f[A: Inner #send](m: Matcher[A] box, x: A): String =>\n"
    "    match consume x\n"
    "    | m => \"matched\"\n"
    "    else\n"
    "      \"no\"\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, EphemeralCaptureNeverUniqueCompiles)
{
  const char* src =
    "class Inner\n"
    "type Eph[X] is X^\n"
    "class C[A: Inner #read]\n"
    "  fun box this_arrow(x: this->A): String =>\n"
    "    match x\n"
    "    | let y: this->A^ => \"matched\"\n"
    "    end\n"
    "primitive P\n"
    "  fun read[T: Inner #read](x: T): String =>\n"
    "    match x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun share[T: Inner #share](x: T): String =>\n"
    "    match x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun alias_cap[T: Inner #alias](x: T): String =>\n"
    "    match x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun box_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: box->T^ => \"matched\"\n"
    "    end\n"
    "  fun val_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: val->T^ => \"matched\"\n"
    "    end\n"
    "  fun this_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: this->T^ => \"matched\"\n"
    "    end\n"
    "  fun ref_share[T: Inner #share](x: T): String =>\n"
    "    match x\n"
    "    | let y: ref->T^ => \"matched\"\n"
    "    end\n"
    "  fun ref_read[T: Inner #read](x: T): String =>\n"
    "    match x\n"
    "    | let y: ref->T^ => \"matched\"\n"
    "    end\n"
    "  fun alias_left[B: Con #read, T: Inner #share](x: (Inner val | None))\n"
    "  : String =>\n"
    "    match x\n"
    "    | let y: (B->T^ | None) => \"matched\"\n"
    "    end\n"
    "  fun share_left[B: Con val, T: Inner #send](x: (Inner val | None))\n"
    "  : String =>\n"
    "    match x\n"
    "    | let y: (B->T^ | None) => \"matched\"\n"
    "    end\n"
    "  fun aliased[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: Eph[T!] => \"matched\"\n"
    "    end\n"
    "  fun plain[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: T => \"matched\"\n"
    "    end\n"
    "  fun cast[T: Inner #send](x: (T | None)): T^ ? =>\n"
    "    (consume x) as T^";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, StructOutOfAnyNeverMatches)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(x: Any ref): S ref ? =>\n"
    "    x as S ref";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, StructCapabilitiesInTuple)
{
  // The descriptor doesn't have the capability.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(x: ((S val, U8) | (S ref, U8))) =>\n"
    "    match x\n"
    "    | (let s: S ref, let n: U8) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CaptureThroughBoxOfEphemeralIsoTypeParam)
{
  // Through a box, an iso^ is a tag.
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner iso](x: T): Bool =>\n"
    "    match consume x\n"
    "    | let y: box->T^ => true\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CaptureThroughRefOfEphemeralIsoTypeParamRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner iso](x: T): Bool =>\n"
    "    match consume x\n"
    "    | let y: ref->T^ => true\n"
    "    end\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

// GrowBare[P1] against LoopI stops at the subtype check's guard for expansive
// cycles, so could_overlap gives OVERLAP_INDETERMINATE for the pair. C
// provides LoopI, so C and LoopI can share a value, and D can't be a LoopI.
static const char* const stop_prelude =
  "primitive P1\n"
  "class W[X]\n"
  "interface LoopI\n"
  "  fun f(): LoopI\n"
  "class GrowBare[X]\n"
  "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
  "class C\n"
  "  fun f(): LoopI => C\n"
  "class D\n";

static std::string with_stop_prelude(const char* src)
{
  return std::string(stop_prelude) + src;
}

// Whether `frame` or a frame after it holds `text`.
static bool frames_hold(errormsg_t* frame, const char* text)
{
  for(errormsg_t* f = frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, text) != NULL)
      return true;
  }

  return false;
}

static const char* const stopped_note =
  "the check of whether these types can match stopped before it decided";
static const char* const stopped_advice =
  "this can happen with very large types, with long chains";
static const char* const no_proof_note =
  "the compiler can't rule out that these types match, so their capabilities "
  "must fit";

TEST_F(MatchTypeTest, SameClassConstraintsShareValues)
{
  // Two type parameters constrained by one class share a value when the
  // class's type arguments can be the same. See #7974.
  const char* src =
    "class Wrap[W]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[X: Any val, Y: Any val, S: String val, A: Wrap[X],\n"
    "    B: Wrap[Y], C: Wrap[U8], D: Wrap[S], E: (Wrap[X] | None),\n"
    "    F: Wrap[U16]]\n"
    "    (box_a: Box[A], box_b: Box[B], box_c: Box[C], box_d: Box[D],\n"
    "     box_e: Box[E], box_b_none: Box[(B | None)], box_f: Box[F])";

  TEST_COMPILE(src);

  // Wrap[X] and Wrap[Y]: X and Y can both be U8.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_a"), type_of("box_b"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_b"), type_of("box_a"), NULL, &opt));

  // Wrap[X] and Wrap[U8]: X can be U8.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_a"), type_of("box_c"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_c"), type_of("box_a"), NULL, &opt));

  // A union constraint: E can be (B | None).
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_e"), type_of("box_b_none"), NULL, &opt));

  // A is a Wrap, so it can't be (B | None).
  ASSERT_EQ(OVERLAP_NO,
    could_overlap(type_of("box_a"), type_of("box_b_none"), &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_a"), type_of("box_b_none"), NULL, &opt));

  // No type argument is both a Wrap[U8] and a Wrap[U16], but could_overlap
  // doesn't prove that for two type parameters.
  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("box_c"), type_of("box_f"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_c"), type_of("box_f"), NULL, &opt));
}

TEST_F(MatchTypeTest, CanMatchTypeParamsConstrainedBySameClass)
{
  // See #7974.
  const char* src =
    "class Wrap[W]\n"
    "class Box[T]\n"

    "primitive P\n"
    "  fun f[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]]\n"
    "    (x: (Box[A] | None)): Bool\n"
    "  =>\n"
    "    match x\n"
    "    | let y: Box[B] => true\n"
    "    else\n"
    "      false\n"
    "    end\n"

    "  fun g[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]]\n"
    "    (x: (Box[A] | None)): Box[B] ?\n"
    "  =>\n"
    "    x as Box[B]";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintSameEntityBinding)
{
  // A Pair[X, U8] is a Pair[String, X] only if X is both String and U8.
  // could_overlap doesn't prove that from the constraints of two type
  // parameters.
  const char* src =
    "class Pair[P, Q]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[X: Any val, A: Pair[X, U8], B: Pair[String, X]]\n"
    "    (box_a: Box[A], box_b: Box[B], pair_a: Pair[X, U8],\n"
    "     pair_b: Pair[String, X])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("pair_a"), type_of("pair_b"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_a"), type_of("box_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintSameEntitySelfReferential)
{
  // Comparing the constraints of A and B compares A with B again.
  const char* src =
    "class Pair[P, Q]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[X: Any val, A: Pair[A, X], B: Pair[B, U8]]\n"
    "    (box_a: Box[A], box_b: Box[B])";

  TEST_COMPILE(src);

  ASSERT_EQ(OVERLAP_MAYBE,
    could_overlap(type_of("box_a"), type_of("box_b"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_a"), type_of("box_b"), NULL, &opt));
}


// Whether G[A^] and G[A] are one type depends on A, so code generation decides.
// An iso^ and an iso beside a type parameter are always different.
TEST_F(MatchTypeTest, EphemeralTypeParamIsLeftToCodegen)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "class Two[X: #any*, Y: #any*]\n"
    "trait TA[X: #any*]\n"
    "trait TB\n"
    "class K[X] is TA[X]\n"
    "interface I[X]\n"
    "  fun f(): X\n"
    "trait FA[X]\n"
    "  fun f(): X\n"
    "interface Test\n"
    "  fun z[A](g: G[A], g_eph: G[A^],\n"
    "    two: Two[C iso, A], two_iso: Two[C iso^, A],\n"
    "    two_a: Two[C iso, A^], two_both: Two[C iso^, A^],\n"
    "    k: K[A], ta_eph: TA[A^], k_iso: K[C iso], ta_iso: TA[C iso^],\n"
    "    isect: (FA[G[A^] val] ref & TB ref), i: I[G[A] val],\n"
    "    isect_iso: (FA[G[C iso^] val] ref & TB ref), i_iso: I[G[C iso] val])";

  TEST_COMPILE(src);

  auto match = [this](const char* operand, const char* pattern)
  {
    return is_matchtype(type_of(operand), type_of(pattern), NULL, &opt);
  };

  EXPECT_EQ(MATCHTYPE_ACCEPT, match("g_eph", "g"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("g", "g_eph"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("two_a", "two"));
  EXPECT_EQ(MATCHTYPE_REJECT, match("two_iso", "two"));
  EXPECT_EQ(MATCHTYPE_REJECT, match("two_both", "two"));
  EXPECT_EQ(MATCHTYPE_REJECT, match("two_iso", "two_a"));

  EXPECT_EQ(MATCHTYPE_ACCEPT, match("k", "ta_eph"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("ta_eph", "k"));
  EXPECT_EQ(MATCHTYPE_REJECT, match("k_iso", "ta_iso"));

  EXPECT_EQ(MATCHTYPE_ACCEPT, match("isect", "i"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("i", "isect"));

  // The check finds no proof that an object can't be both.
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("isect_iso", "i_iso"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("i_iso", "isect_iso"));
}


// The check takes a type parameter to have any capability (could_overlap). So
// it accepts each of these pairs, also those that no type argument makes match,
// and code generation decides.
TEST_F(MatchTypeTest, EphemeralTypeArgsThatCanFitAreLeftToCodegen)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "trait T[X: #any*]\n"
    "trait T2[X] is T[X]\n"
    "class K[X] is T[X]\n"
    "class Both[X] is (T[C iso^] & T2[X])\n"
    "interface Test\n"
    "  fun z[A: C iso, B](g: G[A], g_iso: G[C iso], g_eph: G[C iso^],\n"
    "    k: K[A], t_iso: T[C iso], t_eph: T[C iso^], both: Both[B])";

  TEST_COMPILE(src);

  auto match = [this](const char* operand, const char* pattern)
  {
    return is_matchtype(type_of(operand), type_of(pattern), NULL, &opt);
  };

  EXPECT_EQ(MATCHTYPE_ACCEPT, match("g", "g_eph"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("g", "g_iso"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("k", "t_eph"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("t_eph", "k"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("both", "t_iso"));
}


// The capability of B->C iso depends on B, and that of this->C iso on the
// receiver, so some of these pairs can be one type. In `deep`, the ^ is inside
// a type argument that has no view, and that keeps the types apart. T is a
// trait, so an object can provide both t_this and t_this_eph.
TEST_F(MatchTypeTest, EphemeralTypeArgBehindAViewIsLeftToCodegen)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "trait T[X: #any*, Y]\n"
    "class K[B: Con #read, Y] is T[G[B->C iso^], Y]\n"
    "type View[B: Any #read] is B->C iso^\n"
    "interface Test\n"
    "  fun z[A, B: Con #read](g_b: G[B->C iso], g_b_eph: G[B->C iso^],\n"
    "    g_view: G[View[B]], g_this: G[this->C iso],\n"
    "    g_this_eph: G[this->C iso^], k: K[B, A], t_b: T[G[B->C iso], A],\n"
    "    deep: G[B->G[C iso]], deep_eph: G[B->G[C iso^]],\n"
    "    t_this: T[(C iso, this->C ref), U8],\n"
    "    t_this_eph: T[(C iso^, this->C ref), U8])";

  TEST_COMPILE(src);

  auto match = [this](const char* operand, const char* pattern)
  {
    return is_matchtype(type_of(operand), type_of(pattern), NULL, &opt);
  };

  EXPECT_EQ(MATCHTYPE_ACCEPT, match("g_b_eph", "g_b"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("g_view", "g_b"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("g_this_eph", "g_this"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("k", "t_b"));

  EXPECT_EQ(MATCHTYPE_REJECT, match("deep_eph", "deep"));
  EXPECT_EQ(MATCHTYPE_ACCEPT, match("t_this_eph", "t_this"));
}


// A Fit is an I[C iso, A] for every A, and never an I[C iso^, A].
TEST_F(MatchTypeTest, ClassIsNotAnInterfaceWithAnotherEphemeralTypeArg)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "interface I[X: #any*, Y]\n"
    "  fun f(): G[X] val\n"
    "  fun g(y: Y): U8\n"
    "class Fit\n"
    "  fun f(): G[C iso] val => recover G[C iso] end\n"
    "  fun g(y: Any tag): U8 => 1\n"
    "interface Test\n"
    "  fun z[A: Any tag](i: I[C iso^, A], i_iso: I[C iso, A], fit: Fit)";

  TEST_COMPILE(src);

  EXPECT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("i"), type_of("fit"), NULL, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("fit"), type_of("i"), NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("i_iso"), type_of("fit"), NULL, &opt));
}


// An interface that provides a trait isn't a subtype of it, so a class that
// provides only the interface isn't one either. See #7832.
TEST_F(MatchTypeTest, TraitThroughInterfaceNeverMatches)
{
  const char* prelude =
    "trait T\n"
    "interface I is T\n"
    "class C is I\n"
    "class D is T\n"
    "primitive P\n";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors((std::string(prelude) +
    "  fun f(c: C) =>\n"
    "    match c\n"
    "    | let t: T => None\n"
    "    end").c_str(), "expr", errs));

  DO(test_compile((std::string(prelude) +
    "  fun f(x: (C val | D ref)) =>\n"
    "    match x\n"
    "    | let t: T ref => None\n"
    "    end").c_str(), "expr"));
}


// K has a method with the name and the types of the interface's method, but
// its receiver must be ref, so no K is an I.
TEST_F(MatchTypeTest, InterfaceWithOtherReceiverCapNeverMatches)
{
  const char* src =
    "interface I\n"
    "  fun f(): U8\n"
    "class K[A]\n"
    "  fun ref f(): U8 => 1\n"
    "interface Test\n"
    "  fun z(k: K[U8] tag, i: I val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("k"), type_of("i"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable_subtype_only(type_of("k"), type_of("i"), &opt));
}


// Each type parameter is bound to a type that holds the one before it three
// times. The limit is far below 3 to the power of 20. See #7098.
TEST_F(MatchTypeTest, SharedBindingsAreComparedOnce)
{
  std::string params, operand, pattern = "U8";

  for(int side = 0; side < 2; side++)
  {
    std::string p = (side == 0) ? "A" : "B";

    for(int i = 1; i <= 20; i++)
    {
      std::string n = p + std::to_string(i);
      params += n + ", ";
      operand += n + ", ";

      if(i < 20)
        pattern += ", Bar[" + n + ", " + n + ", " + n + "]";
    }

    pattern += (side == 0) ? ", U8" : ", B20";
  }

  std::string foo;

  for(int i = 0; i <= 40; i++)
    foo += ((i == 0) ? "P" : ", P") + std::to_string(i);

  std::string src = "class Bar[Q0, Q1, Q2]\nclass Foo[" + foo + "]\n"
    "interface Test\n"
    "  fun z[" + params + "C](x: Foo[" + operand + "A20], y: Foo[" + pattern +
    "])";

  TEST_COMPILE(src.c_str());
  overlap_set_work_limit(100000);

  match_indet_t indet = {false, NULL, NULL};
  EXPECT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype_codegen(type_of("x"), type_of("y"), &indet, &opt));
  EXPECT_FALSE(indet.set);
  match_indet_clear(&indet);
}


TEST_F(MatchTypeTest, CantCaptureByCapabilityWithSameClassConstraints)
{
  // A and B can both be Wrap[U8], so a Box[B] ref capture would have to tell
  // a Box[A] val from a Box[B] ref by capability. See #7974.
  const char* src =
    "class Wrap[W]\n"
    "class Box[T]\n"

    "primitive P\n"
    "  fun f[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]]\n"
    "    (x: (Box[A] val | Box[B] ref))\n"
    "  =>\n"
    "    match x\n"
    "    | let y: Box[B] ref => None\n"
    "    end";

  DO(test_expected_error_with_frame(src, "expr",
    "this capture violates capabilities", no_proof_note));
}

TEST_F(MatchTypeTest, FalseNeverMatchShapesCompile)
{
  // Each match below can match, or the compiler finds no proof that it can't.
  // So none is an error.
  const char* src =
    // A Box[A] is a T[U8] when A is U8.
    "trait T[X]\n"
    "class Box[X] is T[X]\n"
    // The check of GrowBare[P1] against LoopI stops at the subtype check's
    // guard, so it can't prove that no LoopI is a GrowBare[P1].
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    // A can be the alias R, which equals Pair[R, (R | U8)].
    "class Pair[X, Y]\n"
    "type R is Pair[R, (R | U8)]\n"
    "class Wrap[X]\n"

    "primitive Q\n"
    "  fun p1[A: Any val](x: (T[U8] | None)) =>\n"
    "    match x\n"
    "    | let y: Box[A] => None\n"
    "    end\n"
    "  fun p3(x: (LoopI | None)) =>\n"
    "    match x\n"
    "    | let y: GrowBare[P1] => None\n"
    "    end\n"
    "  fun sibling[A](x: (Box[A] | None)) =>\n"
    "    match x\n"
    "    | let y: Box[Pair[A, (A | U8)]] => None\n"
    "    end\n"
    // A type argument's `^` on val doesn't make another type.
    "  fun eph(x: (Wrap[String val^] | None)) =>\n"
    "    match x\n"
    "    | let y: Wrap[String val] => None\n"
    "    end";

  TEST_COMPILE(src);
}

// No value has a struct's type and a type with another definition, so such a
// pair is a REJECT without a could_overlap call that can stop.
TEST_F(MatchTypeTest, StructPairKeepsRejectWhenOverlapStops)
{
  const char* src =
    "struct S\n"
    "  var x: USize = 0\n"
    "  new create() => None\n"
    "trait T\n"
    "class C is T\n"

    "interface Test\n"
    "  fun z(s: S ref, t: T ref, c: C ref)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("s"), type_of("t"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("s"), type_of("c"), NULL, &opt));

  overlap_set_work_limit(1);
  ASSERT_EQ(OVERLAP_INDETERMINATE,
    could_overlap(type_of("s"), type_of("t"), &opt));
  ASSERT_TRUE(overlap_limit_hit());

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("s"), type_of("t"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("s"), type_of("c"), NULL, &opt));
}

// No value has the types of two different concrete definitions, so such a pair
// is a REJECT without a could_overlap call that can stop.
TEST_F(MatchTypeTest, DistinctConcreteDefinitionsRejectWhenOverlapStops)
{
  const char* src =
    "class C[A]\n"
    "class D[A]\n"
    "primitive P\n"
    "actor Act\n"

    "interface Test\n"
    "  fun z(c: C[U8] ref, d: D[U8] ref, p: P, act: Act)";

  TEST_COMPILE(src);
  overlap_set_work_limit(1);
  ASSERT_EQ(OVERLAP_INDETERMINATE,
    could_overlap(type_of("c"), type_of("d"), &opt));

  const char* names[] = {"c", "d", "p", "act"};

  for(const char* a : names)
  {
    for(const char* b : names)
    {
      if(a == b)
        continue;

      match_indet_t indet = {false, NULL, NULL};
      EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype_codegen(type_of(a), type_of(b),
        &indet, &opt)) << a << " " << b;
      EXPECT_FALSE(indet.set) << a << " " << b;
      match_indet_clear(&indet);
    }
  }
}

// Two instances of one struct follow the rule for two instances of one class.
// With a proof that they differ, the pair is a REJECT, also when they differ
// only in a ^. When the check stops before it decides, the capabilities decide,
// and code generation gets the pair to report.
TEST_F(MatchTypeTest, SameStructFollowsTheClassRule)
{
  const char* src =
    "class C\n"
    "struct S[A: #any*]\n"
    "  var x: USize = 0\n"
    "  new create() => None\n"
    "type Eph is C iso^\n"

    "interface Test\n"
    "  fun z(iso_ref: S[C iso] ref, iso_tag: S[C iso] tag,\n"
    "    eph_ref: S[C iso^] ref, alias_ref: S[Eph] ref, u8_ref: S[U8] ref,\n"
    "    u16_ref: S[U16] ref)";

  TEST_COMPILE(src);
  match_indet_t indet = {false, NULL, NULL};

  ASSERT_EQ(OVERLAP_NO,
    could_overlap(type_of("iso_ref"), type_of("eph_ref"), &opt));

  for(const char* operand : {"iso_ref", "iso_tag"})
  {
    for(const char* pattern : {"eph_ref", "alias_ref"})
    {
      EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of(operand),
        type_of(pattern), NULL, &opt)) << operand << " " << pattern;
      EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of(pattern),
        type_of(operand), NULL, &opt)) << pattern << " " << operand;
    }
  }

  ASSERT_EQ(OVERLAP_NO,
    could_overlap(type_of("u8_ref"), type_of("u16_ref"), &opt));
  EXPECT_EQ(MATCHTYPE_REJECT,
    is_matchtype_codegen(type_of("u8_ref"), type_of("u16_ref"), &indet, &opt));
  EXPECT_FALSE(indet.set);
  EXPECT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("u8_ref"), type_of("u8_ref"), NULL, &opt));

  overlap_set_work_limit(1);
  ASSERT_EQ(OVERLAP_INDETERMINATE,
    could_overlap(type_of("u8_ref"), type_of("u16_ref"), &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype_codegen(type_of("u8_ref"), type_of("u16_ref"), &indet, &opt));
  EXPECT_TRUE(indet.set);
  match_indet_clear(&indet);
}

// When could_overlap stops before it decides, a capability denial gets a note
// that says so. When one type is a subtype of the other, it gets no note, and
// a match that the capabilities allow isn't undecided.
TEST_F(MatchTypeTest, DenialNotesStoppedOverlapCheck)
{
  const char* src =
    "class Wrap[W]\n"
    "trait Tr[T]\n"
    "interface In[T]\n"
    "  fun f(): T\n"
    "class Box[T] is Tr[T]\n"
    "  fun f(): T => f()\n"

    "interface Test\n"
    "  fun z[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]]\n"
    "    (box_a_val: Box[A] val, box_b_ref: Box[B] ref,\n"
    "     box_a_ref: Box[A] ref, tr_ref: Tr[A] ref, in_ref: In[A] ref)";

  TEST_COMPILE(src);
  overlap_set_work_limit(1);

  ASSERT_EQ(OVERLAP_INDETERMINATE,
    could_overlap(type_of("box_a_val"), type_of("box_b_ref"), &opt));
  ASSERT_TRUE(overlap_limit_hit());

  errorframe_t frame = NULL;
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("box_a_val"), type_of("box_b_ref"), &frame, &opt));
  EXPECT_TRUE(frames_hold(frame, stopped_note));
  EXPECT_TRUE(frames_hold(frame, stopped_advice));
  EXPECT_FALSE(frames_hold(frame, no_proof_note));
  // With `is`, the types can match, and the denial stays.
  EXPECT_FALSE(frames_hold(frame, "with `is`"));
  errorframe_discard(&frame);

  frame = NULL;
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("box_a_val"), type_of("box_a_ref"), &frame, &opt));
  EXPECT_FALSE(frames_hold(frame, stopped_note));
  EXPECT_FALSE(frames_hold(frame, stopped_advice));
  EXPECT_FALSE(frames_hold(frame, no_proof_note));
  errorframe_discard(&frame);

  // A value of a subtype has both types.
  const char* related[][2] = {
    {"box_a_ref", "box_a_ref"},
    {"box_a_ref", "tr_ref"}, {"tr_ref", "box_a_ref"},
    {"box_a_ref", "in_ref"}, {"in_ref", "box_a_ref"}
  };

  for(auto& pair : related)
  {
    ASSERT_EQ(OVERLAP_INDETERMINATE,
      could_overlap(type_of(pair[0]), type_of(pair[1]), &opt)) << pair[1];
    match_indet_t indet = {false, NULL, NULL};
    EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype_codegen(type_of(pair[0]),
      type_of(pair[1]), &indet, &opt)) << pair[0] << " " << pair[1];
    EXPECT_FALSE(indet.set) << pair[0] << " " << pair[1];
    match_indet_clear(&indet);
  }
}

// `as` reports a capability denial for two types that can share a value,
// although neither is a subtype of the other, and adds the note when
// could_overlap stopped before it decided.
TEST_F(MatchTypeTest, AsDenialOnPairWithoutProof)
{
  const char* src =
    "class Wrap[W]\n"
    "class Box[T]\n"

    "primitive P\n"
    "  fun f[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]]\n"
    "    (x: Box[A] val): Box[B] ref ?\n"
    "  =>\n"
    "    x as Box[B] ref";

  DO(test_expected_error_with_frame(src, "expr",
    "this capture violates capabilities", no_proof_note));
}

TEST_F(MatchTypeTest, AsDenialNotesStoppedOverlapCheck)
{
  std::string src = with_stop_prelude(
    "primitive P\n"
    "  fun f(x: LoopI box): GrowBare[P1] ref ? =>\n"
    "    x as GrowBare[P1] ref");

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this capture violates capabilities", stopped_note));
}

// Capture checks. A capture that needs an ephemeral operand fails on a
// non-ephemeral operand that can match it. Viewpoint-adapted `this->` captures
// are checked directly by is_matchtype (reporting violates_caps and
// stopped_advice when the overlap check stops). With SOUNDNESS_PARAMS, an A
// passes is_matchtype for a capture of type B!. capture_soundness_cap decides
// it: B! is a C iso when A and B are C iso^, and a C iso that isn't ephemeral
// can't be captured as one. It reports may_be_unsound when the overlap check
// stops and is_unsound otherwise.

#define SOUNDNESS_PARAMS "[A: C #any*, B: (A | None)]"

static const char* const may_be_unsound = "this capture may be unsound";
static const char* const is_unsound = "this capture is unsound";
static const char* const violates_caps = "this capture violates capabilities";

static bool error_frame_has(pass_opt_t* opt, const char* substr)
{
  for(errormsg_t* e = errors_get_first(opt->check.errors); e != NULL;
    e = e->next)
  {
    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
    {
      if(strstr(f->msg, substr) != NULL)
        return true;
    }
  }

  return false;
}

TEST_F(MatchTypeTest, UnsafeCaseNamesTypeParameterWithoutConstraint)
{
  const char* note = "can be any type, with any capability";
  struct
  {
    const char* method;
    const char* param;
  } const cases[] =
  {
    {"[A](x: (A | C val)) =>\n"
      "    match x\n"
      "    | let y: C val => None\n"
      "    end", "with [A: Any val]"},
    {"[A: Any val, B](x: (A | B)) =>\n"
      "    match x\n"
      "    | let y: A => None\n"
      "    end", "with [B: Any val]"},
    {"[A: #any](x: (A | C val)) =>\n"
      "    match x\n"
      "    | let y: C val => None\n"
      "    end", "with [A: Any val]"},

    // B has a constraint, so the note is for the one that has none.
    {"[A, B: A](x: (B | None)) =>\n"
      "    match x\n"
      "    | let y: B => None\n"
      "    end", "with [A: Any val]"},
    {"[A: Any #any](x: (A | C val)) =>\n"
      "    match x\n"
      "    | let y: C val => None\n"
      "    end", NULL},

    // The note is for the type parameter in the pattern first.
    {"[A, B](x: A) =>\n"
      "    match x\n"
      "    | let y: B => None\n"
      "    end", "with [B: Any val]"},

    // A constraint on A doesn't help.
    {"[A](x: (Array[A] ref | Array[A] val)) =>\n"
      "    match x\n"
      "    | let y: Array[A] ref => None\n"
      "    end", NULL},
    {"[A](x: Array[A] ref) =>\n"
      "    match x\n"
      "    | let y: Array[A] val => None\n"
      "    end", NULL},
    {"[A](x: (Array[A] ref | C ref)) =>\n"
      "    match x\n"
      "    | let y: C val => None\n"
      "    end", NULL},
    {"(x: (C ref | D val)) =>\n"
      "    match x\n"
      "    | let y: C val => None\n"
      "    end", NULL},
  };

  for(auto& c : cases)
  {
    std::string src = std::string(
      "class C\n"
      "class D\n"
      "primitive P\n"
      "  fun f") + c.method + "\n";
    SCOPED_TRACE(src);
    const char* errs[] = {violates_caps, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));

    if(c.param != NULL)
    {
      DO(check_frame_contains(0, note));
      DO(check_frame_contains(0, c.param));
    }
    else
    {
      ASSERT_FALSE(error_frame_has(&opt, note));
    }

    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, CaptureOnStoppedOverlapMayBeUnsound)
{
  std::string src = with_stop_prelude(
    "class Q\n"
    "  fun box f(x: (GrowBare[P1] iso | None)) =>\n"
    "    match x\n"
    "    | let t: this->LoopI iso => None\n"
    "    end");

  DO(test_expected_error_with_frame(src.c_str(), "expr", violates_caps,
    stopped_advice));

  TearDown();
  SetUp();

  std::string cap_src = with_stop_prelude(
    "class Q\n"
    "  fun box f" SOUNDNESS_PARAMS "\n"
    "    (x: ((GrowBare[P1] box, A) | (C box, A^)))\n"
    "  =>\n"
    "    match x\n"
    "    | (let a: LoopI box, let b: B!) => None\n"
    "    end");

  DO(test_expected_error_with_frame(cap_src.c_str(), "expr", may_be_unsound,
    stopped_advice));
}

TEST_F(MatchTypeTest, CaptureOnStoppedOverlapOfConsumedOperand)
{
  std::string src = with_stop_prelude(
    "class Q\n"
    "  fun box f(x: (GrowBare[P1] iso | None)) =>\n"
    "    match consume x\n"
    "    | let t: this->LoopI iso => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

// Each arm of a union operand is checked before any is reported, so an arm
// whose failure isn't definite doesn't hide a definite failure, in either
// order of the arms.
static std::string union_arms_src(const char* operand)
{
  return with_stop_prelude((std::string(
    "class Q\n"
    "  fun box f(x: ") + operand + ") =>\n"
    "    match x\n"
    "    | (let a: this->LoopI iso, let b: U8) => None\n"
    "    end").c_str());
}

TEST_F(MatchTypeTest, CaptureUnionArmDefiniteFailureWins)
{
  std::string src = union_arms_src("((GrowBare[P1] iso, U8) | (C iso, U8))");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = with_stop_prelude(
    "class Q\n"
    "  fun box f" SOUNDNESS_PARAMS "\n"
    "    (x: ((GrowBare[P1] box, A) | (C box, A)))\n"
    "  =>\n"
    "    match x\n"
    "    | (let a: LoopI box, let b: B!) => None\n"
    "    end");
  const char* cap_errs[] = {is_unsound, NULL};
  DO(test_expected_errors(cap_src.c_str(), "expr", cap_errs));
}

TEST_F(MatchTypeTest, CaptureUnionArmDefiniteFailureWinsReversed)
{
  std::string src = union_arms_src("((C iso, U8) | (GrowBare[P1] iso, U8))");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = with_stop_prelude(
    "class Q\n"
    "  fun box f" SOUNDNESS_PARAMS "\n"
    "    (x: ((C box, A) | (GrowBare[P1] box, A)))\n"
    "  =>\n"
    "    match x\n"
    "    | (let a: LoopI box, let b: B!) => None\n"
    "    end");
  const char* cap_errs[] = {is_unsound, NULL};
  DO(test_expected_errors(cap_src.c_str(), "expr", cap_errs));
}

// A capture of a tuple type. Position 0 can't be proved disjoint from its
// operand element, because that check stops, so it can't exempt position 1,
// whose definite failure becomes one that isn't definite. With a position 0
// that can't match, position 1 is exempt, and the union's other member matches
// the case.
TEST_F(MatchTypeTest, TupleCaptureEarlierStoppedPositionMarksLater)
{
  std::string src = with_stop_prelude(
    "type T[A] is (LoopI box, A)\n"
    "class Q\n"
    "  fun box f(x: ((GrowBare[P1] box, C iso) | (C box, C iso^))) =>\n"
    "    match x\n"
    "    | let t: T[this->LoopI iso] => None\n"
    "    end");

  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = with_stop_prelude(
    "type T[X: #any*] is (LoopI box, X)\n"
    "class Q\n"
    "  fun box f" SOUNDNESS_PARAMS "\n"
    "    (x: ((GrowBare[P1] box, A) | (C box, A^)))\n"
    "  =>\n"
    "    match x\n"
    "    | let t: T[B!] => None\n"
    "    end");

  const char* cap_errs[] = {may_be_unsound, NULL};
  DO(test_expected_errors(cap_src.c_str(), "expr", cap_errs));
}

TEST_F(MatchTypeTest, TupleCaptureEarlierDisjointPositionExemptsLater)
{
  std::string src = with_stop_prelude(
    "type T[A] is (LoopI box, A)\n"
    "class Q\n"
    "  fun box f(x: ((D box, C iso) | (C box, C iso^))) =>\n"
    "    match x\n"
    "    | let t: T[this->LoopI iso] => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchTypeTest, DisjointElementOfANestedTupleExemptsLater)
{
  // The operand and the type of the capture are both unions with None.
  static const struct
  {
    const char* operand;
    const char* capture;
    bool ok;
  } cases[] =
  {
    {"((U8, U8), C box)", "((E box, U8), C trn)", true},
    {"((U8, U8), C box)", "((U8, E box), C trn)", true},
    {"(((U8, U8), U8), C box)", "(((U8, E box), U8), C trn)", true},
    {"(Pair[U8, U8], C box)", "(Pair[U8, E box], C trn)", true},
    // The nested tuple can match.
    {"((U8, U8), C box)", "((U8, U8), C trn)", false},
    {"(Any val, C box)", "((E box, U8), C trn)", false},
    // For an Any, an element that no Any can be is no proof.
    {"(Any val, C box)", "((N val, U8), C trn)", false},
    // The element that can't match comes after a C trn.
    {"(C box, (U8, U8))", "(C trn, (E box, U8))", false},
    {"((C box, U8), U8)", "((C trn, E box), U8)", false},
    {"((C box, U8), C box)", "((C trn, E box), C trn)", false}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.operand) + " as " + c.capture);
    TearDown();
    SetUp();
    std::string src = std::string("type Pair[X, Y] is (X, Y)\n"
      "class C\n"
      "class E\n"
      "class \\nosupertype\\ N\n"
      "primitive P\n"
      "  fun f(x: (None | ") + c.operand + ")) =>\n"
      "    match consume x\n"
      "    | let y: (None | " + c.capture + ") => None\n"
      "    end";

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      const char* errs[] = {violates_caps, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

TEST_F(MatchTypeTest, DisjointElementOfANestedTuplePatternExemptsLater)
{
  // The first member can't match a nested pattern with a C, because it has an
  // N there. So an A that isn't ephemeral is never captured as a B!.
  static const struct
  {
    const char* first;
    const char* second;
    const char* pattern;
    bool ok;
  } cases[] =
  {
    {"((N box, U8), A)", "((C box, U8), A^)",
      "((let a: C box, let b: U8), let c: B!)", true},
    {"((U8, N box), A)", "((U8, C box), A^)",
      "((let a: U8, let b: C box), let c: B!)", true},
    {"((C box, U8), A)", "((C box, U8), A^)",
      "((let a: C box, let b: U8), let c: B!)", false},
    // The N comes after the B!.
    {"((A, N box), U8)", "((A^, C box), U8)",
      "((let a: B!, let b: C box), let c: U8)", false}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.first) + " as " + c.pattern);
    TearDown();
    SetUp();
    std::string src = std::string("class C\n"
      "class \\nosupertype\\ N\n"
      "primitive P\n"
      "  fun f" SOUNDNESS_PARAMS "(x: (") + c.first + " | " +
      c.second + ")) =>\n"
      "    match x\n"
      "    | " + c.pattern + " => None\n"
      "    else None\n"
      "    end";

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      const char* errs[] = {is_unsound, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

// The same rule for a tuple pattern, element by element.
TEST_F(MatchTypeTest, TuplePatternEarlierStoppedPositionMarksLater)
{
  std::string src = with_stop_prelude(
    "class Q\n"
    "  fun box f(x: ((GrowBare[P1] box, C iso) | (C box, C iso^))) =>\n"
    "    match x\n"
    "    | (let a: LoopI box, let b: this->LoopI iso) => None\n"
    "    end");

  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = with_stop_prelude(
    "class Q\n"
    "  fun box f" SOUNDNESS_PARAMS "\n"
    "    (x: ((GrowBare[P1] box, A) | (C box, A^)))\n"
    "  =>\n"
    "    match x\n"
    "    | (let a: LoopI box, let b: B!) => None\n"
    "    end");

  const char* cap_errs[] = {may_be_unsound, NULL};
  DO(test_expected_errors(cap_src.c_str(), "expr", cap_errs));
}

// The later position is a value pattern, or in a nested tuple pattern. A check
// that stops inside a nested tuple pattern marks the positions after it too,
// although the operand and the pattern can share a value there.
TEST_F(MatchTypeTest, TuplePatternStoppedPositionMarksLaterPatterns)
{
  struct
  {
    const char* operand;
    const char* pattern;
    const char* error;
  } shapes[] = {
    {"((GrowBare[P1] box, C iso) | (C box, C iso^))",
      "(let a: LoopI box, V[this->LoopI iso])", violates_caps},
    {"((GrowBare[P1] box, (C iso, U8)) | (C box, (C iso^, U8)))",
      "(let a: LoopI box, (let b: this->LoopI iso, let c: U8))",
      violates_caps},
    {"((C box, C iso) | (C box, C iso^))",
      "(let a: LoopI box, V[this->LoopI iso])", violates_caps},
    {"((GrowBare[P1] box, A) | (C box, A^))",
      "(let a: LoopI box, V[B!])", may_be_unsound},
    {"((GrowBare[P1] box, (A, U8)) | (C box, (A^, U8)))",
      "(let a: LoopI box, (let b: B!, let c: U8))", may_be_unsound},
    {"((C box, A) | (C box, A^))",
      "(let a: LoopI box, V[B!])", is_unsound}};

  for(auto& shape : shapes)
  {
    std::string src = with_stop_prelude((std::string(
      "class V[X: #any*]\n"
      "  fun eq(that: X): Bool => false\n"
      "class Q\n"
      "  fun box f" SOUNDNESS_PARAMS "(x: ") + shape.operand + ") =>\n"
      "    match x\n"
      "    | " + shape.pattern + " => None\n"
      "    end").c_str());

    const char* errs[] = {shape.error, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    TearDown();
    SetUp();
  }
}

// Position 0's own check doesn't decide, because its first element's check
// stops, so a proof there could have exempted position 1: its failure isn't
// definite either.
TEST_F(MatchTypeTest, UndecidedPositionMarksLaterPositions)
{
  for(const char* pattern : {"let t: T[this->LoopI iso]",
    "((let a: this->LoopI iso, let b: U8), let c: this->LoopI iso)"})
  {
    std::string src = with_stop_prelude((std::string(
      "type T[A] is ((A, U8), A)\n"
      "class Q\n"
      "  fun box f(x: ((GrowBare[P1] iso, U8), C iso)) =>\n"
      "    match x\n"
      "    | ") + pattern + " => None\n"
      "    end").c_str());

    DO(test_expected_error_with_frame(src.c_str(), "expr", violates_caps,
      stopped_advice));
    TearDown();
    SetUp();
  }

  for(const char* pattern : {"let t: T[B!]",
    "((let a: LoopI box, let b: B!), let c: B!)"})
  {
    std::string src = with_stop_prelude((std::string(
      "type T[X: #any*] is ((LoopI box, X), X)\n"
      "class Q\n"
      "  fun box f" SOUNDNESS_PARAMS "\n"
      "    (x: ((GrowBare[P1] box, A), A))\n"
      "  =>\n"
      "    match x\n"
      "    | ") + pattern + " => None\n"
      "    end").c_str());

    DO(test_error(src.c_str(), "expr"));

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      EXPECT_EQ((const char*)NULL, strstr(e->msg, is_unsound)) << pattern;
    }

    ASSERT_NE((const char*)NULL, strstr(
      errors_get_first(opt.check.errors)->msg, may_be_unsound)) << pattern;
    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, TuplePatternEarlierDisjointPositionExemptsLater)
{
  std::string src = with_stop_prelude(
    "class Q\n"
    "  fun box f(x: ((D box, C iso) | (C box, C iso^))) =>\n"
    "    match x\n"
    "    | (let a: LoopI box, let b: this->LoopI iso) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

// The type parameters A1 to An, each constrained by the next one and by
// Any `cap`, and the last one by Any `last`. Each link takes one level of the
// depth that the check of whether two types can share a value allows.
static std::string constraint_chain(size_t links, const char* cap,
  const char* last)
{
  std::string params;

  for(size_t i = 1; i < links; i++)
    params += "A" + std::to_string(i) + ": (A" + std::to_string(i + 1) +
      " & Any " + cap + "), ";

  return params + "A" + std::to_string(links) + ": Any " + last;
}

// Both `this->LoopI iso` (`constraint_chain_src`) and unconstrained `B`
// (`constraint_chain_cap_src`) are rejected directly by is_matchtype against
// the non-ephemeral `Any iso` chain `A1` (unconstrained `B` can be an unsafe
// tuple, ponylang/ponyc#7068).
static std::string constraint_chain_src(size_t links)
{
  return with_stop_prelude((
    "class Q\n"
    "  fun box f[" + constraint_chain(links, "#send", "iso") +
    "](x: (A1 | None)) =>\n"
    "    match x\n"
    "    | (let a: this->LoopI iso, let b: Any tag) => None\n"
    "    else None\n"
    "    end").c_str());
}

static std::string constraint_chain_cap_src(size_t links)
{
  return with_stop_prelude((
    "class Q\n"
    "  fun box f[" + constraint_chain(links, "#send", "iso") +
    ", B](x: (A1 | None)) =>\n"
    "    match x\n"
    "    | (let a: B, let b: Any tag) => None\n"
    "    else None\n"
    "    end").c_str());
}

TEST_F(MatchTypeTest, TuplePatternStoppedWholeCheckMarksPositions)
{
  std::string src = constraint_chain_src(16);
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  // Unconstrained B can be an unsafe tuple from A1 (Any iso), so is_matchtype
  // rejects it directly (ponylang/ponyc#7068).
  std::string cap_src = constraint_chain_cap_src(16);
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

TEST_F(MatchTypeTest, TuplePatternDecidedWholeCheckLeavesDefiniteFailure)
{
  std::string src = constraint_chain_src(15);
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  // Unconstrained B can be an unsafe tuple from A1 (Any iso), so is_matchtype
  // rejects it directly (ponylang/ponyc#7068).
  std::string cap_src = constraint_chain_cap_src(15);
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

// A match on an intersection of empty interfaces, which can hold a tuple, or
// on a tuple with the element types `other`. N is a class that no interface
// holds, so a position that takes an N rules the intersection out.
static std::string isect_tuple_src(const std::string& params,
  const char* tuple_type, const char* other, const char* pattern)
{
  return with_stop_prelude((std::string(
    "interface E\n"
    "class \\nosupertype\\ N\n"
    "type T[A, B] is ") + tuple_type + "\n"
    "class Q\n"
    "  fun box f[" + params + "](x: ((Any iso & E iso) | " + other + ")) =>\n"
    "    match x\n"
    "    | " + pattern + " => None\n"
    "    else None\n"
    "    end").c_str());
}

// A capture at position 0 needs an ephemeral operand, and the intersection
// isn't ephemeral. Both `this->A1` (`isect_own_src`) and `P[A1, U]` with
// unconstrained `U` (`isect_own_cap_src`, ponylang/ponyc#7068) are rejected
// directly by is_matchtype.
static std::string isect_own_src(size_t links, const char* pattern)
{
  return isect_tuple_src(constraint_chain(links, "#send", "iso"),
    "(A, B)", "(C iso^, U8)", pattern);
}

static std::string isect_own_cap_src(size_t links, const char* pattern)
{
  return with_stop_prelude((std::string(
    "interface E\n"
    "type P[X, Y] is (X, Y)\n"
    "type T[A, B] is (A, B)\n"
    "class Q\n"
    "  fun box f[") + constraint_chain(links, "#any", "tag") +
    ", U](x: ((Any iso & E iso) | ((C tag, C iso^), U8))) =>\n"
    "    match x\n"
    "    | " + pattern + " => None\n"
    "    else None\n"
    "    end").c_str());
}

TEST_F(MatchTypeTest, IsectProjectionStoppedOwnPositionNotDefinite)
{
  std::string src = isect_own_src(16, "(let a: this->A1, let b: Any tag)");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  // Unconstrained U can be an unsafe tuple from (Any iso & E iso), so
  // is_matchtype rejects it directly (ponylang/ponyc#7068).
  std::string cap_src = isect_own_cap_src(16,
    "(let a: P[A1, U], let b: Any tag)");
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

TEST_F(MatchTypeTest, IsectProjectionDecidedOwnPositionDefinite)
{
  std::string src = isect_own_src(15, "(let a: this->A1, let b: Any tag)");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = isect_own_cap_src(15,
    "(let a: P[A1, U], let b: Any tag)");
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

TEST_F(MatchTypeTest, IsectProjectionCaptureStoppedOwnPositionNotDefinite)
{
  std::string src = isect_own_src(16, "let t: T[this->A1, Any tag]");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = isect_own_cap_src(16, "let t: T[P[A1, U], Any tag]");
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

TEST_F(MatchTypeTest, IsectProjectionCaptureDecidedOwnPositionDefinite)
{
  std::string src = isect_own_src(15, "let t: T[this->A1, Any tag]");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = isect_own_cap_src(15, "let t: T[P[A1, U], Any tag]");
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

TEST_F(MatchTypeTest, IsectProjectionDisjointOwnPositionExempt)
{
  std::string src = isect_tuple_src("X", "(A, B)", "(N iso^, U8)",
    "(let a: this->N iso, let b: Any tag)");
  TEST_COMPILE(src.c_str());
}

TEST_F(MatchTypeTest, IsectProjectionDisjointOwnPositionExemptCapture)
{
  std::string src = isect_tuple_src("X", "(A, B)", "(N iso^, U8)",
    "let t: T[this->N iso, Any tag]");
  TEST_COMPILE(src.c_str());
}

// Position 1 needs an ephemeral operand and position 0 doesn't. Both
// viewpoint-adapted `this->LoopI iso` and unconstrained `B` are rejected
// directly by is_matchtype against `(Any iso & E iso)` (ponylang/ponyc#7068).
static std::string isect_later_src(size_t links, const char* pattern)
{
  return isect_tuple_src(constraint_chain(links, "#any", "tag") + ", B",
    "(A, B)", "(C tag, C iso^)", pattern);
}

TEST_F(MatchTypeTest, IsectProjectionStoppedEarlierPositionMarksLater)
{
  std::string src = isect_later_src(16,
    "(let a: A1, let b: this->LoopI iso)");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  // Unconstrained B can be an unsafe tuple from (Any iso & E iso), so
  // is_matchtype rejects it directly (ponylang/ponyc#7068).
  std::string cap_src = isect_later_src(16, "(let a: A1, let b: B)");
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

TEST_F(MatchTypeTest, IsectProjectionDecidedEarlierPositionLeavesLaterDefinite)
{
  std::string src = isect_later_src(15,
    "(let a: A1, let b: this->LoopI iso)");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = isect_later_src(15, "(let a: A1, let b: B)");
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

TEST_F(MatchTypeTest, IsectProjectionDisjointEarlierPositionExemptsLater)
{
  // is_matchtype checks `this->LoopI iso` against non-ephemeral `Any iso`
  // regardless of the earlier \nosupertype\ N tag position.
  std::string src = isect_tuple_src("X", "(A, B)", "(N tag, C iso^)",
    "(let a: N tag, let b: this->LoopI iso)");
  TEST_ERRORS_1(src.c_str(), violates_caps);

  TearDown();
  SetUp();

  // Unconstrained X can be an unsafe tuple from (Any iso & E iso), and under
  // element capability safety N tag does not exempt sibling element X
  // (ponylang/ponyc#7068).
  std::string cap_src = isect_tuple_src("X", "(A, B)", "(N tag, C iso^)",
    "(let a: N tag, let b: X)");
  TEST_ERRORS_1(cap_src.c_str(), violates_caps);
}

TEST_F(MatchTypeTest, IsectProjectionCaptureStoppedEarlierPositionMarksLater)
{
  std::string src = isect_later_src(16, "let t: T[A1, this->LoopI iso]");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = isect_later_src(16, "let t: T[A1, B]");
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

TEST_F(MatchTypeTest,
  IsectProjectionCaptureDecidedEarlierPositionLeavesLaterDefinite)
{
  std::string src = isect_later_src(15, "let t: T[A1, this->LoopI iso]");
  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = isect_later_src(15, "let t: T[A1, B]");
  DO(test_expected_errors(cap_src.c_str(), "expr", errs));
}

TEST_F(MatchTypeTest, IsectProjectionCaptureDisjointEarlierPositionExemptsLater)
{
  // is_matchtype checks `this->LoopI iso` against non-ephemeral `Any iso`
  // regardless of the earlier \nosupertype\ N tag position.
  std::string src = isect_tuple_src("X", "(A, B)", "(N tag, C iso^)",
    "let t: T[N tag, this->LoopI iso]");
  TEST_ERRORS_1(src.c_str(), violates_caps);

  TearDown();
  SetUp();

  // Unconstrained X can be an unsafe tuple from (Any iso & E iso), and under
  // element capability safety N tag does not exempt sibling element X
  // (ponylang/ponyc#7068).
  std::string cap_src = isect_tuple_src("X", "(A, B)", "(N tag, C iso^)",
    "let t: T[N tag, X]");
  TEST_ERRORS_1(cap_src.c_str(), violates_caps);
}

// Position 0 may match, which exempts nothing, so position 1 fails for the
// first tuple, whose C isn't ephemeral.
TEST_F(MatchTypeTest, TupleCaptureFailsAfterPositionThatMayMatch)
{
  std::string src = with_stop_prelude(
    "type T[A] is (LoopI box, A)\n"
    "class Q\n"
    "  fun box f(x: ((C box, C iso) | (C box, C iso^))) =>\n"
    "    match x\n"
    "    | let t: T[this->LoopI iso] => None\n"
    "    end");

  const char* errs[] = {violates_caps, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));

  TearDown();
  SetUp();

  std::string cap_src = with_stop_prelude(
    "type T[X: #any*] is (LoopI box, X)\n"
    "class Q\n"
    "  fun box f" SOUNDNESS_PARAMS "\n"
    "    (x: ((C box, A) | (C box, A^)))\n"
    "  =>\n"
    "    match x\n"
    "    | let t: T[B!] => None\n"
    "    end");

  const char* cap_errs[] = {is_unsound, NULL};
  DO(test_expected_errors(cap_src.c_str(), "expr", cap_errs));
}

// A C iso isn't a tuple, so it can't match the pattern, and the capture in the
// pattern doesn't need it to be ephemeral.
TEST_F(MatchTypeTest, TuplePatternExemptsMemberThatIsNoTuple)
{
  std::string src = with_stop_prelude(
    "class Q\n"
    "  fun box f(x: (C iso | (C box, C iso^))) =>\n"
    "    match x\n"
    "    | (let a: LoopI box, let b: this->LoopI iso) => None\n"
    "    else None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

// Whether (G[A] ref, U8) or (G[C ref] ref, U8) is a subtype of the capture's
// type depends on the type argument or the receiver. The capture compiles for
// each of them.
TEST_F(MatchTypeTest, WholeTupleCaptureDependsOnTypeArgument)
{
  std::string src = with_stop_prelude(
    "class G[A]\n"
    "type T is (G[C] ref, U8)\n"
    "primitive Q\n"
    "  fun f[A](x: ((G[A] ref, U8) | None)) =>\n"
    "    match x\n"
    "    | let t: T => None\n"
    "    else None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchTypeTest, WholeTupleCaptureDependsOnReceiver)
{
  std::string src = with_stop_prelude(
    "class G[A]\n"
    "type TG[Z] is (G[Z] ref, U8)\n"
    "class H\n"
    "  fun box f(x: ((G[C ref] ref, U8) | None)) =>\n"
    "    match x\n"
    "    | let t: TG[this->C ref] => None\n"
    "    else None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

// An intersection capture is checked for each of its members in is_matchtype.
// The check of `this->LoopI iso` against `GrowBare[P1] iso` stops before
// deciding and attaches stopped_advice. An alias in the capture unfolds to its
// intersection members.
TEST_F(MatchTypeTest, IsectCaptureOnStoppedOverlap)
{
  std::string src = with_stop_prelude(
    "class Q\n"
    "  fun box f(x: GrowBare[P1] iso) =>\n"
    "    match x\n"
    "    | let t: (this->Any iso & this->LoopI iso) => None\n"
    "    end");

  DO(test_expected_error_with_frame(src.c_str(), "expr", violates_caps,
    stopped_advice));
}

TEST_F(MatchTypeTest, IsectCaptureWithAliasOnStoppedOverlap)
{
  std::string src = with_stop_prelude(
    "interface E\n"
    "type Tops[A, B] is (A & B)\n"
    "class Q\n"
    "  fun box f(x: GrowBare[P1] iso) =>\n"
    "    match x\n"
    "    | let t: (Tops[this->Any iso, this->E iso] & this->LoopI iso) => None\n"
    "    end");

  DO(test_expected_error_with_frame(src.c_str(), "expr", violates_caps,
    stopped_advice));
}

TEST_F(MatchTypeTest, IsectCaptureOnDisjointMemberCompiles)
{
  std::string src = with_stop_prelude(
    "class Q\n"
    "  fun box f(x: (D iso | C iso^)) =>\n"
    "    match x\n"
    "    | let t: (this->Any iso & this->LoopI iso) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

static const char* const undecided_match =
  "the compiler can't decide whether this pattern can match a value that "
  "reaches it: a check of its types stopped before it decided";
static const char* const undecided_trace =
  "the compiler can't decide how to trace a value of this type for garbage "
  "collection: a check of its types stopped before it decided";

// Whether a match result in code generation rests on a check that stopped
// doesn't depend on the order of the members of a union or an intersection.
// A stopped check counts for each member of a union, whatever the others
// give. An intersection settles it only with a member that rejects and
// whose own check didn't stop.
class StoppedMemberTest : public MatchTypeTest
{
protected:
  std::vector<ast_t*> _tuples;

  virtual void TearDown()
  {
    for(ast_t* tuple : _tuples)
      ast_free_unattached(tuple);

    _tuples.clear();
    MatchTypeTest::TearDown();
  }

  // A tuple type of copies of `elements`. It is freed when the test ends.
  ast_t* tuple_of(const std::vector<ast_t*>& elements)
  {
    ast_t* tuple = ast_from(elements[0], TK_TUPLETYPE);

    for(ast_t* element : elements)
      ast_append(tuple, ast_dup(element));

    _tuples.push_back(tuple);
    return tuple;
  }

  // The result for each order of the two members of an operand or a pattern
  // of kind `id`, and whether it rests on a stopped check.
  void check(token_id id, bool split_operand, const char* a, const char* b,
    const char* other, bool extract, matchtype_t result, bool undecided)
  {
    for(int reversed = 0; reversed < 2; reversed++)
    {
      ast_t* split = typeexpr_of(id, {reversed ? b : a, reversed ? a : b});
      ast_t* operand = split_operand ? split : type_of(other);
      ast_t* pattern = split_operand ? type_of(other) : split;
      match_indet_t indet = {false, NULL, NULL};
      matchtype_t r = extract ?
        is_extractable(operand, pattern, &indet, &opt) :
        is_matchtype_codegen(operand, pattern, &indet, &opt);
      EXPECT_EQ(result, r) << a << " " << b << " " << reversed;
      EXPECT_EQ(undecided, indet.set) << a << " " << b << " " << reversed;
      match_indet_clear(&indet);
    }
  }

  // GrowBare[P1] against LoopI stops. G is a trait that GrowBare provides,
  // C is a LoopI, and D and S are neither.
  void compile()
  {
    const char* src =
      "primitive P1\n"
      "class W[X]\n"
      "interface LoopI\n"
      "  fun f(): LoopI\n"
      "trait G\n"
      "class GrowBare[X] is G\n"
      "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
      "class C\n"
      "  fun f(): LoopI => C\n"
      "class D\n"
      "struct S\n"
      "interface Test\n"
      "  fun z(s_ref: S ref, grow_ref: GrowBare[P1] ref,\n"
      "    grow_box: GrowBare[P1] box,\n"
      "    c_ref: C ref, c_box: C box, d_ref: D ref, l_ref: LoopI ref,\n"
      "    l_box: LoopI box, g_ref: G ref, g_tag: G tag, any_ref: Any ref)";

    TEST_COMPILE(src);
  }
};

TEST_F(StoppedMemberTest, UnionOperandCountsEveryMember)
{
  DO(compile());

  for(bool extract : {false, true})
  {
    // An accepting member.
    check(TK_UNIONTYPE, true, "c_ref", "grow_ref", "l_ref", extract,
      MATCHTYPE_ACCEPT, true);
    check(TK_UNIONTYPE, true, "c_ref", "d_ref", "l_ref", extract,
      MATCHTYPE_ACCEPT, false);
    // A denying member.
    check(TK_UNIONTYPE, true, "c_box", "grow_ref", "l_ref", extract,
      MATCHTYPE_DENY_CAP, true);
    check(TK_UNIONTYPE, true, "c_box", "d_ref", "l_ref", extract,
      MATCHTYPE_DENY_CAP, false);
  }
}

TEST_F(StoppedMemberTest, UnionPatternCountsEveryMember)
{
  DO(compile());

  for(bool extract : {false, true})
  {
    check(TK_UNIONTYPE, false, "any_ref", "l_ref", "grow_ref", extract,
      MATCHTYPE_ACCEPT, true);
    check(TK_UNIONTYPE, false, "any_ref", "d_ref", "grow_ref", extract,
      MATCHTYPE_ACCEPT, false);
    // g_ref denies a box, and no other member covers it.
    check(TK_UNIONTYPE, false, "g_ref", "l_box", "grow_box", extract,
      MATCHTYPE_DENY_CAP, true);
  }
}

TEST_F(StoppedMemberTest, IntersectionPatternSettledByDecidingMember)
{
  DO(compile());

  for(bool extract : {false, true})
  {
    // A member that rejects settles the intersection, even against a stopped
    // member that accepts or denies.
    check(TK_ISECTTYPE, false, "d_ref", "l_ref", "grow_ref", extract,
      MATCHTYPE_REJECT, false);
    check(TK_ISECTTYPE, false, "d_ref", "l_ref", "grow_box", extract,
      MATCHTYPE_REJECT, false);
    // A member that denies doesn't settle a stopped member, because a proof of
    // disjointness on the stopped member would change the result to rejection.
    check(TK_ISECTTYPE, false, "g_ref", "l_box", "grow_box", extract,
      MATCHTYPE_DENY_CAP, true);
    check(TK_ISECTTYPE, false, "g_ref", "l_ref", "grow_box", extract,
      MATCHTYPE_DENY_CAP, true);
    // A member that accepts doesn't settle the other's result.
    check(TK_ISECTTYPE, false, "any_ref", "l_ref", "grow_ref", extract,
      MATCHTYPE_ACCEPT, true);
    check(TK_ISECTTYPE, false, "any_ref", "d_ref", "grow_ref", extract,
      MATCHTYPE_REJECT, false);
  }

  // A member that rejects while stopped leaves the intersection undecided.
  ast_t* op_t = tuple_of({type_of("grow_ref"), type_of("d_ref")});
  ast_t* pat_t = tuple_of({type_of("l_ref"), type_of("c_ref")});

  for(bool rev : {false, true})
  {
    ast_t* pat = ast_from(pat_t, TK_ISECTTYPE);
    ast_append(pat, ast_dup(rev ? type_of("any_ref") : pat_t));
    ast_append(pat, ast_dup(rev ? pat_t : type_of("any_ref")));
    match_indet_t indet = {false, NULL, NULL};
    matchtype_t r = is_matchtype_codegen_direct(op_t, pat, &indet, &opt);
    EXPECT_EQ(MATCHTYPE_REJECT, r) << rev;
    EXPECT_TRUE(indet.set) << rev;
    match_indet_clear(&indet);
    ast_free_unattached(pat);
  }
}

TEST_F(StoppedMemberTest, IntersectionOperand)
{
  DO(compile());

  // Only a member that rejects settles an intersection operand, in both
  // is_extractable and is_matchtype_codegen.
  for(bool extract : {false, true})
  {
    check(TK_ISECTTYPE, true, "d_ref", "l_ref", "grow_ref", extract,
      MATCHTYPE_REJECT, false);
    check(TK_ISECTTYPE, true, "d_ref", "l_box", "grow_ref", extract,
      MATCHTYPE_REJECT, false);
  }

  // is_extractable accepts through any unstopped accepting member when no
  // member rejects, clearing stopped siblings; a rejecting member still wins
  // regardless of member order.
  check(TK_ISECTTYPE, true, "g_ref", "l_ref", "grow_ref", true,
    MATCHTYPE_ACCEPT, false);
  check(TK_ISECTTYPE, true, "g_ref", "l_box", "grow_ref", true,
    MATCHTYPE_ACCEPT, false);
  check(TK_ISECTTYPE, true, "g_tag", "l_ref", "grow_ref", true,
    MATCHTYPE_ACCEPT, true);
  check(TK_ISECTTYPE, true, "g_tag", "l_box", "grow_ref", true,
    MATCHTYPE_DENY_CAP, true);

  const char* names[3] = {"d_ref", "g_ref", "l_ref"};
  int perm[3] = {0, 1, 2};
  do
  {
    ast_t* op = typeexpr_of(TK_ISECTTYPE,
      {names[perm[0]], names[perm[1]], names[perm[2]]});
    match_indet_t indet = {false, NULL, NULL};
    EXPECT_EQ(MATCHTYPE_REJECT,
      is_extractable(op, type_of("grow_ref"), &indet, &opt));
    EXPECT_FALSE(indet.set);
    match_indet_clear(&indet);
  } while(std::next_permutation(perm, perm + 3));

  // The match check needs every member to accept, and a denial does not settle
  // a stopped sibling that might prove disjointness.
  check(TK_ISECTTYPE, true, "g_ref", "l_ref", "grow_ref", false,
    MATCHTYPE_ACCEPT, true);
  check(TK_ISECTTYPE, true, "g_tag", "l_ref", "grow_ref", false,
    MATCHTYPE_DENY_CAP, true);
}

TEST_F(StoppedMemberTest, TypeParamPatternIntersection)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "trait G\n"
    "class GrowBare[X] is G\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "class D\n"
    "class E\n"
    "primitive Test\n"
    "  fun z[X: (GrowBare[P1] box | E box), XD: (X & D box)](x: X,\n"
    "    g_box: G box, l_box: LoopI box, d_box: D box, any_box: Any box,\n"
    "    xl: (X | LoopI box), xd: (XD | D box))\n"
    "  => None\n";

  TEST_COMPILE(src);

  ast_t* x = type_of("x");

  for(bool extract : {false, true})
  {
    for(bool rev : {false, true})
    {
      ast_t* pat_acc = rev ?
        typeexpr_of(TK_ISECTTYPE, {"l_box", "g_box", "x"}) :
        typeexpr_of(TK_ISECTTYPE, {"x", "g_box", "l_box"});
      match_indet_t indet = {false, NULL, NULL};
      matchtype_t r = extract ?
        is_extractable(x, pat_acc, &indet, &opt) :
        is_matchtype_codegen_direct(x, pat_acc, &indet, &opt);
      EXPECT_EQ(MATCHTYPE_ACCEPT, r) << extract << " " << rev;
      EXPECT_TRUE(indet.set) << extract << " " << rev;
      match_indet_clear(&indet);

      // D box is disjoint and settles LoopI box's stop in either order.
      ast_t* pat_rej = rev ?
        typeexpr_of(TK_ISECTTYPE, {"l_box", "d_box", "x"}) :
        typeexpr_of(TK_ISECTTYPE, {"x", "d_box", "l_box"});
      r = extract ?
        is_extractable(x, pat_rej, &indet, &opt) :
        is_matchtype_codegen_direct(x, pat_rej, &indet, &opt);
      EXPECT_EQ(MATCHTYPE_REJECT, r) << extract << " " << rev;
      EXPECT_FALSE(indet.set) << extract << " " << rev;
      match_indet_clear(&indet);

      // Each X is an (X | LoopI box), so the check of LoopI box, which stops,
      // doesn't matter. (D box & G box) rejects.
      ast_t* pat_self_stop_acc = rev ?
        typeexpr_of(TK_ISECTTYPE, {"any_box", "g_box", "xl"}) :
        typeexpr_of(TK_ISECTTYPE, {"xl", "g_box", "any_box"});
      r = extract ?
        is_extractable(x, pat_self_stop_acc, &indet, &opt) :
        is_matchtype_codegen_direct(x, pat_self_stop_acc, &indet, &opt);
      EXPECT_EQ(MATCHTYPE_ACCEPT, r) << extract << " " << rev;
      EXPECT_FALSE(indet.set) << extract << " " << rev;
      match_indet_clear(&indet);

      ast_t* pat_self_stop_rej = rev ?
        typeexpr_of(TK_ISECTTYPE, {"g_box", "d_box", "xl"}) :
        typeexpr_of(TK_ISECTTYPE, {"xl", "d_box", "g_box"});
      r = extract ?
        is_extractable(x, pat_self_stop_rej, &indet, &opt) :
        is_matchtype_codegen_direct(x, pat_self_stop_rej, &indet, &opt);
      EXPECT_EQ(MATCHTYPE_REJECT, r) << extract << " " << rev;
      EXPECT_FALSE(indet.set) << extract << " " << rev;
      match_indet_clear(&indet);

      // (XD | D box) rejects X without stopping and short-circuits remaining
      // (G box & LoopI box) so LoopI box does not make the match undecided.
      ast_t* pat_self_rej = rev ?
        typeexpr_of(TK_ISECTTYPE, {"l_box", "g_box", "xd"}) :
        typeexpr_of(TK_ISECTTYPE, {"xd", "g_box", "l_box"});
      r = extract ?
        is_extractable(x, pat_self_rej, &indet, &opt) :
        is_matchtype_codegen_direct(x, pat_self_rej, &indet, &opt);
      EXPECT_EQ(MATCHTYPE_REJECT, r) << extract << " " << rev;
      EXPECT_FALSE(indet.set) << extract << " " << rev;
      match_indet_clear(&indet);
    }
  }
}

// A tuple's result rests on the elements up to the first one that doesn't
// accept, the last one that code generation tests.
TEST_F(StoppedMemberTest, TupleCountsUpToFirstElementNotAccepted)
{
  DO(compile());

  struct Case
  {
    const char* operand[2];
    const char* pattern[2];
    matchtype_t result;
    bool undecided;
  };

  for(const Case& t : std::vector<Case>{
    {{"grow_ref", "d_ref"}, {"l_ref", "d_ref"}, MATCHTYPE_ACCEPT, true},
    {{"d_ref", "grow_ref"}, {"d_ref", "l_ref"}, MATCHTYPE_ACCEPT, true},
    {{"grow_ref", "d_ref"}, {"l_ref", "c_ref"}, MATCHTYPE_REJECT, true},
    {{"grow_ref", "c_box"}, {"l_ref", "c_ref"}, MATCHTYPE_DENY_CAP, true},
    {{"d_ref", "grow_ref"}, {"c_ref", "l_ref"}, MATCHTYPE_REJECT, false}})
  {
    ast_t* operand = tuple_of({type_of(t.operand[0]), type_of(t.operand[1])});
    ast_t* pattern = tuple_of({type_of(t.pattern[0]), type_of(t.pattern[1])});
    std::string what = std::string(ast_print_type(operand, opt.strtab)) + " " +
      ast_print_type(pattern, opt.strtab);

    for(bool extract : {false, true})
    {
      match_indet_t indet = {false, NULL, NULL};
      matchtype_t r = extract ?
        is_extractable(operand, pattern, &indet, &opt) :
        is_matchtype_codegen(operand, pattern, &indet, &opt);
      EXPECT_EQ(t.result, r) << what << " " << extract;
      EXPECT_EQ(t.undecided, indet.set) << what << " " << extract;
      match_indet_clear(&indet);
    }
  }
}

// The denial of a Foo makes the match take each member of the operand on its
// own. It goes on after the denial, so the stopped check of the other member
// counts, in either order.
TEST_F(StoppedMemberTest, SplitCountsEveryAlternative)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "trait Tr\n"
    "class Foo is Tr\n"
    "interface Test\n"
    "  fun z(foo: Foo box, grow: GrowBare[P1] box,\n"
    "    pattern: (Tr ref | LoopI box))";

  TEST_COMPILE(src);

  for(bool extract : {false, true})
    check(TK_UNIONTYPE, true, "foo", "grow", "pattern", extract,
      MATCHTYPE_DENY_CAP, true);
}

// Ends the scope of matchtype_keep_results also when an ASSERT leaves the test.
// Otherwise a later test in the process would reuse this test's results.
class KeptResults
{
public:
  explicit KeptResults(ast_t* at) : root(matchtype_keep_results(at)) {}
  ~KeptResults() { matchtype_drop_results(root); }
  KeptResults(const KeptResults&) = delete;
  KeptResults& operator=(const KeptResults&) = delete;

  ast_t* const root;
};

// Inside matchtype_keep_results, a second match of equal types reuses the first
// one's results, a nested scope goes on using the outer one, and nothing is
// kept after the end.
TEST_F(StoppedMemberTest, KeptResultsAreReusedAcrossMatches)
{
  DO(compile());
  ast_t* operand = tuple_of({type_of("c_box"), type_of("d_ref")});
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c_box", "d_ref"});
  ast_t* first = tuple_of({both, both});
  ast_t* second = tuple_of({both, both});

  auto count = [&](ast_t* pattern) {
    size_t before = matchtype_union_match_count();
    EXPECT_EQ(MATCHTYPE_ACCEPT, is_extractable(operand, pattern, NULL, &opt));
    return matchtype_union_match_count() - before;
  };

  ASSERT_EQ((size_t)2, count(first));
  ASSERT_EQ((size_t)2, count(second));

  {
    KeptResults kept(operand);
    ASSERT_NE((ast_t*)NULL, kept.root);
    ASSERT_EQ((size_t)2, count(first));

    {
      KeptResults nested(operand);
      ASSERT_EQ((ast_t*)NULL, nested.root);
    }

    ASSERT_EQ((size_t)0, count(second));
  }

  ASSERT_EQ((size_t)2, count(second));
}

// Inside matchtype_keep_results, a match doesn't reuse the result of a match of
// the same types that runs with other flags.
TEST_F(StoppedMemberTest, KeptResultsAreSeparateForEachKindOfMatch)
{
  DO(compile());
  ast_t* at = type_of("grow_ref");
  ast_t* operand = tuple_of({at, at});
  ast_t* loops = typeexpr_of(TK_UNIONTYPE, {"l_ref", "d_ref"});
  ast_t* pattern = tuple_of({loops, loops});

  {
    KeptResults kept(at);
    EXPECT_EQ(MATCHTYPE_REJECT,
      is_extractable_subtype_only(operand, pattern, &opt));
    EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(operand, pattern, NULL, &opt));

    for(bool extract : {false, true})
    {
      match_indet_t indet = {false, NULL, NULL};
      matchtype_t r = extract ?
        is_extractable(operand, pattern, &indet, &opt) :
        is_matchtype_codegen(operand, pattern, &indet, &opt);
      EXPECT_EQ(MATCHTYPE_ACCEPT, r) << extract;
      EXPECT_TRUE(indet.set) << extract;
      match_indet_clear(&indet);
    }
  }

  // is_matchtype_codegen consumes the pattern, so is_matchtype gets a consumed
  // pattern here to match the same types.
  KeptResults kept(at);
  ast_t* consumed = consume_binding_type(pattern, &opt);
  ASSERT_NE((ast_t*)NULL, consumed);
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(operand, consumed, NULL, &opt));
  match_indet_t indet = {false, NULL, NULL};
  EXPECT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype_codegen(operand, pattern, &indet, &opt));
  EXPECT_TRUE(indet.set);
  match_indet_clear(&indet);

  if(consumed != pattern)
    ast_free_unattached(consumed);
}

// A pattern type that is iso^ or trn^ can't be consumed. That isn't a proof
// that no value can match, so it has its own result, also when the types
// themselves rule out a match.
TEST_F(StoppedMemberTest, EphemeralPatternTypeIsItsOwnResult)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "class C\n"
    "class D\n"
    "interface Test\n"
    "  fun z(c_iso: C iso^, c_trn: C trn^, d_iso: D iso^,\n"
    "    grow: GrowBare[P1] iso^, loop: LoopI iso^)";

  TEST_COMPILE(src);

  ast_t* c_iso = type_of("c_iso");
  ast_t* d_iso = type_of("d_iso");
  struct {ast_t* operand; ast_t* pattern;} cases[] =
  {
    {c_iso, c_iso},
    {type_of("c_trn"), type_of("c_trn")},
    {typeexpr_of(TK_UNIONTYPE, {"c_iso", "d_iso"}), c_iso},
    {tuple_of({c_iso, d_iso}), tuple_of({c_iso, d_iso})},
    {d_iso, c_iso},
    {tuple_of({c_iso, d_iso}), tuple_of({c_iso, c_iso})},
    {type_of("grow"), type_of("loop")}
  };

  for(auto& t : cases)
  {
    std::string what = std::string(ast_print_type(t.operand, opt.strtab)) +
      " " + ast_print_type(t.pattern, opt.strtab);
    EXPECT_EQ(MATCHTYPE_DENY_EPH, is_matchtype_with_consumed_pattern(t.operand,
      t.pattern, NULL, &opt)) << what;
  }
}

// Matches of unions, intersections and tuples in code generation. A denial
// isn't a proof that no value can match, so it has its own result.
class CodegenMatchTest : public StoppedMemberTest
{
protected:
  // K provides T1 and T2, and L provides neither. A K ref is safe to bind
  // from a T1 ref, and not from a T1 box.
  void compile_types()
  {
    const char* src =
      "trait T1\n"
      "trait T2\n"
      "trait T3\n"
      "class K is (T1 & T2)\n"
      "class L\n"
      "type KU is (K val | K ref)\n"
      "interface Test\n"
      "  fun z(k_ref: K ref, k_box: K box, l_ref: L ref, ku: KU,\n"
      "    t1_ref: T1 ref, t1_box: T1 box, t2_val: T2 val, t2_box: T2 box,\n"
      "    t2_tag: T2 tag, t3_ref: T3 ref, t3_box: T3 box)";

    TEST_COMPILE(src);
  }

  void codegen(ast_t* operand, ast_t* pattern, matchtype_t result)
  {
    std::string what = std::string(ast_print_type(operand, opt.strtab)) + " " +
      ast_print_type(pattern, opt.strtab);
    match_indet_t indet = {false, NULL, NULL};

    EXPECT_EQ(result, is_matchtype_codegen(operand, pattern, &indet, &opt))
      << what;
    EXPECT_FALSE(indet.set) << what;
    match_indet_clear(&indet);

    // The next match isn't affected.
    EXPECT_EQ(result, is_matchtype(operand, pattern, NULL, &opt)) << what;
  }

  ast_t* both(token_id id, const char* a, const char* b, bool reversed)
  {
    return typeexpr_of(id, {reversed ? b : a, reversed ? a : b});
  }
};

// A value of an intersection has the type of each member, so one member that
// no value can match is enough to reject. Otherwise one that denies is enough
// to deny.
TEST_F(CodegenMatchTest, IntersectionOperandMemberThatRejectsWins)
{
  DO(compile_types());

  for(bool reversed : {false, true})
  {
    ast_t* k_ref = type_of("k_ref");
    codegen(both(TK_ISECTTYPE, "t1_ref", "t2_tag", reversed), k_ref,
      MATCHTYPE_DENY_CAP);
    codegen(both(TK_ISECTTYPE, "t1_box", "t2_tag", reversed), k_ref,
      MATCHTYPE_DENY_CAP);
    codegen(both(TK_ISECTTYPE, "t2_tag", "t3_ref", reversed), k_ref,
      MATCHTYPE_REJECT);
    codegen(both(TK_ISECTTYPE, "t1_ref", "t3_ref", reversed), k_ref,
      MATCHTYPE_REJECT);
  }
}

// In is_extractable, each member of an intersection pattern can match a
// different member of an intersection operand, while any disjoint pair still
// rejects.
TEST_F(CodegenMatchTest, IntersectionOperandAgainstIntersectionPattern)
{
  DO(compile_types());

  for(bool op_rev : {false, true})
  {
    for(bool pat_rev : {false, true})
    {
      // Use *_direct because consume_binding_type rejects a pattern
      // intersection with incompatible capabilities.
      ast_t* op_incompat = both(TK_ISECTTYPE, "t1_ref", "t2_val", op_rev);
      ast_t* pat_incompat = both(TK_ISECTTYPE, "t1_ref", "t2_val", pat_rev);
      match_indet_t indet = {false, NULL, NULL};

      EXPECT_EQ(MATCHTYPE_DENY_CAP,
        is_matchtype(op_incompat, pat_incompat, NULL, &opt));
      EXPECT_EQ(MATCHTYPE_DENY_CAP,
        is_matchtype_codegen_direct(op_incompat, pat_incompat, &indet, &opt));
      EXPECT_FALSE(indet.set);
      match_indet_clear(&indet);
      EXPECT_EQ(MATCHTYPE_ACCEPT,
        is_extractable(op_incompat, pat_incompat, &indet, &opt));
      EXPECT_FALSE(indet.set);
      match_indet_clear(&indet);

      ast_t* op_disjoint = both(TK_ISECTTYPE, "k_ref", "t2_box", op_rev);
      ast_t* pat_disjoint = both(TK_ISECTTYPE, "t1_box", "t3_box", pat_rev);
      codegen(op_disjoint, pat_disjoint, MATCHTYPE_REJECT);
      EXPECT_EQ(MATCHTYPE_REJECT,
        is_extractable(op_disjoint, pat_disjoint, NULL, &opt));
    }
  }
}

// One member of an intersection pattern that no value can match is enough to
// reject.
TEST_F(CodegenMatchTest, IntersectionPatternMemberThatRejectsWins)
{
  DO(compile_types());

  for(bool reversed : {false, true})
  {
    ast_t* pattern = both(TK_ISECTTYPE, "t1_ref", "t2_tag", reversed);
    codegen(type_of("k_box"), pattern, MATCHTYPE_DENY_CAP);
    codegen(both(TK_UNIONTYPE, "k_box", "k_ref", reversed), pattern,
      MATCHTYPE_DENY_CAP);
    codegen(type_of("k_box"), both(TK_ISECTTYPE, "t1_ref", "t3_ref", reversed),
      MATCHTYPE_REJECT);
  }
}

// An element that no value can match is enough to reject, also before an
// element that denies. An alias means what it stands for.
TEST_F(CodegenMatchTest, TupleElementThatRejectsWins)
{
  DO(compile_types());
  ast_t* k_ref = type_of("k_ref");
  ast_t* k_box = type_of("k_box");
  ast_t* l_ref = type_of("l_ref");

  for(bool reversed : {false, true})
  {
    for(token_id id : {TK_UNIONTYPE, TK_ISECTTYPE})
    {
      ast_t* mixed = (id == TK_UNIONTYPE) ?
        both(id, "k_box", "k_ref", reversed) :
        both(id, "t2_tag", "t1_ref", reversed);
      ast_t* operand = tuple_of({mixed, k_box});
      codegen(operand, tuple_of({k_ref, k_box}), MATCHTYPE_DENY_CAP);
      codegen(operand, tuple_of({k_ref, k_ref}), MATCHTYPE_DENY_CAP);
      codegen(tuple_of({k_box, mixed}), tuple_of({k_box, k_ref}),
        MATCHTYPE_DENY_CAP);
      codegen(tuple_of({k_box, mixed}), tuple_of({l_ref, k_ref}),
        MATCHTYPE_REJECT);
    }
  }

  codegen(tuple_of({type_of("ku"), l_ref}), tuple_of({k_ref, l_ref}),
    MATCHTYPE_DENY_CAP);
  codegen(type_of("ku"), k_ref, MATCHTYPE_DENY_CAP);
}

// Matching the whole operand is a denial, and the check of whether LoopI covers
// the denied member stops. Each of the operand's alternatives decides on its
// own: a Foo is within LoopI, and a Bar is neither. Their results replace the
// whole's, and so does what they rest on.
TEST_F(StoppedMemberTest, SplitOperandDropsWholeOperandsStop)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "trait Grow[X]\n"
    "  fun f(): Grow[W[X]]\n"
    "class Foo is (Grow[P1] & LoopI)\n"
    "  fun f(): (Grow[W[P1]] & LoopI) => f()\n"
    "class Bar\n"
    "interface Test\n"
    "  fun z(operand: (Foo box | Bar box), member: Grow[P1] ref,\n"
    "    coverer: LoopI box, pattern: (Grow[P1] ref | LoopI box))";

  TEST_COMPILE(src);
  match_indet_t indet = {false, NULL, NULL};
  bool stopped = false;

  ASSERT_FALSE(is_subtype_ignore_cap_noting_guard(type_of("member"),
    type_of("coverer"), &stopped, &opt));
  ASSERT_TRUE(stopped);
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("operand"), type_of("member"), NULL, &opt));

  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype_codegen(type_of("operand"),
    type_of("pattern"), &indet, &opt));
  EXPECT_FALSE(indet.set);
  match_indet_clear(&indet);
}

// The match of the whole operand is a denial, so the match takes each of its
// alternatives on its own, and a later member of the pattern covers the
// denial for each. Every alternative matches GrowBare[P1] against the nested
// union, whose result the whole operand's match has recorded, so the recorded
// result must bring its stopped check with it.
TEST_F(StoppedMemberTest, RecordedUnionResultKeepsStoppedCheck)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "trait Tr\n"
    "class Foo is Tr\n"
    "class Bar\n"
    "class C\n"
    "  fun f(): LoopI => C\n"
    "interface Test\n"
    "  fun z(operand: (GrowBare[P1] ref, (Foo box | Bar box)),\n"
    "    decided: (C ref, (Foo box | Bar box)),\n"
    "    pattern: (((LoopI ref | U8), Tr ref) | (Any ref, Foo box) |\n"
    "      (Any ref, Bar box)))";

  TEST_COMPILE(src);
  match_indet_t indet = {false, NULL, NULL};

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype_codegen(type_of("operand"),
    type_of("pattern"), &indet, &opt));
  EXPECT_TRUE(indet.set);
  match_indet_clear(&indet);

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype_codegen(type_of("decided"),
    type_of("pattern"), &indet, &opt));
  EXPECT_FALSE(indet.set);
}

// Code generation checks each case again on the reified types. A union
// operand: D tag can't be a LoopI ref, and C ref matches. Under a work limit,
// could_overlap stops on D tag, so code generation has no proof that a
// D tag can't match, and tag can't be read as ref: the union is a capability
// denial, which rests on the stopped check.
TEST_F(MatchTypeTest, CodegenDenialRestsOnStoppedOverlap)
{
  std::string src = with_stop_prelude(
    "interface Test\n"
    "  fun z(d_tag: D tag, d_ref: D ref, c_ref: C ref, l_ref: LoopI ref)");

  TEST_COMPILE(src.c_str());
  ast_t* operand = typeexpr_of(TK_UNIONTYPE, {"d_tag", "c_ref"});
  ast_t* pattern = type_of("l_ref");
  match_indet_t indet = {false, NULL, NULL};

  ASSERT_EQ(OVERLAP_NO, could_overlap(type_of("d_tag"), pattern, &opt));
  ASSERT_FALSE(overlap_limit_hit());
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c_ref"), pattern, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype_codegen(operand, pattern, &indet, &opt));
  ASSERT_FALSE(indet.set);
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype_codegen(type_of("d_ref"), pattern, &indet, &opt));
  ASSERT_FALSE(indet.set);
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("d_tag"), pattern, &indet, &opt));
  ASSERT_FALSE(indet.set);

  overlap_set_work_limit(1);
  ASSERT_EQ(OVERLAP_INDETERMINATE,
    could_overlap(type_of("d_tag"), pattern, &opt));
  ASSERT_TRUE(overlap_limit_hit());

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype_codegen(operand, pattern, &indet, &opt));
  ASSERT_TRUE(indet.set);
  EXPECT_STREQ("D tag", ast_print_type(indet.operand, opt.strtab));
  EXPECT_STREQ("LoopI ref^", ast_print_type(indet.pattern, opt.strtab));
  match_indet_clear(&indet);

  // With a capability that fits, the same stop accepts.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype_codegen(type_of("d_ref"), pattern, &indet, &opt));
  ASSERT_TRUE(indet.set);
  match_indet_clear(&indet);

  ASSERT_NE(MATCHTYPE_ACCEPT,
    is_extractable(type_of("d_tag"), pattern, &indet, &opt));
  ASSERT_TRUE(indet.set);
  match_indet_clear(&indet);
}

// The same operand in an exhaustive match, end to end. The expr pass proves
// that D tag can't match the second case. Under a work limit in code
// generation, that proof stops, and the second case is a capability denial
// that rests on it. Generated as never matching, the case would make the
// match reach unreachable code for a C, so the compiler reports an error and
// writes nothing.
TEST_F(MatchTypeTest, CodegenStoppedCheckInExhaustiveMatchIsError)
{
  std::string src = with_stop_prelude(
    "primitive Q\n"
    "  fun f(x: (D tag | C ref)): U32 =>\n"
    "    match x\n"
    "    | let d: D tag => 1\n"
    "    | let l: LoopI ref => 2\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q.f(C)\n");

  DO(test_compile(src.c_str(), "final"));
  overlap_set_work_limit(1);

  const char* errs[] = {undecided_match, NULL};
  DO(test_expected_errors_resume("ir", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  EXPECT_EQ((size_t)14, e->line);
  EXPECT_EQ((size_t)7, e->pos);
  EXPECT_STREQ(undecided_match, e->msg);
  EXPECT_TRUE(frames_hold(e->frame, "match type: (D tag | C ref)"));
  EXPECT_TRUE(frames_hold(e->frame, "pattern type: LoopI ref"));
  EXPECT_TRUE(frames_hold(e->frame,
    "the check that stopped compared this type: D tag"));
  EXPECT_TRUE(frames_hold(e->frame, "with this type: LoopI ref^"));
  EXPECT_TRUE(frames_hold(e->frame, stopped_advice));
}

// The source line of each error, in order.
static std::vector<size_t> error_lines(errors_t* errors)
{
  std::vector<size_t> lines;

  for(errormsg_t* e = errors_get_first(errors); e != NULL; e = e->next)
    lines.push_back(e->line);

  std::sort(lines.begin(), lines.end());
  return lines;
}

// Each inheriting class has a copy of a trait's method, and each type argument
// gives a copy of a generic method. A case in either is reported once.
TEST_F(MatchTypeTest, CodegenStoppedCheckReportedOncePerPosition)
{
  std::string src = with_stop_prelude(
    "trait T\n"
    "  fun f(x: (D tag | C ref)): U32 =>\n"
    "    match x\n"
    "    | let l: LoopI ref => 1\n"
    "    else 2\n"
    "    end\n"
    "class T1 is T\n"
    "class T2 is T\n"
    "primitive Q\n"
    "  fun g[A](x: (D tag | C ref)): U32 =>\n"
    "    match x\n"
    "    | let l: LoopI ref => 1\n"
    "    else 2\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    T1.f(C)\n"
    "    T2.f(C)\n"
    "    Q.g[U8](C)\n"
    "    Q.g[U16](C)\n");

  DO(test_compile(src.c_str(), "final"));
  overlap_set_work_limit(1);

  const char* errs[] = {undecided_match, undecided_match, NULL};
  DO(test_expected_errors_resume("ir", errs));
  EXPECT_EQ((std::vector<size_t>{13, 21}), error_lines(opt.check.errors));
}

// The advice fits the types whose check stopped. `is` can't relate two
// instances of one class. A method that keeps them apart would make the pattern
// one that can never match, so the advice is to remove it. Each G is a G[Mid],
// so reach accepts the pair.
TEST_F(MatchTypeTest, CodegenStoppedCheckOfTypeArgumentsAdvice)
{
  const char* src =
    "interface Mid\n"
    "  fun turn(): Mid\n"
    "  fun swap(): Mid\n"
    "interface R5[A, B, C1, D, E]\n"
    "  fun turn(): R5[B, C1, D, E, A]\n"
    "  fun swap(): R5[B, A, C1, D, E]\n"
    "interface R3[A, B, C1]\n"
    "  fun turn(): R3[B, C1, A]\n"
    "  fun swap(): R3[B, A, C1]\n"
    "type Two is R5[U8, U16, U32, U64, None]\n"
    "type Three is R3[U8, U16, U32]\n"
    "class G[A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let m: G[Mid] = G[Two]\n"
    "    f(m)\n"
    "  fun f(x: (G[Two] | None)): U32 =>\n"
    "    match x\n"
    "    | let g: G[Three] => 1\n"
    "    else 2\n"
    "    end";

  const char* errs[] = {undecided_match, NULL};
  DO(test_expected_errors(src, "ir", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  EXPECT_TRUE(frames_hold(e->frame, "simplify the types, or, if they should "
    "never match, remove this pattern"));
  EXPECT_FALSE(frames_hold(e->frame, "add a method"));
  EXPECT_FALSE(frames_hold(e->frame, "with `is`"));
}

// The first element of the pattern can match. Whether the second one can rests
// on a check that stops, so the case is an error.
TEST_F(MatchTypeTest, CodegenStoppedCheckOfLaterElementIsError)
{
  std::string src = with_stop_prelude(
    "primitive Q\n"
    "  fun f[A: LoopI val, B: Any ref](x: ((D ref | B), A)): U32 =>\n"
    "    match x\n"
    "    | (let d: D ref, let c: (GrowBare[P1] val | C val)) => 1\n"
    "    else 2\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q.f[LoopI val, C ref]((D, recover val C end))\n");

  DO(test_expected_error_with_frame(src.c_str(), "ir", undecided_match,
    "in Q.f[LoopI val, C ref]"));
  DO(check_error_line(0, 13));
}

// The check of the first case stops, so that case is an error. The check of the
// second case decides, so that one isn't, although the first case would take
// each value that it can match.
TEST_F(MatchTypeTest, CodegenStoppedCaseIsTheOnlyError)
{
  std::string src = with_stop_prelude(
    "primitive Q\n"
    "  fun f[A: Any ref](x: (GrowBare[P1] ref | A)): U32 =>\n"
    "    match x\n"
    "    | let l: (LoopI box | GrowBare[P1] box) => 1\n"
    "    | let g: GrowBare[P1] ref => 2\n"
    "    else 3\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q.f[C ref](GrowBare[P1])\n");

  const char* errs[] = {undecided_match, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 13));

  // The method is in the program's own package, and Q doesn't inherit it.
  DO(check_no_frame_contains(0, "perhaps through another type"));
  DO(check_no_frame_contains(0, "this type inherits the method"));
}

// A type argument in a provides list decides a case's types only for a method
// that is inherited from a generic trait. The error for another method doesn't
// say so.
TEST_F(MatchTypeTest, CodegenStoppedCaseNamesTypeThatInheritsFromGenericTrait)
{
  struct
  {
    const char* type;
    const char* params;
    const char* last;
    bool inherits;
  } static const cases[] =
  {
    // A method of a generic type.
    {"primitive Q[A: Any ref]\n", "",
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Q[C ref].f(GrowBare[P1])\n", false},
    // An inherited generic method.
    {"trait T\n", "[A: Any ref]",
      "primitive Q is T\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Q.f[C ref](GrowBare[P1])\n", false},
    {"trait T[A: Any ref]\n", "",
      "primitive Q is T[C ref]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Q.f(GrowBare[P1])\n", true}
  };

  for(const auto& c : cases)
  {
    std::string src = with_stop_prelude((std::string(c.type) +
      "  fun f" + c.params + "(x: (GrowBare[P1] ref | A)): U32 =>\n"
      "    match x\n"
      "    | let l: (LoopI box | GrowBare[P1] box) => 1\n"
      "    else 2\n"
      "    end\n" + c.last).c_str());
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    const char* errs[] = {undecided_match, NULL};
    DO(test_expected_errors(src.c_str(), "ir", errs));
    EXPECT_EQ(c.inherits, frames_hold(
      errors_get_first(opt.check.errors)->frame,
      "this type inherits the method"));
  }
}

// G[X iso] and G[X iso^] are two types at run time, so neither a match nor a
// trace takes an object of one as an object of the other.
TEST_F(MatchTypeTest, EphemeralTypeArgIsNotExtractable)
{
  const char* src =
    "class X\n"
    "class G[A: #any*]\n"
    "interface Test\n"
    "  fun z(op: (G[X iso] ref | None), pat: G[X iso^] ref)";

  TEST_COMPILE(src);

  match_indet_t indet = {false, NULL, NULL};
  EXPECT_EQ(MATCHTYPE_REJECT,
    is_matchtype_codegen(type_of("op"), type_of("pat"), &indet, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("op"), type_of("pat"), &indet, &opt));
  EXPECT_FALSE(indet.set);
}

// An error message is cut at a fixed length. The types that make a check stop
// can be longer than that, so the first line of the error doesn't hold them.
TEST_F(MatchTypeTest, CodegenStoppedCheckWithLongTypesKeepsHeadline)
{
  std::string names;
  std::string args;

  for(int i = 0; i < 40; i++)
  {
    std::string name = "ALongNameForOneOfManyTypeArguments" +
      std::to_string(i);
    names += "class " + name + "\n";
    args += ((i > 0) ? ", " : "") + name;
  }

  std::string params = "T0";

  for(int i = 1; i < 40; i++)
    params += ", T" + std::to_string(i);

  std::string big = "Big[" + args + "]";
  std::string src = with_stop_prelude((names +
    "class Big[" + params + "]\n"
    "primitive Q\n"
    "  fun f(x: (" + big + " tag | C ref)): U32 =>\n"
    "    match x\n"
    "    | let l: LoopI ref => 1\n"
    "    else 2\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q.f(C)\n").c_str());

  DO(test_compile(src.c_str(), "final"));
  overlap_set_work_limit(1);

  const char* errs[] = {undecided_match, NULL};
  DO(test_expected_errors_resume("ir", errs));
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  EXPECT_STREQ(undecided_match, e->msg);
  EXPECT_TRUE(frames_hold(e->frame, "pattern type: LoopI ref"));
  EXPECT_TRUE(frames_hold(e->frame, "with this type: LoopI ref^"));
  EXPECT_TRUE(frames_hold(e->frame, stopped_advice));
}

// A union pattern: a capability denial on one member counts unless another
// member covers it. Here IK[Z] ref accepts QK[P1] through QK's provides
// list, but the subtype check of QK[P1] against IK[Z] that coverage needs
// stops at its guard. So the denial on IK[P1] iso rests on a stopped check,
// in code generation and in the expr pass.
static const char* const covers_src =
  "primitive P1\n"
  "class W[X]\n"
  "interface IK[T]\n"
  "  fun f(): IK[W[T]]\n"
  "class QK[X] is IK[X]\n"
  "  fun f(): QK[W[X]] => QK[W[X]]\n";

TEST_F(MatchTypeTest, CoverageStoppedAtGuardRecordsPair)
{
  std::string src = std::string(covers_src) +
    "interface Test\n"
    "  fun z[Z](x: QK[P1] ref, m: IK[P1] iso, k: IK[Z] ref)";

  TEST_COMPILE(src.c_str());
  match_indet_t indet = {false, NULL, NULL};

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype_codegen(type_of("x"), type_of("k"), &indet, &opt));
  ASSERT_FALSE(indet.set);
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("x"), type_of("m"), NULL, &opt));

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("x"), type_of("k"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);

  ast_t* pattern = typeexpr_of(TK_UNIONTYPE, {"m", "k"});
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype_codegen(type_of("x"), pattern, &indet, &opt));
  ASSERT_TRUE(indet.set);
  EXPECT_STREQ("QK[P1 val] ref", ast_print_type(indet.operand, opt.strtab));
  EXPECT_STREQ("IK[Z #any] ref^", ast_print_type(indet.pattern, opt.strtab));
  match_indet_clear(&indet);
}

// Another member that covers the denied one settles it, on either side of the
// member whose check stops.
TEST_F(MatchTypeTest, CoverageByOtherMemberDropsStoppedCheck)
{
  std::string src = std::string(covers_src) +
    "interface Test\n"
    "  fun z[Z](x: QK[P1] ref, m: IK[P1] iso, k: IK[Z] ref, any: Any ref)";

  TEST_COMPILE(src.c_str());

  for(int reversed = 0; reversed < 2; reversed++)
  {
    ast_t* pattern = typeexpr_of(TK_UNIONTYPE, {"m", reversed ? "any" : "k",
      reversed ? "k" : "any"});
    match_indet_t indet = {false, NULL, NULL};
    EXPECT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype_codegen(type_of("x"), pattern, &indet, &opt)) << reversed;
    EXPECT_FALSE(indet.set) << reversed;
    match_indet_clear(&indet);
  }
}

// The check of whether one pattern member is within another can stop too:
// QK[P1] against IK[P1] stops, for an operand that provides neither.
TEST_F(MatchTypeTest, CoverageOfMemberStoppedAtGuardRecordsPair)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface IK[T]\n"
    "  fun f(): IK[W[T]]\n"
    "trait Foo\n"
    "class QK[X] is Foo\n"
    "  fun f(): QK[W[X]] => QK[W[X]]\n"
    "interface Test\n"
    "  fun z(x: Foo ref, m: QK[P1] iso, k: IK[P1] ref)";

  TEST_COMPILE(src);
  match_indet_t indet = {false, NULL, NULL};

  for(const char* pattern : {"m", "k"})
  {
    is_matchtype_codegen(type_of("x"), type_of(pattern), &indet, &opt);
    ASSERT_FALSE(indet.set) << pattern;
  }

  ast_t* pattern = typeexpr_of(TK_UNIONTYPE, {"m", "k"});
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype_codegen(type_of("x"), pattern, &indet, &opt));
  ASSERT_TRUE(indet.set);
  EXPECT_STREQ("QK[P1 val] iso^", ast_print_type(indet.operand, opt.strtab));
  EXPECT_STREQ("IK[P1 val] ref^", ast_print_type(indet.pattern, opt.strtab));
  match_indet_clear(&indet);
}

static size_t count_frames(errormsg_t* frame, const char* text)
{
  size_t count = 0;

  for(errormsg_t* f = frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, text) != NULL)
      count++;
  }

  return count;
}

// The note goes to the member that another member would cover, not to a union
// that holds it, wherever the union is written.
TEST_F(MatchTypeTest, CoverageStoppedInNestedUnionNotesOneMember)
{
  for(const char* pattern : {"(Inner[Z] | U8)", "(U8 | Inner[Z])",
    "(Oth ref | Inner[Z])"})
  {
    std::string src = std::string(covers_src) +
      "class Oth\n"
      "type Inner[Z] is (IK[P1] iso | IK[Z] ref)\n"
      "primitive Q\n"
      "  fun f[Z](x: QK[P1] ref) =>\n"
      "    match x\n"
      "    | let y: " + pattern + " => None\n"
      "    end";

    DO(test_error(src.c_str(), "expr"));
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((errormsg_t*)NULL, e);
    EXPECT_EQ((size_t)1, count_frames(e->frame,
      "covers this one stopped before it decided")) << pattern;
    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, CoverageStoppedAtGuardNotesDenial)
{
  std::string src = std::string(covers_src) +
    "primitive Q\n"
    "  fun f[Z](x: QK[P1] ref) =>\n"
    "    match x\n"
    "    | let y: (IK[P1] iso | IK[Z] ref) => None\n"
    "    end";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this capture violates capabilities",
    "covers this one stopped before it decided"));
}

// Trace probes check, for each run-time type of a holder's member, whether
// code can read a value of the holder as that type. The probes share the
// match checks' rule.
static const char* const trace_src =
  "primitive P1\n"
  "class W[X]\n"
  "interface I\n"
  "  fun f(): I\n"
  "  fun o(): U32\n"
  "interface Other\n"
  "  fun z(): None\n"
  "trait A\n"
  "  fun f(): A\n"
  "  fun o(): U32\n"
  "class Q[X] is A\n"
  "  let _n: U32\n"
  "  new create(n: U32) => _n = n\n"
  "  fun f(): Q[W[X]] => Q[W[X]](_n)\n"
  "  fun o(): U32 => _n\n";

// A Q[P1] can be read as box out of (I ref | Other tag): it is an I, and the
// overlap check proves that no Other is a Q[P1]. So it is traced as mutable.
TEST_F(MatchTypeTest, ExtractableThroughProvidedTraitIsMutable)
{
  std::string src = std::string(trace_src) +
    "interface Test\n"
    "  fun z(holder: (I ref | Other tag), q: Q[P1] box)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A = Q[P1](1)\n"
    "    let i: I = a\n"
    "    i.o()\n";

  DO(test_compile(src.c_str(), "reach"));
  match_indet_t indet = {false, NULL, NULL};

  ASSERT_EQ(OVERLAP_NO,
    could_overlap(type_of("q"), ast_childidx(type_of("holder"), 1), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("holder"), type_of("q"), &indet, &opt));
  ASSERT_FALSE(indet.set);
}

// GrowBare[P1] provides traits that LoopI and Other provide, so a holder
// (LoopI ref | Other tag) can hold one. Code can't read it as box: its Other
// tag member has no proof that it can't be a GrowBare[P1], and tag can't be
// read. A probe with subtype checks instead of could_overlap denies it too, so
// it is traced as opaque.
TEST_F(MatchTypeTest, ExtractableDeniedThroughTagMemberIsOpaque)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "interface Other\n"
    "  fun g(): Other\n"
    "trait TA\n"
    "  fun f(): TA\n"
    "trait TB\n"
    "  fun g(): TB\n"
    "class GrowBare[X] is (TA & TB)\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "  fun g(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "interface Test\n"
    "  fun z(holder: (LoopI ref | Other tag), g: GrowBare[P1] box)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g: GrowBare[P1] = GrowBare[P1]\n"
    "    let ta: TA = g\n"
    "    let l: LoopI = ta\n"
    "    let tb: TB = g\n"
    "    let o: Other = tb\n";

  DO(test_compile(src, "reach"));
  match_indet_t indet = {false, NULL, NULL};

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("holder"), type_of("g"), &indet, &opt));
  ASSERT_FALSE(indet.set);
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable_subtype_only(type_of("holder"), type_of("g"), &opt));
}

// is_extractable_subtype_only counts two types as related only if one is a
// subtype of the other. A ^ in a type argument keeps them apart.
TEST_F(MatchTypeTest, ExtractableSubtypeOnlyKeepsEphemeralTypeArgsApart)
{
  const char* src =
    "class X\n"
    "trait T[A: #any*, B: #any*]\n"
    "class G[A: #any*]\n"
    "class K is T[X iso^, X iso]\n"
    "class Other\n"
    "interface Test\n"
    "  fun z(\n"
    "    g: G[X iso] ref, g_eph: G[X iso^] ref, g_tag: G[X iso^] tag,\n"
    "    k: K ref, t_none: T[X iso, X iso] ref, t_all: T[X iso^, X iso^] ref,\n"
    "    t_tag: T[X iso, X iso] tag, t_k: T[X iso^, X iso] ref,\n"
    "    t_k_tag: T[X iso^, X iso] tag, other: Other ref)\n";

  TEST_COMPILE(src);

  struct
  {
    const char* operand;
    const char* pattern;
    matchtype_t extractable;
  } tests[] = {
    {"g_eph", "g_eph", MATCHTYPE_ACCEPT},
    {"g_tag", "g_eph", MATCHTYPE_DENY_CAP},
    {"g_eph", "g", MATCHTYPE_REJECT},
    {"g", "g_eph", MATCHTYPE_REJECT},
    {"g_tag", "g", MATCHTYPE_REJECT},
    {"t_k", "k", MATCHTYPE_ACCEPT},
    {"k", "t_k", MATCHTYPE_ACCEPT},
    {"t_k_tag", "k", MATCHTYPE_DENY_CAP},
    {"t_none", "k", MATCHTYPE_REJECT},
    {"t_all", "k", MATCHTYPE_REJECT},
    {"k", "t_none", MATCHTYPE_REJECT},
    {"t_tag", "k", MATCHTYPE_REJECT}};

  for(auto& test : tests)
  {
    SCOPED_TRACE(std::string(test.operand) + " " + test.pattern);
    ast_t* operand = type_of(test.operand);
    ast_t* pattern = type_of(test.pattern);
    EXPECT_EQ(test.extractable,
      is_extractable_subtype_only(operand, pattern, &opt));
  }

  EXPECT_EQ(MATCHTYPE_REJECT, is_extractable_subtype_only(type_of("other"),
    type_of("g"), &opt));
  EXPECT_EQ(MATCHTYPE_REJECT, is_extractable_subtype_only(type_of("other"),
    type_of("k"), &opt));
}

// The same holder as a field of a class sent to another actor. ponyc can't
// compare all of G's type arguments, so the program takes the fallback in
// tracing, which runs the probes. Under a work limit in code generation, the
// probe of the Other tag member stops, so the trace mode rests on a stopped
// check: the compiler reports an error at the holder's type and writes nothing.
//
// G is a struct, because a struct is never a subtype of a trait. For a class,
// the work limit would also stop reach's check of whether a G is an A, and that
// is another error.
TEST_F(MatchTypeTest, CodegenStoppedTraceProbeIsError)
{
  std::string src = std::string(trace_src) +
    "struct G[X]\n"
    "  new create() => None\n"
    "class Holder\n"
    "  let s: W[U8] = W[U8]\n"
    "  let h: (I ref | Other tag)\n"
    "  new create(h': (I ref | Other tag)) => h = h'\n"
    "actor Receiver\n"
    "  be take(x: Holder iso) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let holder = recover iso\n"
    "      let a: A = Q[P1](1)\n"
    "      let i: I = a\n"
    "      Holder(i)\n"
    "    end\n"
    "    Receiver.take(consume holder)\n"
    "    G[Two]\n"
    "    G[Mid]\n"
    "    G[Three]\n" +
    uncompared_types;

  DO(test_compile(src.c_str(), "final"));
  overlap_set_work_limit(1);

  const char* errs[] = {undecided_trace, NULL};
  DO(test_expected_errors_resume("ir", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  EXPECT_EQ((size_t)20, e->line);
  EXPECT_STREQ(undecided_trace, e->msg);
  EXPECT_TRUE(frames_hold(e->frame, "type to trace: (I ref | Other tag)"));
  EXPECT_TRUE(frames_hold(e->frame,
    "the check that stopped compared this type: Other tag^"));
  EXPECT_TRUE(frames_hold(e->frame, "with this type: Q[P1 val] box"));
  EXPECT_TRUE(frames_hold(e->frame,
    "declare that one type provides the other with `is`"));
  EXPECT_TRUE(frames_hold(e->frame,
    "whether two type arguments of a generic type are the same"));
}

// Pair[A, String val] and Pair[U8, String iso] share no value, whatever A is,
// so the capability of a member with the one doesn't matter for a pattern with
// the other.

TEST_F(MatchTypeTest, UnionMemberWithOtherTypeArgCapCompiles)
{
  const char* src =
    "class Pair[X, Y]\n"
    "primitive P\n"
    "  fun f[A](x: (Pair[A, String val] val | Pair[U8, String iso] ref)) =>\n"
    "    match x\n"
    "    | let p: Pair[U8, String iso] ref => None\n"
    "    end\n"
    "  fun g[A](x: (Pair[A, String val] val | Pair[U8, String iso] ref)) ? =>\n"
    "    x as Pair[U8, String iso] ref";

  TEST_COMPILE(src);
}

// The type arguments differ in a capability. They are two types, and no value
// has both.
TEST_F(MatchTypeTest, UnionMemberWithAliasedTypeArgCapCompiles)
{
  const char* pairs[][2] = {{"String tag", "String iso"},
    {"String box", "String trn"}, {"String val", "String tag"},
    {"String tag", "String val"}, {"(String val, U8)", "(String tag, U8)"},
    {"(String tag | None)", "(String iso | None)"},
    {"(String box, U8)", "(String trn, U8)"}};

  for(auto& args : pairs)
  {
    std::string src = std::string("class Pair[X, Y]\n"
      "primitive P\n"
      "  fun f[A](x: (Pair[A, ") + args[0] + "] val |\n"
      "    Pair[U8, " + args[1] + "] ref))\n"
      "  =>\n"
      "    match x\n"
      "    | let p: Pair[U8, " + args[1] + "] ref => None\n"
      "    end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// An iso! is a tag and a trn! is a box, so for A = U8 the two members are one
// type, and the match could take a ref out of a val.
TEST_F(MatchTypeTest, UnionMemberWithSameTypeArgCapIsRejected)
{
  const char* pairs[][2] = {{"String iso!", "String tag"},
    {"String trn!", "String box"}, {"(String iso!, U8)", "(String tag, U8)"}};

  for(auto& args : pairs)
  {
    std::string src = std::string("class Pair[X, Y]\n"
      "primitive P\n"
      "  fun f[A](x: (Pair[A, ") + args[0] + "] val |\n"
      "    Pair[U8, " + args[1] + "] ref))\n"
      "  =>\n"
      "    match x\n"
      "    | let p: Pair[U8, " + args[1] + "] ref => None\n"
      "    end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "this capture violates capabilities, because "
      "the match would need to differentiate by capability at runtime instead "
      "of matching on type alone");
  }
}

// No instantiation gives a value that the pattern matches.
TEST_F(MatchTypeTest, GenericPatternWithOtherCapabilityCanNeverMatch)
{
  const char* receiver =
    "interface HasF[X]\n"
    "  fun f(x: X)\n"
    "class C[X]\n"
    "  fun ref f(x: X) => None\n"
    "primitive P\n"
    "  fun g[A](c: C[A]) =>\n"
    "    match c\n"
    "    | let i: HasF[A] box => None\n"
    "    end";

  TEST_ERRORS_1(receiver, "this pattern can never match");

  TearDown();
  SetUp();

  const char* type_argument =
    "class Box[X]\n"
    "class Pair[X, Y]\n"
    "primitive P\n"
    "  fun f[A](p: Pair[A, Box[A] iso]) =>\n"
    "    match p\n"
    "    | let q: Pair[U8, Box[U8] val] => None\n"
    "    end";

  TEST_ERRORS_1(type_argument, "this pattern can never match");
}

// A use of an iftype's type parameter in the branch has the narrowed type.
TEST_F(MatchTypeTest, IftypeNarrowedPatternCanNeverMatch)
{
  const char* src =
    "class Box[X]\n"
    "primitive P\n"
    "  fun f[A: (U8 | String val)](x: Box[A]) =>\n"
    "    iftype A <: U8 then\n"
    "      match x\n"
    "      | let b: Box[String val] => None\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, UnionPatternMemberWithOtherTypeArgCapCompiles)
{
  const char* src =
    "class Pair[X, Y]\n"
    "primitive P\n"
    "  fun f[A, B](x: Pair[A, String val] ref) =>\n"
    "    match x\n"
    "    | let p: (Pair[U8, String iso] val | Pair[B, String val] ref) =>\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, UnionTupleMemberEarlierDenyHidesLaterNoCompiles)
{
  const char* src =
    "class Pair[X, Y]\n"
    "type T is (Pair[U8, String iso] ref, U16)\n"
    "primitive P\n"
    "  fun f[A](x: ((Pair[A, String val] val, U8) |\n"
    "    (Pair[U8, String iso] ref, U16)))\n"
    "  =>\n"
    "    match x\n"
    "    | let t: T => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, UnionTupleMemberLaterElementCapCompiles)
{
  const char* src =
    "class Pair[X, Y]\n"
    "type T is (Pair[U8, String iso] ref, String ref)\n"
    "primitive P\n"
    "  fun f[A](x: ((Pair[A, String val] ref, String iso) |\n"
    "    (Pair[U8, String iso] ref, String ref)))\n"
    "  =>\n"
    "    match x\n"
    "    | let t: T => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest,
  UnionMemberTupleLayoutWithOtherTypeArgCapCompiles)
{
  const char* src =
    "class Pair[X, Y]\n"
    "class C\n"
    "type T is (Any ref, Pair[U8, String iso] ref)\n"
    "primitive P\n"
    "  fun f[A: Any ref, B](x: ((A, Pair[B, String val] ref) |\n"
    "    (C ref, Pair[U8, String iso] ref)))\n"
    "  =>\n"
    "    match x\n"
    "    | let t: T => None\n"
    "    end";

  TEST_COMPILE(src);
}

// Inside the iftype, A is a U8, so no Box[A] is a Box[String val], and the
// capability of the first member doesn't matter.
TEST_F(MatchTypeTest, IftypeNarrowedUnionMemberCompiles)
{
  const char* src =
    "class Box[X]\n"
    "primitive P\n"
    "  fun f[A: (U8 | String val)](x: (Box[A] val | Box[String val] ref)) =>\n"
    "    iftype A <: U8 then\n"
    "      match x\n"
    "      | let b: Box[String val] ref => None\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

// Inside the iftype, A is a Box[String val], so no Pair[A, (B | String iso)] is
// a Pair[Box[String ref], (U8 | String iso)].
TEST_F(MatchTypeTest, IftypeNarrowedMemberWithIsoCompiles)
{
  const char* src =
    "class Box[X]\n"
    "class Pair[X, Y]\n"
    "primitive P\n"
    "  fun f[A: (Box[String val] | Box[String ref]), B](\n"
    "    x: (Pair[A, (B | String iso)] val |\n"
    "      Pair[Box[String ref], (U8 | String iso)] ref))\n"
    "  =>\n"
    "    iftype A <: Box[String val] then\n"
    "      match x\n"
    "      | let p: Pair[Box[String ref], (U8 | String iso)] ref => None\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

// The narrowing holds in each kind of branch and in a method with a guard.
TEST_F(MatchTypeTest, NarrowedPatternCanNeverMatchInEachPlace)
{
  const char* places[] = {
    "  fun f[A: (U8 | U16 | String val)](x: Box[A]) =>\n"
    "    iftype A <: U16 then None\n"
    "    elseif A <: U8 then\n"
    "      match x | let b: Box[String val] => None end\n"
    "    end",

    "  fun f[A: (U8 | U16 | String val)](x: Box[A]) =>\n"
    "    iftype A <: (U8 | String val) then\n"
    "      iftype A <: (U8 | U16) then\n"
    "        match x | let b: Box[String val] => None end\n"
    "      end\n"
    "    end",

    "  fun f[A: (U8 | String val)](x: Box[A]) => None\n"
    "  fun f[A: (U8 | String val)](x: Box[A]) iftype A <: U8 =>\n"
    "    match x | let b: Box[String val] => None end"};

  for(const char* place : places)
  {
    std::string src = std::string("class Box[X]\nprimitive P\n") + place;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "this pattern can never match");
  }
}

// The work of the last could_overlap call on this thread, as the work limit
// counts it.
static size_t overlap_work()
{
  return overlap_step_count() + overlap_validation_count() +
    overlap_occurs_visit_count() + overlap_scan_count() +
    overlap_node_count();
}

// One order of a program's declarations, methods, union members and
// provides list.
struct DeclOrder
{
  bool iface_first;
  bool methods_reversed;
  bool union_reversed;
  bool provides_reversed;
};

static std::vector<DeclOrder> every_decl_order()
{
  std::vector<DeclOrder> orders;

  for(int i = 0; i < 16; i++)
    orders.push_back({(i & 1) != 0, (i & 2) != 0, (i & 4) != 0,
      (i & 8) != 0});

  return orders;
}

static std::string join_lines(std::vector<std::string> lines, bool reversed)
{
  if(reversed)
    std::reverse(lines.begin(), lines.end());

  std::string out;

  for(const std::string& l : lines)
    out += l;

  return out;
}

// C provides T1 and T2, and has I's methods but z. So could_overlap proves
// that no C is an I, the case's member C val is a REJECT, and the program
// compiles. When the work limit stops that query, the member is a capability
// denial: val can't be read as ref.
static std::string decl_order_src(const DeclOrder& o)
{
  std::string traits =
    "trait T1\n"
    "  fun t1(): U8\n"
    "trait T2\n"
    "  fun t2(): U8\n";
  std::string iface = "interface I\n" + join_lines({
    "  fun a(): U8\n",
    "  fun b(): U16\n",
    "  fun z(): None\n"}, o.methods_reversed);
  std::string cls = std::string("class C is ") +
    (o.provides_reversed ? "(T2 & T1)" : "(T1 & T2)") + "\n" + join_lines({
    "  fun a(): U8 => 0\n",
    "  fun b(): U16 => 0\n",
    "  fun t1(): U8 => 0\n",
    "  fun t2(): U8 => 0\n"}, o.methods_reversed);
  std::string use = std::string(
    "primitive P\n"
    "  fun f(x: ") +
    (o.union_reversed ? "(I ref | C val)" : "(C val | I ref)") +
    ") =>\n"
    "    match x\n"
    "    | let y: I ref => None\n"
    "    end\n"
    "interface Test\n"
    "  fun z(c: C val, i: I ref^)\n";

  return traits + (o.iface_first ? (iface + cls) : (cls + iface)) + use;
}

// Each error and frame text, with the operand union written as the source
// wrote it in place of `swapped`.
static std::vector<std::string> error_texts(errors_t* errors,
  const std::string& swapped, const std::string& written)
{
  std::vector<std::string> out;

  for(errormsg_t* e = errors_get_first(errors); e != NULL; e = e->next)
  {
    out.push_back(e->msg);

    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      out.push_back(std::string("  ") + f->msg);
  }

  for(std::string& text : out)
  {
    size_t at;

    while((at = text.find(swapped)) != std::string::npos)
      text.replace(at, swapped.size(), written);
  }

  return out;
}

// The match check gives the same errors in every order of the declarations,
// with no work limit, at a limit that the deciding query just fits in, and
// at one below it, where the query stops in every order.
TEST_F(MatchTypeTest, MatchCheckSameInEveryDeclarationOrder)
{
  size_t work = 0;
  std::vector<std::string> stopped_errors;

  for(const DeclOrder& o : every_decl_order())
  {
    std::string src = decl_order_src(o);
    TEST_COMPILE(src.c_str());

    ASSERT_EQ(OVERLAP_NO, could_overlap(type_of("c"), type_of("i"), &opt));
    ASSERT_FALSE(overlap_limit_hit());

    if(work == 0)
      work = overlap_work();

    ASSERT_EQ(work, overlap_work());

    overlap_set_work_limit(work);
    ASSERT_EQ(OVERLAP_NO, could_overlap(type_of("c"), type_of("i"), &opt));
    ASSERT_FALSE(overlap_limit_hit());

    overlap_set_work_limit(work - 1);
    ASSERT_EQ(OVERLAP_INDETERMINATE,
      could_overlap(type_of("c"), type_of("i"), &opt));
    ASSERT_TRUE(overlap_limit_hit());

    overlap_set_work_limit(work);
    TEST_COMPILE(src.c_str());

    overlap_set_work_limit(work - 1);
    const char* errs[] = {"this capture violates capabilities", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    std::vector<std::string> texts = error_texts(opt.check.errors,
      "(I ref | C val)", "(C val | I ref)");

    if(stopped_errors.empty())
      stopped_errors = texts;

    ASSERT_EQ(stopped_errors, texts);
    overlap_set_work_limit(0);

    // A new compile starts with no errors.
    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, AsCastMixedAliasedTypeParamAndNonEphemeralIso)
{
  const char* ok_src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "trait SomeTrait\n"
    "  fun m()\n"
    "class C[T: SomeTrait #any]\n"
    "  fun get(): (T! | Foo iso | NoSup) => NoSup\n"
    "  fun get_trn(): (T! | Foo trn | NoSup) => NoSup\n"
    "  fun test_non_eph(): (T! | Foo iso) ? =>\n"
    "    get() as (T! | Foo iso)\n"
    "  fun test_non_eph_trn(): (T! | Foo trn) ? =>\n"
    "    get_trn() as (T! | Foo trn)\n"
    "  fun test_consumed_exact(x: (T! | Foo iso | NoSup))\n"
    "    : (T! | Foo iso) ?\n"
    "  =>\n"
    "    (consume x) as (T! | Foo iso)\n"
    "  fun test_consumed_eph(x: (T! | Foo iso | NoSup)): (T! | Foo val) ? =>\n"
    "    (consume x) as (T! | Foo iso^)\n"
    "  fun test_consumed_trn_exact(x: (T! | Foo trn | NoSup))\n"
    "    : (T! | Foo trn) ?\n"
    "  =>\n"
    "    (consume x) as (T! | Foo trn)\n";

  TEST_COMPILE(ok_src);

  const char* bad_over_eph =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "trait SomeTrait\n"
    "  fun m()\n"
    "class C[T: SomeTrait #any]\n"
    "  fun test_over_eph(x: (T! | Foo iso | NoSup)): (T! | Foo val) ? =>\n"
    "    (consume x) as (T! | Foo iso)\n"
    "  fun test_over_eph_trn(x: (T! | Foo trn | NoSup)): (T! | Foo val) ? =>\n"
    "    (consume x) as (T! | Foo trn)\n";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(bad_over_eph, "expr", errs));
}

TEST_F(MatchTypeTest, AsCastPreservesExactTargetCapabilitiesAndModifiers)
{
  const char* ok_src =
    "class A\n"
    "class B\n"
    "class Foo\n"
    "class Inner\n"
    "trait T1\n"
    "trait T2\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun iso_alias(u: (A val | None)): A iso! ? => u as A iso!\n"
    "  fun iso_alias_as_tag(u: (A val | None)): A tag ? => u as A iso!\n"
    "  fun trn_alias(u: (A val | None)): A trn! ? => u as A trn!\n"
    "  fun trn_alias_as_box(u: (A val | None)): A box ? => u as A trn!\n"
    "  fun mixed_union(u: (A val | B iso | None)): (A iso! | B iso) ? =>\n"
    "    u as (A iso! | B iso)\n"
    "  fun aliased_view(x: (Aliased[iso->A ref] | None)): A tag ? =>\n"
    "    x as Aliased[iso->A ref]\n"
    "  fun star_producer[T: Inner #any*](p: {(): (T | None)} val): T ? =>\n"
    "    p() as T\n"
    "  fun tuple_eph(x: ((Foo iso, U8) | None)): Foo iso^ ? =>\n"
    "    (consume x) as (Foo iso^, _)\n"
    "  fun tuple_aliased(x: ((Foo val, U8) | None)): Foo iso! ? =>\n"
    "    x as (Foo iso!, _)\n"
    "  fun tuple_non_eph(x: ((Foo iso, U8) | None)): Foo iso ? =>\n"
    "    x as (Foo iso, _)\n"
    "  fun tuple_trn_eph(x: ((Foo trn, U8) | None)): Foo trn^ ? =>\n"
    "    (consume x) as (Foo trn^, _)\n"
    "  fun tuple_trn_aliased(x: ((Foo val, U8) | None)): Foo trn! ? =>\n"
    "    x as (Foo trn!, _)\n"
    "  fun tuple_trn_non_eph(x: ((Foo trn, U8) | None)): Foo trn ? =>\n"
    "    x as (Foo trn, _)\n"
    "  fun isect_non_eph(x: ((T1 iso & T2 iso) | None)): (T1 iso & T2 iso) ? =>\n"
    "    x as (T1 iso & T2 iso)\n"
    "  fun isect_eph(x: ((T1 iso & T2 iso) | None)): (T1 iso^ & T2 iso^) ? =>\n"
    "    (consume x) as (T1 iso^ & T2 iso^)\n";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "class A\n"
    "  var v: U64 = 1\n"
    "class B\n"
    "class Foo\n"
    "type Aliased[X: Any #any] is X!\n"
    "primitive P\n"
    "  fun bad_iso_alias_field(u: (A val | None)) ? =>\n"
    "    let x = (u as A iso!).v\n"
    "  fun bad_iso_alias_as_iso(u: (A val | None)): A iso ? =>\n"
    "    u as A iso!\n"
    "  fun bad_trn_alias_write(u: (A val | None)) ? =>\n"
    "    (u as A trn!).v = 2\n"
    "  fun bad_trn_alias_recover_iso(u: (A val | None)): A iso ? =>\n"
    "    recover iso (u as A trn!) end\n"
    "  fun bad_mixed_union_val(u: (A val | B iso | None))\n"
    "    : (A iso! | B val) ?\n"
    "  =>\n"
    "    (consume u) as (A iso! | B iso)\n"
    "  fun bad_aliased_view_iso(x: (Aliased[iso->A ref] | None)): A iso ? =>\n"
    "    x as Aliased[iso->A ref]\n"
    "  fun bad_tuple_non_eph_val(x: ((Foo iso, U8) | None)): Foo val ? =>\n"
    "    (consume x) as (Foo iso, _)\n"
    "  fun bad_tuple_trn_non_eph_val(x: ((Foo trn, U8) | None)): Foo val ? =>\n"
    "    (consume x) as (Foo trn, _)\n";

  const char* errs[] = {
    "can't read a field through A iso!",
    "function body isn't the result type",
    "left side is immutable",
    "can't recover to this capability",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(MatchTypeTest, AsCastDisjointStarTargetOmitsEphemeralityNote)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Foo #send*](x: U32): A ? =>\n"
    "    x as A\n";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    ASSERT_EQ(nullptr, strstr(f->msg, "has the capability #send*"));
  }
}

TEST_F(MatchTypeTest, AsCastToTypeWithAnotherEphemeralTypeArgNeverMatches)
{
  const char* src =
    "class C\n"
    "trait T[A: #any*]\n"
    "class Eph is T[C iso^]\n"
    "primitive P\n"
    "  fun f(x: (Eph iso | None)): T[C iso] iso^ ? =>\n"
    "    (consume x) as T[C iso] iso^\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, AsCastEphemeralTargetsRequireEphemeralOperand)
{
  const char* ok_src =
    "trait Tr\n"
    "class A is Tr\n"
    "class B\n"
    "interface I1\n"
    "interface I2\n"
    "class C\n"
    "  fun box arrow_iso(x: (this->A iso | None)): this->A iso ? =>\n"
    "    x as this->A iso\n"
    "  fun box arrow_trn(x: (this->A trn | None)): this->A trn ? =>\n"
    "    x as this->A trn\n"
    "primitive P\n"
    "  fun trait_iso(x: (A iso | None)): Tr iso ? =>\n"
    "    x as Tr iso\n"
    "  fun trait_trn(x: (A trn | None)): Tr trn ? =>\n"
    "    x as Tr trn\n"
    "  fun isect_tuple(x: (I1 iso & I2 iso)): (A iso, B tag) ? =>\n"
    "    x as (A iso, B tag)\n"
    "  fun consumed[T](x: A iso): T^ ? =>\n"
    "    (consume x) as T^\n";

  TEST_COMPILE(ok_src);
  TearDown();
  SetUp();

  // Consuming the operand makes this safe (A is a concrete class, not an empty
  // interface, so T cannot extract an unsafe tuple from it).
  DO(test_expected_error_with_frame(
    "class A\n"
    "primitive P\n"
    "  fun f[T](x: A iso): T^ ? =>\n"
    "    x as T^\n",
    "expr", "this capture violates capabilities",
    "Perhaps you meant to consume this variable"));
  TearDown();
  SetUp();

  // Consuming the operand doesn't make these safe, or the operand is a
  // viewpoint or a union.
  const char* cap_cases[] = {
    // Unconstrained T can be an unsafe tuple even after consuming x (#7068).
    "interface I1\n"
    "interface I2\n"
    "class B\n"
    "primitive P\n"
    "  fun f[T](x: (I1 iso & I2 iso)): (T^, B tag) ? =>\n"
    "    x as (T^, B tag)\n",

    "class A\n"
    "type Eph[X: Any #any] is X^\n"
    "class C\n"
    "  fun box f(x: (this->A iso | None)): Eph[this->A iso] ? =>\n"
    "    x as Eph[this->A iso]\n",

    "class A\n"
    "primitive P\n"
    "  fun f[T](x: A val): T^ ? =>\n"
    "    x as T^\n",

    "trait Tr\n"
    "class A is Tr\n"
    "primitive P\n"
    "  fun f(x: (A iso | None)): Tr iso^ ? =>\n"
    "    x as Tr iso^\n",

    "trait Tr\n"
    "class A is Tr\n"
    "primitive P\n"
    "  fun f(x: (A trn | None)): Tr trn^ ? =>\n"
    "    x as Tr trn^\n",

    "trait I1\n"
    "trait I2\n"
    "class A is (I1 & I2)\n"
    "primitive P\n"
    "  fun f(x: (A iso | None)): (I1 iso^ & I2 iso^) ? =>\n"
    "    x as (I1 iso^ & I2 iso^)\n",

    "class A\n"
    "primitive P\n"
    "  fun f[T: A #send*](x: (T! | None)): T ? =>\n"
    "    x as T\n",

    "class A\n"
    "primitive P\n"
    "  fun f(x: (A iso | None)): A iso^ ? =>\n"
    "    x as A iso^\n",

    "class A\n"
    "primitive P\n"
    "  fun f(x: (A trn | None)): A trn^ ? =>\n"
    "    x as A trn^\n",

    "class A\n"
    "primitive P\n"
    "  fun f(x: ((A iso, U8) | None)): (A iso^, U8) ? =>\n"
    "    x as (A iso^, U8)\n",

    "class A\n"
    "primitive P\n"
    "  fun f(x: ((A trn, U8) | None)): (A trn^, U8) ? =>\n"
    "    x as (A trn^, U8)\n"
  };

  for(const char* src : cap_cases)
  {
    TEST_ERRORS_1(src, "this capture violates capabilities");
    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, MatchAnyTrnAliasedResolvesUniqueAndPreservesAliased)
{
  // Any trn! aliases to Any box (not unique), so the tuple pattern is not
  // rejected via pairwise alias compatibility.
  const char* ok_src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun ok_match(u: (Any trn! | (Foo box, NoSup iso))): Bool =>\n"
    "    match consume u\n"
    "    | (let f: Foo box, let n: NoSup iso) => true\n"
    "    else false\n"
    "    end\n"
    "  fun ok_as(u: (Any trn! | (Foo box, NoSup iso)))\n"
    "    : (Foo box, NoSup iso) ?\n"
    "  =>\n"
    "    u as (Foo box, NoSup iso)\n";

  TEST_COMPILE(ok_src);
  TearDown();
  SetUp();

  // Any trn! and Foo trn! stay aliased against val and ref.
  const char* bad_src =
    "trait Mut\n"
    "  fun ref m()\n"
    "class Foo is Mut\n"
    "  fun ref m() => None\n"
    "primitive P\n"
    "  fun bad_any_val(u: Any trn!) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun bad_mut_ref(u: Foo trn!) =>\n"
    "    match u\n"
    "    | let m: Mut ref => None\n"
    "    end\n";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
  {
    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
    {
      ASSERT_EQ(nullptr, strstr(f->msg, "Perhaps you meant to consume"));
    }
  }
}

TEST_F(MatchTypeTest, MatchTypeCodegenDirectVsConsumed)
{
  const char* src =
    "class Foo\n"
    "interface Test\n"
    "  fun z(trn_op: Foo trn, trn_pat: Foo trn,\n"
    "    iso_eph_op: Foo iso^, iso_eph_pat: Foo iso^,\n"
    "    iso_op: Foo iso, mixed_op: (Foo val | Foo iso), iso_pat: Foo iso)";

  TEST_COMPILE(src);

  match_indet_t indet = {false, NULL, NULL};

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype_codegen_direct(
    type_of("trn_op"), type_of("trn_pat"), &indet, &opt));
  ASSERT_FALSE(indet.set);
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype_codegen(
    type_of("trn_op"), type_of("trn_pat"), &indet, &opt));
  ASSERT_FALSE(indet.set);

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype_codegen_direct(
    type_of("iso_eph_op"), type_of("iso_eph_pat"), &indet, &opt));
  ASSERT_FALSE(indet.set);

  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype_codegen_direct(
    type_of("iso_op"), type_of("iso_eph_pat"), &indet, &opt));
  ASSERT_FALSE(indet.set);

  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype_codegen_direct(
    type_of("mixed_op"), type_of("iso_pat"), &indet, &opt));
  ASSERT_FALSE(indet.set);
}

TEST_F(MatchTypeTest, TypeArgumentsThatDifferInAUnionMemberNeverMatch)
{
  struct
  {
    const char* operand;
    const char* pattern;
    bool matches;
  } cases[] =
  {
    {"Box[(C ref | C box)]", "Box[C box]", false},
    {"Box[Box[(C ref | C box)]]", "Box[Box[C box]]", false},
    {"Box[((C ref | C box), U8)]", "Box[(C box, U8)]", false},
    // K's method returns a Box[(C ref | C box)].
    {"K", "I[C box]", false},
    {"K", "I[(C ref | C box)]", true},
    {"Box[(C ref | C box)]", "Box[(C box | C ref)]", true},
    {"Box[(A | C box)]", "Box[C box]", true}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class C\n"
      "class Box[X]\n"
      "interface val I[X]\n"
      "  fun f(): Box[X] ref\n"
      "primitive K\n"
      "  fun f(): Box[(C ref | C box)] ref => Box[(C ref | C box)]\n"
      "primitive P\n"
      "  fun m[A: C #read](x: (") + c.operand + " | None)): U8 =>\n"
      "    match x\n"
      "    | let y: " + c.pattern + " => 1\n"
      "    else 2 end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.matches)
    {
      TEST_COMPILE(src.c_str());
    } else {
      const char* errs[] = {"this pattern can never match", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

TEST_F(MatchTypeTest, MatchNonEphemeralOperandAgainstTraitAndInterfaceRejected)
{
  const char* prelude =
    "trait T\n"
    "trait U\n"
    "interface I\n"
    "interface J\n"
    "class A is T\n";

  // Each rejected case uses a non-ephemeral iso or trn operand against a trait
  // or interface pattern that requires an ephemeral capability. All must fail
  // with a capability error and the consume hint.
  const char* rejected_with_hint[] = {
    "primitive P\n  fun f(x: A iso) => match x | let y: T val => None end\n",
    "primitive P\n  fun f(x: A iso) => match x | let y: T ref => None end\n",
    "primitive P\n  fun f(x: A iso) => match x | let y: T box => None end\n",
    "primitive P\n  fun f(x: A iso) => match x | let y: T iso => None end\n",
    "primitive P\n  fun f(x: A iso) => match x | let y: T trn => None end\n",
    "primitive P\n  fun f(x: A trn) => match x | let y: T val => None end\n",
    "primitive P\n  fun f(x: A trn) => match x | let y: T ref => None end\n",
    "primitive P\n  fun f(x: A trn) => match x | let y: T trn => None end\n",
    "primitive P\n  fun f(x: A iso) => match x | let y: I val => None end\n",
    "primitive P\n  fun f(x: A iso) => match x | let y: I ref => None end\n",
    "primitive P\n  fun f(x: A iso) => match x | let y: I box => None end\n",
    "primitive P\n  fun f(x: A iso) => match x | let y: I iso => None end\n",
    "primitive P\n  fun f(x: A trn) => match x | let y: I val => None end\n",
    "primitive P\n  fun f(x: A trn) => match x | let y: I ref => None end\n",
    "primitive P\n  fun f(x: A trn) => match x | let y: I trn => None end\n",
    "primitive P\n  fun f(x: T iso) => match x | let y: U val => None end\n",
    "primitive P\n  fun f(x: T iso) => match x | let y: U ref => None end\n",
    "primitive P\n  fun f(x: T iso) => match x | let y: U box => None end\n",
    "primitive P\n  fun f(x: T iso) => match x | let y: U iso => None end\n",
    "primitive P\n  fun f(x: T trn) => match x | let y: U val => None end\n",
    "primitive P\n  fun f(x: T trn) => match x | let y: U ref => None end\n",
    "primitive P\n  fun f(x: T trn) => match x | let y: U trn => None end\n",
    "primitive P\n  fun f(x: I iso) => match x | let y: J val => None end\n",
    "primitive P\n  fun f(x: I iso) => match x | let y: J ref => None end\n",
    "primitive P\n  fun f(x: I iso) => match x | let y: J box => None end\n",
    "primitive P\n  fun f(x: I iso) => match x | let y: J iso => None end\n",
    "primitive P\n  fun f(x: I trn) => match x | let y: J val => None end\n",
    "primitive P\n  fun f(x: I trn) => match x | let y: J ref => None end\n",
    "primitive P\n  fun f(x: I trn) => match x | let y: J trn => None end\n",
    "primitive P\n  fun f(x: A iso): T val ? => x as T val\n",
    "primitive P\n  fun f(x: A iso): T ref ? => x as T ref\n",
    "primitive P\n  fun f(x: A iso): T iso^ ? => x as T iso^\n",
    "primitive P\n  fun f(x: A trn): T val ? => x as T val\n",
    "primitive P\n  fun f(x: T iso): U val ? => x as U val\n",
    "primitive P\n  fun f(x: I iso): J val ? => x as J val\n",
  };

  for(const char* body : rejected_with_hint)
  {
    SCOPED_TRACE(body);
    std::string src = std::string(prelude) + body;
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "this capture violates capabilities",
      "Perhaps you meant to consume this variable"));
    TearDown();
    SetUp();
  }

  // Consumed operands and non-upgrading capability matches compile.
  std::string ok_src = std::string(prelude) +
    "primitive P\n"
    "  fun ok1(x: A iso) => match consume x | let y: T val => None end\n"
    "  fun ok2(x: A iso) => match consume x | let y: T ref => None end\n"
    "  fun ok3(x: A iso) => match consume x | let y: T box => None end\n"
    "  fun ok4(x: A iso) => match consume x | let y: T iso => None end\n"
    "  fun ok5(x: A trn) => match consume x | let y: T val => None end\n"
    "  fun ok6(x: A trn) => match consume x | let y: T ref => None end\n"
    "  fun ok7(x: A trn) => match consume x | let y: T trn => None end\n"
    "  fun ok8(x: A iso) => match consume x | let y: I val => None end\n"
    "  fun ok9(x: T iso) => match consume x | let y: U val => None end\n"
    "  fun ok10(x: T trn) => match consume x | let y: U val => None end\n"
    "  fun ok11(x: I iso) => match consume x | let y: J val => None end\n"
    "  fun ok12(x: (A iso | None)): T val ? => (consume x) as T val\n"
    "  fun ok13(x: (A iso | None)): T iso^ ? => (consume x) as T iso^\n"
    "  fun ok14(x: A iso) => match x | let y: T tag => None end\n"
    "  fun ok15(x: A trn) => match x | let y: T box => None end\n"
    "  fun ok16(x: A trn) => match x | let y: T tag => None end\n";

  TEST_COMPILE(ok_src.c_str());
}

TEST_F(MatchTypeTest, MatchNonEphemeralTypeParamAgainstSameTypeParamRejected)
{
  const char* prelude =
    "class Foo\n"
    "class Holder[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n";

  // Plain and cap-series non-ephemeral typeparam matches against the same
  // typeparam fail with the consume hint.
  const char* rejected_with_hint[] = {
    "primitive P\n"
    "  fun f[A: Any #send](x: A) => match x | let y: A => None end\n",
    "primitive P\n"
    "  fun f[A: Foo iso](x: A) => match x | let y: A => None end\n",
    "primitive P\n"
    "  fun f[A: Foo trn](x: A) => match x | let y: A => None end\n",
    "primitive P\n"
    "  fun f[A: Foo #any](x: A): A^ ? => x as A^\n",
    "primitive P\n"
    "  fun f[A: Foo #any*](x: A!) => match x | let y: A! => None end\n",
  };

  for(const char* body : rejected_with_hint)
  {
    SCOPED_TRACE(body);
    std::string src = std::string(prelude) + body;
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "this capture violates capabilities",
      "Perhaps you meant to consume this variable"));
    TearDown();
    SetUp();
  }

  // Operands where consuming does not recover the required capability (such as
  // non-ephemeral trn matched against iso, or already-aliased operands), and a
  // field, which can't be consumed here, must not emit the consume hint.
  const char* rejected_no_hint[] = {
    "primitive P\n"
    "  fun f[A: Foo #send](h: Holder[A] ref) =>\n"
    "    match h.item | let y: A => None end\n",
    "trait T\n"
    "class C is T\n"
    "primitive P\n"
    "  fun f(x: C trn) => match x | let y: T iso => None end\n",
    "trait T\n"
    "trait U\n"
    "primitive P\n"
    "  fun f(x: T iso!) => match x | let y: U val => None end\n",
    "trait T\n"
    "trait U\n"
    "primitive P\n"
    "  fun f(x: T trn!) => match x | let y: U val => None end\n",
    "primitive P\n"
    "  fun f[A: Foo #send](x: A!) => match x | let y: A => None end\n",
    "type Al[Z: Any #any*] is Z!\n"
    "primitive P\n"
    "  fun f[A: Foo #any*](x: Al[A!]) => match x | let y: A! => None end\n",
  };

  for(const char* body : rejected_no_hint)
  {
    SCOPED_TRACE(body);
    std::string src = std::string(prelude) + body;
    TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      {
        ASSERT_EQ(nullptr, strstr(f->msg, "Perhaps you meant to consume"))
          << body;
      }
    }

    TearDown();
    SetUp();
  }

  // Consumed typeparam operands compile.
  std::string ok_src = std::string(prelude) +
    "primitive P\n"
    "  fun ok1[A: Any #send](x: A) => match consume x | let y: A => None end\n"
    "  fun ok2[A: Foo iso](x: A) => match consume x | let y: A => None end\n"
    "  fun ok3[A: Foo trn](x: A) => match consume x | let y: A => None end\n"
    "  fun ok4[A: Foo #any](x: (A | None)): A^ ? => (consume x) as A^\n"
    "  fun ok5[A: Foo #any*](x: A!) => match consume x | let y: A! => None end\n";

  TEST_COMPILE(ok_src.c_str());
}

TEST_F(MatchTypeTest, MatchEntityIsoAgainstTraitStoppedOverlapViolatesCap)
{
  std::string src = with_stop_prelude(
    "primitive Q\n"
    "  fun f(x: (GrowBare[P1] iso | None)) =>\n"
    "    match x\n"
    "    | let t: LoopI iso => None\n"
    "    end");

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this capture violates capabilities", stopped_note));
}

TEST_F(MatchTypeTest, DisjointIntersectionMemberOverridesDenyCap)
{
  const char* src =
    "interface LoopI\n"
    "  fun ref next(): LoopI\n"
    "trait E\n"
    "  fun other(): U8 => 0\n"
    "class D\n"
    "  fun other(): U8 => 0\n"
    "class C\n"
    "  fun ref next(): LoopI => this\n"
    "primitive N\n"
    "trait T1\n"
    "trait T2\n"
    "trait U\n"
    "class K is (T1 & U)\n"
    "class Foo\n"
    "interface NonEmpty\n"
    "  fun foo()\n"
    "class Bar is NonEmpty\n"
    "  fun foo() => None\n"
    "primitive Test\n"
    // #8847: pattern intersection (both orders).
    "  fun f1a(d: D iso, b: Bool) =>\n"
    "    match (if b then d else recover iso C end end)\n"
    "    | let t: (Any iso & LoopI iso) => None\n"
    "    end\n"
    "  fun f1b(d: D iso, b: Bool) =>\n"
    "    match (if b then d else recover iso C end end)\n"
    "    | let t: (LoopI iso & Any iso) => None\n"
    "    end\n"
    // #8847: operand intersection (both orders).
    "  fun f2a(e: (Any iso & E iso), b: Bool) =>\n"
    "    match (if b then e else (N, recover iso C end) end)\n"
    "    | (let a: N tag, let c: LoopI iso) => None\n"
    "    end\n"
    "  fun f2b(e: (E iso & Any iso), b: Bool) =>\n"
    "    match (if b then e else (N, recover iso C end) end)\n"
    "    | (let a: N tag, let c: LoopI iso) => None\n"
    "    end\n"
    // #7991 (both orders).
    "  fun f3a(v: ((T1 tag & T2 tag) | U val)): (K val | None) =>\n"
    "    match v | let k: K val => k else None end\n"
    "  fun f3b(v: ((T2 tag & T1 tag) | U val)): (K val | None) =>\n"
    "    match v | let k: K val => k else None end\n"
    // #7847: tuple vs intersection and intersection vs tuple (both orders).
    "  fun f4a(x: ((Foo ref, Bool) | Bar val)) =>\n"
    "    match x | let a: (Any val & NonEmpty val) => None end\n"
    "  fun f4b(x: ((Foo ref, Bool) | Bar val)) =>\n"
    "    match x | let a: (NonEmpty val & Any val) => None end\n"
    "  fun f4c(x: ((Any box & NonEmpty box) | (Foo ref, U8))): Bool =>\n"
    "    match x | (let f: Foo ref, let u: U8) => true else false end\n"
    "  fun f4d(x: ((NonEmpty box & Any box) | (Foo ref, U8))): Bool =>\n"
    "    match x | (let f: Foo ref, let u: U8) => true else false end\n";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, UnionOperandSplitBeforePatternIntersection)
{
  // #7831: valid union-vs-intersection match compiles in both orders.
  const char* valid_src =
    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "class C is (T1 & T2)\n"
    "type AB is (A ref | B val)\n"
    "type CB is (C ref | B val)\n"
    "primitive Test\n"
    "  fun f1(x: (C ref | B val)) =>\n"
    "    match x | let y: (T1 ref & T2 ref) => None end\n"
    "  fun f2(x: (C ref | B val)) =>\n"
    "    match x | let y: (T2 ref & T1 ref) => None end\n"
    "  fun f3(x: CB) =>\n"
    "    match x | let y: (T1 ref & T2 ref) => None end\n"
    "  fun f4[X: (C ref | B val)](x: X) =>\n"
    "    match x | let y: (T1 ref & T2 ref) => None end\n"
    "  fun f5[X: CB](x: X) =>\n"
    "    match x | let y: (T1 ref & T2 ref) => None end\n"
    "  fun z(ab: (A | B), ab_alias: AB, cb_alias: CB,\n"
    "    p: (T1 & T2), p_ref: (T1 ref & T2 ref), p_box: (T1 box & T2 box),\n"
    "    p_val: (T1 val & T2 val))\n"
    "  => None\n"
    "class ArrowHost\n"
    "  fun box arrow_rej[X: (A ref | B val)](x: this->X) => None\n"
    "  fun box arrow_acc[X: (C val | B ref)](x: this->X) => None\n"
    "  fun box arrow_deny[X: (C ref | B val)](x: this->X) => None\n";

  TEST_COMPILE(valid_src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("ab"), type_of("p"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("ab"), type_of("p"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("ab_alias"), type_of("p_ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("ab_alias"), type_of("p_ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cb_alias"), type_of("p_ref"), NULL, &opt));

  ast_t* x_rej = ast_type(ast_child(ast_childidx(
    lookup_member("ArrowHost", "arrow_rej"), 3)));
  ast_t* x_acc = ast_type(ast_child(ast_childidx(
    lookup_member("ArrowHost", "arrow_acc"), 3)));
  ast_t* x_deny = ast_type(ast_child(ast_childidx(
    lookup_member("ArrowHost", "arrow_deny"), 3)));

  ASSERT_EQ(TK_ARROW, ast_id(x_rej));
  ASSERT_EQ(TK_ARROW, ast_id(x_acc));
  ASSERT_EQ(TK_ARROW, ast_id(x_deny));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(x_rej, type_of("p_box"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(x_rej, type_of("p_box"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(x_acc, type_of("p_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(x_deny, type_of("p_ref"), NULL, &opt));

  // Unflattened TK_ARROW over a union alias reaches TK_UNIONTYPE directly.
  ast_t* arrow_ab = ast_dup(x_rej);
  ast_t* arrow_ab_rhs = ast_childidx(arrow_ab, 1);
  ast_replace(&arrow_ab_rhs, ast_dup(type_of("ab_alias")));
  ast_t* arrow_cb = ast_dup(x_rej);
  ast_t* arrow_cb_rhs = ast_childidx(arrow_cb, 1);
  ast_replace(&arrow_cb_rhs, ast_dup(type_of("cb_alias")));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(arrow_ab, type_of("p_box"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(arrow_cb, type_of("p_box"), NULL, &opt));
  ast_free_unattached(arrow_ab);
  ast_free_unattached(arrow_cb);

  const char* impossible_cases[] = {
    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "primitive P\n"
    "  fun f(x: (A | B)) => match x | let y: (T1 & T2) => None end\n",

    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "type AB is (A | B)\n"
    "primitive P\n"
    "  fun f(x: AB) => match x | let y: (T1 & T2) => None end\n",

    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "type AB is (A | B)\n"
    "primitive P\n"
    "  fun f[X: AB](x: X) => match x | let y: (T1 & T2) => None end\n",

    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "primitive P\n"
    "  fun f[X: (A | B)](x: X) => match x | let y: (T1 & T2) => None end\n",

    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "class Host\n"
    "  fun box f[X: (A ref | B val)](x: this->X) =>\n"
    "    match x | let y: (T1 box & T2 box) => None end\n",
  };

  for(const char* src : impossible_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "this pattern can never match");
  }
}

// A union can only be a member of an intersection through a type parameter: in
// its constraint, or in what an iftype adds to it. #8899.
static const char* const nested_union_types =
  "trait T1\n"
  "trait T2\n"
  "trait T3\n"
  "class A is (T1 & T3)\n"
  "class B is (T2 & T3)\n"
  "class C is (T1 & T2 & T3)\n"
  "trait T4\n"
  "class D is (T1 & T4)\n"
  "interface HasF\n"
  "  fun f()\n"
  "interface HasG\n"
  "  fun g()\n"
  "interface HasFG\n"
  "  fun f()\n"
  "  fun g()\n"
  "primitive P\n";

TEST_F(MatchTypeTest, UnionInIntersectionOperandCanNeverMatch)
{
  const char* cases[] = {
    "  fun f[X: (A ref | B ref), W: (X & T3 ref)](w: W) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n",

    "  fun f[X: (A ref | B ref), W: (T3 ref & X)](w: W) =>\n"
    "    match w | let y: (T2 ref & T1 ref) => None end\n",

    "  fun f[X: (A ref | B ref)](x: X) =>\n"
    "    iftype X <: T3 ref then\n"
    "      match x | let y: (T1 ref & T2 ref) => None end\n"
    "    end\n",

    "  fun f[X: (A ref | B ref), W: (X & T3 ref)](w: this->W) =>\n"
    "    match w | let y: (T1 box & T2 box) => None end\n",

    "  fun f[X: (A ref | B ref), W: (X & T3 ref), V: (W & T3 ref)](v: V) =>\n"
    "    match v | let y: (T1 ref & T2 ref) => None end\n",

    // Each of the four pairs of a class and a trait is ruled out.
    "  fun f[X: (A ref | B ref), Y: (T1 ref | T2 ref), W: (X & Y)](w: W) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n",

    "  fun f[X: (A ref | B ref), W: (X & T3 ref)](w: (W, U8)) =>\n"
    "    match w | (let y: (T1 ref & T2 ref), let n: U8) => None end\n",

    "  fun f[X: (A ref | B ref), W: (X & T3 ref)](w: (W | None)) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n",

    "  fun f[X: (A ref | B ref), W: (X & T3 ref)](w: W) ? =>\n"
    "    let y = w as (T1 ref & T2 ref)\n",

    // C has both traits of the pattern, but it isn't a T4, so W is a D.
    "  fun f[X: (C ref | D ref), W: (X & T4 ref)](w: W) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n",

    "  fun f[X: (A ref | B ref), W: (X & T3 ref), Y: (T1 ref & T2 ref)](\n"
    "    w: W)\n"
    "  =>\n"
    "    match w | let y: Y => None end\n",

    // C isn't a T4, so Y is only a B.
    "  fun f[Z: (C ref & T4 ref), Y: (B ref | Z), W: (Y & T3 ref)](w: W) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n",

    // No value can match, so the capability doesn't matter.
    "  fun f[X: (A val | B val), W: (X & T3 val)](w: W) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n"};

  for(const char* c : cases)
  {
    std::string src = std::string(nested_union_types) + c;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "this pattern can never match");
  }
}

TEST_F(MatchTypeTest, UnionInIntersectionOperandCanMatch)
{
  const char* cases[] = {
    "  fun f[X: (A ref | C ref), W: (X & T3 ref)](w: W) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n",

    "  fun f[X: (A ref | T1 ref), W: (X & T3 ref)](w: W) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n",

    "  fun f[X: (A ref | C ref)](x: X) =>\n"
    "    iftype X <: T3 ref then\n"
    "      match x | let y: (T1 ref & T2 ref) => None end\n"
    "    end\n",

    "  fun f[X: (A ref | B ref), W: (X & T3 ref)](w: W) =>\n"
    "    match w | let y: (T1 ref & T3 ref) => None end\n",

    // An object can have the methods of both interfaces.
    "  fun f[X: (HasF ref | B ref), W: (X & HasG ref)](w: W) =>\n"
    "    match w | let y: (HasFG ref & T1 ref) => None end\n"};

  for(const char* c : cases)
  {
    std::string src = std::string(nested_union_types) + c;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(MatchTypeTest, UnionInIntersectionOperandCapabilityStaysDenied)
{
  std::string src = std::string(nested_union_types) +
    "  fun f[X: (A val | C val), W: (X & T3 val)](w: W) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n";

  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
}

// #8996: T3 #any alone could be a val, but only a C can match, and a C is a
// ref.
TEST_F(MatchTypeTest, CapabilitySetBesideUnionInOperandCompiles)
{
  const char* cases[][2] = {
    {"[X: (B val | C ref), W: (X & T3 #any)]", "T1 ref"},
    {"[X: (B val | C ref), W: (T3 #any & X)]", "T1 ref"},
    {"[X: (B val | C ref), W: (X & T3 #read)]", "T1 ref"},
    {"[X: (B val | C ref), W: (X & T3 #any)]", "C ref"},
    {"[X: (A val | C ref), W: (X & T3 #any)]", "(T1 ref & T2 ref)"},
    {"[X: (B val | C ref), W: (X & T3 #any)]", "(T1 ref | U8)"}};

  for(auto& c : cases)
  {
    std::string src = std::string(nested_union_types) +
      "  fun f" + c[0] + "(w: W) =>\n"
      "    match w | let y: " + c[1] + " => None end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(MatchTypeTest, CapabilitySetBesideUnionInOperandStaysDenied)
{
  const char* cases[][2] = {
    // A B can match, and it is a val.
    {"[X: (B val | C ref), W: (X & T3 #any)]", "T2 ref"},
    {"[X: (C val | C ref), W: (X & T3 #any)]", "T1 ref"},
    {"[X: (B val | C ref), W: (X & T3 #any)]", "T1 val"},
    // The T1 can be any class.
    {"[X: (B val | T1 #read), W: (X & T3 #any)]", "T2 ref"},
    // w is a tag if W is a C iso.
    {"[X: (B val | C iso), W: (X & T3 #any)]", "T1 ref"},
    {"[X: (A val | C box), W: (X & T3 #any)]", "(T1 ref & T2 ref)"}};

  for(auto& c : cases)
  {
    std::string src = std::string(nested_union_types) +
      "  fun f" + c[0] + "(w: W) =>\n"
      "    match w | let y: " + c[1] + " => None end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
  }
}

// The result for a union in the pattern is recorded, and must be the same
// inside an intersection and outside of it.
TEST_F(MatchTypeTest, UnionInIntersectionPatternAndOperandCanNeverMatch)
{
  std::string src = std::string("trait T5\ntrait T6\n"
    "type E is ((T1 ref & T2 ref) | T4 ref)\n") + nested_union_types +
    "  fun f[X: (A ref | B ref), W: (X & T3 ref), V: (E & T6 ref)](w: W) =>\n"
    "    match w | let y: (V | T5 ref) => None end\n";

  TEST_ERRORS_1(src.c_str(), "this pattern can never match");
}

// The union has a member that can match, and one that can't.
TEST_F(MatchTypeTest, UnionInIntersectionOperandLeavesOtherMembers)
{
  std::string src = std::string(nested_union_types) +
    "  fun f[X: (A val | B val), W: (X & T3 val)](w: (W | C ref)) =>\n"
    "    match w | let y: (T1 ref & T2 ref) => None end\n";

  TEST_COMPILE(src.c_str());
}

// Each type parameter adds a union, so the choices double with each one. Past
// the limit, the match is accepted. Only the last union rules a choice out.
TEST_F(MatchTypeTest, ManyUnionsInIntersectionOperandAreBounded)
{
  for(int unions : {4, 40})
  {
    std::string traits;
    std::string all;
    std::string params;
    std::string members;

    for(int i = 0; i < unions; i++)
    {
      std::string n = std::to_string(i);
      traits += "trait UU" + n + "\ntrait VV" + n + "\n";
      all += " & UU" + n + " & VV" + n;
      params += "X" + n + ": (UU" + n + " ref | VV" + n + " ref), ";
      members += "X" + n + " & ";
    }

    std::string src = traits +
      "trait T1\n"
      "trait T2\n"
      "class A is (T1" + all + ")\n"
      "class B is (T2" + all + ")\n"
      "primitive P\n"
      "  fun f[" + params + "Z: (A ref | B ref), W: (" + members + "Z)](\n"
      "    w: W)\n"
      "  =>\n"
      "    match w | let y: (T1 ref & T2 ref) => None end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(unions == 4)
    {
      TEST_ERRORS_1(src.c_str(), "this pattern can never match");
    } else {
      TEST_COMPILE(src.c_str());
    }
  }
}

// Each constraint names the two before it, so the paths to T3 double with each
// one.
TEST_F(MatchTypeTest, DoublingConstraintsInMatchOperandAreBounded)
{
  std::string params = "VV0: T3 ref, UU0: T3 ref, ";

  for(int i = 1; i <= 12; i++)
  {
    std::string n = std::to_string(i);
    std::string before = std::to_string(i - 1);
    std::string both = ": (VV" + before + " & UU" + before + "), ";
    params += "VV" + n + both + "UU" + n + both;
  }

  const char* cases[][2] = {
    {"X: (A ref | C ref), W: (X & VV12)", "(T1 ref & T2 ref)"},
    {"X: (A ref | C ref), Q: (VV12 & T1 ref & T2 ref), W: (X & T3 ref)",
      "Q"}};

  for(auto& c : cases)
  {
    std::string src = std::string(nested_union_types) +
      "  fun f[" + params + c[0] + "](w: W) =>\n"
      "    match w | let y: " + c[1] + " => None end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(MatchTypeTest, TypeParamOperandPreservesIdentityInPatternIntersection)
{
  const char* valid_src =
    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "class C is (T1 & T2)\n"
    "type WithT1[T] is (T & T1 box)\n"
    "type WithT1Rev[T] is (T1 box & T)\n"
    "primitive P\n"
    "  fun f1[X: Con #read, Y: X](x: X) =>\n"
    "    iftype Y <: X then\n"
    "      match x | let y: Y => None end\n"
    "    end\n"
    "  fun f2[X: Con #read, Y: (X & X)](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f3[X: Con #any, Y: (X & X)](x: X) =>\n"
    "    match consume x | let y: Y => None end\n"
    "  fun f4a[X: Con #read, Y: (X & T1 box)](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f4b[X: Con #read, Y: (T1 box & X)](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f5[X, Y: (X & T1 tag)](x: X): Y ? =>\n"
    "    consume x as Y\n"
    "  fun f6a[X: Con #read, Z: (X & T1 box), Y: (X & Z)](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f6b[X: Con #read, Z: (T1 box & X), Y: (Z & X)](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f7[X: (A #read | B val), Y: (X & T1 box)](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f8a[X: (C #read | B val), Y: (X & T1 box & T2 box)](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f8b[X: (C #read | B val), Y: (T2 box & T1 box & X)](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f9a[X: (C #read | B val), Z: (X & T1 box), Y: (Z & T2 box)](\n"
    "    x: X)\n"
    "  =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f9b[X: (C #read | B val), Z: (T1 box & X), Y: (T2 box & Z)](\n"
    "    x: X)\n"
    "  =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f10a[X: (C #read | B val), Y: (WithT1[X] & T2 box)](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    "  fun f10b[X: (C #read | B val), Y: (T2 box & WithT1Rev[X])](x: X) =>\n"
    "    match x | let y: Y => None end\n"
    // Order-independence when an iftype-narrowed W shares a root with outer W.
    "  fun f_wz[X: (C #read | B val), W, Z: (W & W), U, Y](x: X) =>\n"
    "    iftype W <: (X & X) then\n"
    "      iftype U <: (W & Z) then\n"
    "        iftype Y <: (U & T1 box & T2 box) then\n"
    "          match x | let y: Y => None end\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "  fun f_zw[X: (C #read | B val), W, Z: (W & W), U, Y](x: X) =>\n"
    "    iftype W <: (X & X) then\n"
    "      iftype U <: (Z & W) then\n"
    "        iftype Y <: (U & T1 box & T2 box) then\n"
    "          match x | let y: Y => None end\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "trait T3\n"
    "class D is T3\n"
    "class Foo\n"
    "class E2\n"
    "interface I2[E: #any*]\n"
    "  fun a(): E\n"
    "  fun b()\n"
    "trait T1a\n"
    "  fun a(): Foo iso\n"
    "interface T2b\n"
    "  fun b()\n"
    "type T1Box is T1 box\n"
    "type WithT1Box[T] is (T & T1 box)\n"
    "type AliasT[T] is T\n"
    "class Host\n"
    "  fun box h1[X: Con #read, Y: (X & T1 box)](x: this->X) =>\n"
    "    match x | let y: this->Y => None end\n"
    "  fun box h2[X: Con #read, Y: (T1 box & X)](x: this->X) =>\n"
    "    match x | let y: this->Y => None end\n"
    // Order-independence when a reference to Y narrowed to ref (via W1)
    // precedes Y.
    "  fun box cap_order1[X: (C #share | B val), Y: (X | D ref),\n"
    "    W1: (Y & T3 ref), Z: ((W1 | Y) & T1 tag & T2 tag)](x: X)\n"
    "  =>\n"
    "    match x | let z: Z => None end\n"
    "  fun box cap_order2[X: (C #share | B val), Y: (X | D ref),\n"
    "    W1: (Y & T3 ref), Z: ((Y | W1) & T1 tag & T2 tag)](x: X)\n"
    "  =>\n"
    "    match x | let z: Z => None end\n"
    // An I2[Foo iso^] isn't a T1a, but an object can be both, so the pattern
    // can match. That includes nested type-parameter constraints.
    "  fun box whole_pattern_eph[X: (I2[Foo iso^] ref | D ref),\n"
    "    Y: (X & T1a ref & T2b ref)](x: X)\n"
    "  =>\n"
    "    match x | let y: Y => None end\n"
    "  fun box whole_pattern_eph_nested1[W: (I2[Foo iso^] ref | D ref),\n"
    "    X: W, Y: (X & (W | U8) & T1a ref & T2b ref)](x: X)\n"
    "  =>\n"
    "    match x | let y: Y => None end\n"
    "  fun box whole_pattern_eph_nested2[W: (I2[Foo iso^] ref | D ref),\n"
    "    X: (W | E2 ref), Y: (X & W & T1a ref & T2b ref)](x: X)\n"
    "  =>\n"
    "    match x | let y: Y => None end\n"
    "  fun box identity_read[X: (C #read | B val), Z: (X | A val),\n"
    "    Zc: (X | C val), Xa: (C #share | B val), Za: (Xa & T1 tag),\n"
    "    Zb: (Xa | A val), Zbc: (Xa | C val), Ra: WithT1Box[X],\n"
    "    U: T2 box, W: T2 #read, WTag: T2 tag, WBox: T2 box](\n"
    "    x: X, xa: this->Xa, tza: this->Za, tzb: this->Zb, zc: Zc,\n"
    "    tzbc: this->Zbc, tw1: this->AliasT[Za], ra: Ra, u: U,\n"
    "    tw: this->W, z: Z, xu: (X | A val), xuc: (X | C val),\n"
    "    t1: T1 box, t2: T2 box, t1t: T1 tag, t2t: T2 tag, t1a: T1Box,\n"
    "    u23: (T2 box | T3 box), twt: this->WTag, tx: this->X,\n"
    "    twb: this->WBox, bwt: box->WTag, bxa: box->Xa, btza: box->Za,\n"
    "    btzb: box->Zb, btzbc: box->Zbc, btw1: box->AliasT[Za])\n"
    "  => None\n"
    "  fun box identity_reject[X: (A #read | B val), Z: (X | A val),\n"
    "    Xa: (A #share | B val), Za: (Xa & T1 tag), Zb: (Xa | A val),\n"
    "    Ra: WithT1Box[X], U: T2 box, W: T2 #read, WTag: T2 tag,\n"
    "    WBox: T2 box](\n"
    "    x: X, xa: this->Xa, tza: this->Za, tzb: this->Zb,\n"
    "    tw1: this->AliasT[Za], ra: Ra, u: U, tw: this->W, z: Z,\n"
    "    xu: (X | A val), t1: T1 box, t2: T2 box, t1t: T1 tag, t2t: T2 tag,\n"
    "    t1a: T1Box, u23: (T2 box | T3 box), twt: this->WTag, tx: this->X,\n"
    "    twb: this->WBox, bwt: box->WTag, bxa: box->Xa, btza: box->Za,\n"
    "    btzb: box->Zb, btw1: box->AliasT[Za])\n"
    "  => None\n"
    "  fun box arrow_cover[A2: Con #read, X1: C ref, X2: (C ref | B ref),\n"
    "    X3: (A ref | B ref)](\n"
    "    tc: this->C ref, tcu: (this->C ref | C ref),\n"
    "    tct: this->C trn, tctu: (this->C trn | C trn),\n"
    "    ac: A2->C ref, acu: (A2->C ref | C ref),\n"
    "    tx1: this->X1, tx1u: (this->X1 | X1 ref),\n"
    "    tx2: this->X2, tx2u: (this->X2 | X2 ref),\n"
    "    tx3: this->X3, tx3u: (this->X3 | X3 ref),\n"
    "    ta2: this->AliasT[X2], ta2u: (this->AliasT[X2] | X2 ref),\n"
    "    ta3: this->AliasT[X3], ta3u: (this->AliasT[X3] | X3 ref),\n"
    "    t1: T1 box, t2: T2 box)\n"
    "  => None\n"
    "  fun box no_bounds[X, B2: Con #read, Y](by: B2->Y, any_ref: Any ref,\n"
    "    x: X)\n"
    "  =>\n"
    "    iftype X <: X then\n"
    "      let cx_null = consume x\n"
    "    end\n"
    "  fun box other_deny[X: (C val | B ref)](\n"
    "    x: X, t1r: T1 ref, t2r: T2 ref)\n"
    "  => None\n"
    // Diamond constraint DAGs (both reaching and non-reaching): memoize to
    // avoid exponential work.
    "  fun box diamond[X: (C #read | B val),\n"
    "    A0: (X & T1 box), A1: (A0 & A0), A2: (A1 & A1), A3: (A2 & A2),\n"
    "    A4: (A3 & A3), A5: (A4 & A4), A6: (A5 & A5), A7: (A6 & A6),\n"
    "    A8: (A7 & A7), A9: (A8 & A8), A10: (A9 & A9), A11: (A10 & A10),\n"
    "    A12: (A11 & A11), A13: (A12 & A12), A14: (A13 & A13),\n"
    "    A15: (A14 & A14), A16: (A15 & A15), A17: (A16 & A16),\n"
    "    A18: (A17 & A17), A19: (A18 & A18), A20: (A19 & A19),\n"
    "    B0: (T1 box & T2 box), B1: (B0 & B0), B2: (B1 & B1), B3: (B2 & B2),\n"
    "    B4: (B3 & B3), B5: (B4 & B4), B6: (B5 & B5), B7: (B6 & B6),\n"
    "    B8: (B7 & B7), B9: (B8 & B8), B10: (B9 & B9), B11: (B10 & B10),\n"
    "    B12: (B11 & B11), B13: (B12 & B12), B14: (B13 & B13),\n"
    "    Y: (B14 & A20)](x: X)\n"
    "  =>\n"
    "    match x | let y: Y => None end\n";

  TEST_COMPILE(valid_src);

  // Uses capability sets so losing X's identity turns ACCEPT into DENY_CAP.
  ast_t* id_params = ast_childidx(lookup_member("Host", "identity_read"), 3);
  ast_t* ir_x = ast_type(ast_childidx(id_params, 0));
  ast_t* ir_xa = ast_type(ast_childidx(id_params, 1));
  ast_t* ir_tza = ast_type(ast_childidx(id_params, 2));
  ast_t* ir_tzb = ast_type(ast_childidx(id_params, 3));
  ast_t* ir_zc = ast_type(ast_childidx(id_params, 4));
  ast_t* ir_tzbc = ast_type(ast_childidx(id_params, 5));
  ast_t* ir_tw1 = ast_type(ast_childidx(id_params, 6));
  ast_t* ir_ra = ast_type(ast_childidx(id_params, 7));
  ast_t* ir_u = ast_type(ast_childidx(id_params, 8));
  ast_t* ir_tw = ast_type(ast_childidx(id_params, 9));
  ast_t* ir_z = ast_type(ast_childidx(id_params, 10));
  ast_t* ir_xu = ast_type(ast_childidx(id_params, 11));
  ast_t* ir_xuc = ast_type(ast_childidx(id_params, 12));
  ast_t* ir_t1 = ast_type(ast_childidx(id_params, 13));
  ast_t* ir_t2 = ast_type(ast_childidx(id_params, 14));
  ast_t* ir_t1t = ast_type(ast_childidx(id_params, 15));
  ast_t* ir_t2t = ast_type(ast_childidx(id_params, 16));
  ast_t* ir_t1a = ast_type(ast_childidx(id_params, 17));
  ast_t* ir_u23 = ast_type(ast_childidx(id_params, 18));
  ast_t* ir_twt = ast_type(ast_childidx(id_params, 19));
  ast_t* ir_tx = ast_type(ast_childidx(id_params, 20));
  ast_t* ir_twb = ast_type(ast_childidx(id_params, 21));
  ast_t* ir_bwt = ast_type(ast_childidx(id_params, 22));
  ast_t* ir_bxa = ast_type(ast_childidx(id_params, 23));
  ast_t* ir_btza = ast_type(ast_childidx(id_params, 24));
  ast_t* ir_btzb = ast_type(ast_childidx(id_params, 25));
  ast_t* ir_btzbc = ast_type(ast_childidx(id_params, 26));
  ast_t* ir_btw1 = ast_type(ast_childidx(id_params, 27));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ir_xa));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ir_tza));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ir_tzb));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ir_tzbc));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ir_tw1));
  ASSERT_EQ(TK_ARROW, ast_id(ir_bxa));
  ASSERT_EQ(TK_ARROW, ast_id(ir_btza));
  ASSERT_EQ(TK_ARROW, ast_id(ir_btzb));
  ASSERT_EQ(TK_ARROW, ast_id(ir_btzbc));
  ASSERT_EQ(TK_ARROW, ast_id(ir_btw1));
  ASSERT_EQ(TK_ARROW, ast_id(ir_tw));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ir_twt));
  ASSERT_EQ(TK_ARROW, ast_id(ir_tx));
  ASSERT_EQ(TK_ARROW, ast_id(ir_twb));
  ASSERT_EQ(TK_ARROW, ast_id(ir_bwt));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(ir_xu));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ir_t1a));

  ast_t* rej_params = ast_childidx(
    lookup_member("Host", "identity_reject"), 3);
  ast_t* rj_x = ast_type(ast_childidx(rej_params, 0));
  ast_t* rj_xa = ast_type(ast_childidx(rej_params, 1));
  ast_t* rj_tza = ast_type(ast_childidx(rej_params, 2));
  ast_t* rj_tzb = ast_type(ast_childidx(rej_params, 3));
  ast_t* rj_tw1 = ast_type(ast_childidx(rej_params, 4));
  ast_t* rj_ra = ast_type(ast_childidx(rej_params, 5));
  ast_t* rj_u = ast_type(ast_childidx(rej_params, 6));
  ast_t* rj_tw = ast_type(ast_childidx(rej_params, 7));
  ast_t* rj_z = ast_type(ast_childidx(rej_params, 8));
  ast_t* rj_xu = ast_type(ast_childidx(rej_params, 9));
  ast_t* rj_t1 = ast_type(ast_childidx(rej_params, 10));
  ast_t* rj_t2 = ast_type(ast_childidx(rej_params, 11));
  ast_t* rj_t1t = ast_type(ast_childidx(rej_params, 12));
  ast_t* rj_t2t = ast_type(ast_childidx(rej_params, 13));
  ast_t* rj_t1a = ast_type(ast_childidx(rej_params, 14));
  ast_t* rj_u23 = ast_type(ast_childidx(rej_params, 15));
  ast_t* rj_twt = ast_type(ast_childidx(rej_params, 16));
  ast_t* rj_tx = ast_type(ast_childidx(rej_params, 17));
  ast_t* rj_twb = ast_type(ast_childidx(rej_params, 18));
  ast_t* rj_bwt = ast_type(ast_childidx(rej_params, 19));
  ast_t* rj_bxa = ast_type(ast_childidx(rej_params, 20));
  ast_t* rj_btza = ast_type(ast_childidx(rej_params, 21));
  ast_t* rj_btzb = ast_type(ast_childidx(rej_params, 22));
  ast_t* rj_btw1 = ast_type(ast_childidx(rej_params, 23));

  auto check_isect = [&](ast_t* op, std::vector<ast_t*> members,
    matchtype_t expected)
  {
    for(bool rev : {false, true})
    {
      ast_t* pat = ast_from(members[0], TK_ISECTTYPE);

      if(rev)
      {
        for(auto it = members.rbegin(); it != members.rend(); ++it)
          ast_append(pat, ast_dup(*it));
      } else {
        for(ast_t* m : members)
          ast_append(pat, ast_dup(m));
      }

      EXPECT_EQ(expected, is_matchtype(op, pat, NULL, &opt)) << rev;
      ast_free_unattached(pat);
    }
  };

  check_isect(ir_xa, {ir_xa, ir_t1t, ir_t2t}, MATCHTYPE_ACCEPT);
  check_isect(ir_xa, {ir_tza, ir_t2t}, MATCHTYPE_ACCEPT);
  check_isect(ir_xa, {ir_tw1, ir_t2t}, MATCHTYPE_ACCEPT);
  check_isect(ir_bxa, {ir_bxa, ir_t1t, ir_t2t}, MATCHTYPE_ACCEPT);
  check_isect(ir_bxa, {ir_btza, ir_t2t}, MATCHTYPE_ACCEPT);
  check_isect(ir_bxa, {ir_btw1, ir_t2t}, MATCHTYPE_ACCEPT);
  check_isect(ir_x, {ir_ra, ir_t2}, MATCHTYPE_ACCEPT);
  check_isect(ir_x, {ir_xu, ir_t1, ir_t2}, MATCHTYPE_ACCEPT);
  // X can be a (C ref | C val), and then Z can be only the C ref.
  check_isect(ir_x, {ir_z, ir_t1, ir_t2}, MATCHTYPE_DENY_CAP);
  check_isect(ir_x, {ir_x, ir_t1a, ir_u23}, MATCHTYPE_ACCEPT);
  check_isect(ir_x, {ir_x, ir_t1a, ir_u}, MATCHTYPE_ACCEPT);
  // Xa can be a (C val | C tag), and Zb only the C val.
  check_isect(ir_xa, {ir_tzb, ir_t1t, ir_t2t}, MATCHTYPE_DENY_CAP);
  check_isect(ir_bxa, {ir_btzb, ir_t1t, ir_t2t}, MATCHTYPE_DENY_CAP);
  // With this = ref, X = C ref, and W = T2 val, X vs this->W is C ref vs
  // T2 val, which violates capabilities.
  check_isect(ir_x, {ir_x, ir_t1a, ir_tw}, MATCHTYPE_DENY_CAP);
  check_isect(ir_x, {ir_x, ir_t1a, ir_twt}, MATCHTYPE_ACCEPT);
  check_isect(ir_x, {ir_x, ir_t1a, ir_bwt}, MATCHTYPE_ACCEPT);
  check_isect(ir_tx, {ir_tx, ir_t1a, ir_twb}, MATCHTYPE_ACCEPT);

  // Union-constrained type parameters and viewpoints stay intact (no union
  // member covering), unlike an explicit union pattern member.
  check_isect(ir_x, {ir_zc, ir_t1, ir_t2}, MATCHTYPE_DENY_CAP);
  check_isect(ir_x, {ir_xuc, ir_t1, ir_t2}, MATCHTYPE_ACCEPT);
  check_isect(ir_xa, {ir_tzbc, ir_t1t, ir_t2t}, MATCHTYPE_DENY_CAP);
  check_isect(ir_bxa, {ir_btzbc, ir_t1t, ir_t2t}, MATCHTYPE_DENY_CAP);

  check_isect(rj_xa, {rj_xa, rj_t1t, rj_t2t}, MATCHTYPE_REJECT);
  check_isect(rj_xa, {rj_tza, rj_t2t}, MATCHTYPE_REJECT);
  check_isect(rj_xa, {rj_tzb, rj_t1t, rj_t2t}, MATCHTYPE_REJECT);
  check_isect(rj_xa, {rj_tw1, rj_t2t}, MATCHTYPE_REJECT);
  check_isect(rj_bxa, {rj_bxa, rj_t1t, rj_t2t}, MATCHTYPE_REJECT);
  check_isect(rj_bxa, {rj_btza, rj_t2t}, MATCHTYPE_REJECT);
  check_isect(rj_bxa, {rj_btzb, rj_t1t, rj_t2t}, MATCHTYPE_REJECT);
  check_isect(rj_bxa, {rj_btw1, rj_t2t}, MATCHTYPE_REJECT);
  check_isect(rj_x, {rj_ra, rj_t2}, MATCHTYPE_REJECT);
  check_isect(rj_x, {rj_xu, rj_t1, rj_t2}, MATCHTYPE_REJECT);
  check_isect(rj_x, {rj_z, rj_t1, rj_t2}, MATCHTYPE_REJECT);
  check_isect(rj_x, {rj_x, rj_t1a, rj_u23}, MATCHTYPE_REJECT);
  check_isect(rj_x, {rj_x, rj_t1a, rj_u}, MATCHTYPE_REJECT);
  check_isect(rj_x, {rj_x, rj_t1a, rj_tw}, MATCHTYPE_REJECT);
  check_isect(rj_x, {rj_x, rj_t1a, rj_twt}, MATCHTYPE_REJECT);
  check_isect(rj_x, {rj_x, rj_t1a, rj_bwt}, MATCHTYPE_REJECT);
  check_isect(rj_tx, {rj_tx, rj_t1a, rj_twb}, MATCHTYPE_REJECT);

  // Arrow operands keep their arrow identity for union-member coverage in
  // intersection patterns (both non-union and union-constrained targets).
  ast_t* ac_params = ast_childidx(lookup_member("Host", "arrow_cover"), 3);
  ast_t* ac_tc = ast_type(ast_childidx(ac_params, 0));
  ast_t* ac_tcu = ast_type(ast_childidx(ac_params, 1));
  ast_t* ac_tct = ast_type(ast_childidx(ac_params, 2));
  ast_t* ac_tctu = ast_type(ast_childidx(ac_params, 3));
  ast_t* ac_ac = ast_type(ast_childidx(ac_params, 4));
  ast_t* ac_acu = ast_type(ast_childidx(ac_params, 5));
  ast_t* ac_tx1 = ast_type(ast_childidx(ac_params, 6));
  ast_t* ac_tx1u = ast_type(ast_childidx(ac_params, 7));
  ast_t* ac_tx2 = ast_type(ast_childidx(ac_params, 8));
  ast_t* ac_tx2u = ast_type(ast_childidx(ac_params, 9));
  ast_t* ac_tx3 = ast_type(ast_childidx(ac_params, 10));
  ast_t* ac_tx3u = ast_type(ast_childidx(ac_params, 11));
  ast_t* ac_ta2 = ast_type(ast_childidx(ac_params, 12));
  ast_t* ac_ta2u = ast_type(ast_childidx(ac_params, 13));
  ast_t* ac_ta3 = ast_type(ast_childidx(ac_params, 14));
  ast_t* ac_ta3u = ast_type(ast_childidx(ac_params, 15));
  ast_t* ac_t1 = ast_type(ast_childidx(ac_params, 16));
  ast_t* ac_t2 = ast_type(ast_childidx(ac_params, 17));
  ASSERT_EQ(TK_ARROW, ast_id(ac_tc));
  ASSERT_EQ(TK_ARROW, ast_id(ac_tct));
  ASSERT_EQ(TK_ARROW, ast_id(ac_ac));
  ASSERT_EQ(TK_ARROW, ast_id(ac_tx1));
  ASSERT_EQ(TK_ARROW, ast_id(ac_tx2));
  ASSERT_EQ(TK_ARROW, ast_id(ac_ta2));
  check_isect(ac_tc, {ac_tcu, ac_t1}, MATCHTYPE_ACCEPT);
  check_isect(ac_tct, {ac_tctu, ac_t1}, MATCHTYPE_ACCEPT);
  check_isect(ac_ac, {ac_acu, ac_t1}, MATCHTYPE_ACCEPT);
  check_isect(ac_tx1, {ac_tx1u, ac_t1}, MATCHTYPE_ACCEPT);
  check_isect(ac_tx2, {ac_tx2u, ac_t1, ac_t2}, MATCHTYPE_ACCEPT);
  check_isect(ac_tx3, {ac_tx3u, ac_t1, ac_t2}, MATCHTYPE_REJECT);
  check_isect(ac_ta2, {ac_ta2u, ac_t1, ac_t2}, MATCHTYPE_ACCEPT);
  check_isect(ac_ta3, {ac_ta3u, ac_t1, ac_t2}, MATCHTYPE_REJECT);

  // An operand without a constraint can be a tag, which can't be an Any ref.
  ast_t* nb_fun = lookup_member("Host", "no_bounds");
  ast_t* nb_params = ast_childidx(nb_fun, 3);
  ast_t* nb_by = ast_type(ast_childidx(nb_params, 0));
  ast_t* nb_any = ast_type(ast_childidx(nb_params, 1));
  ast_t* nb_cx = type_of("cx_null");
  ASSERT_NE(nullptr, nb_cx);
  ASSERT_EQ(TK_ARROW, ast_id(nb_by));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(nb_cx));
  ASSERT_EQ(nullptr, typeparam_upper(nb_cx, &opt));
  check_isect(nb_cx, {nb_by, nb_any}, MATCHTYPE_DENY_CAP);

  // Pattern member X accepts, while (T1 ref & T2 ref) denies (C val vs T1 ref).
  ast_t* od_params = ast_childidx(lookup_member("Host", "other_deny"), 3);
  ast_t* od_x = ast_type(ast_childidx(od_params, 0));
  ast_t* od_t1r = ast_type(ast_childidx(od_params, 1));
  ast_t* od_t2r = ast_type(ast_childidx(od_params, 2));
  ast_t* pat_other_deny = ast_from(od_x, TK_ISECTTYPE);
  ast_append(pat_other_deny, ast_dup(od_x));
  ast_append(pat_other_deny, ast_dup(od_t1r));
  ast_append(pat_other_deny, ast_dup(od_t2r));
  errorframe_t other_deny_err = NULL;
  EXPECT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(od_x, pat_other_deny, &other_deny_err, &opt));
  bool saw_cval_t1ref = false;

  for(errormsg_t* f = other_deny_err; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "matching C val with T1 ref") != NULL)
      saw_cval_t1ref = true;

    EXPECT_EQ(nullptr, strstr(f->msg, "matching B ref")) << f->msg;
  }

  EXPECT_TRUE(saw_cval_t1ref);
  errorframe_discard(&other_deny_err);
  ast_free_unattached(pat_other_deny);

  const char* impossible_cases[] = {
    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "primitive P\n"
    "  fun f[X: (A #read | B val), Y: (X & T1 box & T2 box)](x: X) =>\n"
    "    match x | let y: Y => None end\n",

    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "primitive P\n"
    "  fun f[X: (A #read | B val), Y: (T2 box & T1 box & X)](x: X) =>\n"
    "    match x | let y: Y => None end\n",

    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "primitive P\n"
    "  fun f[X: (A #read | B val), Z: (X & T1 box), Y: (Z & T2 box)](\n"
    "    x: X)\n"
    "  =>\n"
    "    match x | let y: Y => None end\n",

    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "type WithT1[T] is (T & T1 box)\n"
    "primitive P\n"
    "  fun f[X: (A #read | B val), Y: (WithT1[X] & T2 box)](x: X) =>\n"
    "    match x | let y: Y => None end\n",

    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "class Host\n"
    "  fun box f[X: (A ref | B val), Y: (X & T1 #read & T2 #read)]\n"
    "    (x: this->X)\n"
    "  =>\n"
    "    match x | let y: this->Y => None end\n",

    // Pattern member X denies (X #read vs X ref), while (T1 ref & T2 ref)
    // rejects: REJECT wins and omits capability-denial frames.
    "trait T1\n"
    "trait T2\n"
    "class A is T1\n"
    "class B is T2\n"
    "primitive P\n"
    "  fun f[X: (A ref | B val), Y: (X & T1 ref & T2 ref)](x: X) =>\n"
    "    match x | let y: Y => None end\n",
  };

  for(const char* src : impossible_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "this pattern can never match");

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      {
        ASSERT_EQ(nullptr, strstr(f->msg, "could violate capabilities"))
          << src << "\nunexpected frame: " << f->msg;
      }
    }
  }

  // Pattern member X alone denies (X #read vs X ref). But Y can only be a
  // C ref, and a B val isn't a C.
  const char* deny_self_src =
    "trait T1\n"
    "trait T2\n"
    "class B is T2\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun f[X: (C ref | B val), Y: (X & T1 ref & T2 ref)](x: X) =>\n"
    "    match x | let y: Y => None end\n";

  TearDown();
  SetUp();
  TEST_COMPILE(deny_self_src);

  // Both the type-parameter part and the remaining members accept, so the match
  // compiles. The I2 and the T1a differ in a ^.
  const char* accept_eph_src =
    "class Foo\n"
    "class D\n"
    "interface I2[E: #any*]\n"
    "  fun a(): E\n"
    "  fun b()\n"
    "trait T1a\n"
    "  fun a(): Foo iso\n"
    "interface T2b\n"
    "  fun b()\n"
    "primitive P\n"
    "  fun f[X: (I2[Foo iso^] ref | D ref),\n"
    "    Y: ((X | Any ref) & T1a ref & T2b ref)](x: X)\n"
    "  =>\n"
    "    match x | let y: Y => None end\n";

  TearDown();
  SetUp();
  TEST_COMPILE(accept_eph_src);
}

TEST_F(MatchTypeTest, DisjointIntersectionRejectOmitsDenyCapFrames)
{
  const char* prelude =
    "interface LoopI\n"
    "  fun ref next(): LoopI\n"
    "trait E\n"
    "  fun other(): U8 => 0\n"
    "class D\n"
    "  fun other(): U8 => 0\n"
    "class C\n"
    "  fun ref next(): LoopI => this\n"
    "trait T1\n"
    "trait T2\n"
    "class B is T2\n"
    "class K is (T1 & T2)\n"
    "primitive N\n";

  struct RejectCase
  {
    const char* body;
    const char* expected_frame;
    const char* member_frame;
  };

  const RejectCase cases[] = {
    {
      "primitive P\n"
      "  fun f(d: D iso) =>\n"
      "    match d | let t: (Any iso & LoopI iso) => None end\n",
      "cannot match every element of",
      "D iso cannot match LoopI iso"
    },
    {
      "primitive P\n"
      "  fun f(d: D iso) =>\n"
      "    match d | let t: (LoopI iso & Any iso) => None end\n",
      "cannot match every element of",
      "D iso cannot match LoopI iso"
    },
    {
      "primitive P\n"
      "  fun f(e: (Any iso & E iso)) =>\n"
      "    match e | (let a: N tag, let c: LoopI iso) => None end\n",
      "not every element of",
      "E iso cannot match"
    },
    {
      "primitive P\n"
      "  fun f(e: (E iso & Any iso)) =>\n"
      "    match e | (let a: N tag, let c: LoopI iso) => None end\n",
      "not every element of",
      "E iso cannot match"
    },
  };

  for(const RejectCase& c : cases)
  {
    SCOPED_TRACE(c.body);
    std::string src = std::string(prelude) + c.body;
    TEST_ERRORS_1(src.c_str(), "this pattern can never match");

    bool saw_expected = false;
    bool saw_member = false;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      {
        if(strstr(f->msg, c.expected_frame) != NULL)
          saw_expected = true;

        if(strstr(f->msg, c.member_frame) != NULL)
          saw_member = true;

        ASSERT_EQ(nullptr, strstr(f->msg, "could violate capabilities"))
          << c.body << "\nunexpected frame: " << f->msg;
      }
    }

    ASSERT_TRUE(saw_expected) << c.body;
    ASSERT_TRUE(saw_member) << c.body;
    TearDown();
    SetUp();
  }

  // When a union denies capabilities, error reporting omits capability-denial
  // frames from any disjoint intersection arm and keeps the denying arm's
  // frame.
  struct DenyCase
  {
    const char* body;
    const char* expected_frame;
    const char* forbidden_frame;
  };

  const DenyCase deny_cases[] = {
    {
      "primitive P\n"
      "  fun f(x: ((Any box & E box) | C box)) =>\n"
      "    match x | let c: C ref => None end\n",
      "matching C box with C ref",
      "matching Any box with C ref"
    },
    {
      "primitive P\n"
      "  fun f(x: ((E box & Any box) | C box)) =>\n"
      "    match x | let c: C ref => None end\n",
      "matching C box with C ref",
      "matching Any box with C ref"
    },
    {
      "primitive P\n"
      "  fun f(x: (K box | B val)) =>\n"
      "    match x | let y: (T1 ref & T2 ref) => None end\n",
      "matching K box with T1 ref",
      "matching B val with T2 ref"
    },
    {
      "primitive P\n"
      "  fun f(x: (K box | B val)) =>\n"
      "    match x | let y: (T2 ref & T1 ref) => None end\n",
      "matching K box with T1 ref",
      "matching B val with T2 ref"
    },
  };

  for(const DenyCase& c : deny_cases)
  {
    SCOPED_TRACE(c.body);
    std::string src = std::string(prelude) + c.body;
    TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");

    bool saw_expected = false;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      {
        if(strstr(f->msg, c.expected_frame) != NULL)
          saw_expected = true;

        ASSERT_EQ(nullptr, strstr(f->msg, c.forbidden_frame))
          << c.body << "\nunexpected frame: " << f->msg;
        ASSERT_EQ(nullptr, strstr(f->msg, "not every element of"))
          << c.body << "\nunexpected frame: " << f->msg;
        ASSERT_EQ(nullptr, strstr(f->msg, "cannot match every element of"))
          << c.body << "\nunexpected frame: " << f->msg;
      }
    }

    ASSERT_TRUE(saw_expected) << c.body;
    TearDown();
    SetUp();
  }
}

TEST_F(MatchTypeTest, EphemeralTypeArgCannotMatch)
{
  const char* src =
    "class Wrap[X: #any*]\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(x: (Wrap[String iso^] | None)): String =>\n"
    "    match x\n"
    "    | let y: Wrap[String iso] => \"matched\"\n"
    "    else\n"
    "      \"no match\"\n"
    "    end\n";

  const char* errs[] = {"this pattern can never match", NULL};
  const char* frame0[] = {
    "match type: (Wrap[String iso^] ref | None val)",
    "pattern type: Wrap[String iso] ref",
    "Wrap[String iso^] ref cannot match Wrap[String iso] ref^: "
    "Wrap[String iso] isn't a subtype of Wrap[String iso^]",
    "None val cannot match Wrap[String iso] ref^: "
    "Wrap[String iso] isn't a subtype of None",
    "no element of (Wrap[String iso^] ref | None val) can match "
    "Wrap[String iso] ref^",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, EphemeralTypeArgInDefinition)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "  new create() => None\n"
    "trait T[X: #any*]\n"
    "interface I[X]\n"
    "  fun i(x: G[X])\n"
    "type Iso is C iso^\n"
    "type Aliased[X: #any*] is X!\n"
    "class Eph is T[C iso^]\n"
    "class Plain is T[C iso]\n"
    "class Trn is T[C trn^]\n"
    "class InAlias is T[Iso]\n"
    "class InUnion is T[(C iso^ | U8)]\n"
    "class InTuple is T[(C iso^, U8)]\n"
    "class Nested is T[G[C iso^]]\n"
    "class Bang[X: #any*] is T[X!]\n"
    "class Same[X] is T[X]\n"
    "trait Sub is T[C iso^]\n"
    "class Deep is Sub\n"
    "class Fits\n"
    "  fun i(x: G[C iso^]) => None\n"
    "trait WithConstraint[X: #any*]\n"
    "  fun m[Y: G[X]]()\n"
    "class Constrained is WithConstraint[C iso^]\n"
    "  fun m[Y: G[C iso^]]() => None\n"
    "interface Two[X, Y: #any*]\n"
    "  fun two(): (G[X] | G[Y])\n"
    "primitive P\n"
    "  fun in_trait(x: Eph) =>\n"
    "    match x | let y: T[C iso] => None end\n"
    "  fun without_ephemeral(x: Plain) =>\n"
    "    match x | let y: T[C iso^] => None end\n"
    "  fun trn_arg(x: (Trn | None)) =>\n"
    "    match x | let y: T[C trn] => None end\n"
    "  fun alias_arg(x: (InAlias | None)) =>\n"
    "    match x | let y: T[C iso] => None end\n"
    "  fun union_arg(x: (InUnion | None)) =>\n"
    "    match x | let y: T[(C iso | U8)] => None end\n"
    "  fun tuple_arg(x: (InTuple | None)) =>\n"
    "    match x | let y: T[(C iso, U8)] => None end\n"
    "  fun nested_arg(x: (Nested | None)) =>\n"
    "    match x | let y: T[G[C iso]] => None end\n"
    "  fun aliased_arg(x: (Bang[C iso^] | None)) =>\n"
    "    match x | let y: T[C iso^] => None end\n"
    "  fun aliased_plain_arg(x: (Bang[C iso] | None)) =>\n"
    "    match x | let y: T[C iso] => None end\n"
    "  fun aliased_by_alias(x: (Same[Aliased[C iso^]] | None)) =>\n"
    "    match x | let y: T[C iso^] => None end\n"
    "  fun through_a_trait(x: (Deep | None)) =>\n"
    "    match x | let y: T[C iso] => None end\n"
    "  fun interface_pattern(x: (Fits | None)) =>\n"
    "    match x | let y: I[C iso] => None end\n"
    "  fun method_constraint(x: (Constrained | None)) =>\n"
    "    match x | let y: WithConstraint[C iso] => None end\n"
    "  fun tuple_element(x: (Eph, U8)) =>\n"
    "    match x | (let y: T[C iso], let n: U8) => None end\n"
    "  fun apart_in_alias(x: (G[Iso] | None)) =>\n"
    "    match x | let y: G[C iso!] => None end\n"
    "  fun apart_as_written(x: (G[C iso^] | None)) =>\n"
    "    match x | let y: G[C iso!] => None end\n"
    "primitive Accepted\n"
    "  fun beside_the_trait(x: (T[C iso] | Eph)) =>\n"
    "    match x | let y: T[C iso] => None end\n"
    "  fun trait_operand(x: (Sub | None)) =>\n"
    "    match x | let y: T[C iso] => None end\n"
    "  fun intersection_operand(x: ((Sub & I[U8]) | None)) =>\n"
    "    match x | let y: T[C iso] => None end\n"
    "  fun two_type_args(x: (Two[C iso, U8] | None)) =>\n"
    "    match x | let y: Two[U8, C iso^] => None end\n"
    "primitive As\n"
    "  fun apply(x: (Eph | None)) ? =>\n"
    "    x as T[C iso]\n";

  const char* errs[18];
  for(size_t i = 0; i < 17; i++)
    errs[i] = "this pattern can never match";
  errs[17] = NULL;

  DO(test_expected_errors(src, "expr", errs));
  for(size_t i = 0; i < 16; i++)
    DO(check_error_at(i, 30 + i * 2, i == 13 ? 31 : 15));
  DO(check_error_at(16, 72, 10));
}

TEST_F(MatchTypeTest, EphemeralTypeArgInGenericMethod)
{
  const char* src =
    "class C\n"
    "class G[X: #any*, Y]\n"
    "trait T[X: #any*]\n"
    "class K[X] is T[C iso]\n"
    "trait Pair[X, Y]\n"
    "class Bang[X, Y] is Pair[G[X!, U8], Y]\n"
    "class Hold[X]\n"
    "interface Methods[X, Y, Z]\n"
    "  fun first(): (G[X!, U8] | G[Y, U8])\n"
    "  fun second(): G[Z, U8]\n"
    "interface Method[X]\n"
    "  fun f(): G[X, U8] val\n"
    "class Has[A]\n"
    "  fun f(): G[C iso^, U8] val => f()\n"
    "primitive P\n"
    "  fun pattern_provides[A](x: (T[C iso^] | None)) =>\n"
    "    match x | let y: K[A] => None end\n"
    "  fun through_an_alias[A](x: (Bang[C iso, A] tag | None)) =>\n"
    "    match x | let y: Pair[G[C iso, U8], A] => None end\n"
    "  fun type_args_together[A](x: (Hold[Methods[C iso, None, A]] tag | None)) =>\n"
    "    match x | let y: Hold[Methods[None, C iso, A]] => None end\n"
    "  fun method_type[A](x: (Has[A] | None)) =>\n"
    "    match x | let y: Method[C iso] => None end\n"
    "  fun operand_ephemeral[A](x: (G[C iso^, A] | None)) =>\n"
    "    match x | let y: G[C iso, A] => None end\n"
    "  fun pattern_ephemeral[A](x: (G[C iso, A] | None)) =>\n"
    "    match x | let y: G[C iso^, A] => None end\n"
    "  fun beside_this(x: (G[(C iso^, this->C ref), U8] box | None)) =>\n"
    "    match x | let y: G[(C iso, this->C ref), U8] box => None end\n"
    "primitive Accepted\n"
    "  fun beside_this(x: (T[(C iso^, this->C ref)] box | None)) =>\n"
    "    match x | let y: T[(C iso, this->C ref)] box => None end\n";

  const char* errs[8];
  for(size_t i = 0; i < 7; i++)
    errs[i] = "this pattern can never match";
  errs[7] = NULL;

  DO(test_expected_errors(src, "expr", errs));
  for(size_t i = 0; i < 7; i++)
    DO(check_error_at(i, 17 + i * 2, 15));
}

TEST_F(MatchTypeTest, EphemeralTypeArgProvidedByPattern)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "  new create() => None\n"
    "trait T[X: #any*]\n"
    "interface I[X: #any*]\n"
    "  fun tag i(x: G[X])\n"
    "class ClassEph is T[C iso^]\n"
    "class ClassPlain is T[C iso]\n"
    "trait Pair[X: #any*, Y]\n"
    "class ClassPair is Pair[C iso^, U8]\n"
    "trait TraitEph is T[C iso^]\n"
    "class ClassFits\n"
    "  fun tag i(x: G[C iso^]) => None\n"
    "class GenericClass[X: #any*] is T[C iso^]\n"
    "trait GenericTrait[X] is T[C iso^]\n"
    "class GenericFits[X]\n"
    "  fun tag i(x: G[C iso^]) => None\n"
    "interface Interface\n"
    "  fun tag i(x: G[C iso^])\n"
    "  fun tag other()\n"
    "interface GenericInterface[X]\n"
    "  fun tag i(x: G[C iso^])\n"
    "  fun tag other()\n"
    "trait Both[X] is (T[X] & I[C iso^])\n"
    "class PlainClass[X] is T[C iso]\n"
    "trait PlainTrait[X] is T[C iso]\n"
    "primitive Accepted\n"
    "  fun trait_eph(x: (T[C iso] | None)) =>\n"
    "    match x | let y: TraitEph => None end\n"
    "  fun class_cap(x: (T[C iso] tag | ClassEph)) =>\n"
    "    match x | let y: ClassEph => None end\n"
    "  fun generic_class_in_union(x: (T[C iso] | GenericClass[C iso^])) =>\n"
    "    match x | let y: GenericClass[C iso^] => None end\n"
    "  fun generic_trait(x: (T[C iso] | None)) =>\n"
    "    match x | let y: GenericTrait[C iso!] => None end\n"
    "  fun interface_pattern(x: (I[C iso] | None)) =>\n"
    "    match x | let y: Interface => None end\n"
    "  fun generic_interface(x: (I[C iso] | None)) =>\n"
    "    match x | let y: GenericInterface[U8] => None end\n"
    "  fun trait_with_interface(x: (I[C iso] | None)) =>\n"
    "    match x | let y: Both[C iso!] => None end\n"
    "  fun ephemeral_operand_trait(x: (T[C iso^] | None)) =>\n"
    "    match x | let y: PlainTrait[C iso!] => None end\n"
    "primitive Rejected\n"
    "  fun class_eph(x: T[C iso]) =>\n"
    "    match x | let y: ClassEph => None end\n"
    "  fun beside_type_param[A](x: (Pair[C iso, A] | None)) =>\n"
    "    match x | let y: ClassPair => None end\n"
    "  fun class_plain(x: T[C iso^]) =>\n"
    "    match x | let y: ClassPlain => None end\n"
    "  fun interface_operand(x: (I[C iso] | None)) =>\n"
    "    match x | let y: ClassFits => None end\n"
    "  fun trait_cap(x: (T[C iso^] box | None)) =>\n"
    "    match x | let y: ClassPlain => None end\n"
    "  fun generic_class(x: (T[C iso] | None)) =>\n"
    "    match x | let y: GenericClass[C iso^] => None end\n"
    "  fun generic_class_of_other(x: (T[C iso] | None)) =>\n"
    "    match x | let y: GenericClass[U8] => None end\n"
    "  fun generic_fits(x: (I[C iso] | None)) =>\n"
    "    match x | let y: GenericFits[C iso] => None end\n"
    "  fun ephemeral_operand(x: (T[C iso^] | None)) =>\n"
    "    match x | let y: PlainClass[U8] => None end\n"
    "  fun tuple_element(x: (T[C iso], U8)) =>\n"
    "    match x | (let y: GenericClass[C iso], let n: U8) => None end\n"
    "primitive AsInterface\n"
    "  fun apply(x: (I[C iso] | None)) ? =>\n"
    "    x as Interface\n";

  const char* errs[11];
  for(size_t i = 0; i < 10; i++)
    errs[i] = "this pattern can never match";
  errs[10] = NULL;

  DO(test_expected_errors(src, "expr", errs));
  for(size_t i = 0; i < 10; i++)
    DO(check_error_at(i, 46 + i * 2, i == 9 ? 42 : 15));
}

TEST_F(MatchTypeTest, ExhaustiveMatchNeedsCaseForEachEphemerality)
{
  const char* src =
    "class C\n"
    "class G[A: #any*]\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x: (G[C iso] | G[C iso^]) = G[C iso^]\n"
    "    match \\exhaustive\\ x\n"
    "    | let _: G[C iso] => None\n"
    "    end\n"
    "    match \\exhaustive\\ x\n"
    "    | let _: G[C iso] => None\n"
    "    | let _: G[C iso^] => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "match marked \\exhaustive\\ is not exhaustive");
  DO(check_error_at(0, 6, 5));
}

TEST_F(MatchTypeTest, StructuralInterfaceUnionMemberCaptureCapability)
{
  const char* src =
    "interface Iter[T]\n"
    "  fun next(): T ?\n"
    "class ItemIter[T] is Iter[T]\n"
    "  fun next(): T ? => error\n"
    "interface Reader[T]\n"
    "  fun items(): Iter[T]\n"
    "  fun size(): USize\n"
    "class Items[T]\n"
    "  let _size: USize\n"
    "  new create(size': USize) => _size = size'\n"
    "  fun items(): ItemIter[T] => ItemIter[T]\n"
    "  fun size(): USize => _size\n"
    "primitive P\n"
    "  fun with_else[A: Any val, B: Any val](x: (Items[A] val | Items[B] ref)): String =>\n"
    "    match x\n"
    "    | let y: Reader[B] ref => \"matched\"\n"
    "    else\n"
    "      \"no match\"\n"
    "    end\n"
    "  fun no_else[A: Any val, B: Any val](x: (Items[A] val | Items[B] ref)): String =>\n"
    "    match x\n"
    "    | let y: Reader[B] ref => \"ref\"\n"
    "    | let z: Reader[A] val => \"val\"\n"
    "    end\n";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_at(0, 16, 7));
  DO(check_error_at(1, 22, 7));
  DO(check_error_at(2, 23, 7));
  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
  {
    ASSERT_TRUE(frames_hold(e->frame, no_proof_note)) << e->msg;
  }
}

TEST_F(MatchTypeTest, TuplePatternNosupertypeElementFromAny)
{
  const char* src =
    "class \\nosupertype\\ N\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let a: Any val = U32(1)\n"
    "    match a\n"
    "    | (let n: N val, let m: U32) => None\n"
    "    end\n"
    "    match a\n"
    "    | (let x: U32, (let n: N val, let m: U32)) => None\n"
    "    end\n";

  const char* errs[] = {
    "this pattern can never match",
    "this pattern can never match",
    NULL
  };
  const char* frame0[] = {
    "match type: Any val",
    "pattern type: (N val, U32 val)",
    "Any val cannot match (N val^, U32 val^): the element N val^ is not a "
    "subtype of Any val",
    "Any val cannot match N val^: N isn't a subtype of Any",
    NULL
  };
  const char* frame1[] = {
    "match type: Any val",
    "pattern type: (U32 val, (N val, U32 val))",
    "Any val cannot match (U32 val^, (N val^, U32 val^)): the element "
    "(N val^, U32 val^) is not a subtype of Any val",
    "Any val cannot match (N val^, U32 val^): the element N val^ is not a "
    "subtype of Any val",
    "Any val cannot match N val^: N isn't a subtype of Any",
    NULL
  };
  const char** frames[] = {frame0, frame1, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, TupleUnionMemberStructuralInterfaceLayout)
{
  const char* src =
    "interface Iter[T]\n"
    "  fun next(): T ?\n"
    "class ItemIter[T] is Iter[T]\n"
    "  fun next(): T ? => error\n"
    "interface Reader[T]\n"
    "  fun items(): Iter[T]\n"
    "  fun size(): USize\n"
    "class Items[T]\n"
    "  let _size: USize\n"
    "  new create(size': USize) => _size = size'\n"
    "  fun items(): ItemIter[T] => ItemIter[T]\n"
    "  fun size(): USize => _size\n"
    "type Whole[B: Any val] is (Any val, Reader[B] val)\n"
    "primitive P\n"
    "  fun f[A: Any val, B: Any val](x: ((A, Items[A] val) | (U8, Items[B] val))): String =>\n"
    "    match x\n"
    "    | let t: Whole[B] => \"matched\"\n"
    "    else\n"
    "      \"no match\"\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, TypeArgsDifferingInEphemerality)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "  new create() => None\n"
    "actor A[X: #any*]\n"
    "  new create() => None\n"
    "primitive R[X: #any*]\n"
    "trait T[X: #any*]\n"
    "class K[X: #any*] is T[X]\n"
    "  new create() => None\n"
    "interface J[X: #any*]\n"
    "  fun j(x: G[X]): None\n"
    "class M[X]\n"
    "  new create() => None\n"
    "  fun j(x: G[X]): None => None\n"
    "type Iso is C iso^\n"
    "type Rec is (C iso^ | G[Rec])\n"
    "primitive P\n"
    "  fun class_iso(x: G[C iso]) =>\n"
    "    match x | let y: G[C iso^] => None end\n"
    "  fun class_trn(x: (G[C trn^] | None)) =>\n"
    "    match x | let y: G[C trn] => None end\n"
    "  fun actor_type(x: (A[C iso] | None)) =>\n"
    "    match x | let y: A[C iso^] => None end\n"
    "  fun primitive_type(x: (R[C iso] | None)) =>\n"
    "    match x | let y: R[C iso^] => None end\n"
    "  fun nested_in_alias(x: (G[G[Iso]] | None)) =>\n"
    "    match x | let y: G[G[C iso]] => None end\n"
    "  fun trait_with_class(x: (T[C iso] | None)) =>\n"
    "    match x | let y: K[C iso^] => None end\n"
    "  fun class_with_trait(x: (K[C iso] | None)) =>\n"
    "    match x | let y: T[C iso^] => None end\n"
    "  fun class_with_interface(x: (M[C iso] | None)) =>\n"
    "    match x | let y: J[C iso^] => None end\n"
    "  fun interface_with_class(x: (J[C iso^] | None)) =>\n"
    "    match x | let y: M[C iso] => None end\n"
    "  fun recursive_alias(x: (G[Rec] | None)) =>\n"
    "    match x | let y: G[(C iso | G[Rec])] => None end\n"
    "  fun union_arg(x: (G[(C iso^ | U8)] | None)) =>\n"
    "    match x | let y: G[(C iso | U8)] => None end\n"
    "  fun tuple_arg(x: (G[(C iso^, U8)] | None)) =>\n"
    "    match x | let y: G[(C iso, U8)] => None end\n"
    "  fun tuple_element(x: (G[C iso], U8)) =>\n"
    "    match x | (let y: G[C iso^], let n: U8) => None end\n"
    "primitive Accepted\n"
    "  fun trait_with_trait(x: (T[C iso] | None)) =>\n"
    "    match x | let y: T[C iso^] => None end\n"
    "  fun interface_with_interface(x: (J[C iso] | None)) =>\n"
    "    match x | let y: J[C iso^] => None end\n"
    "  fun operand_has_both(x: (G[C iso] | G[C iso^])) =>\n"
    "    match x | let y: G[C iso^] => None end\n";

  const char* errs[14];
  for(size_t i = 0; i < 13; i++)
    errs[i] = "this pattern can never match";
  errs[13] = NULL;

  DO(test_expected_errors(src, "expr", errs));
  for(size_t i = 0; i < 13; i++)
    DO(check_error_at(i, 19 + i * 2, i == 12 ? 32 : 15));
}

TEST_F(MatchTypeTest, TypeArgsWithManyIsoTypes)
{
  const char* src =
    "class C\n"
    "class W[X]\n"
    "class G[X: #any*, Y]\n"
    "trait T[X: #any*]\n"
    "type Two[X: #any*] is (X, X)\n"
    "type Four[X: #any*] is (Two[X], Two[X])\n"
    "type Eight[X: #any*] is (Four[X], Four[X])\n"
    "class Provides is T[(Eight[C iso], C iso, C ref)]\n"
    "class ProvidesAll[X] is T[(Eight[C iso^], C iso)]\n"
    "class Many[A, B, D, E, F, H]\n"
    "primitive Accepted\n"
    "  fun one_class(x: (Many[C iso, C iso, C iso, C iso, C iso, C ref] tag\n"
    "    | Many[C iso, C iso, C iso, C iso, C iso, C val]))\n"
    "  =>\n"
    "    match x\n"
    "    | let y: Many[C iso, C iso, C iso, C iso, C iso, C val] => None\n"
    "    end\n"
    "  fun other_type(x: (W[(Eight[C iso], W[U8])] tag\n"
    "    | W[(Eight[C iso], C)]))\n"
    "  =>\n"
    "    match x | let y: W[(Eight[C iso], C)] => None end\n"
    "  fun one_type_arg(x: (W[(Eight[C iso], C ref)] tag\n"
    "    | W[(Eight[C iso], C val)]))\n"
    "  =>\n"
    "    match x | let y: W[(Eight[C iso], C val)] => None end\n"
    "  fun two_definitions(x: (Provides tag | T[(Eight[C iso], C iso, C val)])) =>\n"
    "    match x | let y: T[(Eight[C iso], C iso, C val)] => None end\n"
    "primitive Rejected\n"
    "  fun pattern_provides(x: (T[(Eight[C iso], C iso)] | None)) =>\n"
    "    match x | let y: ProvidesAll[U8] => None end\n"
    "  fun beside_type_param[A](x: (G[(Eight[C iso^], C iso^), A] | None)) =>\n"
    "    match x | let y: G[(Eight[C iso], C iso), A] => None end\n";

  const char* errs[] = {
    "this pattern can never match",
    "this pattern can never match",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_at(0, 30, 15));
  DO(check_error_at(1, 32, 15));
}

TEST_F(MatchTypeTest, UndecidedEphemeralTypeArg)
{
  const char* src =
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is GrowTwo[U8]\n"
    "type Three is GrowThree[U8]\n"
    "class X\n"
    "class G[T, U: #any*]\n"
    "primitive P\n"
    "  fun f(x: (G[Two, X iso] ref | None)): String =>\n"
    "    match x\n"
    "    | let g: G[Three, X iso^] ref => \"G\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun no_ephemeral(x: (G[Two, X iso] ref | None)): String =>\n"
    "    match x\n"
    "    | let g: G[Three, X iso] ref => \"G\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun control(x: (G[Two, X ref] ref | None)): String =>\n"
    "    match x\n"
    "    | let g: G[Three, X ref] ref => \"G\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n";

  const char* errs[] = {"this pattern can never match", NULL};
  const char* frame0[] = {
    "match type: (G[Two, X iso] ref | None val)",
    "pattern type: G[Three, X iso^] ref",
    "G[Two, X iso] ref cannot match G[Three, X iso^] ref^: "
    "G[Three, X iso^] isn't a subtype of G[Two, X iso]",
    "None val cannot match G[Three, X iso^] ref^: "
    "G[Three, X iso^] isn't a subtype of None",
    "no element of (G[Two, X iso] ref | None val) can match "
    "G[Three, X iso^] ref^",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
  DO(check_error_at(0, 13, 7));
}

TEST_F(MatchTypeTest, WholeTupleTypeArgDifferingInEphemerality)
{
  const char* src =
    "class X\n"
    "class G[A: #any*]\n"
    "type T is (G[X iso^] ref, U8)\n"
    "primitive P\n"
    "  fun parts(x: (G[X iso] ref, U8)): String =>\n"
    "    match x\n"
    "    | (let g: G[X iso^] ref, let n: U8) => \"matched\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun whole(x: (G[X iso] ref, U8)): String =>\n"
    "    match x\n"
    "    | let t: T => \"matched\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n";

  const char* errs[] = {
    "this pattern can never match",
    "this pattern can never match",
    NULL
  };
  const char* frame0[] = {
    "match type: (G[X iso] ref, U8 val)",
    "pattern type: (G[X iso^] ref, U8 val)",
    "G[X iso] ref cannot match G[X iso^] ref^: "
    "G[X iso^] isn't a subtype of G[X iso]",
    "(G[X iso] ref, U8 val) cannot pairwise match (G[X iso^] ref^, U8 val^)",
    NULL
  };
  const char* frame1[] = {
    "match type: (G[X iso] ref, U8 val)",
    "pattern type: T",
    "G[X iso] ref cannot match G[X iso^] ref^: "
    "G[X iso^] isn't a subtype of G[X iso]",
    "(G[X iso] ref, U8 val) cannot pairwise match (G[X iso^] ref^, U8 val^)",
    NULL
  };
  const char** frames[] = {frame0, frame1, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, EphemeralTypeArgInIntersectionCompiles)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "trait TA[A: #any*]\n"
    "  fun ref take(g: G[A] ref): C iso^\n"
    "trait TB\n"
    "  fun ref other(): None\n"
    "interface I[A: #any*]\n"
    "  fun ref take(g: G[A] ref): C iso^\n"
    "  fun ref other(): None\n"
    "trait T[X: #any*]\n"
    "trait TE is (TA[C iso^] & T[C iso^])\n"
    "type Both is (TE ref & TB ref)\n"
    "type AliasOfTrait is TE ref\n"
    "class Holder\n"
    "  var field: (I[C iso^] ref | None) = None\n"
    "  fun view() =>\n"
    "    match field | let y: (TA[C iso] box & TB box) => None end\n"
    "trait Two[X, Y]\n"
    "trait Marker\n"
    "interface Named\n"
    "  fun name(): String\n"
    "type Nine is (C iso, C iso, C iso, C iso, C iso, C iso, C iso, C iso, C iso)\n"
    "type Four is (C iso, C iso, C iso, C iso)\n"
    "trait First is (Two[Four, C ref] & TA[(Four, C iso)])\n"
    "trait Second is (Two[Four, C val] & TA[(Four, C iso)])\n"
    "primitive DiffersInEphemerality\n"
    "  fun operand(x: (Both | None)) =>\n"
    "    match x | let y: I[C iso] ref => None end\n"
    "  fun pattern(x: (I[C iso^] ref | None)) =>\n"
    "    match x | let y: (TA[C iso] ref & TB ref) => None end\n"
    "  fun tuple_element(x: ((TA[C iso^] ref & TB ref), U8)) =>\n"
    "    match x | (let y: I[C iso] ref, let n: U8) => None end\n"
    "  fun two_intersections(x: ((TA[C iso^] ref & TB ref) | None)) =>\n"
    "    match x | let y: (I[C iso] ref & TB ref) => None end\n"
    "  fun operand_member(x: ((I[C iso^] ref & Marker ref) | None)) =>\n"
    "    match x | let y: (TA[C iso] ref & TB ref) => None end\n"
    "  fun param_operand[X: I[C iso^] ref](x: X) =>\n"
    "    match x | let y: (TA[C iso] ref & TB ref) => None end\n"
    "  fun param_pattern[X: I[C iso] ref](x: ((TA[C iso^] ref & TB ref) | None)) =>\n"
    "    match x | let y: X => None end\n"
    "  fun generic[X](x: ((TA[C iso^] ref & TB ref) | G[X])) =>\n"
    "    match x | let y: I[C iso] ref => None end\n"
    "primitive Other\n"
    "  fun no_type_args(x: (I[C iso] ref | None)) =>\n"
    "    match x | let y: (TE ref & TB ref) => None end\n"
    "  fun as_written_together(x: (I[C iso] ref | None)) =>\n"
    "    match x | let y: (TE ref & TB ref & Named ref) => None end\n"
    "  fun beside_an_interface(x: ((T[C iso] ref & Named ref) | None)) =>\n"
    "    match x | let y: (TE ref & Named ref) => None end\n"
    "  fun alias_of_trait(x: (I[C iso] ref | None)) ? =>\n"
    "    x as (AliasOfTrait & TB ref)\n"
    "  fun alias_of_intersection(x: (I[C iso] ref | None)) ? =>\n"
    "    x as (Both & Named ref)\n"
    "  fun many_iso(x: ((Two[Nine, C ref] ref & Marker ref) | None)) =>\n"
    "    match x | let y: (Two[Nine, C ref] ref & Marker ref) => None end\n"
    "  fun many_iso_operand(\n"
    "    x: ((Two[Nine, C ref] ref & Marker ref) | Two[Nine, C val] ref))\n"
    "  =>\n"
    "    match x | let y: Two[Nine, C val] ref => None end\n"
    "  fun many_iso_pattern(x: (First ref | Second ref)) =>\n"
    "    match x\n"
    "    | let y: (Two[Four, C val] ref & TA[(Four, C iso)] ref) => None\n"
    "    end\n"
    "  fun many_iso_whole_pattern(\n"
    "    x: (Two[Nine, C ref] ref | Two[Nine, C val] ref))\n"
    "  =>\n"
    "    match x | let y: (Two[Nine, C val] ref & Marker ref) => None end\n"
    "  fun as_written(x: ((TA[C iso] ref & TB ref) | None)) =>\n"
    "    match x | let y: I[C iso] ref => None end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(MatchTypeTest, RecursiveAliasOfIsoTypeArgCompiles)
{
  const char* src =
    "class C\n"
    "class Box[X]\n"
    "class G[X]\n"
    "class Pair[X, Y]\n"
    "type Rec is (C iso | Box[Rec])\n"
    "primitive P\n"
    "  fun apply(x: (G[(Rec, C ref)] | G[(Rec, C val)])): String =>\n"
    "    match x\n"
    "    | let y: G[(Rec, C val)] => \"val\"\n"
    "    | let y: G[(Rec, C ref)] => \"ref\"\n"
    "    end\n"
    "  fun decided(x: (Pair[Rec, C ref] | Pair[Rec, C val])): String =>\n"
    "    match x\n"
    "    | let y: Pair[Rec, C val] => \"val\"\n"
    "    | let y: Pair[Rec, C ref] => \"ref\"\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

// K is a T[B] when B is X iso^, so the pattern could capture a K tag as a ref
// for some caller's type argument.
TEST_F(MatchTypeTest, MatchEphemeralTypeArgUnsafeForCaller)
{
  const char* src =
    "class X\n"
    "trait T[A: Any #any*]\n"
    "  fun ref bump()\n"
    "class K is T[X iso^]\n"
    "  fun ref bump() => None\n"
    "class L is T[X iso]\n"
    "  fun ref bump() => None\n"
    "primitive Bump[B: Any #any*]\n"
    "  fun apply(x: (K tag | L ref)): Bool =>\n"
    "    match x\n"
    "    | let t: T[B] ref => t.bump(); true\n"
    "    else\n"
    "      false\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bump[X iso](K)\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone");
  ASSERT_EQ(errors_get_first(opt.check.errors)->line, 11u);
  ASSERT_TRUE(has_info(
    "matching K tag with T[B #any*] ref^ could violate capabilities: tag "
    "isn't a subcap of ref^"));
  ASSERT_TRUE(has_info(no_proof_note));
}

// Three is a subtype of Two after 6 recursive unfolding steps, so the value
// pattern uses EqTwo.eq(Two box), which can also receive Other tag.
TEST_F(MatchTypeTest, MatchValuePatternOfRecursiveInterface)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "interface Two[X, Y]\n"
    "  fun f(): (Two[Y, X] | None)\n"
    "  fun get(): U32\n"
    "class Three[A, B, C]\n"
    "  fun f(): (Three[B, C, A] | None) => None\n"
    "  fun get(): U32 => 1\n"
    "class Other\n"
    "  var n: U32 = 42\n"
    "  fun f(): None => None\n"
    "  fun get(): U32 => n\n"
    "interface EqThree\n"
    "  fun eq(that: Three[P1, P2, P3] box): Bool\n"
    "interface EqTwo\n"
    "  fun eq(that: Two[P1, P2] box): Bool\n"
    "class Pattern\n"
    "  fun eq(that: Any box): Bool => true\n"
    "primitive Try\n"
    "  fun apply(x: (Three[P1, P2, P3] box | Other tag),\n"
    "    p: (EqThree box & EqTwo box)): String\n"
    "  =>\n"
    "    match x\n"
    "    | p => \"equal\"\n"
    "    else\n"
    "      \"not equal\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o: Other tag = Other\n"
    "    Try(o, Pattern)\n"
    "    Try(Three[P1, P2, P3], Pattern)\n";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone");
  ASSERT_EQ(errors_get_first(opt.check.errors)->line, 25u);
}

// Two and Three are both equivalent to Mid, but comparing them directly hits
// the step limit. Matching G[Three] ref against (G[Two] tag | Any ref) must be
// rejected because the check stopped before deciding.
TEST_F(MatchTypeTest, UndecidedMatchThatCouldViolateCapabilities)
{
  std::string src =
    "class Boxed\n"
    "  new ref create() => None\n"
    "  fun ref touch() => None\n"
    "class G[T]\n"
    "  var d: Boxed ref = Boxed\n"
    "actor Main\n"
    "  var _any: (G[Two] tag | Any ref)\n"
    "  new create(env: Env) =>\n"
    "    let one: G[Mid] = G[Mid]\n"
    "    let g: G[Two] tag = one\n"
    "    _any = g\n"
    "    match _any\n"
    "    | let g': G[Three] ref => g'.d.touch()\n"
    "    end\n" + std::string(uncompared_types);

  TEST_ERRORS_1(src.c_str(),
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone");
  DO(check_error_line(0, 13));
  ASSERT_TRUE(has_info(
    "matching G[Two] tag with G[Three] ref^ could violate capabilities: tag "
    "isn't a subcap of ref^"));
  ASSERT_TRUE(has_info(stopped_note));
  ASSERT_TRUE(frames_hold(errors_get_first(opt.check.errors)->frame,
    stopped_advice));
}

TEST_F(MatchTypeTest, GenericViewpointOperandMatchAndAs)
{
  // Reproducers for ponylang/ponyc#9006: operand-side generic viewpoints must
  // hold across every instantiation of the left viewpoint.
  const char* bad_src =
    "trait T1\n"
    "trait T2\n"
    "trait T4\n"
    "class C1 is (T1 & T2 & T4)\n"
    "class Foo\n"
    "type LeftView[O: Any #any, R: Any #any] is O->R\n"
    "primitive P\n"
    "  fun match_box_as_val[V: Foo #read](w: V->C1 box): String =>\n"
    "    match w\n"
    "    | let y: T4 val => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun match_tp_box_as_val[V: Foo #read, W: C1 box](w: V->W): String =>\n"
    "    match w\n"
    "    | let y: T4 val => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun match_left_nested[W: Foo #read](w: LeftView[box->W, C1 box]): String =>\n"
    "    match w\n"
    "    | let y: T4 val => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun match_isect_tp_operand[V: Foo #read, X: (T1 box & C1 box)](\n"
    "    w: V->X): String\n"
    "  =>\n"
    "    match w\n"
    "    | let y: T4 val => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun match_isect_pattern_val[V: Foo #read](w: V->C1 box): String =>\n"
    "    match w\n"
    "    | let y: (T1 val & T2 val) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun match_narrowed_iftype_union_bad[V: Foo #read](w: V->C1 box): String =>\n"
    "    iftype V <: (Foo ref | Foo val) then\n"
    "      match w\n"
    "      | let y: T4 val => \"yes\"\n"
    "      else \"no\"\n"
    "      end\n"
    "    else\n"
    "      \"skip\"\n"
    "    end\n"
    "  fun match_arrow_union_denied[V: Foo #read](w: V->C1 ref): String =>\n"
    "    match w\n"
    "    | let y: (T4 ref | T4 val) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun match_arrow_union_disjoint[V: Foo #read](w: V->C1 box): String =>\n"
    "    match w\n"
    "    | let y: (U32 | Bool) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun match_pair_alias_compat_narrowed_bad[V: Foo #read](w: Any iso): String =>\n"
    "    iftype V <: (Foo ref | Foo val) then\n"
    "      match consume w\n"
    "      | (let a: V->C1 ref, let b: C1 val) => \"yes\"\n"
    "      else \"no\"\n"
    "      end\n"
    "    else \"skip\" end\n"
    "  fun match_union_pattern_pat_denied[V: Foo #read](w: C1 box): String =>\n"
    "    match w\n"
    "    | let y: (V->C1 box | C1 val) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun cast_box_as_val[V: Foo #read](w: V->C1 box): T4 val ? =>\n"
    "    w as T4 val\n";

  const char* bad_errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this pattern can never match",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", bad_errs));

  TearDown();
  SetUp();

  const char* ok_src =
    "trait T1\n"
    "trait T2\n"
    "trait T4\n"
    "class C1 is (T1 & T2 & T4)\n"
    "class C2\n"
    "class Foo\n"
    "type Id[X] is X\n"
    "type ViewC1[V: Foo #read] is V->C1 ref\n"
    "type ViewT1[V: Foo #read] is V->T1 ref\n"
    "type LeftView[O: Any #any, R: Any #any] is O->R\n"
    "type RecUnion is (C1 ref | C2 val | Array[box->RecUnion])\n"
    "primitive P\n"
    "  fun match_trn_box[V: Foo #read](w: V->C1 trn): String =>\n"
    "    match w\n"
    "    | let y: T4 box => \"yes\"\n"
    "    end\n"
    "  fun match_box_box[V: Foo #read](w: V->C1 box): String =>\n"
    "    match w\n"
    "    | let y: T4 box => \"yes\"\n"
    "    end\n"
    "  fun match_correlated[V: Foo #read](w: V->C1 ref): String =>\n"
    "    match w\n"
    "    | let y: V->T4 ref => \"yes\"\n"
    "    end\n"
    "  fun match_tp_self[V: Foo #read, W: C1 box](w: V->W): String =>\n"
    "    match w\n"
    "    | let y: W => \"yes\"\n"
    "    end\n"
    "  fun match_tp_isect[V: Foo #read, W: (C1 box | C2 val)](w: V->W): String =>\n"
    "    match w\n"
    "    | let y: (V->T1 box & V->T2 box) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun match_narrowed_iftype_val[V: Foo #read](w: (V->C1 box | C2 val)): String =>\n"
    "    iftype V <: Foo val then\n"
    "      match w\n"
    "      | let y: T4 val => \"yes\"\n"
    "      else \"no\"\n"
    "      end\n"
    "    else\n"
    "      \"skip\"\n"
    "    end\n"
    "  fun match_narrowed_iftype_union[V: Foo #read](w: V->C1 iso): String =>\n"
    "    iftype V <: (Foo ref | Foo val) then\n"
    "      match consume w\n"
    "      | let y: T4 box => \"yes\"\n"
    "      end\n"
    "    else\n"
    "      \"skip\"\n"
    "    end\n"
    "  fun match_union_pattern_iftype[V: Foo #read](w: V->C1 ref): String =>\n"
    "    iftype V <: (Foo ref | Foo val) then\n"
    "      match w\n"
    "      | let y: (T4 ref | T4 val) => \"yes\"\n"
    "      end\n"
    "    else\n"
    "      \"skip\"\n"
    "    end\n"
    "  fun match_union_pattern_aliased_iftype[V: Foo #read](\n"
    "    w: Id[V->C1 ref], v: ViewC1[V], u: ViewT1[V]): String\n"
    "  =>\n"
    "    iftype V <: (Foo ref | Foo val) then\n"
    "      let a: String = match w | let y: (T4 ref | T4 val) => \"yes\" end\n"
    "      let b: String = match v | let y: (T4 ref | T4 val) => \"yes\" end\n"
    "    end\n"
    "    match u | let y: (V->T4 ref | T4 val) => \"yes\" else \"no\" end\n"
    "  fun match_union_pattern_narrowed_pat[V: Foo #read](w: C1 box): String =>\n"
    "    iftype V <: (Foo ref | Foo box) then\n"
    "      match w | let y: (V->C1 box | C1 val) => \"yes\" end\n"
    "      match w | let y: (Id[V->C1 box] | C1 val) => \"yes\" end\n"
    "    else\n"
    "      \"skip\"\n"
    "    end\n"
    "  fun match_isect_arrows[V: Foo #read](\n"
    "    w1: (V->T1 ref & V->T2 ref), w2: (V->T1 trn & V->T2 trn)): String\n"
    "  =>\n"
    "    match w1 | let y: (V->T4 ref & V->T2 ref) => \"yes\" else \"no\" end\n"
    "    match w1 | let y: (T4 ref | T4 val | T4 box) => \"yes\" else \"no\" end\n"
    "    iftype V <: (Foo ref | Foo val) then\n"
    "      match w1 | let y: (T4 ref | T4 val) => \"yes\" else \"no\" end\n"
    "    end\n"
    "    match w2 | let y: T4 box => \"yes\" else \"no\" end\n"
    "  fun match_pair_alias_compat_narrowed[V: Foo #read](\n"
    "    w1: Any iso, w2: Any iso): String\n"
    "  =>\n"
    "    iftype V <: (Foo val | Foo box) then\n"
    "      match consume w1\n"
    "      | (let a: V->C1 ref, let b: C1 val) => \"yes\"\n"
    "      else \"no\"\n"
    "      end\n"
    "    else \"skip\" end\n"
    "    iftype V <: (Foo ref | Foo box) then\n"
    "      match consume w2\n"
    "      | (let a: V->C1 ref, let b: C1 ref) => \"yes\"\n"
    "      else \"no\"\n"
    "      end\n"
    "    else \"skip\" end\n"
    "  fun cast_union_pattern_iftype[V: Foo #read](\n"
    "    w: (V->C1 ref | None)): (T4 ref | T4 val) ?\n"
    "  =>\n"
    "    iftype V <: (Foo ref | Foo val) then\n"
    "      w as (T4 ref | T4 val)\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "  fun match_union_pattern_rec_alias(w: box->RecUnion): String =>\n"
    "    match w\n"
    "    | let y: (C1 box | C2 val) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun match_left_nested_ok[W: Foo #read](\n"
    "    w: LeftView[box->W, C1 box]): String\n"
    "  =>\n"
    "    match w\n"
    "    | let y: T4 box => \"yes\"\n"
    "    end\n"
    "  fun match_left_nested_correlated[W: Foo #read](\n"
    "    w: LeftView[box->W, C1 ref]): String\n"
    "  =>\n"
    "    match w\n"
    "    | let y: LeftView[box->W, T4 ref] => \"yes\"\n"
    "    end\n"
    "  fun match_left_nested_iftype_val[W: Foo #read](\n"
    "    w: LeftView[box->W, C1 box]): String\n"
    "  =>\n"
    "    iftype W <: Foo val then\n"
    "      match w\n"
    "      | let y: T4 val => \"yes\"\n"
    "      end\n"
    "    else\n"
    "      \"skip\"\n"
    "    end\n"
    "class ThisUnionHolder\n"
    "  fun box match_this_union(w: this->T1 ref): String =>\n"
    "    match w\n"
    "    | let y: (this->T4 ref | T4 val) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box match_this_union_aliased(w: Id[this->T1 ref]): String =>\n"
    "    match w\n"
    "    | let y: (this->T4 ref | T4 val) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box match_this_union_in_union(w: (this->T1 ref | C2 val)): String =>\n"
    "    match w\n"
    "    | let y: (this->T4 ref | T4 val) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box match_this_union_pat_cover(w: T4 val, t: T1 val): String =>\n"
    "    match w | let y: (this->C1 ref | this->C1 box) => \"yes\" else \"no\" end\n"
    "    match t | let y: (this->C1 box | C1 ref) => \"yes\" else \"no\" end\n"
    "  fun box tuple_arrow_sig(w: (this->T1 ref, U8),\n"
    "    p: ((this->T4 ref, U8) | (T4 val, U8)),\n"
    "    p_bad: ((T4 ref, U8) | (T4 val, U8)))\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(ok_src);

  ast_t* fn = lookup_member("ThisUnionHolder", "tuple_arrow_sig");
  ASSERT_NE(fn, nullptr);
  ast_t* params = ast_childidx(fn, 3);
  ast_t* w_type = ast_type(ast_childidx(params, 0));
  ast_t* p_type = ast_type(ast_childidx(params, 1));
  ast_t* p_bad = ast_type(ast_childidx(params, 2));
  ASSERT_NE(w_type, nullptr);
  ASSERT_NE(p_type, nullptr);
  ASSERT_NE(p_bad, nullptr);
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(w_type, p_type, NULL, &opt));

  match_indet_t indet = {false, NULL, NULL};
  EXPECT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype_codegen(w_type, p_type, &indet, &opt));
  EXPECT_FALSE(indet.set);
  match_indet_clear(&indet);

  errorframe_t errf = NULL;
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(w_type, p_bad, &errf, &opt));
  ASSERT_NE((errorframe_t)NULL, errf);
  errorframe_discard(&errf);
}

TEST_F(MatchTypeTest, ViewpointPatternMatchAndAs)
{
  // Pattern-side viewpoints must hold across every instantiation of `this` or
  // the viewpoint type parameter.
  const char* bad_src =
    "trait T4\n"
    "class C1 is T4\n"
    "class Foo\n"
    "class Inner\n"
    "trait Tv\n"
    "primitive KViewEq[V: Foo #read] is Tv\n"
    "  fun eq(that: V->Tv ref): Bool => this is that\n"
    "  fun ne(that: V->Tv ref): Bool => not eq(that)\n"
    "trait SameViewEq[V: Foo #read]\n"
    "  fun eq(that: V->Any ref): Bool => this is that\n"
    "  fun ne(that: V->Any ref): Bool => not eq(that)\n"
    "primitive ProvidedViewEq[V: Foo #read] is SameViewEq[V]\n"
    "primitive PViewEq\n"
    "  fun f[V: Foo #read](x: (KViewEq[V] | C1 val)): String =>\n"
    "    match x\n"
    "    | KViewEq[V] => \"K\"\n"
    "    | let c: C1 val => \"C1\"\n"
    "    end\n"
    "  fun with_else[V: Foo #read](x: (KViewEq[V] | C1 val)): String =>\n"
    "    match x\n"
    "    | KViewEq[V] => \"K\"\n"
    "    else \"else\"\n"
    "    end\n"
    "  fun last_case[V: Foo #read](x: (ProvidedViewEq[V] | U8)): String =>\n"
    "    match x\n"
    "    | let n: U8 => \"U8\"\n"
    "    | ProvidedViewEq[V] => \"Provided\"\n"
    "    end\n"
    "  fun in_tuple[V: Foo #read](x: (KViewEq[V] | C1 val), y: Bool): String =>\n"
    "    match \\exhaustive\\ (x, y)\n"
    "    | (KViewEq[V], true) => \"K true\"\n"
    "    | (KViewEq[V], false) => \"K false\"\n"
    "    | (let c: C1 val, let b: Bool) => \"C1\"\n"
    "    end\n"
    "class Holder[A: Inner #read]\n"
    "  fun box box_vs_this_ref(w: C1 box): String =>\n"
    "    match w\n"
    "    | let y: this->T4 ref => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box box_vs_v_box[V: Foo #read](w: C1 box): String =>\n"
    "    match w\n"
    "    | let y: V->T4 box => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box ref_vs_this_ref(w: C1 ref): String =>\n"
    "    match w\n"
    "    | let y: this->T4 ref => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box tuple_vs_this_any_box(w: (C1 ref, U8)): String =>\n"
    "    match w\n"
    "    | let y: this->Any box => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box independent_vs[V1: Foo #read, V2: Foo #read](w: V1->C1 ref): String =>\n"
    "    match w\n"
    "    | let y: V2->T4 ref => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box this_arrow_eph(x: A): String =>\n"
    "    match x\n"
    "    | let y: this->A^ => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box v_any_box_tuple_val[V: Foo #read](w: V->Any box): String =>\n"
    "    match w\n"
    "    | (let a: String val, let b: String val) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box box_vs_iso_any[X: C1 #any](w: C1 box): String =>\n"
    "    match w\n"
    "    | let y: iso->X => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box receiver_union_vs_this(x: (this->C1 ref | C1 val | None)): String =>\n"
    "    match x\n"
    "    | let c: this->C1 ref => \"own\"\n"
    "    else \"other\"\n"
    "    end\n"
    "  fun box tag_as_this_iso(w: C1 tag): this->T4 iso ? =>\n"
    "    w as this->T4 iso\n";

  const char* bad_errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", bad_errs));

  TearDown();
  SetUp();

  const char* ok_src =
    "trait T4\n"
    "class C1 is T4\n"
    "class Foo\n"
    "class Holder\n"
    "  fun box correlated_this(w: this->C1 ref): String =>\n"
    "    match w\n"
    "    | let y: this->T4 ref => \"yes\"\n"
    "    end\n"
    "  fun box iso_eph_vs_this_ref(w: C1 iso): String =>\n"
    "    match consume w\n"
    "    | let y: this->T4 ref => \"yes\"\n"
    "    end\n"
    "  fun box val_vs_this_box(w: C1 val): String =>\n"
    "    match w\n"
    "    | let y: this->T4 box => \"yes\"\n"
    "    end\n"
    "  fun box v_any_box_tuple_box[V: Foo #read](w: V->Any box): String =>\n"
    "    match w\n"
    "    | (let a: String box, let b: String box) => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun box iso_any_self[X: C1 #any](w: iso->X): String =>\n"
    "    match consume w\n"
    "    | let y: iso->X => \"yes\"\n"
    "    end\n"
    "  fun box iso_eph_vs_iso_any[X: C1 #any](w: C1 iso): String =>\n"
    "    match consume w\n"
    "    | let y: iso->X => \"yes\"\n"
    "    end\n"
    "primitive PrimHolder\n"
    "  // A primitive is never ref, so `this` is {val, box}.\n"
    "  fun box val_vs_prim_this_ref(w: C1 val): String =>\n"
    "    match w\n"
    "    | let y: this->T4 ref => \"yes\"\n"
    "    end\n";

  TEST_COMPILE(ok_src);

  TearDown();
  SetUp();

  // Direct is_matchtype test for viewpoint-adapted type parameters inside an
  // intersection pattern against a union-constrained type parameter: pattern
  // arrows must not be replaced by viewpoint_upper.
  const char* isect_pat_src =
    "trait I1\n"
    "trait I2\n"
    "class A is (I1 & I2)\n"
    "class B is I1\n"
    "class Foo\n"
    "class Holder\n"
    "  fun box f[V: Foo #read, T: (A box | B box), TV: (A val | B val)](\n"
    "    t: T, tv: TV, vt: V->T, th_t: this->T, vtv: V->TV, th_tv: this->TV,\n"
    "    i1: I1 box, i2: I2 box) => None\n";

  TEST_COMPILE(isect_pat_src);
  ast_t* iparams = ast_childidx(lookup_member("Holder", "f"), 3);
  ast_t* t_box = ast_type(ast_childidx(iparams, 0));
  ast_t* t_val = ast_type(ast_childidx(iparams, 1));
  ast_t* vt_box = ast_type(ast_childidx(iparams, 2));
  ast_t* th_box = ast_type(ast_childidx(iparams, 3));
  ast_t* vt_val = ast_type(ast_childidx(iparams, 4));
  ast_t* th_val = ast_type(ast_childidx(iparams, 5));
  ast_t* i1_box = ast_type(ast_childidx(iparams, 6));
  ast_t* i2_box = ast_type(ast_childidx(iparams, 7));

  auto make_isect3 = [&](ast_t* a, ast_t* b, ast_t* c) {
    ast_t* isect = ast_from(a, TK_ISECTTYPE);
    ast_append(isect, ast_dup(a));
    ast_append(isect, ast_dup(b));
    ast_append(isect, ast_dup(c));
    return isect;
  };

  ast_t* pat_vt_box = make_isect3(vt_box, i1_box, i2_box);
  ast_t* pat_th_box = make_isect3(th_box, i1_box, i2_box);
  ast_t* pat_vt_val = make_isect3(vt_val, i1_box, i2_box);
  ast_t* pat_th_val = make_isect3(th_val, i1_box, i2_box);

  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(t_box, pat_vt_box, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(t_box, pat_th_box, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(t_val, pat_vt_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(t_val, pat_th_val, NULL, &opt));

  ast_free_unattached(pat_vt_box);
  ast_free_unattached(pat_th_box);
  ast_free_unattached(pat_vt_val);
  ast_free_unattached(pat_th_val);
}

TEST_F(MatchTypeTest, ViewpointArrowSpineAliasesMatch)
{
  const char* prelude =
    "trait T1\n"
    "trait T2\n"
    "trait T4\n"
    "class C1 is (T1 & T2 & T4)\n"
    "class C2 is (T1 & T2 & T4)\n"
    "class Foo\n"
    "type ReadFoo[V: Foo #read] is V\n"
    "type LeftView[O: Any #any, R: Any #any] is O->R\n";

  std::string bad_src = std::string(prelude) +
    "primitive P\n"
    "  fun left_alias[V: Foo #read](w: ReadFoo[V]->C1 box): String =>\n"
    "    match w | let y: T4 val => \"yes\" else \"no\" end\n"
    "  fun right_nested_alias[V: Foo box, U: Foo #read](\n"
    "    w: V->(ReadFoo[U]->C1 box)): String\n"
    "  =>\n"
    "    match w | let y: T4 val => \"yes\" else \"no\" end\n"
    "  fun left_nested_alias[V: Foo #read](\n"
    "    w: LeftView[ReadFoo[V]->C1 box, C2 box]): String\n"
    "  =>\n"
    "    match w | let y: T4 val => \"yes\" else \"no\" end\n"
    "  fun left_under_right_alias[V: Foo #read](\n"
    "    w: box->LeftView[ReadFoo[V]->C1 box, C2 box]): String\n"
    "  =>\n"
    "    match w | let y: T4 val => \"yes\" else \"no\" end\n"
    "  fun pat_left_alias[V: Foo #read](w: C1 box): String =>\n"
    "    match w | let y: ReadFoo[V]->T4 box => \"yes\" else \"no\" end\n"
    "  fun pat_right_nested_alias[V: Foo box, U: Foo #read](w: C1 box): String =>\n"
    "    match w | let y: V->(ReadFoo[U]->T4 box) => \"yes\" else \"no\" end\n"
    "  fun pat_left_nested_alias[V: Foo #read](w: C1 box): String =>\n"
    "    match w\n"
    "    | let y: LeftView[ReadFoo[V]->C1 box, T4 box] => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun pat_left_under_right_alias[V: Foo #read](w: C1 box): String =>\n"
    "    match w\n"
    "    | let y: box->LeftView[ReadFoo[V]->C1 box, T4 box] => \"yes\"\n"
    "    else \"no\"\n"
    "    end\n"
    "  fun open_compound_union_bad(w: box->(C1 box | C2 val)): String =>\n"
    "    match w | let y: T4 val => \"yes\" else \"no\" end\n"
    "  fun open_compound_pat_bad(w: C1 box): String =>\n"
    "    match w | let y: val->(T1 ref & T2 ref) => \"yes\" else \"no\" end\n";

  const char* bad_errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src.c_str(), "expr", bad_errs));

  TearDown();
  SetUp();

  std::string ok_src = std::string(prelude) +
    "primitive P\n"
    "  fun left_alias_correlated[V: Foo #read](w: ReadFoo[V]->C1 ref): String =>\n"
    "    match w | let y: V->T4 ref => \"yes\" end\n"
    "  fun left_alias_isect[V: Foo #read, W: (C1 box | C2 val)](\n"
    "    w: ReadFoo[V]->W): String\n"
    "  =>\n"
    "    match w | let y: (V->T1 box & V->T2 box) => \"yes\" end\n"
    "  fun right_nested_ok[V: Foo box, U: Foo #read](\n"
    "    w: V->(ReadFoo[U]->C1 box)): String\n"
    "  =>\n"
    "    match w | let y: T4 box => \"yes\" end\n"
    "  fun left_nested_ok[V: Foo #read](\n"
    "    w: LeftView[ReadFoo[V]->C1 box, C2 box]): String\n"
    "  =>\n"
    "    match w | let y: T4 box => \"yes\" end\n"
    "  fun left_under_right_ok[V: Foo #read](\n"
    "    w: box->LeftView[ReadFoo[V]->C1 box, C2 box]): String\n"
    "  =>\n"
    "    match w | let y: T4 box => \"yes\" end\n"
    "  fun left_under_right_self[V: Foo #read](\n"
    "    w: box->LeftView[ReadFoo[V]->C1 box, C2 box]): String\n"
    "  =>\n"
    "    match w\n"
    "    | let y: box->LeftView[ReadFoo[V]->C1 box, C2 box] => \"yes\"\n"
    "    end\n"
    "  fun pat_left_alias_ok[V: Foo #read](w: C1 val): String =>\n"
    "    match w | let y: ReadFoo[V]->T4 box => \"yes\" end\n"
    "  fun pat_right_nested_ok[V: Foo box, U: Foo #read](w: C1 val): String =>\n"
    "    match w | let y: V->(ReadFoo[U]->T4 box) => \"yes\" end\n"
    "  fun pat_left_nested_ok[V: Foo #read](w: C1 val): String =>\n"
    "    match w | let y: LeftView[ReadFoo[V]->C1 box, T4 box] => \"yes\" end\n"
    "  fun pat_left_under_right_ok[V: Foo #read](w: C1 val): String =>\n"
    "    match w\n"
    "    | let y: box->LeftView[ReadFoo[V]->C1 box, T4 box] => \"yes\"\n"
    "    end\n"
    "  fun open_compound_op_ok(w: box->(C1 box | C2 val), t: box->(C1 box, U8)): String =>\n"
    "    match w | let y: T4 box => \"yes\" end\n"
    "    match t | (let a: T4 box, let n: U8) => \"yes\" end\n"
    "  fun open_compound_pat_ok(w: C1 val, t: (C1 val, U8)): String =>\n"
    "    match w | let y: box->(T1 box & T2 box) => \"yes\" end\n"
    "    match t | let p: box->(T4 box, U8) => \"yes\" end\n";

  TEST_COMPILE(ok_src.c_str());

  TearDown();
  SetUp();

  // Direct C++ AST tests with unreduced TK_ARROW nodes so flatten_arrow does
  // not pre-reduce them before viewpoint_unfold_spine_aliases and
  // viewpoint_open run inside match_reify_arrow.
  std::string direct_src = std::string(prelude) +
    "type C1Alias is C1 box\n"
    "type RecUnion is (C1 ref | C2 val | Array[box->RecUnion])\n"
    "primitive Direct\n"
    "  fun f[V: Foo #read, U: Foo #read](\n"
    "    rv: ReadFoo[V], ru: ReadFoo[U], c1: C1 box, c2: C2 box,\n"
    "    c1_val: C1 val, c1_alias: C1Alias, t4_val: T4 val, t4_box: T4 box,\n"
    "    u_t: (C1 box | C2 val), i_t: (T1 ref & T2 ref),\n"
    "    tup_t: (C1 box, U8), arr_rec: Array[box->RecUnion]) => None\n";

  TEST_COMPILE(direct_src.c_str());
  ast_t* params = ast_childidx(lookup_member("Direct", "f"), 3);
  ast_t* rv = ast_type(ast_childidx(params, 0));
  ast_t* ru = ast_type(ast_childidx(params, 1));
  ast_t* c1_box = ast_type(ast_childidx(params, 2));
  ast_t* c2_box = ast_type(ast_childidx(params, 3));
  ast_t* c1_val = ast_type(ast_childidx(params, 4));
  ast_t* c1_alias = ast_type(ast_childidx(params, 5));
  ast_t* t4_val = ast_type(ast_childidx(params, 6));
  ast_t* t4_box = ast_type(ast_childidx(params, 7));
  ast_t* union_t = ast_type(ast_childidx(params, 8));
  ast_t* isect_t = ast_type(ast_childidx(params, 9));
  ast_t* tup_t = ast_type(ast_childidx(params, 10));
  ast_t* arr_rec = ast_type(ast_childidx(params, 11));

  auto make_arrow = [&](ast_t* lhs, ast_t* rhs) {
    ast_t* arrow = ast_from(rhs, TK_ARROW);
    ast_append(arrow, ast_dup(lhs));
    ast_append(arrow, ast_dup(rhs));
    return arrow;
  };
  auto make_cap_arrow = [&](token_id cap, ast_t* rhs) {
    ast_t* arrow = ast_from(rhs, TK_ARROW);
    ast_append(arrow, ast_from(rhs, cap));
    ast_append(arrow, ast_dup(rhs));
    return arrow;
  };

  ast_t* left_a = make_arrow(rv, c1_box);
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(left_a)));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(left_a, t4_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(left_a, t4_box, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(c1_box, left_a, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(c1_val, left_a, NULL, &opt));

  ast_t* right_a = make_cap_arrow(TK_BOX, c1_alias);
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(right_a, 1)));
  ast_t* unfolded_r = viewpoint_unfold_spine_aliases(right_a, &opt);
  ASSERT_NE((ast_t*)NULL, unfolded_r);
  ast_free_unattached(unfolded_r);
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(right_a, t4_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(right_a, t4_box, NULL, &opt));

  ast_t* r_inner = make_arrow(ru, c1_box);
  ast_t* r_nested = make_cap_arrow(TK_BOX, r_inner);
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(r_nested, t4_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(r_nested, t4_box, NULL, &opt));

  ast_t* l_nested = make_arrow(left_a, c2_box);
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(l_nested, t4_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(l_nested, t4_box, NULL, &opt));

  ast_t* outer_l_nested = make_cap_arrow(TK_BOX, l_nested);
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(outer_l_nested, t4_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(outer_l_nested, t4_box, NULL, &opt));

  ast_t* box_union = make_cap_arrow(TK_BOX, union_t);
  ASSERT_TRUE(viewpoint_can_open(box_union));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(box_union, t4_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(box_union, t4_box, NULL, &opt));

  ast_t* val_isect = make_cap_arrow(TK_VAL, isect_t);
  ASSERT_TRUE(viewpoint_can_open(val_isect));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(c1_box, val_isect, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(c1_val, val_isect, NULL, &opt));

  ast_t* box_tup = make_cap_arrow(TK_BOX, tup_t);
  ASSERT_TRUE(viewpoint_can_open(box_tup));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(box_tup, tup_t, NULL, &opt));

  // A spine-alias arrow and a `box->(...)` arrow wrapping a type-parameter
  // viewpoint inside a union-pattern operand exercise find_open_arrow_walk.
  ast_t* tup_left_a = ast_from(left_a, TK_TUPLETYPE);
  ast_append(tup_left_a, ast_dup(left_a));
  ast_append(tup_left_a, ast_dup(c1_box));
  ast_t* pat_tup_union = ast_from(t4_val, TK_UNIONTYPE);
  ast_t* pat_tup1 = ast_from(t4_val, TK_TUPLETYPE);
  ast_append(pat_tup1, ast_dup(t4_val));
  ast_append(pat_tup1, ast_dup(c1_box));
  ast_t* pat_tup2 = ast_from(t4_box, TK_TUPLETYPE);
  ast_append(pat_tup2, ast_dup(t4_box));
  ast_append(pat_tup2, ast_dup(c1_box));
  ast_append(pat_tup_union, pat_tup1);
  ast_append(pat_tup_union, pat_tup2);
  EXPECT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(tup_left_a, pat_tup_union, NULL, &opt));

  ast_t* open_in_union = ast_from(left_a, TK_UNIONTYPE);
  ast_append(open_in_union, ast_dup(left_a));
  ast_append(open_in_union, ast_dup(c2_box));
  ast_t* box_over_open = make_cap_arrow(TK_BOX, open_in_union);
  ast_t* box_over_open_tup = ast_from(box_over_open, TK_TUPLETYPE);
  ast_append(box_over_open_tup, ast_dup(box_over_open));
  ast_append(box_over_open_tup, ast_dup(c1_box));
  EXPECT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(box_over_open_tup, pat_tup_union, NULL, &opt));

  ast_t* closed_union_op = ast_from(box_union, TK_UNIONTYPE);
  ast_append(closed_union_op, ast_dup(box_union));
  ast_append(closed_union_op, ast_dup(c1_box));
  ast_t* val_union_pat = ast_from(t4_val, TK_UNIONTYPE);
  ast_append(val_union_pat, ast_dup(t4_val));
  ast_append(val_union_pat, ast_dup(val_isect));
  errorframe_t closed_errf = NULL;
  EXPECT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(closed_union_op, val_union_pat, &closed_errf, &opt));
  ASSERT_NE((errorframe_t)NULL, closed_errf);
  bool saw_opened_member = false;

  for(errormsg_t* f = closed_errf; f != NULL; f = f->frame)
  {
    if((strstr(f->msg, "C1 box") != NULL) &&
      (strstr(f->msg, "T4 val") != NULL))
      saw_opened_member = true;
  }

  EXPECT_TRUE(saw_opened_member);
  errorframe_discard(&closed_errf);

  ast_t* deferred_rec = ast_child(ast_childidx(arr_rec, 2));
  ASSERT_EQ(TK_ARROW, ast_id(deferred_rec));
  ASSERT_TRUE(viewpoint_can_open(deferred_rec));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(deferred_rec, union_t, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(deferred_rec, t4_val, NULL, &opt));

  ast_free_unattached(left_a);
  ast_free_unattached(right_a);
  ast_free_unattached(r_inner);
  ast_free_unattached(r_nested);
  ast_free_unattached(l_nested);
  ast_free_unattached(outer_l_nested);
  ast_free_unattached(box_union);
  ast_free_unattached(val_isect);
  ast_free_unattached(box_tup);
  ast_free_unattached(tup_left_a);
  ast_free_unattached(pat_tup_union);
  ast_free_unattached(open_in_union);
  ast_free_unattached(box_over_open);
  ast_free_unattached(box_over_open_tup);
  ast_free_unattached(closed_union_op);
  ast_free_unattached(val_union_pat);
}

TEST_F(MatchTypeTest, ViewpointNarrowedUnionAndNullTypeparamUpper)
{
  // With X: (A ref | B val), this->X (after splitting `this`) and box->X leave
  // right-side X unsplit and reject disjoint C val as never matching.
  const char* rej_src =
    "class A\n"
    "class B\n"
    "class C\n"
    "class Holder\n"
    "  fun box op_this[X: (A ref | B val)](x: this->X) =>\n"
    "    match x | let c: C val => None end\n"
    "  fun box pat_this[X: (A ref | B val)](c: C val) =>\n"
    "    match c | let x: this->X => None end\n"
    "  fun box op_box[X: (A ref | B val)](x: box->X) =>\n"
    "    match x | let c: C val => None end\n"
    "  fun box pat_box[X: (A ref | B val)](c: C val) =>\n"
    "    match c | let x: box->X => None end\n";

  const char* rej_errs[] = {
    "this pattern can never match",
    "this pattern can never match",
    "this pattern can never match",
    "this pattern can never match",
    NULL
  };
  DO(test_expected_errors(rej_src, "expr", rej_errs));

  TearDown();
  SetUp();

  // In a primitive, enclosing `this` is never ref ({val, box}), so C1 val
  // matches this->T4 ref inside a lambda; in a class, the ref split fails.
  const char* narrowed_src =
    "trait T4\n"
    "class C1 is T4\n"
    "class val Matcher[A]\n"
    "  fun eq(that: A): Bool => false\n"
    "  fun ne(that: A): Bool => true\n"
    "primitive PrimLambda\n"
    "  fun box make(m: Matcher[this->T4 ref]): {(C1 val): String} =>\n"
    "    {(w: C1 val): String =>\n"
    "      match w | m => \"yes\" else \"no\" end\n"
    "    }\n";

  TEST_COMPILE(narrowed_src);

  TearDown();
  SetUp();

  const char* class_lambda_src =
    "trait T4\n"
    "class C1 is T4\n"
    "class val Matcher[A]\n"
    "  fun eq(that: A): Bool => false\n"
    "  fun ne(that: A): Bool => true\n"
    "class ClassLambda\n"
    "  fun box make(m: Matcher[this->T4 ref]): {(C1 val): String} =>\n"
    "    {(w: C1 val): String =>\n"
    "      match w | m => \"yes\" else \"no\" end\n"
    "    }\n";

  TEST_ERRORS_1(class_lambda_src, "this capture violates capabilities");

  TearDown();
  SetUp();

  const char* direct_src =
    "trait T4\n"
    "class C1 is T4\n"
    "class Foo\n"
    "class C\n"
    "primitive P\n"
    "  fun f[X: (#share | Foo ref), U: (Foo ref | Foo val),\n"
    "    SS: Foo #send*, SA: Foo #any*](\n"
    "    x: X, c: C val, u: U, ss: SS, sa: SA,\n"
    "    c1_iso: C1 iso, c1_trn: C1 trn, c1_box: C1 box,\n"
    "    t4_box: T4 box) =>\n"
    "    iftype SS <: Foo iso^ then\n"
    "      let s_iso: (SS! | None) = None\n"
    "      None\n"
    "    end\n"
    "    iftype SA <: Foo trn^ then\n"
    "      let s_trn: (SA! | None) = None\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(direct_src);
  ast_t* fn = lookup_member("P", "f");
  ast_t* params = ast_childidx(fn, 3);
  ast_t* body = ast_childidx(fn, 7);
  ast_t* x_type = ast_type(ast_childidx(params, 0));
  ast_t* c_val = ast_type(ast_childidx(params, 1));
  ast_t* u_type = ast_type(ast_childidx(params, 2));
  ast_t* ss_type = ast_type(ast_childidx(params, 3));
  ast_t* c1_iso = ast_type(ast_childidx(params, 5));
  ast_t* c1_trn = ast_type(ast_childidx(params, 6));
  ast_t* c1_box = ast_type(ast_childidx(params, 7));
  ast_t* t4_box = ast_type(ast_childidx(params, 8));

  ast_t* if_iso = ast_childidx(body, 0);
  ast_t* iso_then = ast_childidx(ast_child(if_iso), 2);
  ast_t* s_iso_type = ast_child(ast_type(lookup_in(iso_then, "s_iso")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(s_iso_type));

  ast_t* if_trn = ast_childidx(body, 1);
  ast_t* trn_then = ast_childidx(ast_child(if_trn), 2);
  ast_t* s_trn_type = ast_child(ast_type(lookup_in(trn_then, "s_trn")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(s_trn_type));

  ast_t* x_box = ast_dup(x_type);
  type_set_start_cap(x_box, TK_BOX);

  ASSERT_EQ((ast_t*)NULL, typeparam_upper(x_box, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(x_box, c_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(c_val, x_box, NULL, &opt));
  ast_free_unattached(x_box);

  auto make_arrow = [&](ast_t* lhs, ast_t* rhs) {
    ast_t* arrow = ast_from(rhs, TK_ARROW);
    ast_append(arrow, ast_dup(lhs));
    ast_append(arrow, ast_dup(rhs));
    return arrow;
  };

  // U: (Foo ref | Foo val) has start cap #read; narrowed reification drops
  // impossible `box`, producing 2 splits (iso, val) instead of 3.
  ast_t* u_arrow = make_arrow(u_type, c1_iso);
  ast_t* r_arrow = NULL;
  ast_t* r_other = NULL;
  ASSERT_TRUE(viewpoint_reifyarrow_left_pair(u_arrow, u_arrow, t4_box,
    &r_arrow, &r_other, &opt));
  ASSERT_EQ((size_t)2, ast_childcount(r_arrow));
  EXPECT_EQ((size_t)2, ast_childcount(r_other));
  EXPECT_EQ(TK_ISO, type_cap(ast_childidx(r_arrow, 0)));
  EXPECT_EQ(TK_NONE, type_eph(ast_childidx(r_arrow, 0)));
  EXPECT_EQ(TK_VAL, type_cap(ast_childidx(r_arrow, 1)));
  EXPECT_EQ(TK_NONE, type_eph(ast_childidx(r_arrow, 1)));
  viewpoint_reify_free(r_arrow, r_other);
  ast_free_unattached(u_arrow);

  // #send* left viewpoint preserves ephemeral splits (iso, val, tag, iso^).
  ast_t* ss_arrow = make_arrow(ss_type, c1_box);
  ASSERT_TRUE(viewpoint_reifyarrow_left_pair(ss_arrow, ss_arrow,
    t4_box, &r_arrow, &r_other, &opt));
  ASSERT_EQ((size_t)4, ast_childcount(r_arrow));
  EXPECT_EQ((size_t)4, ast_childcount(r_other));
  EXPECT_EQ(TK_TAG, type_cap(ast_childidx(r_arrow, 0)));
  EXPECT_EQ(TK_VAL, type_cap(ast_childidx(r_arrow, 1)));
  EXPECT_EQ(TK_ARROW, ast_id(ast_childidx(r_arrow, 2)));
  EXPECT_EQ(TK_TAG, type_cap(ast_child(ast_childidx(r_arrow, 2))));
  EXPECT_EQ(TK_VAL, type_cap(ast_childidx(r_arrow, 3)));
  viewpoint_reify_free(r_arrow, r_other);
  ast_free_unattached(ss_arrow);

  // Star #send* / #any* narrowed to iso^ / trn^ keep only the single ephemeral
  // split (do not widen to non-ephemeral iso / trn).
  ASSERT_EQ(TK_CAP_SEND_STAR, type_start_cap(s_iso_type));
  ast_t* s_iso_plain = ast_dup(s_iso_type);
  type_clear_changes(s_iso_plain);
  type_set_eph(s_iso_plain, TK_NONE);
  ast_t* s_iso_star_arrow = make_arrow(s_iso_plain, c1_iso);
  ASSERT_TRUE(viewpoint_reifyarrow_left_pair(s_iso_star_arrow,
    s_iso_star_arrow, t4_box, &r_arrow, &r_other, &opt));
  ASSERT_EQ((size_t)1, ast_childcount(r_arrow));
  EXPECT_EQ((size_t)1, ast_childcount(r_other));
  EXPECT_EQ(TK_ISO, type_cap(ast_child(r_arrow)));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(ast_child(r_arrow)));
  viewpoint_reify_free(r_arrow, r_other);
  ast_free_unattached(s_iso_star_arrow);

  ASSERT_EQ(TK_CAP_ANY_STAR, type_start_cap(s_trn_type));
  ast_t* s_trn_plain = ast_dup(s_trn_type);
  type_clear_changes(s_trn_plain);
  type_set_eph(s_trn_plain, TK_NONE);
  ast_t* s_trn_star_arrow = make_arrow(s_trn_plain, c1_trn);
  ASSERT_TRUE(viewpoint_reifyarrow_left_pair(s_trn_star_arrow,
    s_trn_star_arrow, t4_box, &r_arrow, &r_other, &opt));
  ASSERT_EQ((size_t)1, ast_childcount(r_arrow));
  EXPECT_EQ((size_t)1, ast_childcount(r_other));
  EXPECT_EQ(TK_TRN, type_cap(ast_child(r_arrow)));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(ast_child(r_arrow)));
  viewpoint_reify_free(r_arrow, r_other);
  ast_free_unattached(s_trn_star_arrow);

  // Non-star #send narrowed to iso^ keeps the iso split.
  ast_t* s_iso_nonstar = ast_dup(s_iso_plain);
  type_set_start_cap(s_iso_nonstar, TK_CAP_SEND);
  ast_t* s_iso_arrow = make_arrow(s_iso_nonstar, c1_iso);
  ASSERT_TRUE(viewpoint_reifyarrow_left_pair(s_iso_arrow, s_iso_arrow,
    t4_box, &r_arrow, &r_other, &opt));
  ASSERT_EQ((size_t)1, ast_childcount(r_arrow));
  EXPECT_EQ((size_t)1, ast_childcount(r_other));
  EXPECT_EQ(TK_ISO, type_cap(ast_child(r_arrow)));
  EXPECT_EQ(TK_NONE, type_eph(ast_child(r_arrow)));
  viewpoint_reify_free(r_arrow, r_other);
  ast_free_unattached(s_iso_arrow);
  ast_free_unattached(s_iso_nonstar);
  ast_free_unattached(s_iso_plain);

  // Non-star #any narrowed to trn^ keeps the trn split.
  ast_t* s_trn_any = ast_dup(s_trn_plain);
  type_set_start_cap(s_trn_any, TK_CAP_ANY);
  ast_t* s_trn_arrow = make_arrow(s_trn_any, c1_trn);
  ASSERT_TRUE(viewpoint_reifyarrow_left_pair(s_trn_arrow, s_trn_arrow,
    t4_box, &r_arrow, &r_other, &opt));
  ASSERT_EQ((size_t)1, ast_childcount(r_arrow));
  EXPECT_EQ((size_t)1, ast_childcount(r_other));
  EXPECT_EQ(TK_TRN, type_cap(ast_child(r_arrow)));
  EXPECT_EQ(TK_NONE, type_eph(ast_child(r_arrow)));
  viewpoint_reify_free(r_arrow, r_other);
  ast_free_unattached(s_trn_arrow);
  ast_free_unattached(s_trn_any);

  // Empty-intersection fallback: trn^ has no overlap with #send, so narrowed
  // reification falls back to all 3 #send members.
  ast_t* s_trn_send = ast_dup(s_trn_plain);
  type_set_start_cap(s_trn_send, TK_CAP_SEND);
  ast_t* s_empty_arrow = make_arrow(s_trn_send, c1_box);
  ASSERT_TRUE(viewpoint_reifyarrow_left_pair(s_empty_arrow,
    s_empty_arrow, t4_box, &r_arrow, &r_other, &opt));
  ASSERT_EQ((size_t)3, ast_childcount(r_arrow));
  EXPECT_EQ((size_t)3, ast_childcount(r_other));
  EXPECT_EQ(TK_TAG, type_cap(ast_childidx(r_arrow, 0)));
  EXPECT_EQ(TK_VAL, type_cap(ast_childidx(r_arrow, 1)));
  EXPECT_EQ(TK_ARROW, ast_id(ast_childidx(r_arrow, 2)));
  EXPECT_EQ(TK_TAG, type_cap(ast_child(ast_childidx(r_arrow, 2))));
  viewpoint_reify_free(r_arrow, r_other);
  ast_free_unattached(s_empty_arrow);
  ast_free_unattached(s_trn_send);
  ast_free_unattached(s_trn_plain);
}

TEST_F(MatchTypeTest, ViewpointArrowRejectFramesAndConsumeHints)
{
  const char* rej_nom =
    "class C1\n"
    "class C2\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f[V: Foo #read](w: V->C1 box): String =>\n"
    "    match w | let y: C2 val => \"yes\" else \"no\" end\n";

  DO(test_expected_error_with_frame(rej_nom, "expr",
    "this pattern can never match", "isn't a subtype of"));

  TearDown();
  SetUp();

  const char* rej_tup =
    "class C1\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f[V: Foo #read](w: V->C1 box): String =>\n"
    "    match w | (let a: U32, let b: U32) => \"yes\" else \"no\" end\n";

  DO(test_expected_error_with_frame(rej_tup, "expr",
    "this pattern can never match", "the pattern type is a tuple"));

  TearDown();
  SetUp();

  // Arrow operand matched against a distinct type parameter whose constraint
  // matches must accept without attaching rejection frames.
  const char* arrow_vs_tp_ok =
    "trait T4\n"
    "class C1 is T4\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f[V: Foo #read, U: T4 box](w: V->C1 box): String =>\n"
    "    match w | let y: U => \"yes\" else \"no\" end\n";

  TEST_COMPILE(arrow_vs_tp_ok);

  TearDown();
  SetUp();

  const char* arrow_vs_tp_rej =
    "class C1\n"
    "class C2\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f[V: Foo #read, U: C2 val](w: V->C1 box): String =>\n"
    "    match w | let y: U => \"yes\" else \"no\" end\n";

  DO(test_expected_error_with_frame(arrow_vs_tp_rej, "expr",
    "this pattern can never match", "isn't a subtype of"));
  size_t not_sub_frames = 0;

  for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
    f = f->frame)
  {
    if(strstr(f->msg, "isn't a subtype of") != NULL)
      not_sub_frames++;
  }

  EXPECT_EQ((size_t)1, not_sub_frames);

  TearDown();
  SetUp();

  // Consuming does not fix `this->C1 iso` against `C1 iso` (val/box splits
  // still fail), so no consume hint should be emitted.
  const char* no_hint =
    "class C1\n"
    "class Holder\n"
    "  fun box f(w: this->C1 iso): String =>\n"
    "    match w | let y: C1 iso => \"yes\" else \"no\" end\n";

  TEST_ERRORS_1(no_hint, "this capture violates capabilities");
  EXPECT_FALSE(error_frame_has(&opt, "Perhaps you meant to consume"));

  TearDown();
  SetUp();

  // Consuming fixes `this->C1 iso` against `this->C1 iso` across every split,
  // so the consume hint should be emitted.
  const char* with_hint =
    "class C1\n"
    "class Holder\n"
    "  fun box f(w: this->C1 iso): String =>\n"
    "    match w | let y: this->C1 iso => \"yes\" end\n";

  DO(test_expected_error_with_frame(with_hint, "expr",
    "this capture violates capabilities", "Perhaps you meant to consume"));
}

TEST_F(MatchTypeTest, ViewpointNullBoundDisjointAndTagTuple)
{
  // Build tag-> arrows directly because Pony syntax forbids them.
  const char* src =
    "interface E\n"
    "trait NonEmpty\n"
    "  fun m()\n"
    "class C1\n"
    "class C2\n"
    "class \\nosupertype\\ NoSup\n"
    "class \\nosupertype\\ NoSup2\n"
    "class \\nosupertype\\ NoSupBox[T]\n"
    "type AnyAlias is Any val\n"
    "type RecBase is (NoSup2 val | Any val | Array[RecBase])\n"
    "type TupAlias is (NoSup val, U32)\n"
    "type RecPat is (NoSup val | NoSupBox[RecPat] val | (NoSup val, U32))\n"
    "primitive P\n"
    "  fun f[X: C1 box, TopTp: Any val](c1: C1 box, c1v: C1 val, c2: C2 val,\n"
    "    x: X, a: Any val, ns: NoSup val, ns2: NoSup2 val,\n"
    "    tup: (NoSup val, U32), u_tup: (U32, U32), u_any: (C1 box | Any val),\n"
    "    i_top: (Any val & E val), i_non: (Any val & NonEmpty val),\n"
    "    a_alias: AnyAlias, r_base: RecBase, t_alias: TupAlias,\n"
    "    r_pat: RecPat, tup_or_ns: (NoSup val | (NoSup val, U32)),\n"
    "    top_tp: TopTp, ref_tup: (C1 ref, NoSup val)) => None\n";

  TEST_COMPILE(src);
  ast_t* params = ast_childidx(lookup_member("P", "f"), 3);
  ast_t* c1_box = ast_type(ast_childidx(params, 0));
  ast_t* c1_val = ast_type(ast_childidx(params, 1));
  ast_t* c2_val = ast_type(ast_childidx(params, 2));
  ast_t* x_tp = ast_type(ast_childidx(params, 3));
  ast_t* any_val = ast_type(ast_childidx(params, 4));
  ast_t* nosup_val = ast_type(ast_childidx(params, 5));
  ast_t* nosup2_val = ast_type(ast_childidx(params, 6));
  ast_t* nosup_tup = ast_type(ast_childidx(params, 7));
  ast_t* u32_tup = ast_type(ast_childidx(params, 8));
  ast_t* u_any = ast_type(ast_childidx(params, 9));
  ast_t* i_top = ast_type(ast_childidx(params, 10));
  ast_t* i_non = ast_type(ast_childidx(params, 11));
  ast_t* a_alias = ast_type(ast_childidx(params, 12));
  ast_t* r_base = ast_type(ast_childidx(params, 13));
  ast_t* t_alias = ast_type(ast_childidx(params, 14));
  ast_t* r_pat = ast_type(ast_childidx(params, 15));
  ast_t* tup_or_ns = ast_type(ast_childidx(params, 16));
  ast_t* top_tp = ast_type(ast_childidx(params, 17));
  ast_t* ref_tup = ast_type(ast_childidx(params, 18));

  auto make_cap_arrow = [&](token_id cap, ast_t* rhs) {
    ast_t* arrow = ast_from(rhs, TK_ARROW);
    ast_append(arrow, ast_from(rhs, cap));
    ast_append(arrow, ast_dup(rhs));
    return arrow;
  };
  auto make_tag_arrow = [&](ast_t* rhs) {
    return make_cap_arrow(TK_TAG, rhs);
  };

  ast_t* tag_c1 = make_tag_arrow(c1_box);
  ast_t* tag_x = make_tag_arrow(x_tp);
  ast_t* tag_any = make_tag_arrow(any_val);
  ast_t* tag_u_any = make_tag_arrow(u_any);
  ast_t* tag_i_top = make_tag_arrow(i_top);
  ast_t* tag_i_non = make_tag_arrow(i_non);
  ast_t* tag_a_alias = make_tag_arrow(a_alias);
  ast_t* tag_r_base = make_tag_arrow(r_base);
  ast_t* tag_top_tp = make_tag_arrow(top_tp);
  ast_t* box_any = make_cap_arrow(TK_BOX, any_val);
  ast_t* union_arrow_base = ast_from(nosup2_val, TK_UNIONTYPE);
  ast_append(union_arrow_base, ast_dup(nosup2_val));
  ast_append(union_arrow_base, ast_dup(box_any));
  ast_t* tag_arrow_base = make_tag_arrow(union_arrow_base);
  ast_t* box_nosup_tup = make_cap_arrow(TK_BOX, nosup_tup);
  ast_t* isect_non_tup = ast_from(nosup_val, TK_ISECTTYPE);
  ast_append(isect_non_tup, ast_dup(any_val));
  ast_append(isect_non_tup, ast_dup(nosup_val));

  errorframe_t rej_frame = NULL;
  EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(tag_c1, c2_val, &rej_frame, &opt));
  ASSERT_NE((errorframe_t)NULL, rej_frame);
  EXPECT_NE((const char*)NULL, strstr(rej_frame->msg, "isn't a subtype of"));
  errorframe_discard(&rej_frame);

  EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(tag_x, c2_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(tag_x, u32_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(c2_val, tag_c1, NULL, &opt));

  // Empty-interface base vs non-tuple \nosupertype\ returns REJECT.
  EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(tag_any, nosup_val, NULL, &opt));

  ast_t* union_op = ast_from(nosup_val, TK_UNIONTYPE);
  ast_append(union_op, ast_dup(tag_any));
  ast_append(union_op, ast_dup(nosup_val));
  EXPECT_EQ(MATCHTYPE_ACCEPT, is_matchtype(union_op, nosup_val, NULL, &opt));
  ast_free_unattached(union_op);

  // Empty-interface base vs tuple returns DENY_CAP in is_matchtype, even when
  // an element rejects, while is_extractable returns REJECT.
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(tag_any, nosup_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT,
    is_extractable(tag_any, nosup_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_extractable(tag_any, ref_tup, NULL, &opt));

  // Verify the stripped base and pattern are disjoint so the DENY_CAP results
  // below depend on arrow_base_may_hold_top_type and pattern_may_hold_tuple.
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(r_base, r_pat, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(top_tp, nosup_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(tag_u_any, nosup_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(tag_u_any, nosup_val, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(tag_i_top, nosup_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT, is_matchtype(tag_i_non, u32_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(tag_a_alias, t_alias, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(tag_r_base, r_pat, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(tag_any, tup_or_ns, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(tag_top_tp, nosup_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(tag_arrow_base, nosup_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(tag_any, box_nosup_tup, NULL, &opt));
  EXPECT_EQ(MATCHTYPE_REJECT,
    is_matchtype(tag_any, isect_non_tup, NULL, &opt));

  errorframe_t op_frame = NULL;
  EXPECT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(tag_c1, c1_val, &op_frame, &opt));
  ASSERT_NE((errorframe_t)NULL, op_frame);
  EXPECT_NE((const char*)NULL,
    strstr(op_frame->msg, "the match type has no upper bounds"));
  errorframe_discard(&op_frame);

  errorframe_t pat_frame = NULL;
  EXPECT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(c1_val, tag_c1, &pat_frame, &opt));
  ASSERT_NE((errorframe_t)NULL, pat_frame);
  EXPECT_NE((const char*)NULL,
    strstr(pat_frame->msg, "the pattern type has no lower bounds"));
  errorframe_discard(&pat_frame);

  ast_free_unattached(tag_c1);
  ast_free_unattached(tag_x);
  ast_free_unattached(tag_any);
  ast_free_unattached(tag_u_any);
  ast_free_unattached(tag_i_top);
  ast_free_unattached(tag_i_non);
  ast_free_unattached(tag_a_alias);
  ast_free_unattached(tag_r_base);
  ast_free_unattached(tag_top_tp);
  ast_free_unattached(box_any);
  ast_free_unattached(union_arrow_base);
  ast_free_unattached(tag_arrow_base);
  ast_free_unattached(box_nosup_tup);
  ast_free_unattached(isect_non_tup);
}


TEST_F(MatchTypeTest, CapabilityUnsafeMatchInInheritedAndGenericCode)
{
  struct Case
  {
    const char* name;
    const char* src;
    size_t err_line;
    size_t info_count;
    const char* match_type_frame;
    const char* pattern_frame;
    const char* cap_frame;
  } const cases[] = {
    {"read_constrained_interface_default",
      "class S\n"
      "  new create() => None\n"
      "interface Foo[A: Any #read]\n"
      "  fun f(x: A): String =>\n"
      "    match x\n"
      "    | let s: S val => \"val\"\n"
      "    else \"other\" end\n"
      "class C is Foo[(S ref | S val)]\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.f(S)\n",
      6, 4,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. match type: A #read",
      "pattern type: S val",
      "matching Any #read with S val^ could violate capabilities: "
      "#read isn't a subcap of val^"},
    {"read_constrained_trait_default",
      "class S\n"
      "  new create() => None\n"
      "trait Foo[A: Any #read]\n"
      "  fun f(x: A): String =>\n"
      "    match x\n"
      "    | let s: S val => \"val\"\n"
      "    else \"other\" end\n"
      "class C is Foo[(S ref | S val)]\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.f(S)\n",
      6, 4,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. match type: A #read",
      "pattern type: S val",
      "matching Any #read with S val^ could violate capabilities: "
      "#read isn't a subcap of val^"},
    {"generic_class_control",
      "class S\n"
      "  new create() => None\n"
      "class G[A: Any val]\n"
      "  new create() => None\n"
      "  fun f(x: (A | S ref)): String =>\n"
      "    match x\n"
      "    | let s: S val => \"val\"\n"
      "    else \"other\" end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[S val].f(S)\n"
      "    G[S val].f(recover val S end)\n",
      7, 5,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. "
      "match type: (A val | S ref)",
      "pattern type: S val",
      "matching S ref with S val^ could violate capabilities: "
      "ref isn't a subcap of val^"},
    {"generic_method_control",
      "class Foo\n"
      "  var v: U8 = 0\n"
      "  new create() => None\n"
      "primitive K\n"
      "  fun f[A: Any val, B: Any ref](x: (A | B)): String =>\n"
      "    match x\n"
      "    | let y: A => \"a\"\n"
      "    else \"other\" end\n"
      "actor Main\n"
      "  new create(env: Env) => K.f[Foo val, Foo ref](Foo)\n",
      7, 5,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. "
      "match type: (A val | B ref)",
      "pattern type: A val",
      "matching Any ref with Any val could violate capabilities: "
      "ref isn't a subcap of val"},
    {"trait_two_type_parameters",
      "class Foo\n"
      "  var v: U8 = 0\n"
      "  new create() => None\n"
      "trait T[A: Any val, B: Any ref]\n"
      "  fun f(x: (A | B)): String =>\n"
      "    match x\n"
      "    | let y: A => \"a\"\n"
      "    else \"other\" end\n"
      "class C is T[Foo val, Foo ref]\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.f(Foo)\n",
      7, 5,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. "
      "match type: (A val | B ref)",
      "pattern type: A val",
      "matching Any ref with Any val could violate capabilities: "
      "ref isn't a subcap of val"},
    {"interface_default_reported_once",
      "class S\n"
      "  new create() => None\n"
      "interface Foo[A: Any val]\n"
      "  fun f(x: (A | S ref)): String =>\n"
      "    match x\n"
      "    | let s: S val => \"val\"\n"
      "    else \"other\" end\n"
      "class C is Foo[S val]\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    C.f(S)\n"
      "    C.f(recover val S end)\n",
      6, 5,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. "
      "match type: (A val | S ref)",
      "pattern type: S val",
      "matching S ref with S val^ could violate capabilities: "
      "ref isn't a subcap of val^"},
    {"plain_class_control",
      "class S\n"
      "  new create() => None\n"
      "class C\n"
      "  new create() => None\n"
      "  fun f(x: (S val | S ref)): String =>\n"
      "    match x\n"
      "    | let s: S val => \"val\"\n"
      "    else \"other\" end\n"
      "actor Main\n"
      "  new create(env: Env) => C.f(S)\n",
      7, 5,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. "
      "match type: (S val | S ref)",
      "pattern type: S val",
      "matching S ref with S val^ could violate capabilities: "
      "ref isn't a subcap of val^"},
    {"read_constrained_generic_class_control",
      "class S\n"
      "  new create() => None\n"
      "class G[A: Any #read]\n"
      "  new create() => None\n"
      "  fun f(x: A): String =>\n"
      "    match x\n"
      "    | let s: S val => \"val\"\n"
      "    else \"other\" end\n"
      "actor Main\n"
      "  new create(env: Env) => G[(S ref | S val)].f(S)\n",
      7, 4,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. match type: A #read",
      "pattern type: S val",
      "matching Any #read with S val^ could violate capabilities: "
      "#read isn't a subcap of val^"},
    {"trait_default_reported_once",
      "class S\n"
      "  new create() => None\n"
      "trait Foo[A: Any val]\n"
      "  fun f(x: (A | S ref)): String =>\n"
      "    match x\n"
      "    | let s: S val => \"val\"\n"
      "    else \"other\" end\n"
      "class C is Foo[S val]\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    C.f(S)\n"
      "    C.f(recover val S end)\n",
      6, 5,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. "
      "match type: (A val | S ref)",
      "pattern type: S val",
      "matching S ref with S val^ could violate capabilities: "
      "ref isn't a subcap of val^"},
    {"type_parameter_capture_generic_primitive",
      "class Foo\n"
      "  new create() => None\n"
      "primitive G[A: Any val]\n"
      "  fun f(x: (A | Foo ref)): String =>\n"
      "    match x\n"
      "    | let y: A => \"a\"\n"
      "    else \"other\" end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[Foo val].f(Foo)\n"
      "    G[Foo val].f(recover val Foo end)\n",
      6, 5,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. match type: "
      "(A val | Foo ref)",
      "pattern type: A val",
      "matching Foo ref with Any val could violate capabilities: "
      "ref isn't a subcap of val"},
    {"type_parameter_capture_inherited_match_once",
      "class Foo\n"
      "  new create() => None\n"
      "trait T[A: Any val]\n"
      "  fun f(x: (A | Foo ref)): String =>\n"
      "    match x\n"
      "    | let y: A => \"a\"\n"
      "    else \"other\" end\n"
      "class C is T[Foo val]\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.f(Foo)\n",
      6, 5,
      "the match type allows for more than one possibility with the same type "
      "as pattern type, but different capabilities. match type: "
      "(A val | Foo ref)",
      "pattern type: A val",
      "matching Foo ref with Any val could violate capabilities: "
      "ref isn't a subcap of val"}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src,
      "this capture violates capabilities, because the match would need to "
      "differentiate by capability at runtime instead of matching on type "
      "alone");
    DO(check_error_line(0, c.err_line));
    DO(check_info_count(0, c.info_count));
    DO(check_frame_exact(0, c.match_type_frame));
    DO(check_frame_exact(0, c.pattern_frame));
    DO(check_frame_exact(0, c.cap_frame));
    DO(check_frame_exact(0,
      "the match expression with the inadequate capability is here"));
    DO(check_no_frame_contains(0, "inherited by"));
  }
}

TEST_F(MatchTypeTest, StructMatchImpossiblePatternPlainClass)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "struct S\n"
    "  new create() => None\n"
    "class C\n"
    "  new create() => None\n"
    "  fun get(): S => S\n"
    "  fun f(): String =>\n"
    "    match get()\n"
    "    | let b: B ref => \"b\"\n"
    "    else \"o\" end\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()\n";

  TEST_ERRORS_1(src, "this pattern can never match");
  DO(check_error_line(0, 10));
  DO(check_info_count(0, 3));
  DO(check_frame_exact(0, "match type: S ref"));
  DO(check_frame_exact(0, "pattern type: B ref"));
  DO(check_frame_exact(0,
    "S ref cannot match B ref^: B isn't a subtype of S"));
}

// A value of a type parameter is a value of at least one member of its
// constraint. A None or an Other val here can match only the None or the Other
// val member, which needs no ephemeral operand. See ponylang/ponyc#7936.
TEST_F(MatchTypeTest, CaptureOfTypeParamChecksEachConstraintMember)
{
  const char* const src =
    "trait T\n"
    "class Inner is T\n"
    "class Other is T\n"

    "class Holder\n"
    "  fun box view[A: (Inner iso | None)](x: (A | None)) =>\n"
    "    match consume x\n"
    "    | let y: this->A => None\n"
    "    | None => None\n"
    "    end\n"

    "primitive P\n"
    "  fun param[A: (Inner iso | None)](x: (A | None)): (A^ | None) =>\n"
    "    match consume x\n"
    "    | let y: A => consume y\n"
    "    | None => None\n"
    "    end\n"

    "  fun join[A: (Inner iso | None)](x: A, b: Bool) =>\n"
    "    match (if b then consume x else None end)\n"
    "    | let y: A => None\n"
    "    end\n"

    "  fun arrow[A: (Inner ref | Other val)](x: (Inner iso | Other val)) =>\n"
    "    match consume x\n"
    "    | let y: iso->A => None\n"
    "    end\n"

    "  fun isect[A: ((Inner ref | Other val) & T #read)]\n"
    "    (x: (Inner iso | Other val))\n"
    "  =>\n"
    "    match consume x\n"
    "    | let y: iso->A => None\n"
    "    end\n"

    "  fun chain[A: (Inner iso | None), B: A](x: (B | None)) =>\n"
    "    match consume x\n"
    "    | let y: B => None\n"
    "    | None => None\n"
    "    end\n"

    "  fun tuple[A: (Inner iso | None)](x: ((A, U8) | (None, U8))) =>\n"
    "    match consume x\n"
    "    | (let y: A, let n: U8) => None\n"
    "    end\n"

    "  fun cast[A: (Inner iso | None)](x: (A | None)): A^ ? =>\n"
    "    (consume x) as A^";

  TEST_COMPILE(src);
}

// The members of a union don't count toward the limit on combinations, also
// when it's the constraint of a type parameter in another constraint.
TEST_F(MatchTypeTest, CaptureOfTypeParamWithLargeConstraint)
{
  std::string src;
  std::string constraint;

  for(int i = 0; i < 70; i++)
  {
    std::string name = "K" + std::to_string(i);
    src += "class " + name + "\n";
    constraint += name + " iso | ";
  }

  src +=
    "primitive P\n"
    "  fun f[A: (" + constraint + "None)](x: (A | None)) =>\n"
    "    match consume x\n"
    "    | let y: A => None\n"
    "    | None => None\n"
    "    end\n"
    "  fun g[A: (" + constraint + "U8), B: (A | None)](x: (B | None)) =>\n"
    "    match consume x\n"
    "    | let y: B => None\n"
    "    | None => None\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

// The condition gives A a constraint with two unions of 21 members. 420 of the
// 441 combinations have two different classes. The other 21 are within the
// limits.
TEST_F(MatchTypeTest, CombinationsOfTwoClassesDontCountTowardLimit)
{
  struct Case
  {
    const char* cap;        // The capability of K0 in the constraint of A,
    const char* branch_cap; // and in the condition.
    const char* params;
    const char* match;
    const char* err;
  };

  static const Case cases[] =
  {
    {"#any", "#send", "x: Rest", "match consume x | let a: A => 1 else 2 end",
      NULL},
    {"#any", "#send", "x: (Rest | K0 box)",
      "match consume x | let a: A => 1 else 2 end",
      "this capture violates capabilities"},

    // The match is exhaustive.
    {"val", "val", "x: A, y: Bool",
      "match (consume x, y)\n"
      "      | (let a: Rest, _) => 1\n"
      "      | (let a: K0 val, true) => 1\n"
      "      | (let a: K0 val, false) => 1\n"
      "      end", NULL},
    {"val", "val", "x: A, y: Bool",
      "match (consume x, y)\n"
      "      | (let a: Rest, _) => 1\n"
      "      | (let a: K0 val, true) => 1\n"
      "      end", "function body isn't the result type"},
    {"val", "val", "x: A, y: Bool",
      "match (consume x, y)\n"
      "      | (let a: Rest, _) => 1\n"
      "      | (let a: K0 val, true) => 1\n"
      "      | (let a: K0 val, false) => 1\n"
      "      else 2 end", "match is exhaustive"},

    // The guard of the first case can keep `x`.
    {"#any", "iso", "x: A",
      "match consume x\n"
      "      | let a: Rest if Keep(a) => 1\n"
      "      | let a: A => 1\n"
      "      end", NULL},
    {"#any", "iso", "x: A",
      "match consume x\n"
      "      | let a: K0 box if Keep(a) => 1\n"
      "      | let a: A => 1\n"
      "      end", "this case can bind the match operand as A #send"}
  };

  std::string classes = "class K0\n";
  std::string rest;

  for(int i = 1; i <= 20; i++)
  {
    std::string name = "K" + std::to_string(i);
    classes += "class " + name + "\n";
    rest += ((i > 1) ? " | " : "") + name + " val";
  }

  for(const auto& c : cases)
  {
    std::string src = classes +
      "type Rest is (" + rest + ")\n"
      "primitive Keep\n"
      "  fun apply(a: Any tag): Bool => false\n"
      "primitive P\n"
      "  fun f[A: (Rest | K0 " + c.cap + ")](" + c.params + "): U8\n"
      "  =>\n"
      "    iftype A <: (Rest | K0 " + c.branch_cap + ") then\n"
      "      " + c.match + "\n"
      "    else\n"
      "      3\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.err == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), c.err);
    }
  }
}

// Each constraint or condition leaves at most one combination without two
// different classes.
TEST_F(MatchTypeTest, OneCombinationWithoutTwoClassesIsChecked)
{
  static const struct { const char* fun; const char* err; } cases[] =
  {
    // A is C val here.
    {"[A: (C val | D iso)](x: C val): U8 =>\n"
      "    iftype A <: (C val | E iso) then\n"
      "      match x | let a: A => 1 else 2 end\n"
      "    else 3 end", NULL},
    {"[A: ((C val | D iso) & (C val | E iso))](x: C val): U8 =>\n"
      "    match x | let a: A => 1 else 2 end", NULL},
    {"[A: (C val | D iso)](x: A): U8 =>\n"
      "    iftype A <: (C val | E iso) then\n"
      "      match consume x\n"
      "      | let a: C val if Keep(a) => 1\n"
      "      | let b: A => 2\n"
      "      end\n"
      "    else 3 end", NULL},

    // A is C ref.
    {"[A: (C ref | D iso)](x: (C val | None)): U8 =>\n"
      "    iftype A <: (C ref | E iso) then\n"
      "      match x | let a: A => 1 else 2 end\n"
      "    else 3 end", "this capture violates capabilities"},

    // No value has the type of A. The case doesn't cover it.
    {"[A: (C val & D val), B: Any val](x: A): U8 =>\n"
      "    match x | let b: B => 1 end", "function body isn't the result type"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class C\n"
      "class D\n"
      "class E\n"
      "primitive Keep\n"
      "  fun apply(a: Any tag): Bool => false\n"
      "primitive P\n"
      "  fun f") + c.fun + "\n"
      "actor Main\n"
      "  new create(env: Env) => None";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.err == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), c.err);
    }
  }
}

// One of the two unions has more members than the check compares combinations.
// The other one leaves two of them.
TEST_F(MatchTypeTest, LargeUnionWithFewPossibleCombinationsIsChecked)
{
  std::string classes;
  std::string large;

  for(int i = 0; i < 70; i++)
  {
    std::string name = "K" + std::to_string(i);
    classes += "class " + name + "\n";
    large += ((i > 0) ? " | " : "") + name + " val";
  }

  large += " | E iso";
  const std::string small = "K0 val | K1 val | D iso";

  for(int i = 0; i < 2; i++)
  {
    std::string src = classes +
      "class D\n"
      "class E\n"
      "primitive P\n"
      "  fun f[A: (" + ((i == 0) ? large : small) + ")](x: K0 val): U8 =>\n"
      "    iftype A <: (" + ((i == 0) ? small : large) + ") then\n"
      "      match x | let a: A => 1 else 2 end\n"
      "    else 3 end\n"
      "actor Main\n"
      "  new create(env: Env) => None";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// Nine classes with nine traits are more combinations than the check compares.
TEST_F(MatchTypeTest, CaptureOfTypeParamWithTooManyCombinationsMayBeUnsound)
{
  std::string src;
  std::string classes;
  std::string traits;

  for(int i = 0; i < 9; i++)
  {
    std::string n = std::to_string(i);
    std::string sep = (i > 0) ? " | " : "";
    src += "trait R" + n + "\nclass K" + n + " is R" + n + "\n";
    classes += sep + "K" + n + " iso";
    traits += sep + "R" + n + " iso";
  }

  src +=
    "primitive P\n"
    "  fun f[A: (((" + classes + ") & (" + traits + ")) | None)]\n"
    "    (x: (A | None))\n"
    "  =>\n"
    "    match consume x\n"
    "    | let y: A => None\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "this capture may be unsound");
}

// For the whole types, the check of whether they can share a value stops before
// it decides. The only member that can need an ephemeral operand is Inner iso,
// which shares no value with a GrowBare.
TEST_F(MatchTypeTest, CaptureOfTypeParamUndecidedAsWholeChecksEachMember)
{
  const char* const src =
    "class Inner\n"
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "primitive P\n"
    "  fun f[A: (Inner iso | LoopI val)](x: (A | GrowBare[P1] val)) =>\n"
    "    match consume x\n"
    "    | let y: A => None\n"
    "    end";

  TEST_COMPILE(src);
}

// B can be Any iso when A is, and then a None val would be captured as an Any
// iso. The member that isn't safe is the first or the second one of the
// constraint.
TEST_F(MatchTypeTest, CaptureOfTypeParamWithUnsafeConstraintMemberRejected)
{
  const char* const methods[] =
  {
    "[A, B: (A | Inner iso)](x: (A | None)) =>\n"
    "    match consume x\n"
    "    | let y: B => None\n"
    "    end",

    "[A, B: (Inner iso | A)](x: (A | None)) =>\n"
    "    match consume x\n"
    "    | let y: B => None\n"
    "    end",

    "[A, B: (Inner iso | A)](x: ((A, U8) | (None, U8))) =>\n"
    "    match consume x\n"
    "    | (let y: B, let n: U8) => None\n"
    "    end",

    "[A, B: (Inner iso | A)](x: (A | None)): B^ ? =>\n"
    "    (consume x) as B^"
  };

  for(auto method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    std::string src = std::string("class Inner\nprimitive P\n  fun f") + method;
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "this capture violates capabilities",
      "matching None val^ with any iso^ could violate capabilities"));
  }
}

// The type argument for B can give the captured value a capability that the
// operand doesn't have, such as a ref for a val. The Inner iso member can't
// match, and no other member needs an ephemeral operand.
TEST_F(MatchTypeTest, CaptureOfTypeParamThatChangesCapabilityRejected)
{
  const char* const methods[] =
  {
    "[A: (Other val | Other ref), B: (A | Inner iso)](x: (A | None)) =>\n"
    "    match consume x\n"
    "    | let y: B => None\n"
    "    end",

    "[A: Some #read, B: (Inner iso | A)](x: A) =>\n"
    "    match consume x\n"
    "    | let y: B => None\n"
    "    end",

    "[A: (Other val | Other ref), B: (A | Inner trn)](x: iso->A) =>\n"
    "    match consume x\n"
    "    | let y: B => None\n"
    "    end",

    "[A: (Other val | Other ref), B: (A | Inner iso), C: B](x: A) =>\n"
    "    match consume x\n"
    "    | let y: C => None\n"
    "    end",

    "[A: (Other val | Other ref), B: (A | Inner iso)](x: (A, U8)) =>\n"
    "    match consume x\n"
    "    | (let y: B, let n: U8) => None\n"
    "    end",

    "[A: (Other val | Other ref), B: (A | Inner iso)](x: Other val) =>\n"
    "    match consume x\n"
    "    | let y: B => None\n"
    "    end",

    "[B: (#read | Inner iso)](x: Other val) =>\n"
    "    match x\n"
    "    | let y: B => None\n"
    "    end",

    "[B: (Inner iso | #share)](x: (Other box | None)) =>\n"
    "    match x\n"
    "    | let y: B => None\n"
    "    end",

    "[A: #alias, B: (Inner iso | A)](x: Other tag) =>\n"
    "    match x\n"
    "    | let y: B => None\n"
    "    end",

    "[A: (Other val | Other ref), B: (A | Inner iso)](x: (A | None)): B^ ? =>\n"
    "    (consume x) as B^"
  };

  for(auto method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    std::string src = std::string("trait Some\nclass Inner\nclass Other\n"
      "primitive P\n  fun f") + method;
    TEST_ERRORS_1(src.c_str(), "this capture ");
  }
}

// Methods of a primitive. C is an I, E is a J, Both is both, and D is neither.
static std::string match_on_isect_program(const char* method)
{
  return std::string("interface I\n"
    "  fun i(): U8\n"
    "class C is I\n"
    "  fun i(): U8 => 0\n"
    "class D\n"
    "interface J\n"
    "  fun j(): U8\n"
    "class E is J\n"
    "  fun j(): U8 => 0\n"
    "class Both is (I & J)\n"
    "  fun i(): U8 => 0\n"
    "  fun j(): U8 => 0\n"
    "type DOrI is (D val | ((C iso | I val | I tag) &\n"
    "  (C iso | I val | I box)))\n"
    "primitive P\n"
    "  fun f") + method;
}

TEST_F(MatchTypeTest, CaptureOfTypeParamInSeveralUnionsChecksWhatTheyShare)
{
  // The type argument can be a C iso, and an Any trn can hold a C.
  const char* methods[] =
  {
    "[A: ((C #any | Any #share) & (C #any | Any box))](x: Any trn) =>\n"
    "    match consume x | let y: A => None else None end",

    "[A: ((C #any | Any #share) & (C #any | Any box))](x: Any trn): A^ ? =>\n"
    "    (consume x) as A^",

    "[A: (C #any | Any #share)](x: Any trn) =>\n"
    "    iftype A <: (C #any | Any box) then\n"
    "      match consume x | let y: A => None else None end\n"
    "    end",

    "[A: ((C #any | Any #share) & (C #any | Any box)), B: A](x: Any trn) =>\n"
    "    match consume x | let y: B => None else None end",

    "[A: (D val | ((C #any | Any #share) & (C #any | Any box)))]\n"
    "    (x: Any trn)\n"
    "  =>\n"
    "    match consume x | let y: A => None else None end",

    "[A: ((C #any | Any #share) & (C #any | Any box))](x: Any trn) =>\n"
    "    match consume x | let y: ref->A => None else None end",

    "[A: ((C #any | I #share) & (C #any | I box))](x: I trn) =>\n"
    "    match consume x | let y: iso->A => None else None end",

    // The type argument can be a C iso, and the None doesn't cover that.
    "[A: ((C #any | I #share) & (C #any | I box))](x: I trn) =>\n"
    "    match consume x | let y: (A | None) => None else None end",

    "[A: (D val | ((C #any | I #share) & (C #any | I box)))](x: I trn) =>\n"
    "    match consume x | let y: (A | None) => None else None end",

    "[A: (D val | ((C #any | I #share) & (C #any | I box))), B: A]\n"
    "    (x: I trn)\n"
    "  =>\n"
    "    match consume x | let y: (B | None) => None else None end",

    "[A: (D val | ((C #any | I #share) & (C #any | I box)))](x: I trn) =>\n"
    "    match consume x | let y: (ref->A | None) => None else None end",

    "[A: (D val | ((C #any | I #share) & (C #any | I box)))]\n"
    "    (x: (I trn, U8))\n"
    "  =>\n"
    "    match consume x\n"
    "    | (let y: (A | None), let z: U8) => None\n"
    "    else\n"
    "      None\n"
    "    end",

    // A can be a C iso, inside the union of the alias.
    "[A: (E val | DOrI)](x: I trn) =>\n"
    "    match consume x | let y: ref->A => None else None end",

    "[A: (E val | DOrI)](x: I trn) =>\n"
    "    match consume x | let y: (ref->A | None) => None else None end",

    // B can be a C ref and A a C val. The union in the other member of A's
    // constraint doesn't change that.
    "[B: C #read, A: (C #read | (D val & (Any val | I val)))]\n"
    "    (x: ref->B)\n"
    "  =>\n"
    "    match x | let y: ref->A => None else None end",

    "[B: C #read, A: (C #read | (D val & (Any val | I val)))]\n"
    "    (x: ref->B)\n"
    "  =>\n"
    "    match x | let y: (ref->A | None) => None else None end",

    "[B: C #any, A: (C #any | (D val & (Any val | I val)))]\n"
    "    (x: (box->B | None))\n"
    "  =>\n"
    "    match consume x | let y: box->A => None else None end",

    // X can be a (C ref | C val) and A a C val.
    "[X: I #read, A: (X & (Any #read | X))](x: (X | None)) =>\n"
    "    match consume x | let y: A => None else None end",

    // X can be a D tag and A a D val.
    "[X: D #send, A: ((X | D val) & (X | Any val))](x: X) =>\n"
    "    match consume x | let y: box->A => None else None end",

    // An X can be a C tag, and A can be an Any box. The lower bound of box->A
    // has a tag and a val, which share nothing.
    "[X: (C #any | E #share), A: ((I iso | Any box) & Any #any)](x: X) =>\n"
    "    match consume x | let y: box->A => None else None end",

    // X can be a (C ref | C val), and then A can be a C ref.
    "[X: I #read, A: (X & (X | Any #share))](x: X) =>\n"
    "    match consume x | let y: A => None else None end",

    // Y is an X!, so it can be a tag when X is an iso.
    "[X: D #any, Y: X!, A: (Y & (Any tag | Any val))](x: X) =>\n"
    "    match consume x | let y: A => None else None end",

    // Y and Z name each other, and neither is an X.
    "[X: D #any, W: Y, Y: Z, Z: Y, A: (W & (Any ref | Any val))](x: X) =>\n"
    "    match consume x | let y: A => None else None end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERRORS_1(match_on_isect_program(method).c_str(),
      "this capture violates capabilities");
  }
}

TEST_F(MatchTypeTest, CaptureOfTypeParamInSeveralUnionsIgnoresWhatOnlyOneHas)
{
  const char* methods[] =
  {
    // C can't be an iso, because the second union has no C iso.
    "[A: ((C #any | Any #share) & (C #share | Any box))](x: Any trn) =>\n"
    "    match consume x | let y: A => None else None end",

    "[A: (C #any & (C trn | Any #share))](x: I trn) =>\n"
    "    match consume x | let y: A => None else None end",

    // A D ref isn't a C, and the unions share no other ref.
    "[A: ((C #share | D ref) & (C #any | D val))](x: I trn) =>\n"
    "    match consume x | let y: A => None else None end",

    // The C can't be a J and the E can't be an I, so only a D val matches.
    "[X: (C trn | E trn | D val), A: ((I #any | D val) & (J #any | D val))]\n"
    "    (x: X)\n"
    "  =>\n"
    "    match consume x | let y: A => None else None end",

    // A C ref isn't a D ref, so A is a C val.
    "[B: C #any, A: ((B | I val) & (C val | D ref))](x: I val) =>\n"
    "    match x | let y: A => None else None end",

    // If B is an iso, it's a D. That isn't an I.
    "[B: (C val | D iso), A: (B & (C #any | D #any))](x: I trn) =>\n"
    "    match consume x | let y: A => None else None end",

    // A can be a C ref, a C val or a C box, and the C box covers each.
    "[A: ((C #read | I val) & (C #read | I box))](x: (C ref | I val)) =>\n"
    "    match x | let y: (A | C box) => None end",

    // A value that is an I and a J can be a box->A.
    "[A: (I #any & (J iso | C #any))](x: (I ref & J ref)) =>\n"
    "    match consume x | let y: box->A => None else None end",

    // Both sides have the same type parameter.
    "[A: ((C #any | I #share) & (C #any | I box))](x: (box->A | None)) =>\n"
    "    match consume x | let y: box->A => None else None end",

    "[A: ((C #any | I #share) & (C #any | I box))](x: (box->A | None)) =>\n"
    "    match consume x | let y: (box->A | D box) => None else None end",

    "[A: ((C #read | I val) & (C #read | I box)), B: A]\n"
    "    (x: (box->B | None))\n"
    "  =>\n"
    "    match consume x | let y: box->A => None else None end",

    // B is written as #any, but it can only be a trn or a box.
    "[B: (C #any & (I trn | I box)), A: ((C #any | D val) & (C val | B))]\n"
    "    (x: I trn)\n"
    "  =>\n"
    "    match consume x | let y: A => None else None end",

    // A is an X, so both have the same capability.
    "[X: D #any, A: (X & (Any ref | Any val))](x: X) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #share, A: (X & (Any ref | Any val))](x: X) =>\n"
    "    match consume x | let y: box->A => None else None end",

    "[X: D #share, A: (X & (Any ref | Any val))](x: (X | None)) =>\n"
    "    match consume x | let y: (box->A | None) => None end",

    // The same if A is a Y, and Y an X.
    "[X: D #any, Y: X, A: (Y & (Any ref | Any val | Any trn))](x: X) =>\n"
    "    match consume x | let y: box->A => None else None end",

    "[X: D #any, Z: X, Y: Z, A: (Y & (Any ref | Any val))](x: X) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #read, A: (X & (Any #read | X))](x: (X | None)) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #any, A: (X & (Any #any | I val))](x: (box->X | None)) =>\n"
    "    match consume x | let y: box->A => None else None end",

    "[X: D #any, A: (X & (Any #any | I val))](x: (this->X | None)) =>\n"
    "    match consume x | let y: this->A => None else None end",

    // In a primitive, `this` is a val, so this->A is one too.
    "[A: ((C #any | I #share) & (C #any | I box))](x: I trn) =>\n"
    "    match consume x | let y: this->A => None else None end",

    // The match with B is needed both inside an intersection pattern and
    // outside one.
    "[X: ((I val | C ref) & Both #any), B: I val,\n"
    "    A: ((D tag | Any val) & B)]\n"
    "    (x: X)\n"
    "  =>\n"
    "    match consume x | let y: A => None else None end",

    // Nothing is an iso and also a #read, so A is only a tag.
    "[A: ((Any box | C #share) & ((Any iso & I #read) | Any tag))]\n"
    "    (x: Any ref)\n"
    "  =>\n"
    "    match consume x | let y: A! => None else None end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(match_on_isect_program(method).c_str());
  }
}

TEST_F(MatchTypeTest, CaptureOfTypeParamWithAnotherInItsConstraintRejected)
{
  const char* methods[] =
  {
    // X can be a (C ref | C val), and then A can be only the C ref.
    "[X: I #read, A: (X | None)](x: X) =>\n"
    "    match x | let y: A => None else None end",

    "[X: I #read, A: (X & (X | Any #share))](x: X!) =>\n"
    "    match x | let y: A => None else None end",

    "[X: I #any, A: (X & X)](x: X) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: I #any, Y: (X | I val), A: (X & Y)](x: X) =>\n"
    "    match consume x | let y: A => None else None end",

    // X can be a (C trn | C tag) and A a C trn. An A! is a C box then.
    "[X: I #any, A: (I iso | X)](x: X) =>\n"
    "    match consume x | let y: A! => None else None end",

    "[X: I #any, Y: (I iso | X), A: Y](x: X) =>\n"
    "    match consume x | let y: A! => None else None end",

    // X and Z are each one type, but one can be a D ref and the other a D val.
    "[X: D #any, Z: D #any, Y: (X | Z), A: Y](x: Y) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #any, Z: D #any, Y: (X | Z), A: (Y & (X | Z))](x: Y) =>\n"
    "    match consume x | let y: A => None else None end",

    // X can be a D ref, and Y has a D val too.
    "[X: D #any, Y: (X | D val), A: (Y & (X | C val))](x: Y) =>\n"
    "    match consume x | let y: A => None else None end",

    // The same with other patterns, and with the constraint in a condition.
    "[X: I #read, A: (X | None)](x: X): A^ ? =>\n"
    "    x as A^",

    "[X: I #read, A: (X | None)](x: X) =>\n"
    "    match x | let y: (A | U8) => None else None end",

    "[X: I #any, A: (X | None)](x: X) =>\n"
    "    match consume x | let y: box->A => None else None end",

    "[X: I #read, A: Any #read](x: X) =>\n"
    "    iftype A <: (X | None) then\n"
    "      match x | let y: A => None else None end\n"
    "    end",

    // B can be a D iso, and an Any trn can hold a D.
    "[B: (D #any | Any trn), A: ((D #any | C ref) & B)](x: Any trn) =>\n"
    "    match consume x | let y: A => None else None end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERRORS_1(match_on_isect_program(method).c_str(),
      "this capture violates capabilities");
  }
}

TEST_F(MatchTypeTest, CaptureOfTypeParamWithAnotherInItsConstraintCompiles)
{
  const char* methods[] =
  {
    // An A that is a D is an X, and so is each D in a Y.
    "[X: D #any, Y: (X | C val), A: Y](x: Y) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #any, Y: (X | C val), A: Y](x: (Y | None)) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #any, Y: (X | C val), A: (Y & (X | C val))](x: Y) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #any, Y: (X | C val), A: Y](x: (Y, U8)) =>\n"
    "    match consume x | (let y: A, let z: U8) => None else None end",

    "[X: D #any, Y: (X | C val), Z: Y, A: Y](x: Z) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #any, Y: (X | C val), Z: (Y | None), A: Z](x: Z) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #any, Y: (X | C val), A: (Y & D #any)](x: Y) =>\n"
    "    match consume x | let y: A => None else None end",

    "[X: D #any, Y: (X | C val), A: Y](x: Y): A^ ? =>\n"
    "    (consume x) as A^",

    "[X: D #any, Y: (X | C val), A: Y](x: Y) =>\n"
    "    match consume x | let y: box->A => None else None end",

    "[X: D #any, Y: (X | C val), A: Y](x: box->Y) =>\n"
    "    match consume x | let y: box->A => None else None end",

    "[X: D #any, Y: (X | C val), A: (Y & (X | C val))](x: Y) =>\n"
    "    match consume x | let y: box->A => None else None end",

    "[X: D #any, Y: (X | C val), A: (D #any | C val)](x: Y) =>\n"
    "    iftype A <: Y then\n"
    "      match consume x | let y: A => None else None end\n"
    "    end",

    // X and Y have the same capability, whichever of them A is.
    "[X: C #read, Y: X, A: (Any #any & (X | Y))](x: Y) =>\n"
    "    match x | let y: box->A => None else None end",

    // A can only be a C box or a Both box, and each X fits that.
    "[X: (I trn | I box), Y: (X & (C box | Both box)), A: (Y & X)](x: X) =>\n"
    "    match consume x | let y: A => None else None end",

    // A can be a C ref, a C val or a C box, and the C box covers each.
    "[W: (C #read | D val), A: ((I #read | D val) & W)](x: I val) =>\n"
    "    match x | let y: (A | C box) => None else None end",

    // B rules out each C but a C trn, and an A! is a C box then.
    "[B: (D #any | Any trn), A: ((C #any | C ref) & B)](x: I ref) =>\n"
    "    match x | let y: A! => None else None end",

    // The same if the constraint of B comes from another type parameter.
    "[W: (D #any | Any trn), B: W, A: ((C #any | C ref) & B)]\n"
    "    (x: I ref)\n"
    "  =>\n"
    "    match x | let y: A! => None else None end",

    // Each value of an X has the same capability here.
    "[X: I val, A: (X | None)](x: X) =>\n"
    "    match x | let y: A => None else None end",

    "[X: D #any, A: (X | None)](x: X) =>\n"
    "    match consume x | let y: A => None else None end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(match_on_isect_program(method).c_str());
  }
}

TEST_F(MatchTypeTest, FieldOfTypeParamInSeveralUnionsCanBeRead)
{
  TEST_COMPILE(
    "class C\n"
    "class D\n"
    "class Holder[A: (Any #any & (C #any | D #any))]\n"
    "  let _v: (A | None)\n"
    "  new create(v: (A | None)) => _v = consume v\n"
    "  fun get(): this->A ? => _v as this->A\n");
}

TEST_F(MatchTypeTest, CaptureOfThisViewpointOfTypeParamInSeveralUnionsRejected)
{
  // The receiver can be a ref, and then this->A can be an iso.
  TEST_ERRORS_1(
    "interface I\n"
    "  fun i(): U8\n"
    "class C is I\n"
    "  fun i(): U8 => 0\n"
    "class Holder[A: ((C #any | I #share) & (C #any | I box))]\n"
    "  fun f(x: I trn) =>\n"
    "    match consume x | let y: this->A => None else None end\n",
    "this capture violates capabilities");
}

static bool has_note(errormsg_t* error, const char* note)
{
  for(errormsg_t* e = error->frame; e != NULL; e = e->frame)
  {
    if(strstr(e->msg, note) != NULL)
      return true;
  }

  return false;
}

TEST_F(MatchTypeTest, CaptureOfTypeParamInSeveralUnionsThatNothingFitsRejected)
{
  // A is always a D, but each union alone has a C.
  TEST_ERRORS_1(match_on_isect_program(
    "[A: ((D #any | C iso) & (D #any | C val))](x: I trn) =>\n"
    "    match consume x | let y: A => None else None end").c_str(),
    "this pattern can never match");
  errormsg_t* error = errors_get_first(opt.check.errors);
  ASSERT_TRUE(has_note(error, "cannot match any type that fits"));
  ASSERT_FALSE(has_note(error, "could violate capabilities"));
}

// Interfaces N0, N1 and so on, such as "N0 val | N1 val".
static std::string numbered(int from, int to, const char* suffix,
  const char* separator)
{
  std::string s;

  for(int i = from; i < to; i++)
    s += std::string((i > from) ? separator : "") + "N" + std::to_string(i) +
      suffix;

  return s;
}

static std::string many_choices_program(const char* cap, const char* method)
{
  std::string src;

  // N0 to N31, in four unions of eight.
  for(int i = 0; i < 32; i++)
    src += "interface N" + std::to_string(i) + "\n  fun m" +
      std::to_string(i) + "()\n";

  src += "class C\nprimitive P\n  fun f[A: (";

  for(int i = 0; i < 32; i += 8)
    src += std::string((i > 0) ? " & " : "") + "(" +
      numbered(i, i + 8, cap, " | ") + ")";

  return src + ")]" + method;
}

TEST_F(MatchTypeTest, CaptureOfTypeParamInManyUnionsThatAcceptAllCompiles)
{
  // Trying the combinations would reach the limit, but no interface alone is
  // denied.
  TEST_COMPILE(many_choices_program(" val",
    "(x: Any val) => match x | let y: A => None else None end\n").c_str());
}

TEST_F(MatchTypeTest, CaptureOfTypeParamInTooManyUnionsSaysSo)
{
  // Each possible choice is a val, because a C has none of the methods. But
  // each interface alone can be an iso, so the choices have to be tried.
  std::string src = many_choices_program(" #any",
    "(x: Any val) => match x | let y: A => None else None end\n");
  size_t end = src.find(")]");
  ASSERT_NE(std::string::npos, end);
  src.insert(end, " & (C iso | Any val)");

  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
  ASSERT_TRUE(has_note(errors_get_first(opt.check.errors),
    "too many combinations"));
}

TEST_F(MatchTypeTest, CaptureOfTypeParamInNestedConstraintsCompiles)
{
  // Each constraint names the type parameter before it, and each has unions. An
  // interface alone can be a ref, so the combinations have to be tried. The
  // match with each type parameter and with each viewpoint is kept. Without
  // that, the count grows exponentially.
  std::string src = "interface N0\n  fun m0()\ninterface N1\n  fun m1()\n"
    "interface N2\n  fun m2()\nclass C\nprimitive P\n  fun f[";

  for(int i = 0; i < 12; i++)
  {
    src += (i > 0) ? ", A" : "A";
    src += std::to_string(i) + ": (";

    if(i > 0)
      src += "A" + std::to_string(i - 1) + " & ";

    src += "(" + numbered(0, 3, " #any", " | ") +
      ") & (C ref | Any val))";
  }

  src += "](x: N0 val) => match x | let y: ";

  for(const char* pattern : {"A11", "(A11 | None)", "box->A11",
    "(box->A11 | None)"})
  {
    SCOPED_TRACE(pattern);
    TearDown();
    SetUp();
    size_t before = matchtype_union_match_count();
    TEST_COMPILE((src + pattern + " => None else None end\n").c_str());
    ASSERT_LE(matchtype_union_match_count() - before, (size_t)2000);
  }
}

TEST_F(MatchTypeTest, CaptureOfTypeParamThatSharesTheLimitOfAnother)
{
  // B and F each need more than half of the limit, so a match that needs both
  // reaches it. The match with the union (B | F | C val) is tried on its own
  // and also inside the match with A. The two results differ.
  std::string src;

  for(int i = 0; i < 56; i++)
    src += "interface N" + std::to_string(i) + "\n  fun m" +
      std::to_string(i) + "()\n";

  src += "class C\ninterface J\n  fun j()\nclass E is J\n  fun j() => None\n"
    "primitive P\n  fun f[";

  for(int i = 0; i < 56; i += 28)
    src += std::string((i > 0) ? "F" : "B") + ": ((C iso | Any val) & (" +
      numbered(i, i + 8, " #any", " | ") + ") & (" +
      numbered(i + 8, i + 16, " #any", " | ") + ") & (" +
      numbered(i + 16, i + 24, " #any", " | ") + ") & (" +
      numbered(i + 24, i + 28, " #any", " | ") + ")), ";

  src += "G: ((B | F | C val) & (E iso | Any val)), "
    "A: ((B | F | C val) & G & (E iso | Any val))](x: Any val) =>\n"
    "    match x | let y: (A | None) => None else None end\n";
  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
  ASSERT_TRUE(has_note(errors_get_first(opt.check.errors),
    "stopped before it decided"));
}

// The garbage collector's trace depends on these errors: it treats the objects
// as immutable, because a program can't take one out as mutable. See
// trace_tuple_may_be_mutable.
TEST_F(MatchTypeTest, MutableCaptureOfValTupleBesideUniqueInterfaceRejected)
{
  const char* patterns[] = {"let y: Any iso", "let y: Any trn",
    "let y: Any ref", "(let y: Any iso, _)", "(let y: Foo iso, _)",
    "(let y: Foo trn, _)", "(let y: Foo ref, _)", "(_, let y: Any ref)"};

  for(const char* cap : {"iso", "trn"})
  {
    for(const char* pattern : patterns)
    {
      SCOPED_TRACE(std::string(cap) + " " + pattern);
      TearDown();
      SetUp();
      std::string src = std::string(
        "class Foo\n"
        "primitive P\n"
        "  fun f(x: (Any ") + cap + " | (Any val, Any val))) =>\n"
        "    match consume x\n"
        "    | " + pattern + " => None\n"
        "    end";
      TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
    }

    // The same tuple as something that can't be written.
    TearDown();
    SetUp();
    std::string src = std::string(
      "class Foo\n"
      "primitive P\n"
      "  fun f(x: (Any ") + cap + " | (Any val, Any val))) =>\n"
      "    match consume x\n"
      "    | (let y: Foo box, _) => None\n"
      "    end";
    TEST_COMPILE(src.c_str());
  }
}

static ast_t* make_compound(token_id id, std::initializer_list<ast_t*> members)
{
  ast_t* t = ast_from(*members.begin(), id);
  for(ast_t* m : members)
    ast_append(t, ast_dup(m));
  return t;
}

static bool type_contains_tuple_member(ast_t* type)
{
  if(ast_id(type) == TK_TUPLETYPE)
    return true;

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    {
      if(type_contains_tuple_member(c))
        return true;
    }
  }

  return false;
}

static bool type_contains_top_type(ast_t* type, pass_opt_t* opt)
{
  if(is_top_type(type, true, opt))
    return true;

  if((ast_id(type) == TK_UNIONTYPE) || (ast_id(type) == TK_ISECTTYPE))
  {
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    {
      if(type_contains_top_type(c, opt))
        return true;
    }
  }

  return false;
}

static bool non_tuple_member_accepts(ast_t* operand, ast_t* pattern,
  bool consumed_pattern, pass_opt_t* opt)
{
  if(ast_id(operand) == TK_TUPLETYPE)
    return false;

  if(ast_id(operand) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(operand); c != NULL; c = ast_sibling(c))
    {
      if(non_tuple_member_accepts(c, pattern, consumed_pattern, opt))
        return true;
    }

    return false;
  }

  matchtype_t r = consumed_pattern ?
    is_matchtype_with_consumed_pattern(operand, pattern, NULL, opt) :
    is_matchtype(operand, pattern, NULL, opt);
  return r == MATCHTYPE_ACCEPT;
}

static bool non_top_pattern_member_accepts(ast_t* operand, ast_t* pattern,
  bool consumed_pattern, pass_opt_t* opt)
{
  if(is_top_type(pattern, true, opt))
    return false;

  if(ast_id(pattern) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(pattern); c != NULL; c = ast_sibling(c))
    {
      if(non_top_pattern_member_accepts(operand, c, consumed_pattern, opt))
        return true;
    }

    return false;
  }

  matchtype_t r = consumed_pattern ?
    is_matchtype_with_consumed_pattern(operand, pattern, NULL, opt) :
    is_matchtype(operand, pattern, NULL, opt);
  return r == MATCHTYPE_ACCEPT;
}

// Per rule 3 of is_extractable() in matchtype.h, matching a tuple against a
// nominal pattern returns MATCHTYPE_REJECT, so is_extractable() rejects a
// match that succeeds only because a tuple member matches a top type (such as
// Any).
static bool is_tuple_only_top_exception(ast_t* operand, ast_t* pattern,
  bool consumed_pattern, pass_opt_t* opt)
{
  return type_contains_tuple_member(operand) &&
    type_contains_top_type(pattern, opt) &&
    !non_tuple_member_accepts(operand, pattern, consumed_pattern, opt) &&
    !non_top_pattern_member_accepts(operand, pattern, consumed_pattern, opt);
}

static ast_t* find_first_ast_id(ast_t* ast, token_id id)
{
  if(ast == NULL)
    return NULL;

  if(ast_id(ast) == id)
    return ast;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    ast_t* found = find_first_ast_id(child, id);
    if(found != NULL)
      return found;
  }

  return NULL;
}

static void assert_extractable_accepts(ast_t* operand, ast_t* pattern,
  const char* label, pass_opt_t* opt)
{
  match_indet_t indet = {false, NULL, NULL};
  matchtype_t ext = is_extractable(operand, pattern, &indet, opt);
  bool was_indet = indet.set;
  match_indet_clear(&indet);

  ASSERT_EQ(MATCHTYPE_ACCEPT, ext)
    << label << " accepted but is_extractable returned " << ext
    << " for operand=" << ast_print_type(operand, opt->strtab)
    << " pattern=" << ast_print_type(pattern, opt->strtab);
  ASSERT_FALSE(was_indet)
    << "is_extractable stopped indeterminate for operand="
    << ast_print_type(operand, opt->strtab)
    << " pattern=" << ast_print_type(pattern, opt->strtab);
}

// Verify that is_extractable() accepts every match accepted by is_matchtype()
// and is_matchtype_with_consumed_pattern(), without stopping indeterminate
// (ponylang/ponyc#7996).
TEST_F(MatchTypeTest, ExtractableAcceptsEveryAcceptedMatch)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"
    "trait T2\n"
    "  fun g()\n"
    "interface I1\n"
    "  fun f()\n"
    "class C1 is T1\n"
    "  fun f() => None\n"
    "class C2 is T2\n"
    "  fun g() => None\n"
    "class C12 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"
    "class C3\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive Base\n"
    "  fun defs(\n"
    "    c1_iso: C1 iso, c1_trn: C1 trn, c1_ref: C1 ref,\n"
    "    c1_val: C1 val, c1_box: C1 box, c1_tag: C1 tag,\n"
    "    c2_iso: C2 iso, c2_trn: C2 trn, c2_ref: C2 ref,\n"
    "    c2_val: C2 val, c2_box: C2 box, c2_tag: C2 tag,\n"
    "    c12_iso: C12 iso, c12_trn: C12 trn, c12_ref: C12 ref,\n"
    "    c12_val: C12 val, c12_box: C12 box, c12_tag: C12 tag,\n"
    "    c3_iso: C3 iso, c3_trn: C3 trn, c3_ref: C3 ref,\n"
    "    c3_val: C3 val, c3_box: C3 box, c3_tag: C3 tag,\n"
    "    t1_iso: T1 iso, t1_trn: T1 trn, t1_ref: T1 ref,\n"
    "    t1_val: T1 val, t1_box: T1 box, t1_tag: T1 tag,\n"
    "    t2_iso: T2 iso, t2_trn: T2 trn, t2_ref: T2 ref,\n"
    "    t2_val: T2 val, t2_box: T2 box, t2_tag: T2 tag,\n"
    "    i1_iso: I1 iso, i1_trn: I1 trn, i1_ref: I1 ref,\n"
    "    i1_val: I1 val, i1_box: I1 box, i1_tag: I1 tag,\n"
    "    any_iso: Any iso, any_trn: Any trn, any_ref: Any ref,\n"
    "    any_val: Any val, any_box: Any box, any_tag: Any tag,\n"
    "    ns_iso: NoSup iso, ns_trn: NoSup trn, ns_ref: NoSup ref,\n"
    "    ns_val: NoSup val, ns_box: NoSup box, ns_tag: NoSup tag)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  static const char* const caps[] = {"iso", "trn", "ref", "val", "box", "tag"};
  static const char* const noms[] = {
    "c1", "c2", "c12", "c3", "t1", "t2", "i1", "any", "ns"
  };

  auto base = [&](const char* nom, const char* cap) -> ast_t* {
    std::string name = std::string(nom) + "_" + cap;
    return type_of(name.c_str());
  };

  struct AstOwner
  {
    std::vector<ast_t*> nodes;
    ast_t* add(ast_t* t)
    {
      nodes.push_back(t);
      return t;
    }
    ~AstOwner()
    {
      for(ast_t* t : nodes)
        ast_free_unattached(t);
    }
  };

  AstOwner owned;
  std::vector<ast_t*> operands;
  std::vector<ast_t*> patterns;

  for(const char* nom : noms)
    for(const char* cap : caps)
      operands.push_back(base(nom, cap));

  static const char* const union_pairs[][2] = {
    {"c1", "c2"}, {"c1", "c12"}, {"c1", "t1"}, {"c1", "i1"},
    {"t1", "t2"}, {"t1", "i1"}, {"t1", "any"}, {"c3", "any"},
    {"c1", "ns"}
  };

  for(const auto& pair : union_pairs)
  {
    for(size_t i = 0; i < 6; i++)
    {
      for(size_t j = i; j < 6; j++)
      {
        operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
          {base(pair[0], caps[i]), base(pair[1], caps[j])})));
        if(i != j)
        {
          operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
            {base(pair[0], caps[j]), base(pair[1], caps[i])})));
        }
      }
    }
  }

  static const char* const cap_triples[][3] = {
    {"iso", "trn", "box"}, {"iso", "ref", "val"}, {"iso", "val", "tag"},
    {"trn", "ref", "box"}, {"ref", "val", "box"}, {"val", "box", "tag"},
    {"iso", "box", "tag"}, {"trn", "val", "tag"}
  };

  for(const auto& ct : cap_triples)
  {
    operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
      {base("c1", ct[0]), base("c2", ct[1]), base("t1", ct[2])})));
    operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
      {base("t1", ct[0]), base("t2", ct[1]), base("c12", ct[2])})));
    operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
      {base("c1", ct[0]), base("i1", ct[1]), base("any", ct[2])})));
  }

  for(const char* cap : caps)
  {
    ast_t* t1_t2 = owned.add(make_compound(TK_ISECTTYPE,
      {base("t1", cap), base("t2", cap)}));
    ast_t* t1_i1 = owned.add(make_compound(TK_ISECTTYPE,
      {base("t1", cap), base("i1", cap)}));
    ast_t* t2_any = owned.add(make_compound(TK_ISECTTYPE,
      {base("t2", cap), base("any", cap)}));
    operands.push_back(t1_t2);
    operands.push_back(t1_i1);
    operands.push_back(t2_any);

    for(const char* ocap : caps)
    {
      operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
        {t1_t2, base("c1", ocap)})));
      operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
        {t1_t2, base("c3", ocap)})));
      operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
        {t1_i1, base("c2", ocap)})));
    }
  }

  for(const char* cap1 : caps)
  {
    for(const char* cap2 : caps)
    {
      ast_t* tup = owned.add(make_compound(TK_TUPLETYPE,
        {base("c1", cap1), base("c2", cap2)}));
      operands.push_back(tup);

      if(strcmp(cap1, cap2) == 0)
      {
        operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
          {tup, base("c1", cap1)})));
        operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
          {tup, base("any", cap1)})));
        operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
          {tup, base("ns", cap1)})));
      }
    }

    ast_t* u_elem = owned.add(make_compound(TK_UNIONTYPE,
      {base("c1", cap1), base("c2", "val")}));
    operands.push_back(owned.add(make_compound(TK_TUPLETYPE,
      {u_elem, base("c3", cap1)})));
  }

  // Mixed-cap (tuple | nominal) unions where the tuple elements differ in
  // capability from the nominal member.
  operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
    {owned.add(make_compound(TK_TUPLETYPE,
      {base("c1", "iso"), base("c2", "tag")})),
     base("any", "iso")})));
  operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
    {owned.add(make_compound(TK_TUPLETYPE,
      {base("c1", "tag"), base("c2", "box")})),
     base("c1", "ref")})));
  operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
    {owned.add(make_compound(TK_TUPLETYPE,
      {base("c1", "iso"), base("c2", "val")})),
     owned.add(make_compound(TK_TUPLETYPE,
      {base("c2", "box"), base("c1", "ref")}))})));
  operands.push_back(owned.add(make_compound(TK_UNIONTYPE,
    {owned.add(make_compound(TK_TUPLETYPE,
      {base("c1", "val"), base("c2", "val")})),
     owned.add(make_compound(TK_TUPLETYPE,
      {base("t1", "box"), base("t2", "box")}))})));

  ast_t* dc = owned.add(ast_from(base("c1", "val"), TK_DONTCARETYPE));

  for(const char* nom : {"c1", "c2", "c12", "c3", "t1", "t2", "i1", "any"})
    for(const char* cap : caps)
      patterns.push_back(base(nom, cap));

  for(const char* cap : caps)
  {
    patterns.push_back(owned.add(make_compound(TK_TUPLETYPE,
      {base("c1", cap), dc})));
    patterns.push_back(owned.add(make_compound(TK_TUPLETYPE,
      {dc, base("c2", cap)})));
    patterns.push_back(owned.add(make_compound(TK_TUPLETYPE,
      {base("t1", cap), base("c2", cap)})));
    patterns.push_back(owned.add(make_compound(TK_TUPLETYPE,
      {base("c1", cap), base("c1", cap)})));
    patterns.push_back(owned.add(make_compound(TK_UNIONTYPE,
      {base("c1", cap), base("c2", cap)})));
    patterns.push_back(owned.add(make_compound(TK_UNIONTYPE,
      {base("t1", cap), base("c3", cap)})));
    patterns.push_back(owned.add(make_compound(TK_UNIONTYPE,
      {base("any", cap), base("c3", cap)})));
    patterns.push_back(owned.add(make_compound(TK_ISECTTYPE,
      {base("t1", cap), base("t2", cap)})));
  }

  patterns.push_back(owned.add(make_compound(TK_TUPLETYPE,
    {base("c1", "iso"), base("c1", "val")})));
  patterns.push_back(owned.add(make_compound(TK_TUPLETYPE,
    {base("c1", "ref"), base("c1", "box")})));
  patterns.push_back(owned.add(make_compound(TK_UNIONTYPE,
    {base("c1", "iso"), base("c2", "val")})));
  patterns.push_back(owned.add(make_compound(TK_UNIONTYPE,
    {base("c1", "ref"), base("c2", "box")})));

  size_t accepted_consumed = 0;
  size_t accepted_direct = 0;

  for(ast_t* op : operands)
  {
    AstOwner iter_owned;
    ast_t* consumed_op = consume_type(op, TK_NONE, true, NULL, &opt);
    if((consumed_op != NULL) && (consumed_op != op))
      iter_owned.add(consumed_op);

    ast_t* aliased_op = alias(op, &opt);
    if((aliased_op != NULL) && (aliased_op != op))
      iter_owned.add(aliased_op);

    ast_t* forms[3] = {op, consumed_op, aliased_op};

    for(size_t fi = 0; fi < 3; fi++)
    {
      ast_t* form = forms[fi];
      if((form == NULL) || ((fi > 0) && (form == op)))
        continue;

      for(ast_t* pat : patterns)
      {
        if((is_matchtype_with_consumed_pattern(form, pat, NULL, &opt) ==
          MATCHTYPE_ACCEPT) &&
          !is_tuple_only_top_exception(form, pat, true, &opt))
        {
          accepted_consumed++;
          DO(assert_extractable_accepts(form, pat,
            "consumed-pattern match", &opt));
        }

        if((is_matchtype(form, pat, NULL, &opt) == MATCHTYPE_ACCEPT) &&
          !is_tuple_only_top_exception(form, pat, false, &opt))
        {
          accepted_direct++;
          DO(assert_extractable_accepts(form, pat, "direct match", &opt));
        }
      }
    }
  }

  EXPECT_GT(accepted_consumed, 1000u);
  EXPECT_GT(accepted_direct, 1000u);
}

// Verify that is_extractable() accepts every match accepted by the expr pass,
// without stopping indeterminate (ponylang/ponyc#7996).
TEST_F(MatchTypeTest, ExtractableAcceptsEveryAcceptedExprMatch)
{
  const char* preamble =
    "trait T1\n"
    "  fun f()\n"
    "trait T2\n"
    "  fun g()\n"
    "interface I1\n"
    "  fun f()\n"
    "class C1 is T1\n"
    "  fun f() => None\n"
    "class C2 is T2\n"
    "  fun g() => None\n"
    "class C12 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"
    "class C3\n"
    "primitive P\n";

  static const char* const operand_types[] = {
    "(C1 iso | C2 val)",
    "(C1 trn | C2 box)",
    "(C1 ref | C2 box)",
    "(C1 val | C2 tag)",
    "(T1 iso | T2 box)",
    "(I1 iso | C2 box)",
    "(T1 ref | C2 val | C3 box)",
    "((T1 iso & T2 iso) | C3 val)",
    "((T1 box & T2 box) | C1 ref)",
    "(C1 iso, C2 val)",
    "((C1 ref | C2 val), C3 box)",
    "((C1 val, C2 val) | C1 ref)",
    "((C1 iso, C2 tag) | Any iso)"
  };

  static const char* const patterns[] = {
    "let y: C1 iso",
    "let y: C1 trn",
    "let y: C1 ref",
    "let y: C1 val",
    "let y: C1 box",
    "let y: C1 tag",
    "let y: T1 box",
    "let y: (C1 ref | C2 val)",
    "let y: (T1 box & T2 box)",
    "(let a: C1 ref, let b: C2 box)",
    "(let a: C1 iso, _)",
    "(let a: C1 val, _)"
  };

  size_t accepted = 0;

  for(const char* op_ty : operand_types)
  {
    for(const char* pat_str : patterns)
    {
      for(bool do_consume : {true, false})
      {
        std::string expr_op = do_consume ? "consume x" : "x";
        std::string src = std::string(preamble) +
          "  fun m(x: " + op_ty + ") =>\n"
          "    match " + expr_op + "\n"
          "    | " + pat_str + " => None\n"
          "    else None\n"
          "    end\n";

        SCOPED_TRACE(std::string(op_ty) + " [" + expr_op + "] | " + pat_str);
        TearDown();
        SetUp();
        DO(test_compile_or_error(src.c_str(), "expr"));

        if(program == NULL)
          continue;

        ast_t* match_ast = find_first_ast_id(ast_child(program), TK_MATCH);
        ASSERT_NE((ast_t*)NULL, match_ast);

        ast_t* op_node = ast_child(match_ast);
        ast_t* cases_node = ast_sibling(op_node);
        ast_t* case_node = ast_child(cases_node);

        ast_t* op_type = ast_type(op_node);
        ast_t* pat_type = ast_type(case_node);
        ASSERT_NE((ast_t*)NULL, op_type);
        ASSERT_NE((ast_t*)NULL, pat_type);

        if(is_tuple_only_top_exception(op_type, pat_type, true, &opt))
          continue;

        accepted++;
        DO(assert_extractable_accepts(op_type, pat_type, "expr pass", &opt));
      }
    }
  }

  EXPECT_GE(accepted, 20u);
}

TEST_F(MatchTypeTest, OpenDispatchedThisPairAliasCompat)
{
  // Same open dispatched `this` origin (`a` vs `a2`, `a` vs `a_box`) is
  // alias-compatible, while two distinct origins (`a` vs `b`) can have
  // different capabilities (`ref` vs `val`) and are incompatible. An open
  // union `(this->C ref | D val)` never yields `ref`, so its `cell()` is
  // alias-compatible with `Cell val`, unlike plain `this->C ref`.
  const char* src =
    "class Cell\n"
    "  new create() => None\n"
    "  new val create_val() => None\n"
    "interface HasCell\n"
    "  fun box cell(): this->Cell ref\n"
    "  fun box cell_box(): this->Cell box\n"
    "class C\n"
    "  let _cell: Cell ref = Cell\n"
    "  fun box cell(): this->Cell ref => _cell\n"
    "class D\n"
    "  let _cell: Cell ref = Cell\n"
    "  new val create() => None\n"
    "  fun box cell(): this->Cell ref => _cell\n"
    "primitive P\n"
    "  fun f[A: HasCell #read, B: HasCell #read](x: A, y: B) =>\n"
    "    let a = x.cell()\n"
    "    let a2 = x.cell()\n"
    "    let a_box = x.cell_box()\n"
    "    let b = y.cell()\n"
    "class W\n"
    "  let _c: C ref = C\n"
    "  fun box g(b: Bool) =>\n"
    "    let open_union_cell = (if b then _c else D end).cell()\n"
    "    let plain_this_cell = _c.cell()\n"
    "    let cell_val: Cell val = Cell.create_val()\n"
    "    let cell_ref: Cell ref = Cell\n"
    "    let c_ref: C ref = C\n"
    "    let d_val: D val = D\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);

  ast_t* ta = type_of("a");
  ast_t* ta2 = type_of("a2");
  ast_t* ta_box = type_of("a_box");
  ast_t* tb = type_of("b");
  ast_t* t_open = type_of("open_union_cell");
  ast_t* t_plain = type_of("plain_this_cell");
  ast_t* t_val = type_of("cell_val");
  ASSERT_NE(ta, nullptr);
  ASSERT_NE(ta2, nullptr);
  ASSERT_NE(ta_box, nullptr);
  ASSERT_NE(tb, nullptr);
  ASSERT_NE(t_open, nullptr);
  ASSERT_NE(t_plain, nullptr);
  ASSERT_NE(t_val, nullptr);
  ASSERT_TRUE(is_alias_compat_type(ta, ta2, &opt));
  ASSERT_TRUE(is_alias_compat_type(ta, ta_box, &opt));
  ASSERT_FALSE(is_alias_compat_type(ta, tb, &opt));
  EXPECT_TRUE(is_alias_compat_type(t_open, t_val, &opt));
  EXPECT_FALSE(is_alias_compat_type(t_plain, t_val, &opt));

  ast_t* u_recv = ast_from(t_val, TK_UNIONTYPE);
  ast_append(u_recv, ast_dup(type_of("c_ref")));
  ast_append(u_recv, ast_dup(type_of("d_val")));
  ast_t* closed_dt = ast_from(t_val, TK_DISPATCHTHIS);
  ast_append(closed_dt, u_recv);
  ast_t* closed_arrow = ast_from(t_val, TK_ARROW);
  ast_append(closed_arrow, closed_dt);
  ast_append(closed_arrow, ast_dup(type_of("cell_ref")));
  ast_arrow_mark_provenance(closed_arrow);
  EXPECT_TRUE(is_alias_compat_type(closed_arrow, t_val, &opt));
  ast_t* split_closed = viewpoint_reifydispatch(closed_arrow, closed_dt, &opt);
  ASSERT_NE((void*)NULL, split_closed);
  EXPECT_EQ((size_t)1, ast_childcount(split_closed));
  EXPECT_EQ(TK_BOX, type_cap(ast_child(split_closed)));
  viewpoint_reify_free(split_closed, NULL);
  ast_free_unattached(closed_arrow);

  // Negative control: `this(C ref | C ref)->Cell ref` dispatches `ref`, which
  // is not alias-compatible with `Cell val`.
  ast_t* u_ref = ast_from(t_val, TK_UNIONTYPE);
  ast_append(u_ref, ast_dup(type_of("c_ref")));
  ast_append(u_ref, ast_dup(type_of("c_ref")));
  ast_t* ref_dt = ast_from(t_val, TK_DISPATCHTHIS);
  ast_append(ref_dt, u_ref);
  ast_t* ref_arrow = ast_from(t_val, TK_ARROW);
  ast_append(ref_arrow, ref_dt);
  ast_append(ref_arrow, ast_dup(type_of("cell_ref")));
  ast_arrow_mark_provenance(ref_arrow);
  EXPECT_FALSE(is_alias_compat_type(ref_arrow, t_val, &opt));
  ast_free_unattached(ref_arrow);

  ASSERT_EQ(TK_ARROW, ast_id(t_open));
  ast_t* open_dt = ast_child(t_open);
  ASSERT_TRUE(ast_is_dispatch_this(open_dt));
  ast_t* split_open = viewpoint_reifydispatch(t_open, open_dt, &opt);
  ASSERT_NE((void*)NULL, split_open);
  EXPECT_EQ((size_t)2, ast_childcount(split_open));
  token_id c0 = type_cap(ast_childidx(split_open, 0));
  token_id c1 = type_cap(ast_childidx(split_open, 1));
  EXPECT_TRUE(((c0 == TK_VAL) && (c1 == TK_BOX)) ||
    ((c0 == TK_BOX) && (c1 == TK_VAL)));
  viewpoint_reify_free(split_open, NULL);

  // Positive control: `(C ref | D ref)` dispatches `this` as `ref`, so
  // matching `(Cell ref, Cell ref)` compiles.
  TearDown();
  SetUp();
  const char* ok_src =
    "class Cell\n"
    "class C\n"
    "  fun box cell(): this->Cell ref => Cell\n"
    "class D\n"
    "  fun box cell(): this->Cell ref => Cell\n"
    "class W\n"
    "  fun box f(x: (C ref | D ref)): Bool =>\n"
    "    match (x.cell(), x.cell())\n"
    "    | (let a: Cell ref, let b: Cell ref) => true\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(ok_src, "expr"));

  // Negative case: `(this->C ref | D ref)` can be `box` when `W` is `val` or
  // `box`, so matching `(Cell ref, Cell ref)` is rejected as
  // capability-differentiating.
  TearDown();
  SetUp();
  const char* bad_src =
    "class Cell\n"
    "class C\n"
    "  fun box cell(): this->Cell ref => Cell\n"
    "class D\n"
    "  fun box cell(): this->Cell ref => Cell\n"
    "class W\n"
    "  fun box f(x: (this->C ref | D ref)): Bool =>\n"
    "    match (x.cell(), x.cell())\n"
    "    | (let a: Cell ref, let b: Cell ref) => true\n"
    "    else false\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type alone",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));

  // End-to-end `match` on `TK_DISPATCHTHIS_KEPT` from a non-constructable
  // type parameter `A: (HasCell trn | HasCell ref)`: `(consume x).cell()`
  // always dispatches `ref` so matching `Cell ref` compiles, while partial
  // application `((consume x)~cell())()` retains the receiver (`trn^` ->
  // `box`) so matching `Cell ref` is rejected.
  TearDown();
  SetUp();
  const char* kept_ok_src =
    "class Cell\n"
    "interface HasCell\n"
    "  fun box cell(): this->Cell ref\n"
    "primitive P\n"
    "  fun ok[A: (HasCell trn | HasCell ref)](x: A): Bool =>\n"
    "    match (consume x).cell()\n"
    "    | let c: Cell ref => true\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_compile(kept_ok_src, "expr"));

  TearDown();
  SetUp();
  const char* kept_bad_src =
    "class Cell\n"
    "interface HasCell\n"
    "  fun box cell(): this->Cell ref\n"
    "primitive P\n"
    "  fun bad[A: (HasCell trn | HasCell ref)](x: A): Bool =>\n"
    "    match ((consume x)~cell())()\n"
    "    | let c: Cell ref => true\n"
    "    else false\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  DO(test_expected_errors(kept_bad_src, "expr", errs));
}

// The tuple for the values that are an Any has the capabilities of the tuple
// that they come from. The collector uses them.
TEST_F(MatchTypeTest, TupleWithinAnyKeepsTheCapabilitiesOfItsElements)
{
  const char* src =
    "class C\n"
    "class \\nosupertype\\ val NoSup\n"
    "  new val create() => None\n"
    "type S is ((C val | NoSup), C tag, C ref)\n"
    "primitive P\n"
    "  fun f(x: S): U8 =>\n"
    "    match x | let a: Any tag => 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f((recover val C end, C, C))\n";
  DO(test_compile(src, "ir"));

  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;
  int found = 0;

  while((t = reach_types_next(&compile->reach->types, &i)) != NULL)
  {
    // The tuple itself doesn't have one, because all of its values are an Any.
    if((t->underlying == TK_TUPLETYPE) &&
      (ast_id(ast_child(t->ast)) == TK_NOMINAL))
      EXPECT_EQ((void*)NULL, t->within_any);

    if(t->within_any == NULL)
      continue;

    found++;
    ASSERT_EQ(TK_TUPLETYPE, ast_id(t->within_any));
    ASSERT_EQ((size_t)3, ast_childcount(t->within_any));
    ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(t->within_any)));
    EXPECT_EQ(TK_VAL, type_cap(ast_child(t->within_any)));
    EXPECT_EQ(TK_TAG, type_cap(ast_childidx(t->within_any, 1)));
    EXPECT_EQ(TK_REF, type_cap(ast_childidx(t->within_any, 2)));
  }

  ASSERT_LT(0, found);
}
