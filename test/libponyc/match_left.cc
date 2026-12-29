#include <gtest/gtest.h>
#include <platform.h>

#include <expr/match.h>
#include <type/subtype.h>

#include <random>
#include <string>
#include <vector>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

// match_left_t: the values of a match type that no case so far takes.
class MatchLeftTest : public PassTest
{
protected:
  static const int classes = 5;
  std::mt19937 rng;
  std::vector<ast_t*> owned;

  // Tr is provided by C0 and C1.
  void compile_types()
  {
    std::string src = "trait Tr\n";
    std::string params = "tr: Tr ref";

    for(int i = 0; i < classes; i++)
    {
      std::string n = std::to_string(i);
      src += "class C" + n + ((i < 2) ? " is Tr\n" : "\n");
      params += ", c" + n + ": C" + n + " ref";
    }

    src += "interface Test\n  fun z(" + params + ")";
    TEST_COMPILE(src.c_str());
  }

  virtual void TearDown()
  {
    for(ast_t* ast : owned)
      ast_free_unattached(ast);

    owned.clear();
    PassTest::TearDown();
  }

  size_t pick(size_t n)
  {
    return rng() % n;
  }

  ast_t* own(ast_t* ast)
  {
    owned.push_back(ast);
    return ast;
  }

  ast_t* class_type(int i)
  {
    return type_of(("c" + std::to_string(i)).c_str());
  }

  // A type with the shape of `shape`: a tuple for "(...)", with one type for
  // each character, and a union of classes for "u". Nothing in it is in another
  // tree. `traits` allows the trait as a member of a union.
  ast_t* random_type(const char** shape, bool traits)
  {
    if(*(*shape)++ == '(')
    {
      ast_t* tuple = ast_from(program, TK_TUPLETYPE);

      while(**shape != ')')
        ast_append(tuple, random_type(shape, traits));

      (*shape)++;
      return tuple;
    }

    ast_t* type = ast_from(program, TK_UNIONTYPE);
    size_t members = 1 + pick((1 << classes) - 1);

    for(int i = 0; i < classes; i++)
    {
      if((members & ((size_t)1 << i)) != 0)
        ast_append(type, ast_dup(class_type(i)));
    }

    if(traits && (pick(4) == 0))
      ast_append(type, ast_dup(type_of("tr")));

    return type;
  }

  ast_t* random_type(const char* shape, bool traits)
  {
    return random_type(&shape, traits);
  }

  // A union of `count` types, each with the shape of one of `shapes`.
  ast_t* random_union(const std::vector<const char*>& shapes, size_t count,
    bool traits)
  {
    ast_t* type = own(ast_from(program, TK_UNIONTYPE));

    for(size_t i = 0; i < count; i++)
      ast_append(type, random_type(shapes[pick(shapes.size())], traits));

    return type;
  }

  // Each value with the shape of `shape`, as a type of classes only.
  std::vector<ast_t*> values_of(const char** shape)
  {
    std::vector<ast_t*> values;

    if(*(*shape)++ != '(')
    {
      for(int i = 0; i < classes; i++)
        values.push_back(class_type(i));

      return values;
    }

    values.push_back(own(ast_from(program, TK_TUPLETYPE)));

    while(**shape != ')')
    {
      std::vector<ast_t*> elems = values_of(shape);
      std::vector<ast_t*> longer;

      for(ast_t* value : values)
      {
        for(ast_t* elem : elems)
        {
          ast_t* v = own(ast_dup(value));
          ast_append(v, ast_dup(elem));
          longer.push_back(v);
        }
      }

      values = longer;
    }

    (*shape)++;
    return values;
  }

  bool holds(ast_t* type, ast_t* value)
  {
    for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
    {
      if(holds_in(m, value))
        return true;
    }

    return false;
  }

  int count_holding(ast_t* type, ast_t* value)
  {
    int count = 0;

    for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      count += holds_in(m, value) ? 1 : 0;

    return count;
  }

  bool holds_in(ast_t* type, ast_t* value)
  {
    if(ast_id(type) == TK_UNIONTYPE)
      return holds(type, value);

    if(ast_id(type) != TK_TUPLETYPE)
      return (ast_id(value) != TK_TUPLETYPE) &&
        is_subtype_ignore_cap(value, type, NULL, &opt);

    if((ast_id(value) != TK_TUPLETYPE) ||
      (ast_childcount(type) != ast_childcount(value)))
      return false;

    ast_t* v = ast_child(value);

    for(ast_t* t = ast_child(type); t != NULL; t = ast_sibling(t))
    {
      if(!holds_in(t, v))
        return false;

      v = ast_sibling(v);
    }

    return true;
  }

  // A tuple of `size` elements, with `special` where `is_special` holds for the
  // index and `other` elsewhere.
  template<typename F>
  ast_t* tuple_of(size_t size, ast_t* special, ast_t* other, F is_special)
  {
    ast_t* tuple = own(ast_from(program, TK_TUPLETYPE));

    for(size_t i = 0; i < size; i++)
      ast_append(tuple, ast_dup(is_special(i) ? special : other));

    return tuple;
  }

  // Takes a case whose expression and pattern both have the type `type`.
  void take_case(match_left_t* left, ast_t* the_case, ast_t* type)
  {
    match_left_take(left, the_case, type, type, &opt);
  }

  // Takes cases on tuples of `both`. Each case has the type `one` for two
  // elements that no other case tests, which doubles the parts.
  void take_pairs(match_left_t* left, size_t cases, size_t size, ast_t* one,
    ast_t* both)
  {
    for(size_t i = 0; i < cases; i++)
      take_case(left, case_node(), tuple_of(size, one, both,
        [i](size_t j) { return (j / 2) == i; }));
  }

  // What is left of `type`, a pattern that matches on type alone. `match_type`
  // is what is left of the match type.
  ast_t* left_of_pattern(match_left_t* left, ast_t* type, ast_t** match_type)
  {
    ast_t* pattern = ast_child(case_node());
    ast_t* result = own(match_left_pattern_type(left, pattern, type, type,
      match_type, &opt));
    own(*match_type);
    return result;
  }

  // A case without a guard, whose pattern matches on type alone.
  ast_t* case_node()
  {
    ast_t* the_case = own(ast_from(program, TK_CASE));
    ast_append(the_case, ast_from(program, TK_MATCH_DONTCARE));
    ast_append(the_case, ast_from(program, TK_NONE));
    return the_case;
  }

  // The number of matches in which `limited` was too little work, and enough.
  size_t spent = 0;
  size_t not_spent = 0;

  void compare(const std::vector<const char*>& shapes, bool match_traits,
    bool case_traits, bool limited);

  void same_in_every_order(ast_t* a, ast_t* b, ast_t* case_a, ast_t* case_b,
    ast_t* one);
};

// Compares the parts that are left with the full product of the values, after
// some of up to 6 random cases, and always after the last. Subtyping between
// classes and a trait can make a case take a trait's values only in part. Such
// a value may stay, but a value that no case takes must never go. With
// `limited`, there is too little work for some of the matches.
void MatchLeftTest::compare(const std::vector<const char*>& shapes,
  bool match_traits, bool case_traits, bool limited)
{
  std::vector<ast_t*> values;

  for(const char* shape : shapes)
  {
    const char* s = shape;
    std::vector<ast_t*> v = values_of(&s);
    values.insert(values.end(), v.begin(), v.end());
  }

  for(int round = 0; round < 60; round++)
  {
    ast_t* match_type = random_union(shapes, 1 + pick(3), match_traits);
    std::vector<bool> untaken;

    for(ast_t* value : values)
      untaken.push_back(holds(match_type, value));

    match_left_t left;
    match_left_init(&left, match_type);

    if(limited)
      left.work = 1 + pick(4000);

    ast_t* the_case = case_node();
    std::vector<ast_t*> cases;

    for(size_t n = 1 + pick(6); n > 0; n--)
    {
      ast_t* case_type = random_union(shapes, 1 + pick(2), case_traits);
      cases.push_back(case_type);
      take_case(&left, the_case, case_type);

      for(size_t i = 0; i < values.size(); i++)
        untaken[i] = untaken[i] && !holds(case_type, values[i]);

      // The next call then works out what several cases leave.
      if((n > 1) && (pick(2) == 0))
        continue;

      ast_t* type = own(match_left_type(&left, &opt));
      std::string what = std::string(ast_print_type(match_type, opt.strtab)) +
        " leaves " + ast_print_type(type, opt.strtab);

      for(size_t i = 0; i < values.size(); i++)
      {
        // The parts of one tuple don't overlap, unless the trait and a class
        // that provides it are members of one union.
        if(!match_traits && (left.work > 0) &&
          (ast_childcount(match_type) == 1))
          ASSERT_LE(count_holding(type, values[i]), 1) << what;

        if(untaken[i])
          ASSERT_TRUE(holds(type, values[i])) << what;
        else if(!match_traits && (left.work > 0))
          ASSERT_FALSE(holds(type, values[i])) << what;
      }
    }

    if(!limited)
      ASSERT_GT(left.work, (size_t)0);

    // The values of another pattern that no case takes.
    ast_t* other = random_union(shapes, 1, match_traits);
    ast_t* match_left;
    ast_t* type = left_of_pattern(&left, other, &match_left);
    EXPECT_STREQ(ast_print_type(own(match_left_type(&left, &opt)), opt.strtab),
      ast_print_type(match_left, opt.strtab));
    std::string what = std::string(ast_print_type(other, opt.strtab)) +
      " leaves " + ast_print_type(type, opt.strtab);

    for(ast_t* value : values)
    {
      bool taken = false;

      for(ast_t* case_type : cases)
        taken = taken || holds(case_type, value);

      if(!taken && holds(other, value))
        ASSERT_TRUE(holds(type, value)) << what;
      else if(!match_traits && (left.work > 0))
        ASSERT_FALSE(holds(type, value)) << what;
    }

    (left.work == 0 ? spent : not_spent)++;
    match_left_free(&left);
  }
}

TEST_F(MatchLeftTest, SameAsFullProduct)
{
  DO(compile_types());

  for(const std::vector<const char*>& shapes :
    std::vector<std::vector<const char*>>{{"u"}, {"(uu)"}, {"(uuu)"},
      {"(u(uu))"}, {"((uu)u)"}, {"u", "(uu)"}, {"(uu)", "(uuu)"}})
  {
    DO(compare(shapes, false, false, false));
    DO(compare(shapes, false, true, false));
    DO(compare(shapes, true, true, false));
  }
}

TEST_F(MatchLeftTest, NoValueIsLostWhenTheWorkIsSpent)
{
  DO(compile_types());

  for(const std::vector<const char*>& shapes :
    std::vector<std::vector<const char*>>{{"(uu)"}, {"(uuu)"}, {"(u(uu))"},
      {"u", "(uu)"}, {"(uu)", "(uuu)"}})
  {
    DO(compare(shapes, false, false, true));
    DO(compare(shapes, true, true, true));
  }

  EXPECT_GT(spent, (size_t)100);
  EXPECT_GT(not_spent, (size_t)100);
}

// A case that takes some values of the first element and none of the second
// takes no value of the tuple, so the tuple isn't split.
TEST_F(MatchLeftTest, TupleThatCaseMissesStaysWhole)
{
  DO(compile_types());
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c0", "c1"});
  ast_t* match_type = own(ast_from(program, TK_TUPLETYPE));
  ast_append(match_type, ast_dup(both));
  ast_append(match_type, ast_dup(both));

  ast_t* case_type = own(ast_from(program, TK_TUPLETYPE));
  ast_append(case_type, ast_dup(type_of("c0")));
  ast_append(case_type, ast_dup(type_of("c2")));

  match_left_t left;
  match_left_init(&left, match_type);
  take_case(&left, case_node(), case_type);
  ast_t* type = own(match_left_type(&left, &opt));
  ASSERT_EQ((size_t)1, ast_childcount(type));
  ASSERT_STREQ(ast_print_type(match_type, opt.strtab),
    ast_print_type(ast_child(type), opt.strtab));
  match_left_free(&left);
}

// When the work is spent, the match type is whole again, and stays so, unless
// the cases together take all of it.
TEST_F(MatchLeftTest, TooManyParts)
{
  DO(compile_types());
  const size_t size = 40;
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c0", "c1"});
  ast_t* tuple = tuple_of(size, both, both, [](size_t) { return true; });
  ast_t* match_type = own(ast_from(program, TK_UNIONTYPE));
  ast_append(match_type, ast_dup(tuple));
  ast_append(match_type, ast_dup(type_of("c2")));
  match_left_t left;
  match_left_init(&left, match_type);
  DO(take_pairs(&left, 5, size, type_of("c0"), both));
  EXPECT_EQ((size_t)33, ast_childcount(own(match_left_type(&left, &opt))));
  EXPECT_GT(left.work, (size_t)0);
  DO(take_pairs(&left, size / 2, size, type_of("c0"), both));

  for(int i = 0; i < 2; i++)
  {
    ast_t* type = own(match_left_type(&left, &opt));
    EXPECT_EQ((size_t)0, left.work);
    ASSERT_EQ((size_t)1, ast_childcount(type));
    EXPECT_EQ((size_t)2, ast_childcount(ast_child(type)));
  }

  // The case for C2 and the case for the tuple take all of it only together.
  take_case(&left, case_node(), type_of("c2"));
  EXPECT_EQ((size_t)1, ast_childcount(own(match_left_type(&left, &opt))));
  take_case(&left, case_node(), tuple);
  EXPECT_EQ((size_t)0, ast_childcount(own(match_left_type(&left, &opt))));
  match_left_free(&left);
}

// Each case doubles the parts of each inner tuple, and the outer tuples hold
// copies of them. Each copy is work.
TEST_F(MatchLeftTest, TooManyNestedParts)
{
  DO(compile_types());
  const int depth = 3;
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c0", "c1"});
  ast_t* the_case = case_node();
  match_left_t left;
  ast_t* match_type = NULL;

  // The first type is the match type, and the others are cases.
  for(size_t i = 0; i <= 6; i++)
  {
    ast_t* type = own(ast_from(program, TK_TUPLETYPE));

    for(size_t j = 0; j < 12; j++)
      ast_append(type, ast_dup(((j / 2) + 1 == i) ? type_of("c0") : both));

    for(int d = 0; d < depth; d++)
    {
      ast_t* outer = own(ast_from(program, TK_TUPLETYPE));
      ast_append(outer, ast_dup(type));
      ast_append(outer, ast_dup(type));
      type = outer;
    }

    if(i == 0)
    {
      match_type = type;
      match_left_init(&left, match_type);
    } else {
      take_case(&left, the_case, type);
    }
  }

  EXPECT_EQ((size_t)1, ast_childcount(own(match_left_type(&left, &opt))));
  EXPECT_EQ((size_t)0, left.work);
  take_case(&left, the_case, match_type);
  EXPECT_EQ((size_t)0,
    ast_childcount(own(match_left_type(&left, &opt))));
  match_left_free(&left);
}

// Each case takes every value of the first element, with a union of two tuples.
// What is left then has the element as it was, and not in pieces.
TEST_F(MatchLeftTest, TakenElementStaysWhole)
{
  DO(compile_types());
  const int size = 8;
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c0", "c1"});
  ast_t* first = own(ast_from(program, TK_TUPLETYPE));
  ast_t* match_type = own(ast_from(program, TK_TUPLETYPE));

  for(int i = 0; i < size; i++)
    ast_append(first, ast_dup(both));

  ast_append(match_type, ast_dup(first));
  ast_append(match_type, ast_dup(typeexpr_of(TK_UNIONTYPE,
    {"c0", "c1", "c2", "c3", "c4"})));

  match_left_t left;
  match_left_init(&left, match_type);
  ast_t* the_case = case_node();

  for(int i = 0; i < 4; i++)
  {
    ast_t* halves = ast_from(program, TK_UNIONTYPE);

    for(int half = 0; half < 2; half++)
    {
      ast_t* tuple = ast_append(halves, ast_from(program, TK_TUPLETYPE));

      for(int j = 0; j < size; j++)
        ast_append(tuple, ast_dup((i == j) ? class_type(half) : both));
    }

    ast_t* case_type = own(ast_from(program, TK_TUPLETYPE));
    ast_append(case_type, halves);
    ast_append(case_type, ast_dup(class_type(i)));
    take_case(&left, the_case, case_type);
  }

  ast_t* type = own(match_left_type(&left, &opt));
  ASSERT_EQ((size_t)1, ast_childcount(type));
  EXPECT_STREQ(ast_print_type(first, opt.strtab),
    ast_print_type(ast_child(ast_child(type)), opt.strtab));
  match_left_free(&left);
}

// The cases leave little of the match type, and many parts of the pattern. The
// match type then is whole too.
TEST_F(MatchLeftTest, PatternSpendsTheWork)
{
  DO(compile_types());
  const size_t size = 40;
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c0", "c1"});
  ast_t* wide = tuple_of(size, both, both, [](size_t) { return true; });
  ast_t* match_type = tuple_of(size, both, type_of("c1"),
    [](size_t i) { return i < 2; });
  match_left_t left;
  match_left_init(&left, match_type);
  DO(take_pairs(&left, size / 2, size, type_of("c0"), both));
  EXPECT_EQ((size_t)2, ast_childcount(own(match_left_type(&left, &opt))));
  EXPECT_GT(left.work, (size_t)0);

  ast_t* match_left;
  ast_t* type = left_of_pattern(&left, wide, &match_left);
  EXPECT_EQ((size_t)0, left.work);
  ASSERT_EQ((size_t)1, ast_childcount(type));
  EXPECT_STREQ(ast_print_type(wide, opt.strtab),
    ast_print_type(ast_child(type), opt.strtab));
  ASSERT_EQ((size_t)1, ast_childcount(match_left));
  EXPECT_STREQ(ast_print_type(match_type, opt.strtab),
    ast_print_type(ast_child(match_left), opt.strtab));

  // A case can still take all of the pattern.
  take_case(&left, case_node(), wide);
  EXPECT_EQ((size_t)0,
    ast_childcount(left_of_pattern(&left, wide, &match_left)));
  match_left_free(&left);
}

// The cases leave as many parts of the pattern in both matches. In the second
// one they also leave many parts of the match type, and to compare each pair of
// parts is too much work.
TEST_F(MatchLeftTest, ComparisonSpendsTheWork)
{
  DO(compile_types());
  const size_t size = 12;
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c0", "c1"});
  ast_t* wide = tuple_of(size, both, both, [](size_t) { return true; });
  size_t before = 0;

  for(ast_t* match_type : {type_of("c2"), wide})
  {
    match_left_t left;
    match_left_init(&left, match_type);
    left.work = 200000;
    DO(take_pairs(&left, size / 2, size, type_of("c0"), both));
    ast_t* match_left = own(match_left_type(&left, &opt));
    EXPECT_GT(left.work, (size_t)0);

    if(match_type == wide)
    {
      EXPECT_EQ((size_t)64, ast_childcount(match_left));
      // Enough for all but the comparison: see the first match.
      left.work = before;
    }

    before = left.work;
    ast_t* type = left_of_pattern(&left, wide, &match_left);
    EXPECT_EQ((match_type == wide) ? 1 : 64, (int)ast_childcount(type));
    EXPECT_EQ(match_type == wide, left.work == 0);
    EXPECT_EQ((size_t)1, ast_childcount(match_left));
    match_left_free(&left);
  }
}

// The work for each pattern reduces the work that is left for the later ones.
TEST_F(MatchLeftTest, WorkIsForAllCasesTogether)
{
  DO(compile_types());
  const size_t size = 8;
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c0", "c1"});
  ast_t* wide = tuple_of(size, both, both, [](size_t) { return true; });
  match_left_t left;
  match_left_init(&left, wide);
  DO(take_pairs(&left, size / 2, size, type_of("c0"), both));
  own(match_left_type(&left, &opt));
  ast_t* match_left;
  size_t before = left.work;
  EXPECT_EQ((size_t)16,
    ast_childcount(left_of_pattern(&left, wide, &match_left)));
  size_t cost = before - left.work;
  ASSERT_GT(cost, (size_t)0);

  left.work = (cost * 2) + 1;
  EXPECT_EQ((size_t)16,
    ast_childcount(left_of_pattern(&left, wide, &match_left)));
  EXPECT_EQ(cost + 1, left.work);
  EXPECT_EQ((size_t)16,
    ast_childcount(left_of_pattern(&left, wide, &match_left)));
  EXPECT_EQ((size_t)1, left.work);
  EXPECT_EQ((size_t)1,
    ast_childcount(left_of_pattern(&left, wide, &match_left)));
  EXPECT_EQ((size_t)0, left.work);
  match_left_free(&left);
}

// `a` and `b` are one type, and so are `case_a` and `case_b`, with the members
// in different orders. Compares what is left and the work of matches with each
// of them.
void MatchLeftTest::same_in_every_order(ast_t* a, ast_t* b, ast_t* case_a,
  ast_t* case_b, ast_t* one)
{
  std::string expected;
  size_t work = 0;

  for(int i = 0; i < 4; i++)
  {
    bool swap = (i & 1) != 0;
    ast_t* case_elem = swap ? case_b : case_a;
    ast_t* match_elem = ((i & 2) != 0) ? b : a;
    ast_t* match_type = own(ast_from(program, TK_UNIONTYPE));
    ast_t* tuple = tuple_of(4, match_elem, match_elem,
      [](size_t) { return true; });
    ast_append(match_type, ast_dup(swap ? one : tuple));
    ast_append(match_type, ast_dup(swap ? tuple : one));
    match_left_t left;
    match_left_init(&left, match_type);
    DO(take_pairs(&left, 2, 4, one, case_elem));
    DO(take_pairs(&left, 2, 4, case_elem, match_elem));
    ast_t* match_left;
    ast_t* type = left_of_pattern(&left, match_type, &match_left);
    std::string result = std::string(ast_print_type(type, opt.strtab)) + " " +
      ast_print_type(match_left, opt.strtab);

    if(i == 0)
    {
      expected = result;
      work = left.work;
    }

    EXPECT_EQ(expected, result);
    EXPECT_EQ(work, left.work);
    match_left_free(&left);
  }
}

TEST_F(MatchLeftTest, OrderOfMembersDoesNotMatter)
{
  DO(compile_types());
  DO(same_in_every_order(typeexpr_of(TK_UNIONTYPE, {"c0", "c1", "c2"}),
    typeexpr_of(TK_UNIONTYPE, {"c2", "c1", "c0"}),
    typeexpr_of(TK_UNIONTYPE, {"c0", "c1"}),
    typeexpr_of(TK_UNIONTYPE, {"c1", "c0"}), type_of("c0")));
}

// The same for an intersection, and for a union in a type argument.
TEST_F(MatchLeftTest, OrderOfMembersInsideTypesDoesNotMatter)
{
  const char* src =
    "trait T0\n"
    "trait T1\n"
    "class C0\n"
    "class C1\n"
    "class G[A]\n"
    "interface Test\n"
    "  fun z(a: ((T0 ref & T1 ref) | G[(C0 | C1)] ref | C0 ref),\n"
    "    b: (C0 ref | G[(C1 | C0)] ref | (T1 ref & T0 ref)),\n"
    "    case_a: ((T0 ref & T1 ref) | C0 ref),\n"
    "    case_b: (C0 ref | (T1 ref & T0 ref)),\n"
    "    c0: C0 ref)";

  TEST_COMPILE(src);
  DO(same_in_every_order(type_of("a"), type_of("b"), type_of("case_a"),
    type_of("case_b"), type_of("c0")));
}

// The case leaves one part for each element, and each part has a copy of every
// element.
TEST_F(MatchLeftTest, CopiesAreWork)
{
  DO(compile_types());
  const size_t size = 100;
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c0", "c1"});
  match_left_t left;
  match_left_init(&left, tuple_of(size, both, both,
    [](size_t) { return true; }));
  size_t before = left.work;
  take_case(&left, case_node(), tuple_of(size, type_of("c0"), both,
    [](size_t) { return true; }));
  EXPECT_EQ(size, ast_childcount(own(match_left_type(&left, &opt))));
  EXPECT_GT(before - left.work, size * size);
  match_left_free(&left);
}

// Each member of the match type is compared with each type of the case, and the
// type arguments count.
TEST_F(MatchLeftTest, ComparisonsAreWork)
{
  const size_t size = 40;
  std::string src = "class G[A]\nclass D\nclass E\n";
  std::string classes;
  std::string generics;

  for(size_t i = 0; i < size; i++)
  {
    std::string name = "C" + std::to_string(i);
    src += "class " + name + "\n";
    classes += name + " ref | ";
    generics += "G[(" + name + ", D, D, D)] ref | ";
  }

  src += "interface Test\n  fun z(a: (" + classes + "D ref), b: (" + classes +
    "E ref),\n    ga: (" + generics + "D ref), gb: (" + generics + "E ref))";
  TEST_COMPILE(src.c_str());

  // A G counts as six types.
  for(size_t types : {1, 6})
  {
    bool generic = types > 1;
    match_left_t left;
    match_left_init(&left, type_of(generic ? "ga" : "a"));
    size_t before = left.work;
    take_case(&left, case_node(), type_of(generic ? "gb" : "b"));
    EXPECT_EQ((size_t)1, ast_childcount(own(match_left_type(&left, &opt))));
    EXPECT_GT(before - left.work, size * size * types * types);
    match_left_free(&left);
  }
}

// An interface is compared method by method, in a case and in the comparison
// that follows match_left_pattern_type.
TEST_F(MatchLeftTest, MethodsOfInterfacesAreWork)
{
  const size_t methods = 20;
  std::string few = "interface Few\n  fun m0(): U8\n";
  std::string many = "interface Many\n";
  std::string has = "class Has\n";

  for(size_t i = 0; i < methods; i++)
  {
    std::string method = "  fun m" + std::to_string(i) + "(): U8";
    many += method + "\n";
    has += method + " => 0\n";
  }

  std::string src = few + many + has + "class D\n"
    "interface Test\n"
    "  fun z(x: (Has ref | D ref), few: Few ref, many: Many ref)";
  TEST_COMPILE(src.c_str());

  size_t take_work[2];
  size_t compare_work[2];
  const char* interfaces[] = {"few", "many"};

  for(size_t i = 0; i < 2; i++)
  {
    ast_t* type = type_of(interfaces[i]);
    match_left_t left;
    match_left_init(&left, type_of("x"));
    size_t before = left.work;
    take_case(&left, case_node(), type);
    own(match_left_type(&left, &opt));
    take_work[i] = before - left.work;
    match_left_free(&left);

    match_left_init(&left, type_of("x"));
    ast_t* match_type;
    left_of_pattern(&left, type, &match_type);
    compare_work[i] = before - left.work;
    match_left_free(&left);
  }

  EXPECT_GT(take_work[1], take_work[0] + methods);
  EXPECT_GT(compare_work[1], compare_work[0] + methods);
}

// A copy of a type has its type arguments too.
TEST_F(MatchLeftTest, TypeArgumentsAreWork)
{
  const char* src =
    "class G[A]\n"
    "class C0\n"
    "class C1\n"
    "interface Test\n"
    "  fun z(small: (C0 ref | C1 ref),\n"
    "    large: (G[G[G[G[G[G[(C0, C1, C0, C1)]]]]]] ref | C1 ref),\n"
    "    c1: C1 ref)";

  TEST_COMPILE(src);
  const size_t size = 16;
  size_t used[2];

  for(int i = 0; i < 2; i++)
  {
    ast_t* both = type_of((i == 0) ? "small" : "large");
    match_left_t left;
    match_left_init(&left, tuple_of(size, both, both,
      [](size_t) { return true; }));
    size_t before = left.work;
    DO(take_pairs(&left, 3, size, type_of("c1"), both));
    EXPECT_EQ((size_t)8, ast_childcount(own(match_left_type(&left, &opt))));
    used[i] = before - left.work;
    match_left_free(&left);
  }

  EXPECT_GT(used[1], used[0] * 3);
}

// The last case leaves only what the earlier ones don't take any value of. So
// the parts that the earlier cases would make are never needed.
TEST_F(MatchLeftTest, LaterCaseIsSubtractedFirst)
{
  DO(compile_types());
  const size_t size = 28;
  ast_t* both = typeexpr_of(TK_UNIONTYPE, {"c0", "c1"});
  ast_t* match_type = own(ast_from(program, TK_TUPLETYPE));
  ast_t* last = own(ast_from(program, TK_TUPLETYPE));
  ast_append(match_type, ast_dup(typeexpr_of(TK_UNIONTYPE,
    {"c0", "c1", "c2"})));
  ast_append(last, ast_dup(both));

  for(size_t i = 0; i < size; i++)
  {
    ast_append(match_type, ast_dup(both));
    ast_append(last, ast_dup(both));
  }

  match_left_t left;
  match_left_init(&left, match_type);
  ast_t* the_case = case_node();

  for(size_t i = 0; i < (size / 2); i++)
  {
    ast_t* case_type = own(ast_from(program, TK_TUPLETYPE));
    ast_append(case_type, ast_dup(both));

    for(size_t j = 0; j < size; j++)
      ast_append(case_type, ast_dup(((j / 2) == i) ? type_of("c0") : both));

    take_case(&left, the_case, case_type);
  }

  take_case(&left, the_case, last);
  ast_t* type = own(match_left_type(&left, &opt));
  EXPECT_GT(left.work, (size_t)0);
  ASSERT_EQ((size_t)1, ast_childcount(type));
  EXPECT_TRUE(ast_id(ast_child(ast_child(type))) == TK_NOMINAL);
  match_left_free(&left);
}
