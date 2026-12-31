#include <gtest/gtest.h>
#include <algorithm>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <platform.h>
#include <pkg/package.h>
#include <pkg/program.h>
#include <type/overlap.h>
#include <type/reify.h>
#include <type/subtype.h>
#include <type/typealias.h>
#include <type/typeparam.h>
#include <../libponyrt/mem/pool.h>
#include <vector>
#include "ponyassert.h"
#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

// Runs the query in both argument orders and asserts that each gives
// `expected`.
#define OVERLAP_BOTH(expected, a, b) \
  ASSERT_TRUE(both_orders(OVERLAP_##expected, a, b))

// What one could_overlap call gave: its result, its five counts, and whether
// it reached a limit.
struct OverlapRun
{
  overlap_t result;
  size_t steps;
  size_t validations;
  size_t occurs_visits;
  size_t scans;
  size_t nodes;
  bool hit;

  size_t total() const
  {
    return steps + validations + occurs_visits + scans + nodes;
  }

  bool operator==(const OverlapRun& other) const
  {
    return (result == other.result) && (hit == other.hit) &&
      (steps == other.steps) && (validations == other.validations) &&
      (occurs_visits == other.occurs_visits) && (scans == other.scans) &&
      (nodes == other.nodes);
  }

  std::string describe() const
  {
    const char* names[] = {"NO", "MAYBE", "INDETERMINATE"};
    std::ostringstream out;
    out << names[result] << (hit ? " at the limit" : "") << ", counts "
      << steps << " " << validations << " " << occurs_visits << " " << scans
      << " " << nodes;
    return out.str();
  }
};

static OverlapRun run_overlap(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  OverlapRun r;
  r.result = could_overlap(a, b, opt);
  r.steps = overlap_step_count();
  r.validations = overlap_validation_count();
  r.occurs_visits = overlap_occurs_visit_count();
  r.scans = overlap_scan_count();
  r.nodes = overlap_node_count();
  r.hit = overlap_limit_hit();
  return r;
}

// Shuffles the n items at `items` with `rng`. The standard leaves the
// algorithm of std::shuffle and of the standard distributions to each
// library, but fixes mt19937's output, so this shuffle, which uses only that
// output, gives one order with every standard library.
template <typename T>
static void seeded_shuffle(T* items, size_t n, std::mt19937* rng)
{
  for(size_t i = n; i > 1; i--)
    std::swap(items[i - 1], items[(*rng)() % i]);
}

// The order of n items in variant `variant` of the list numbered `list`.
// Variant 0 keeps the order. Each variant below n! is the next permutation
// in lexicographic order, so a list of up to three items takes every order
// in the first six variants. Each later variant shuffles the list with a
// generator seeded by the variant and the list.
static std::vector<size_t> variant_order(size_t n, size_t variant,
  size_t list)
{
  std::vector<size_t> order(n);

  for(size_t i = 0; i < n; i++)
    order[i] = i;

  size_t permutations = 1;

  for(size_t i = 2; (i <= n) && (permutations <= variant); i++)
    permutations *= i;

  if(variant < permutations)
  {
    for(size_t v = 0; v < variant; v++)
      std::next_permutation(order.begin(), order.end());

    return order;
  }

  std::mt19937 rng((uint32_t)((variant * 7919) + list));
  seeded_shuffle(order.data(), n, &rng);
  return order;
}

// Writes each `<<|a;b;c>>` in `src` as the union and each `<<&a;b;c>>` as
// the intersection of its members, in the order of the variant. A member can
// hold more of them. Numbers each list from *list on.
static std::string expand_alternatives(const std::string& src,
  size_t variant, size_t* list)
{
  std::string out;
  size_t i = 0;

  while(i < src.size())
  {
    if((src.compare(i, 3, "<<|") != 0) && (src.compare(i, 3, "<<&") != 0))
    {
      out += src[i++];
      continue;
    }

    char op = src[i + 2];
    size_t depth = 1;
    size_t j = i + 3;
    size_t start = j;
    std::vector<std::string> members;

    while((depth > 0) && (j < src.size()))
    {
      if(src.compare(j, 2, "<<") == 0)
      {
        depth++;
        j += 3;
      } else if(src.compare(j, 2, ">>") == 0) {
        depth--;

        if(depth == 0)
          members.push_back(src.substr(start, j - start));

        j += 2;
      } else {
        if((src[j] == ';') && (depth == 1))
        {
          members.push_back(src.substr(start, j - start));
          start = j + 1;
        }

        j++;
      }
    }

    size_t own = (*list)++;

    for(std::string& m : members)
      m = expand_alternatives(m, variant, list);

    std::vector<size_t> order = variant_order(members.size(), variant, own);
    out += "(";

    for(size_t k = 0; k < order.size(); k++)
    {
      if(k > 0)
        out += std::string(" ") + op + " ";

      out += members[order[k]];
    }

    out += ")";
    i = j;
  }

  return out;
}

static bool starts_with(const std::string& s, const char* prefix)
{
  return s.compare(0, strlen(prefix), prefix) == 0;
}

static bool is_method_line(const std::string& line)
{
  return starts_with(line, "  fun ") || starts_with(line, "  new ") ||
    starts_with(line, "  be ");
}

// The name of the method declared on `line`.
static std::string method_line_name(const std::string& line)
{
  size_t i = line.find_first_of(' ', 2) + 1;
  const char* caps[] = {"ref ", "box ", "val ", "iso ", "trn ", "tag ", "@"};

  for(const char* cap : caps)
  {
    if(line.compare(i, strlen(cap), cap) == 0)
      i += strlen(cap);
  }

  size_t end = line.find_first_of("[(", i);
  return line.substr(i, end - i);
}

// Variant `variant` of the program `src` (see check_every_order). A `use`
// of a package stays first and in its place, and the FFI declarations follow
// in another order.
static std::string variant_source(const std::string& src, size_t variant)
{
  size_t list = 0;
  std::string text = expand_alternatives(src, variant, &list);
  std::vector<std::string> uses;
  std::vector<std::vector<std::string>> blocks;
  std::istringstream in(text);
  std::string line;

  std::vector<std::string> ffi_uses;

  while(std::getline(in, line))
  {
    if(line.empty())
      continue;

    if(starts_with(line, "use @"))
      ffi_uses.push_back(line);
    else if(starts_with(line, "use "))
      uses.push_back(line);
    else if(line[0] != ' ')
      blocks.push_back({line});
    else
      blocks.back().push_back(line);
  }

  std::vector<std::string> rendered;

  for(const std::vector<std::string>& block : blocks)
  {
    std::string out = block[0] + "\n";
    std::vector<std::string> names;
    std::vector<std::string> groups;
    std::string* current = NULL;

    for(size_t i = 1; i < block.size(); i++)
    {
      const std::string& l = block[i];

      if(is_method_line(l))
      {
        std::string name = method_line_name(l);
        size_t g = std::find(names.begin(), names.end(), name) - names.begin();

        if(g == names.size())
        {
          names.push_back(name);
          groups.push_back("");
        }

        current = &groups[g];
        *current += l + "\n";
      } else if(starts_with(l, "    ") && (current != NULL)) {
        *current += l + "\n";
      } else {
        current = NULL;
        out += l + "\n";
      }
    }

    for(size_t g : variant_order(groups.size(), variant, list++))
      out += groups[g];

    rendered.push_back(out);
  }

  std::string out;

  for(const std::string& u : uses)
    out += u + "\n";

  for(size_t u : variant_order(ffi_uses.size(), variant, list++))
    out += ffi_uses[u] + "\n";

  for(size_t b : variant_order(rendered.size(), variant, list++))
    out += rendered[b];

  return out;
}

class OverlapTest : public PassTest
{
protected:
  virtual void TearDown()
  {
    overlap_set_work_limit(0);
    PassTest::TearDown();
  }

  // The constraint, as written, of the type parameter that is the type of
  // `name`. An `&` in a constraint can combine types that can't be members of
  // one intersection type, such as classes and type parameters. The compiler
  // gives such an intersection to the engine as one of a query's two types
  // when it combines the members of an iftype condition.
  ast_t* constraint_of(const char* name)
  {
    ast_t* type = type_of(name);
    pony_assert((type != NULL) && (ast_id(type) == TK_TYPEPARAMREF));
    return ast_childidx((ast_t*)ast_data(type), 1);
  }

  static const char* result_name(overlap_t r)
  {
    switch(r)
    {
      case OVERLAP_NO: return "NO";
      case OVERLAP_MAYBE: return "MAYBE";
      case OVERLAP_INDETERMINATE: return "INDETERMINATE";
    }

    return "?";
  }

  ::testing::AssertionResult both_orders(overlap_t expected, const char* a,
    const char* b)
  {
    ast_t* ta = type_of(a);
    ast_t* tb = type_of(b);

    if((ta == NULL) || (tb == NULL))
      return ::testing::AssertionFailure() << "no type for " << a << " or "
        << b;

    overlap_t ab = could_overlap(ta, tb, &opt);
    overlap_t ba = could_overlap(tb, ta, &opt);

    if((ab == expected) && (ba == expected))
      return ::testing::AssertionSuccess();

    return ::testing::AssertionFailure() << a << " vs " << b << ": "
      << result_name(ab) << ", reversed " << result_name(ba) << ", expected "
      << result_name(expected);
  }

  // Both orders give `expected`, and each reaches the work limit or work
  // budget exactly when `hit` is true.
  ::testing::AssertionResult both_orders_stop(overlap_t expected,
    const char* a, const char* b, bool hit)
  {
    ast_t* ta = type_of(a);
    ast_t* tb = type_of(b);

    if((ta == NULL) || (tb == NULL))
      return ::testing::AssertionFailure() << "no type for " << a << " or "
        << b;

    overlap_t ab = could_overlap(ta, tb, &opt);
    bool hit_ab = overlap_limit_hit();
    overlap_t ba = could_overlap(tb, ta, &opt);
    bool hit_ba = overlap_limit_hit();

    if((ab == expected) && (ba == expected) && (hit_ab == hit) &&
      (hit_ba == hit))
      return ::testing::AssertionSuccess();

    return ::testing::AssertionFailure() << a << " vs " << b << ": "
      << result_name(ab) << (hit_ab ? " at the limit" : "") << ", reversed "
      << result_name(ba) << (hit_ba ? " at the limit" : "") << ", expected "
      << result_name(expected) << (hit ? " at the limit" : "");
  }

  // Whether check_every_order also compares the order of the anonymous
  // definitions (see anonymous_order).
  bool compare_anonymous = false;

  struct MethodSearch
  {
    ast_t* method;
    size_t position;
    bool found;
  };

  static void find_method(void* env, ast_t* method, size_t position)
  {
    MethodSearch* s = (MethodSearch*)env;

    if(method == s->method)
    {
      s->position = position;
      s->found = true;
    }
  }

  // Sets *position to the position of `method` among the methods of `def`
  // that have its name. False when `method` isn't a method of `def`.
  static bool method_position(ast_t* def, ast_t* method, size_t* position)
  {
    MethodSearch s = {method, 0, false};
    program_method_positions(def, find_method, &s);
    *position = s.position;
    return s.found;
  }

  // A name for the anonymous definition `def` that doesn't use its hygienic
  // name, which changes when earlier declarations move: where the compiler
  // made it, and its text.
  std::string anonymous_label(ast_t* def)
  {
    const anon_key_t* k = program_anon_key(def);
    std::ostringstream out;
    ast_t* e = k->enclosing;

    if(ast_id(e) == TK_MODULE)
    {
      out << "package " << overlap_package_key(e, &opt);
    } else if(program_anon_key(e) != NULL) {
      out << "(" << anonymous_label(e) << ")";
    } else {
      out << ast_name(ast_child(e));
    }

    size_t position = 0;

    if(anon_slot_has_method(k->slot))
      EXPECT_TRUE(method_position(e, k->method, &position));

    out << "/" << k->slot << "/" << ((k->name != NULL) ? k->name : "") << "/"
      << position << "/" << k->index << "/" << ast_nice_name(ast_child(def));

    for(ast_t* m = ast_child(ast_childidx(def, 4)); m != NULL;
      m = ast_sibling(m))
    {
      ast_t* first = (ast_id(m) == TK_METHODGROUP) ? ast_child(m) : m;

      if(ast_id(first) == TK_FUN)
        out << " " << ast_name(ast_childidx(first, 1));
    }

    return out.str();
  }

  // The labels of the anonymous definitions of the program, sorted, with a
  // label that two definitions share listed twice.
  std::vector<std::string> anonymous_labels()
  {
    std::vector<std::string> labels;

    for(ast_t* m = ast_child(program); m != NULL; m = ast_sibling(m))
    {
      for(ast_t* f = ast_child(m); f != NULL; f = ast_sibling(f))
      {
        for(ast_t* d = ast_child(f); d != NULL; d = ast_sibling(d))
        {
          if(program_anon_key(d) != NULL)
            labels.push_back(anonymous_label(d));
        }
      }
    }

    std::sort(labels.begin(), labels.end());
    return labels;
  }

  // For each pair of anonymous definitions of the program, by label, the
  // sign of overlap_cmp_type on nominal types that name them. A label that
  // two definitions share is left out. Two definitions with one key would
  // compare by address, and a query that compares them stops at a limit, so
  // a query on each pair must stop at none.
  std::map<std::string, int> anonymous_order()
  {
    std::map<std::string, ast_t*> defs;
    std::vector<std::string> shared;

    for(ast_t* m = ast_child(program); m != NULL; m = ast_sibling(m))
    {
      for(ast_t* f = ast_child(m); f != NULL; f = ast_sibling(f))
      {
        for(ast_t* d = ast_child(f); d != NULL; d = ast_sibling(d))
        {
          if(program_anon_key(d) == NULL)
            continue;

          std::string label = anonymous_label(d);

          if(defs.count(label) > 0)
            shared.push_back(label);

          defs[label] = d;
        }
      }
    }

    for(const std::string& label : shared)
      defs.erase(label);

    std::vector<std::pair<std::string, ast_t*>> types;

    for(auto& d : defs)
    {
      ast_t* n = ast_from(d.second, TK_NOMINAL);
      ast_append(n, ast_from(d.second, TK_NONE));
      ast_append(n, ast_from_string(d.second, ast_name(ast_child(d.second)),
        opt.strtab));
      ast_append(n, ast_from(d.second, TK_NONE));
      ast_append(n, ast_from(d.second, TK_VAL));
      ast_append(n, ast_from(d.second, TK_NONE));
      ast_setdata(n, d.second);
      types.push_back({d.first, n});
    }

    std::map<std::string, int> order;
    overlap_set_work_limit(0);

    for(size_t i = 0; i < types.size(); i++)
    {
      for(size_t j = i + 1; j < types.size(); j++)
      {
        std::string pair = types[i].first + " vs " + types[j].first;
        int c = overlap_cmp_type(types[i].second, types[j].second, &opt);
        order[pair] = (c < 0) ? -1 : ((c > 0) ? 1 : 0);
        OverlapRun r = run_overlap(types[i].second, types[j].second, &opt);
        EXPECT_FALSE(r.hit) << pair << ": " << r.describe();
      }
    }

    for(auto& t : types)
      ast_free_unattached(t.second);

    return order;
  }

  // Compiles `variants` variants of the program `src`. A variant puts in
  // another order the declarations, the FFI declarations, the methods of
  // each declaration, except that the methods of one name keep their order,
  // and the members of each union and intersection written as `<<|a;b>>` or
  // `<<&a;b>>`. A provides list is an intersection. Each declaration starts
  // at a line with no indent, and each method takes one line, or more with a
  // deeper indent. Variant 0 keeps the order as written. With
  // compare_anonymous, every variant must also give each pair of anonymous
  // definitions the same order as variant 0.
  //
  // Runs each query in both argument orders with no work limit, at each of
  // `limits`, and at a third and two thirds of the work the query takes in
  // variant 0 with no limit. Every variant and argument order must give the
  // same result, counts and limit_hit as variant 0. Sets `first` to the runs
  // of variant 0 with no limit, in the order of the queries.
  void check_every_order(const std::string& src,
    const std::vector<std::pair<std::string, std::string>>& queries,
    size_t variants, const std::vector<size_t>& limits = {},
    std::vector<OverlapRun>* first = NULL)
  {
    std::vector<std::vector<size_t>> query_limits(queries.size());
    std::vector<std::vector<OverlapRun>> expected(queries.size());
    std::map<std::string, int> expected_order;

    for(size_t v = 0; v < variants; v++)
    {
      std::string vs = variant_source(src, v);
      DO(test_compile(vs.c_str(), "expr"));

      if(compare_anonymous)
      {
        std::map<std::string, int> order = anonymous_order();

        if(v == 0)
          expected_order = order;

        ASSERT_EQ(expected_order.size(), order.size()) << "variant " << v;

        for(auto& e : expected_order)
          ASSERT_EQ(e.second, order[e.first]) << e.first << ", variant " << v
            << "\nvariant source:\n" << vs;
      }

      for(size_t q = 0; q < queries.size(); q++)
      {
        ast_t* a = type_of(queries[q].first.c_str());
        ast_t* b = type_of(queries[q].second.c_str());
        ASSERT_NE((void*)NULL, a) << queries[q].first;
        ASSERT_NE((void*)NULL, b) << queries[q].second;

        if(v == 0)
        {
          overlap_set_work_limit(0);
          OverlapRun r = run_overlap(a, b, &opt);

          if(first != NULL)
            first->push_back(r);

          query_limits[q] = {0, r.total() / 3, (2 * r.total()) / 3};
          query_limits[q].insert(query_limits[q].end(), limits.begin(),
            limits.end());
        }

        for(size_t l = 0; l < query_limits[q].size(); l++)
        {
          size_t limit = query_limits[q][l];

          if((l > 0) && (limit == 0))
            continue;

          overlap_set_work_limit(limit);

          for(size_t order = 0; order < 2; order++)
          {
            OverlapRun r = (order == 0) ? run_overlap(a, b, &opt) :
              run_overlap(b, a, &opt);

            if(expected[q].size() <= l)
              expected[q].resize(l + 1, r);

            ASSERT_TRUE(r == expected[q][l]) << queries[q].first << " vs "
              << queries[q].second << ", variant " << v << ", "
              << ((order == 0) ? "as written" : "reversed") << ", limit "
              << limit << ": " << r.describe() << ", variant 0 gave "
              << expected[q][l].describe() << "\nvariant source:\n" << vs;
          }
        }
      }
    }

    overlap_set_work_limit(0);
  }

  // Compiles each program in `srcs` in `variants` variants (see
  // check_every_order), and runs the query `a` against `b` in both argument
  // orders with no work limit. Each run must give `expected` and not set
  // overlap_limit_hit, which the guard and the limit on recursive bindings
  // don't set. Only the results are compared, so the programs can differ in
  // names or in the order of lambda types, which changes the work.
  void check_one_result(overlap_t expected,
    const std::vector<std::string>& srcs, const char* a, const char* b,
    size_t variants)
  {
    overlap_set_work_limit(0);

    for(size_t s = 0; s < srcs.size(); s++)
    {
      for(size_t v = 0; v < variants; v++)
      {
        std::string vs = variant_source(srcs[s], v);
        DO(test_compile(vs.c_str(), "expr"));

        for(size_t order = 0; order < 2; order++)
        {
          OverlapRun r = (order == 0) ?
            run_overlap(type_of(a), type_of(b), &opt) :
            run_overlap(type_of(b), type_of(a), &opt);

          ASSERT_TRUE((r.result == expected) && !r.hit) << a << " vs " << b
            << ", program " << s << ", variant " << v << ", "
            << ((order == 0) ? "as written" : "reversed") << ": "
            << r.describe() << ", expected " << result_name(expected)
            << "\nvariant source:\n" << vs;
        }
      }
    }
  }
};

// Each of the five counts of `large` is at most `factor` times the same count
// of `small`, or at most `factor` where the count of `small` is 0.
static ::testing::AssertionResult counts_within(const OverlapRun& large,
  const OverlapRun& small, size_t factor)
{
  const char* names[] = {"steps", "validations", "occurs visits", "scans",
    "nodes"};
  size_t l[] = {large.steps, large.validations, large.occurs_visits,
    large.scans, large.nodes};
  size_t s[] = {small.steps, small.validations, small.occurs_visits,
    small.scans, small.nodes};

  for(size_t i = 0; i < 5; i++)
  {
    if(l[i] > (factor * std::max(s[i], (size_t)1)))
      return ::testing::AssertionFailure() << names[i] << " grew from "
        << s[i] << " to " << l[i] << ", more than " << factor << " times";
  }

  return ::testing::AssertionSuccess();
}

// Closed types with different type arguments, alone and as type arguments of
// an open pair.
TEST_F(OverlapTest, ClosedTypeArgumentsDiffer)
{
  const char* src =
    "class Box[T]\n"
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A](box_u8: Box[U8], box_string: Box[String],\n"
    "    pair_a_u8: Pair[A, U8], pair_a_string: Pair[A, String],\n"
    "    box_u8_again: Box[U8])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_u8", "box_string");
  OVERLAP_BOTH(NO, "pair_a_u8", "pair_a_string");
  OVERLAP_BOTH(MAYBE, "box_u8", "box_u8_again");
}

// A type argument that holds no type parameter is the same type as another
// only when each is a subtype of the other. U8 is a subtype of
// `(U8 | String)`, but not the other way round.
TEST_F(OverlapTest, ClosedTypeArgumentsCheckBothDirections)
{
  const char* src =
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A](l: Pair[A, U8], r: Pair[A, (U8 | String)])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "l", "r");
}

// A closed alias is unfolded to decompose its union.
TEST_F(OverlapTest, ClosedAliasUnion)
{
  const char* src =
    "class Foo\n"
    "class Box[T]\n"
    "type JT is (F64 | I64 | Bool | None | String | Foo)\n"

    "interface Test\n"
    "  fun z(jt: JT, s: String, u8: U8, box_jt: Box[JT],\n"
    "    box_inline: Box[(F64 | I64 | Bool | None | String | Foo)])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "jt", "s");
  OVERLAP_BOTH(NO, "jt", "u8");
  OVERLAP_BOTH(MAYBE, "box_jt", "box_inline");
}

// Two different classes, closed and open.
TEST_F(OverlapTest, DistinctConcreteDefinitions)
{
  const char* src =
    "class C1\n"
    "class C2\n"
    "class Box[T]\n"
    "class Wrap[T]\n"

    "interface Test\n"
    "  fun z[A, B](c1: C1, c2: C2, box_a: Box[A], wrap_b: Wrap[B],\n"
    "    box_b: Box[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "c1", "c2");
  OVERLAP_BOTH(NO, "box_a", "wrap_b");
  OVERLAP_BOTH(MAYBE, "box_a", "box_b");
}

// A tuple against a tuple of another arity, a class, a trait, or an
// interface with methods.
TEST_F(OverlapTest, TupleAgainstOtherShapes)
{
  const char* src =
    "class C1\n"
    "class Box[T]\n"
    "trait T1\n"
    "  fun f(): U8\n"
    "interface I1\n"
    "  fun f(): U8\n"

    "interface Test\n"
    "  fun z[A](two: (U8, String), three: (U8, String, U8),\n"
    "    two_a: (A, U8), three_a: (A, U8, U8), c1: C1, box_a: Box[A],\n"
    "    two_a_string: (A, String),\n"
    "    t1: T1, i1: I1, two_same: (U8, String))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "two", "three");
  OVERLAP_BOTH(NO, "two_a", "three_a");
  OVERLAP_BOTH(NO, "two", "c1");
  OVERLAP_BOTH(NO, "two_a", "box_a");
  OVERLAP_BOTH(NO, "two", "t1");
  OVERLAP_BOTH(NO, "two_a", "t1");
  OVERLAP_BOTH(NO, "two", "i1");
  OVERLAP_BOTH(NO, "two_a", "i1");
  OVERLAP_BOTH(MAYBE, "two", "two_same");
  OVERLAP_BOTH(MAYBE, "two", "two_a_string");
}

// The tuple rules at invariant positions and in method results: a tuple
// against a tuple of another arity, a tuple against a class, and a class
// against a tuple.
TEST_F(OverlapTest, TupleRulesInTypeArgumentsAndResults)
{
  const char* src =
    "class C1\n"
    "class Box[T]\n"
    "class CT[A]\n"
    "  fun f(): (A, U8) => error\n"
    "interface IC\n"
    "  fun f(): C1\n"
    "interface I3\n"
    "  fun f(): (U8, U8, U8)\n"
    "class CC[A]\n"
    "  fun f(): Box[A] => error\n"
    "interface ITup\n"
    "  fun f(): (U8, U8)\n"

    "interface Test\n"
    "  fun z[A](box_tuple_a: Box[(A, U8)], box_three: Box[(U8, U8, U8)],\n"
    "    box_c1: Box[C1], ct_a: CT[A], ic: IC, i3: I3, cc_a: CC[A],\n"
    "    itup: ITup)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_tuple_a", "box_three");
  OVERLAP_BOTH(NO, "box_tuple_a", "box_c1");
  OVERLAP_BOTH(NO, "ct_a", "ic");
  OVERLAP_BOTH(NO, "ct_a", "i3");
  OVERLAP_BOTH(NO, "cc_a", "itup");
}

// Binding A to a type that holds A only through tuple elements needs an
// infinite type, directly, through a binding, or through an alias.
TEST_F(OverlapTest, OccursThroughTupleOnly)
{
  const char* src =
    "class Box[T]\n"
    "class Pair[X, Y]\n"
    "type TupleOf[Z] is (Z, U8)\n"

    "interface Test\n"
    "  fun z[A, X, Y](box_a: Box[A], box_tuple_a: Box[(A, U8)],\n"
    "    pair_xx: Pair[X, X], pair_tuple_y_y: Pair[(Y, U8), Y],\n"
    "    pair_xy: Pair[X, Y], pair_tuple_y_x: Pair[(Y, U8), X],\n"
    "    box_alias_a: Box[TupleOf[A]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_a", "box_tuple_a");
  OVERLAP_BOTH(NO, "pair_xx", "pair_tuple_y_y");
  OVERLAP_BOTH(NO, "pair_xy", "pair_tuple_y_x");
  OVERLAP_BOTH(NO, "box_a", "box_alias_a");
}

// An occurrence under a union or an intersection on a tuple path can be
// absorbed: `(Any tag, U8)` solves `A = ((A | Any tag), U8)`, since
// `((Any tag, U8) | Any tag)` is `Any tag`.
TEST_F(OverlapTest, OccursThroughUnionOnTuplePath)
{
  const char* src =
    "class Box[T]\n"
    "class Pair[X, Y]\n"
    "interface E\n"
    "trait Tr[T]\n"

    "interface Test\n"
    "  fun z[A, B, X, Y](box_a: Box[A],\n"
    "    box_any: Box[((A | Any tag), U8)], box_b: Box[((A | B), U8)],\n"
    "    box_e: Box[((A | E), U8)], box_isect: Box[((Tr[A] & E), U8)],\n"
    "    pair_xx: Pair[X, X], pair_any_y: Pair[((Y | Any tag), U8), Y])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_any");
  OVERLAP_BOTH(MAYBE, "box_a", "box_b");
  OVERLAP_BOTH(MAYBE, "box_a", "box_e");
  OVERLAP_BOTH(MAYBE, "pair_xx", "pair_any_y");

  // The engine doesn't prove an occurrence under an intersection rigid.
  OVERLAP_BOTH(MAYBE, "box_a", "box_isect");
}

// A trait or an interface is never the same type as a class, and an
// interface is never a subtype of a trait.
TEST_F(OverlapTest, AbstractUnderConcreteOrTrait)
{
  const char* src =
    "class C1\n"
    "class CG[X]\n"
    "class Box[T]\n"
    "trait T1\n"
    "trait TG[X]\n"
    "trait TF[X]\n"
    "  fun f(): X\n"
    "interface I1\n"
    "  fun f(): U8\n"
    "interface IG[X]\n"
    "  fun f(): X\n"

    "interface Test\n"
    "  fun z[A, B](box_t1: Box[T1], box_c1: Box[C1], box_i1: Box[I1],\n"
    "    box_tg_a: Box[TG[A]], box_cg_b: Box[CG[B]], box_ig_a: Box[IG[A]],\n"
    "    box_tg_b: Box[TG[B]], box_tf_b: Box[TF[B]], t1: T1, c1: C1)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_t1", "box_c1");
  OVERLAP_BOTH(NO, "box_tg_a", "box_cg_b");
  OVERLAP_BOTH(NO, "box_i1", "box_t1");
  OVERLAP_BOTH(NO, "box_ig_a", "box_tg_b");
  OVERLAP_BOTH(NO, "t1", "c1");

  // The interface has the trait's method, so only the rule that an interface
  // is never a subtype of a trait gives NO.
  OVERLAP_BOTH(NO, "box_ig_a", "box_tf_b");
}

// Two different traits or interfaces at a value position: one class can
// provide both.
TEST_F(OverlapTest, TwoAbstractTypesAtValuePosition)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U8\n"
    "interface I1\n"
    "  fun f(): U8\n"
    "class C is T1\n"
    "  fun f(): U8 => 0\n"
    "trait TG[X]\n"
    "interface IG[X]\n"
    "  fun f(): X\n"

    "interface Test\n"
    "  fun z[A, B](t1: T1, i1: I1, tg_a: TG[A], ig_b: IG[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "t1", "i1");
  OVERLAP_BOTH(MAYBE, "tg_a", "ig_b");
}

// A value of a type parameter's type is a value of its constraint, so it can
// have another type that overlaps the constraint without being a supertype
// of it: X can be CTW.
TEST_F(OverlapTest, ConstrainedTypeParameterAtValuePosition)
{
  const char* src =
    "trait TW\n"
    "class CTW is TW\n"

    "interface Test\n"
    "  fun z[X: TW](x: X, ctw: CTW)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "x", "ctw");
}

// An intersection at a value position needs a value of every member: C
// provides T1 but not T2, and CG provides T1 but not T2 for any type argument.
TEST_F(OverlapTest, IntersectionAtValuePosition)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is T1\n"
    "class CG[X] is T1\n"
    "class C12 is (T1 & T2)\n"

    "interface Test\n"
    "  fun z[A](t1_t2: (T1 & T2), c: C, cg_a: CG[A], c12: C12)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "t1_t2", "c");
  OVERLAP_BOTH(NO, "t1_t2", "cg_a");
  OVERLAP_BOTH(MAYBE, "t1_t2", "c12");
}

// Two unions as type arguments are the same type when each is a subtype of
// the other. Their members don't pair up one by one: A can be
// `(U8 | String)`.
TEST_F(OverlapTest, UnionTypeArgumentsAsSets)
{
  const char* src =
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A](box_a_u8: Box[(A | U8)], box_u8_string: Box[(U8 | String)],\n"
    "    box_u8: Box[U8])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a_u8", "box_u8_string");
  OVERLAP_BOTH(MAYBE, "box_a_u8", "box_u8");
}

// A struct or a `\nosupertype\` type against another definition, under an
// interface or `Any`, and a bare type against a non-bare one.
TEST_F(OverlapTest, StructNosupertypeAndBareness)
{
  const char* src =
    "struct S1\n"
    "struct SG[X]\n"
    "class C1\n"
    "class Box[T]\n"
    "class \\nosupertype\\ NS[X]\n"
    "interface I1\n"
    "  fun f(): U8\n"
    "class CBare[A]\n"
    "  fun f(): @{(A): None} ? => error\n"
    "interface IAny\n"
    "  fun f(): Any ?\n"

    "interface Test\n"
    "  fun z[A](s1: S1, c1: C1, sg_a: SG[A], box_a: Box[A], any: Any,\n"
    "    ns_a: NS[A], ns_u8: NS[U8], bare: @{(): None}, i1: I1,\n"
    "    bare_a: @{(A): None}, c_bare: CBare[A], i_any: IAny)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "s1", "c1");
  OVERLAP_BOTH(NO, "sg_a", "box_a");
  OVERLAP_BOTH(NO, "sg_a", "any");
  OVERLAP_BOTH(NO, "s1", "any");
  OVERLAP_BOTH(NO, "ns_a", "box_a");
  OVERLAP_BOTH(NO, "ns_a", "any");
  OVERLAP_BOTH(NO, "ns_u8", "any");
  OVERLAP_BOTH(NO, "bare", "i1");
  OVERLAP_BOTH(NO, "bare_a", "i1");

  // `Any` has no methods, so only bareness keeps the bare result type from
  // being a subtype of it.
  OVERLAP_BOTH(NO, "c_bare", "i_any");
}

// A type argument for a type parameter without a type in its constraint can't
// be a bare type, but it can be a tuple with one in it.
TEST_F(OverlapTest, BareTypeAndCapabilitySet)
{
  const char* src =
    "interface Test\n"
    "  fun z[A: #share, B: Any #share, C: (#share & Any)](a: A, b: B, c: C,\n"
    "    bare: @{(): None}, pair: (@{(): None}, U8),\n"
    "    nested: ((@{(): None}, U8), U8), a_pair: (A, U8))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "a", "bare");
  OVERLAP_BOTH(MAYBE, "a", "pair");
  OVERLAP_BOTH(MAYBE, "a", "nested");
  OVERLAP_BOTH(NO, "a_pair", "pair");
  OVERLAP_BOTH(MAYBE, "a_pair", "nested");
  OVERLAP_BOTH(NO, "b", "bare");
  OVERLAP_BOTH(NO, "b", "pair");
  OVERLAP_BOTH(NO, "c", "bare");
  OVERLAP_BOTH(NO, "c", "pair");
}

// A bare type and a `Pointer` never overlap, whatever the type argument is.
TEST_F(OverlapTest, BareTypeAndPointer)
{
  const char* src =
    "class CB[A]\n"
    "  fun f(): @{(A): None} ? => error\n"
    "interface IP[B]\n"
    "  fun f(): Pointer[B] ?\n"

    "interface Test\n"
    "  fun z[A, B](cb_a: CB[A], ip_b: IP[B], ip_none: IP[None],\n"
    "    ip_u8: IP[U8], bare: @{(): None}, bare_a: @{(A): None},\n"
    "    ptr_none: Pointer[None], ptr_b: Pointer[B], ptr_u8: Pointer[U8])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "cb_a", "ip_b");
  OVERLAP_BOTH(NO, "cb_a", "ip_none");
  OVERLAP_BOTH(NO, "cb_a", "ip_u8");
  OVERLAP_BOTH(NO, "bare", "ptr_none");
  OVERLAP_BOTH(NO, "bare_a", "ptr_b");
  OVERLAP_BOTH(NO, "bare_a", "ptr_u8");
}

// One value has two bare types only if one is a subtype of the other for some
// type arguments.
TEST_F(OverlapTest, TwoBareTypes)
{
  const char* src =
    "class C\n"
    "class G[A: Any #any*]\n"

    "interface Test\n"
    "  fun z[A](plain: @{(): None}, same: @{(): None}, u8: @{(U8): None},\n"
    "    result: @{(): U8}, a: @{(A): None},\n"
    "    c_ref: @{(C ref): None}, c_box: @{(C box): None},\n"
    "    c_union: @{((C val | C box)): None},\n"
    "    a_union: @{((A | C box)): None},\n"
    "    eph: @{(): C iso^}, no_eph: @{(): C iso},\n"
    "    in_eph: @{({(): C iso^}): None}, in_no_eph: @{({(): C iso}): None},\n"
    "    a_eph: @{(A): C iso^}, a_no_eph: @{(A): C iso},\n"
    "    arg_eph: @{(G[C iso^]): None}, arg_no_eph: @{(G[C iso]): None})";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "plain", "same");
  OVERLAP_BOTH(NO, "plain", "u8");
  OVERLAP_BOTH(NO, "plain", "result");
  OVERLAP_BOTH(NO, "c_ref", "c_box");

  // These are subtypes of each other, but not statically equivalent.
  OVERLAP_BOTH(NO, "c_box", "c_union");

  // A can be C box or C val.
  OVERLAP_BOTH(MAYBE, "a_union", "c_box");
  OVERLAP_BOTH(MAYBE, "a_union", "c_union");

  OVERLAP_BOTH(NO, "arg_eph", "arg_no_eph");

  // A can be U8.
  OVERLAP_BOTH(MAYBE, "a", "u8");
  OVERLAP_BOTH(NO, "a", "plain");

  OVERLAP_BOTH(NO, "eph", "no_eph");
  OVERLAP_BOTH(NO, "in_eph", "in_no_eph");

  // No value has both types, but the check doesn't compare a ^ in a signature
  // with a type parameter.
  OVERLAP_BOTH(MAYBE, "a_eph", "a_no_eph");
}

// A class against an interface whose method it lacks or can't match in
// shape.
TEST_F(OverlapTest, MethodShapeMismatch)
{
  const char* src =
    "class CMissing[A]\n"
    "  fun f(): A => error\n"
    "interface IMissing[B]\n"
    "  fun g(): B\n"

    "class CNew[A]\n"
    "  new create() => None\n"
    "interface INew[B]\n"
    "  fun create(): B\n"

    "class CParams[A]\n"
    "  fun f(x: A) => None\n"
    "interface IParams[B]\n"
    "  fun f()\n"

    "class CTypeParams[A]\n"
    "  fun f[Q](): A => error\n"
    "interface ITypeParams[B]\n"
    "  fun f(): B\n"

    "class CGroup[A]\n"
    "  fun f(): U8 ? => error\n"
    "  fun f(): U8 iftype A <: U8 ? => error\n"
    "interface IGroup[B]\n"
    "  fun f(): B\n"

    "primitive PBare[A]\n"
    "  fun @f(x: U32) => None\n"
    "interface IBare[B]\n"
    "  fun f(x: U32)\n"

    "interface Test\n"
    "  fun z[A, B](c_missing: CMissing[A], i_missing: IMissing[B],\n"
    "    c_missing_u8: CMissing[U8], i_missing_u8: IMissing[U8],\n"
    "    c_new: CNew[A], i_new: INew[B], c_params: CParams[A],\n"
    "    i_params: IParams[B], c_type_params: CTypeParams[A],\n"
    "    i_type_params: ITypeParams[B], c_group: CGroup[A],\n"
    "    i_group: IGroup[B], p_bare: PBare[A], i_bare: IBare[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "c_missing", "i_missing");
  OVERLAP_BOTH(NO, "c_missing_u8", "i_missing_u8");
  OVERLAP_BOTH(NO, "c_new", "i_new");
  OVERLAP_BOTH(NO, "c_params", "i_params");
  OVERLAP_BOTH(NO, "c_type_params", "i_type_params");
  OVERLAP_BOTH(NO, "c_group", "i_group");
  OVERLAP_BOTH(NO, "p_bare", "i_bare");
}

// Parameters are contravariant: the class's method can take more than the
// interface's method passes, never less.
TEST_F(OverlapTest, ParameterContravariance)
{
  const char* src =
    "class CP[A]\n"
    "  fun f(x: (U8 | String)): A => error\n"
    "interface IP[B]\n"
    "  fun f(x: U8): B\n"
    "class CQ[A]\n"
    "  fun f(x: U8) => None\n"
    "interface IQ[B]\n"
    "  fun f(x: (U8 | String))\n"

    "interface Test\n"
    "  fun z[A, B](cp_a: CP[A], ip_b: IP[B], cq_a: CQ[A], iq_b: IQ[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cp_a", "ip_b");
  OVERLAP_BOTH(NO, "cq_a", "iq_b");
}

// A method that can't fail satisfies an interface method that can, never the
// other way round.
TEST_F(OverlapTest, PartialityDirection)
{
  const char* src =
    "class CNP[A]\n"
    "  fun f(): A => error\n"
    "interface IP[B]\n"
    "  fun f(): B ?\n"
    "class CP[A]\n"
    "  fun f(): A ? => error\n"
    "interface INP[B]\n"
    "  fun f(): B\n"

    "interface Test\n"
    "  fun z[A, B](cnp_a: CNP[A], ip_b: IP[B], cp_a: CP[A], inp_b: INP[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cnp_a", "ip_b");
  OVERLAP_BOTH(NO, "cp_a", "inp_b");
}

// A class that lists a trait can still be a subtype of an interface through
// its methods.
TEST_F(OverlapTest, StructuralAlongsideProvides)
{
  const char* src =
    "trait TW\n"
    "class CP2[A] is TW\n"
    "  fun f(): U8 => 0\n"
    "interface IE\n"
    "  fun f(): U8\n"

    "interface Test\n"
    "  fun z[A](cp2_a: CP2[A], ie: IE)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cp2_a", "ie");
}

// A method that the class lacks gives NO before any method's types are
// compared, even when an earlier method of the interface leads to a chain
// that grows without end.
TEST_F(OverlapTest, MissingMethodBeforeExpansiveMethod)
{
  const char* src =
    "class Box[T]\n"
    "class CE[A]\n"
    "  fun e(): CE[Box[A]] ? => error\n"
    "interface IE[A]\n"
    "  fun e(): IE[Box[A]] ?\n"
    "  fun missing(): U8\n"
    "interface IM[A]\n"
    "  fun missing(): U8\n"

    "interface Test\n"
    "  fun z[A](ce_a: CE[A], ie_a: IE[A], im_a: IM[A])";

  TEST_COMPILE(src);

  // An interface with the missing method alone needs no comparison of
  // types. Finding the missing method first keeps IE within twice that work;
  // comparing `e` first counts more.
  OverlapRun missing_only = run_overlap(type_of("ce_a"), type_of("im_a"), &opt);
  ASSERT_EQ(OVERLAP_NO, missing_only.result);
  OverlapRun reversed = run_overlap(type_of("im_a"), type_of("ce_a"), &opt);
  ASSERT_EQ(OVERLAP_NO, reversed.result);
  overlap_set_work_limit(2 * std::max(missing_only.total(), reversed.total()));
  ASSERT_TRUE(both_orders_stop(OVERLAP_NO, "ce_a", "ie_a", false));
}

// An interface that lists a trait doesn't make its implementers subtypes
// of the trait (ponylang/ponyc#7832), and isn't a subtype of the trait
// itself: CR's f returns such an interface where JT's returns the trait.
TEST_F(OverlapTest, TraitOnlyThroughInterfaceProvides)
{
  const char* src =
    "trait T\n"
    "interface IT is T\n"
    "class CI[A] is IT\n"
    "class CT[A] is T\n"
    "interface ITX[X] is T\n"
    "class CR[A]\n"
    "  fun f(): ITX[A] ? => error\n"
    "interface JT\n"
    "  fun f(): T ?\n"

    "interface Test\n"
    "  fun z[A](ci_a: CI[A], ci_u8: CI[U8], t: T, ct_a: CT[A], cr_a: CR[A],\n"
    "    jt: JT)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "ci_a", "t");
  OVERLAP_BOTH(NO, "ci_u8", "t");
  OVERLAP_BOTH(MAYBE, "ct_a", "t");
  OVERLAP_BOTH(NO, "cr_a", "jt");
}

// A class whose provides list has one trait and an interface is compared with
// a trait through its trait entry alone. With one alternative, the binding of
// A to U8 that the entry forces stays for the rest of the query.
TEST_F(OverlapTest, SingleTraitEntryBindingIsForced)
{
  const char* src =
    "trait T[X]\n"
    "trait T2\n"
    "interface I\n"
    "interface IT is T2\n"
    "class C[A] is (T[A] & I)\n"
    "class CI[A] is (T[A] & IT)\n"
    "class K[X]\n"
    "  fun f(): CI[X] => CI[X]\n"
    "  fun g(): X ? => error\n"
    "interface J\n"
    "  fun f(): T[U8]\n"
    "  fun g(): String ?\n"

    "interface Test\n"
    "  fun z[A](c_a: (C[A], A), t_u8: (T[U8], String), k_a: K[A], j: J)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "c_a", "t_u8");
  OVERLAP_BOTH(NO, "k_a", "j");
}

// A binding that breaks the type parameter's constraint.
TEST_F(OverlapTest, ConstraintViolation)
{
  const char* src =
    "class Box[T]\n"
    "class Wrap[T]\n"

    "interface Test\n"
    "  fun z[S: String val, A](box_wrap_s: Box[Wrap[S]],\n"
    "    box_wrap_u8: Box[Wrap[U8]], box_wrap_string: Box[Wrap[String]],\n"
    "    box_wrap_a: Box[Wrap[A]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_wrap_s", "box_wrap_u8");
  OVERLAP_BOTH(MAYBE, "box_wrap_s", "box_wrap_string");
  OVERLAP_BOTH(MAYBE, "box_wrap_s", "box_wrap_a");
}

// Linking two classes keeps the constraints of both on the root. Unifying A
// with B links them, and then B can't be U8, because A must be a String.
TEST_F(OverlapTest, LinkKeepsConstraints)
{
  const char* src =
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[B, A: String val](l: Pair[A, A], r: Pair[B, U8])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "l", "r");
}

// ponylang/ponyc#7974: type parameters constrained by the same class with
// different type arguments.
TEST_F(OverlapTest, SameClassConstraints)
{
  const char* src =
    "class Wrap[X]\n"
    "class Box[X]\n"

    "interface Test\n"
    "  fun z[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y], C: Wrap[U8],\n"
    "    D: (Wrap[X] | None), E: Array[X], F: Array[Y]]\n"
    "    (box_a: Box[A], box_b: Box[B], box_c: Box[C], box_d: Box[D],\n"
    "     box_b_none: Box[(B | None)], box_e: Box[E], box_f: Box[F])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_b");
  OVERLAP_BOTH(MAYBE, "box_a", "box_c");
  OVERLAP_BOTH(MAYBE, "box_d", "box_b_none");
  OVERLAP_BOTH(MAYBE, "box_e", "box_f");

  // A can't be `(B | None)`: None isn't a Wrap[X].
  OVERLAP_BOTH(NO, "box_a", "box_b_none");
}

// ponylang/ponyc#7096 and the shape in its comments.
TEST_F(OverlapTest, TypeParameterInSuperPosition)
{
  const char* src =
    "interface Empty\n"
    "trait Bar[T]\n"
    "class Box[T]\n"
    "class Wrap[T]\n"

    "interface Test\n"
    "  fun z[A, X: Any val, W: Wrap[X]](box_bar_u32: Box[Bar[U32]],\n"
    "    box_isect: Box[(Bar[A] & Empty)], box_w: Box[W],\n"
    "    box_wrap_u8: Box[Wrap[U8]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_bar_u32", "box_isect");
  OVERLAP_BOTH(MAYBE, "box_w", "box_wrap_u8");
}

// ponylang/ponyc#7973: a class whose methods return subtypes of what the
// interface's methods return.
TEST_F(OverlapTest, StructuralCovariantResults)
{
  const char* src =
    "class MyIter[T] is Iterator[T]\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): T ? => error\n"

    "interface Src[T]\n"
    "  fun get(): Iterator[T]\n"

    "class C[T]\n"
    "  fun get(): MyIter[T] => MyIter[T]\n"

    // The shape of Array and ReadSeq in the standard library.
    "class ArrValues[A, B]\n"
    "  new create() => None\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): A ? => error\n"
    "class Arr[A]\n"
    "  fun values(): ArrValues[A, this->Arr[A]]^ =>\n"
    "    ArrValues[A, this->Arr[A]]\n"
    "interface RSeq[B]\n"
    "  fun values(): Iterator[this->B]^\n"

    "interface Test\n"
    "  fun z[A: Any val, B: Any val](arr_a: Arr[A] val, rseq_b: RSeq[B] val,\n"
    "    c_a: C[A], src_b: Src[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "arr_a", "rseq_b");
  OVERLAP_BOTH(MAYBE, "c_a", "src_b");
}

// ponylang/ponyc#7972: an arrow counts as its right side.
TEST_F(OverlapTest, ArrowCountsAsRightSide)
{
  const char* src =
    "class Pair[X, Y]\n"

    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A: Any val, B: Any val](pair_a: Pair[A, box->A],\n"
    "    pair_b: Pair[box->B, B], box_a: Box[A],\n"
    "    box_arrow_union: Box[(box->A | U8)])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "pair_a", "pair_b");

  // The occurs check also counts an arrow as its right side: `A` can be
  // `(box->A | U8)` when A is a union that holds U8.
  OVERLAP_BOTH(MAYBE, "box_a", "box_arrow_union");
}

// Each arm of a union starts from the same substitution: the first arm's
// binding of A to U8 must not make the second arm fail.
TEST_F(OverlapTest, UnionArmsStartFromSameState)
{
  const char* src =
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A](pair_a_string: Pair[A, String],\n"
    "    arms: (Pair[U8, U8] | Pair[String, String]))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "pair_a_string", "arms");
}

// ponylang/ponyc#7833 and the sibling-union shape: an occurrence under a type
// argument can be satisfied by a recursive alias, so it gives MAYBE.
TEST_F(OverlapTest, OccursUnderTypeArgument)
{
  const char* src =
    "interface WrapI[X]\n"
    "  fun f(): X\n"
    "class Box[T]\n"
    "class Wrap[T]\n"
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A: Any #read, B: Con #read](box_a: Box[A],\n"
    "    box_tree: Box[(None | Array[A])],\n"
    "    box_tree2: Box[Array[(None | A)]], box_iface: Box[WrapI[A]],\n"
    "    box_b: Box[B], box_origin: Box[B->String box],\n"
    "    box_origin_array: Box[Array[B->String box]], box_rhs: Box[B->A],\n"
    "    box_wrap_tuple: Box[(Wrap[A], U8)], box_wrap: Box[Wrap[A]],\n"
    "    box_sibling: Box[Pair[A, (A | U8)]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_tree");
  OVERLAP_BOTH(MAYBE, "box_a", "box_tree2");
  OVERLAP_BOTH(MAYBE, "box_a", "box_iface");
  OVERLAP_BOTH(MAYBE, "box_b", "box_origin");

  // The occurs check looks only at the right side of an arrow, also inside a
  // type argument, so it doesn't count the B on the left.
  OVERLAP_BOTH(MAYBE, "box_b", "box_origin_array");
  OVERLAP_BOTH(MAYBE, "box_a", "box_rhs");
  OVERLAP_BOTH(MAYBE, "box_a", "box_wrap_tuple");
  OVERLAP_BOTH(MAYBE, "box_a", "box_wrap");
  OVERLAP_BOTH(MAYBE, "box_a", "box_sibling");
}

// A generic class pattern against a trait or interface operand: each side
// can be a subtype of the other.
TEST_F(OverlapTest, GenericClassAgainstAbstractOperand)
{
  const char* src =
    "trait T[X]\n"
    "class Box[X] is T[X]\n"
    "interface I[X]\n"
    "  fun get(): X\n"
    "class Cell[X: Any val]\n"
    "  let _x: X\n"
    "  new create(x: X) => _x = x\n"
    "  fun get(): X => _x\n"

    "interface Test\n"
    "  fun z[A: Any val](t_u8: (T[U8] | None), box_a: Box[A],\n"
    "    i_u8: (I[U8] | None), cell_a: Cell[A])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "t_u8", "box_a");
  OVERLAP_BOTH(MAYBE, "i_u8", "cell_a");
}

// An intersection against an interface is compared with its members'
// combined methods: neither member alone has both.
TEST_F(OverlapTest, IntersectionCombinedMethods)
{
  const char* src =
    "interface I1[X]\n"
    "  fun a(): X ?\n"
    "interface I2[X]\n"
    "  fun b(): X ?\n"
    "interface I[X]\n"
    "  fun a(): X ?\n"
    "  fun b(): X ?\n"
    "class K[A]\n"
    "  fun f(x: I[A]) => None\n"
    "interface J[A]\n"
    "  fun f(x: (I1[A] & I2[A]))\n"
    "class KU[A]\n"
    "  fun f(x: (I[A] | U8)) => None\n"

    "interface Test\n"
    "  fun z[A](k_a: K[A], j_a: J[A], ku_a: KU[A])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "k_a", "j_a");

  // Against a union, the whole intersection is compared with each member of
  // the union, not only each member of the intersection.
  OVERLAP_BOTH(MAYBE, "ku_a", "j_a");
}

// A type parameter constrained by an intersection with an unbound type
// parameter can be any subtype of the other members: X can be J, and so can Y.
TEST_F(OverlapTest, IntersectionWithUnboundTypeParameter)
{
  const char* src =
    "class Box[T]\n"
    "interface I1\n"
    "  fun f(): U8\n"
    "interface J\n"
    "  fun f(): U8\n"
    "  fun g(): U8\n"

    "interface Test\n"
    "  fun z[X, Y: (I1 & X)](box_y: Box[Y], box_j: Box[J])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_y", "box_j");
}

// A NO found in a position that names a method type parameter holds for
// every instantiation of it: `(A, U8)` is never a subtype of `(A, String)`.
TEST_F(OverlapTest, NoAtMethodTypeParameterPosition)
{
  const char* src =
    "class CW[X]\n"
    "  fun m[A](x: (A, String), y: X): None => None\n"
    "interface IW\n"
    "  fun m[A](x: (A, U8), y: U8): None\n"

    "interface Test\n"
    "  fun z[B](cw: CW[B], iw: IW)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "cw", "iw");
}

// In a remembered key, a placeholder stands for the method type parameters
// of the comparisons in progress, and matches only them. The union arm
// `K2[A2]` against `J2[A1]` fails with A1 bound to U8 and A2 to String, which
// stores `A1 <: A2` as NO. K's method m then compares B with B, for the
// method type parameter B, which holds. If B matched the stored A1 and A2,
// that comparison would give NO.
TEST_F(OverlapTest, PlaceholderMatchesOnlyMethodTypeParameters)
{
  const char* src =
    "class Pair[X, Y]\n"
    "class K2[X]\n"
    "  fun h(x: X) => None\n"
    "  fun h2() => None\n"
    "interface EH\n"
    "  fun h2()\n"
    "interface J2[Y]\n"
    "  fun h(x: Y)\n"
    "class K[Z]\n"
    "  fun m[B](x: B) => None\n"
    "interface J\n"
    "  fun m[B](x: B)\n"

    "interface Test\n"
    "  fun z[A1, A2](left: (Pair[A1, A2], K2[A2], K[A1]),\n"
    "    right: (Pair[U8, String], (J2[A1] | EH), J))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "left", "right");
}

// `Wrap[String iso^]` and `Wrap[String iso]` are different types, also at run
// time, so no value has both. `A!` can be `A`.
TEST_F(OverlapTest, EphemeralInTypeArguments)
{
  const char* src =
    "class Wrap[X: #any*]\n"

    "interface Test\n"
    "  fun z[A](eph: Wrap[String iso^], plain: Wrap[String iso],\n"
    "    aliased: Wrap[A!], unaliased: Wrap[A],\n"
    "    union_eph: Wrap[(String iso^ | U8)],\n"
    "    union_plain: Wrap[(String iso | U8)],\n"
    "    tuple_eph: Wrap[(String iso^, U8)],\n"
    "    tuple_plain: Wrap[(String iso, U8)])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "eph", "plain");
  OVERLAP_BOTH(MAYBE, "aliased", "unaliased");
  OVERLAP_BOTH(NO, "union_eph", "union_plain");
  OVERLAP_BOTH(NO, "tuple_eph", "tuple_plain");
}

// `!` on `iso` or `trn` changes the capability: `String iso!` is
// `String tag`, and `String trn!` is `String box`.
TEST_F(OverlapTest, AliasedCapabilityInTypeArguments)
{
  const char* src =
    "class Wrap[X]\n"

    "interface Test\n"
    "  fun z(iso_alias: Wrap[String iso!], tag_plain: Wrap[String tag],\n"
    "    trn_alias: Wrap[String trn!], box_plain: Wrap[String box])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "iso_alias", "tag_plain");
  OVERLAP_BOTH(MAYBE, "trn_alias", "box_plain");
}

// Two type arguments with different capabilities are different types, also
// beside a type parameter, inside a tuple or a union, or with a type parameter
// inside.
TEST_F(OverlapTest, CapabilitiesInTypeArguments)
{
  const char* src =
    "class Pair[X, Y]\n"
    "class Wrap[X]\n"
    "type S is String\n"

    "interface Test\n"
    "  fun z[A, B](pair_a_iso: Pair[A, String iso],\n"
    "    pair_u8_val: Pair[U8, String val],\n"
    "    pair_u8_iso: Pair[U8, String iso],\n"
    "    pair_alias: Pair[A, S iso],\n"
    "    tuple_a_iso: (A, Pair[U8, String iso]),\n"
    "    tuple_u8_val: (U8, Pair[U8, String val]),\n"
    "    in_tuple_iso: Pair[A, (String iso, U8)],\n"
    "    in_tuple_val: Pair[U8, (String val, U8)],\n"
    "    in_open_tuple_iso: Pair[A, (String iso, B)],\n"
    "    in_union_iso: Pair[A, (String iso | None)],\n"
    "    in_union_val: Pair[U8, (String val | None)],\n"
    "    nested_iso: Pair[A, Wrap[String iso]],\n"
    "    nested_val: Pair[U8, Wrap[String val]],\n"
    "    open_iso: Pair[A, Wrap[B] iso],\n"
    "    open_val: Pair[U8, Wrap[U8] val])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "pair_u8_iso", "pair_u8_val");
  OVERLAP_BOTH(NO, "tuple_a_iso", "tuple_u8_val");
  OVERLAP_BOTH(NO, "pair_a_iso", "pair_u8_val");
  OVERLAP_BOTH(NO, "pair_alias", "pair_u8_val");
  OVERLAP_BOTH(NO, "in_tuple_iso", "in_tuple_val");
  OVERLAP_BOTH(NO, "in_open_tuple_iso", "in_tuple_val");
  OVERLAP_BOTH(NO, "in_union_iso", "in_union_val");
  OVERLAP_BOTH(NO, "nested_iso", "nested_val");
  OVERLAP_BOTH(NO, "open_iso", "open_val");

  OVERLAP_BOTH(MAYBE, "pair_a_iso", "pair_u8_iso");
  OVERLAP_BOTH(MAYBE, "pair_alias", "pair_u8_iso");
}

// A binding can name the type parameter with another capability than the type
// parameter itself has: A! is a tag if A is an iso.
TEST_F(OverlapTest, CapabilitiesOfABinding)
{
  const char* src =
    "class C\n"
    "class Pair[X, Y]\n"
    "class Wrap[X]\n"

    "interface Test\n"
    "  fun z[A](a: Pair[A, A!], aliased: Pair[C iso, C tag],\n"
    "    in_wrap: Pair[Wrap[A], Wrap[A!]],\n"
    "    wrap_aliased: Pair[Wrap[C trn], Wrap[C box]],\n"
    "    below: Pair[A, A], differs: Pair[Wrap[C ref], Wrap[C val]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "a", "aliased");
  OVERLAP_BOTH(MAYBE, "in_wrap", "wrap_aliased");
  OVERLAP_BOTH(NO, "below", "differs");
}

// The capability of these type arguments isn't known, or differs only in a way
// that the runtime descriptor or the type checker doesn't show.
TEST_F(OverlapTest, CapabilitiesInTypeArgumentsThatCanBeTheSame)
{
  const char* src =
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A, B: Con #read](u8_iso: Pair[U8, String iso],\n"
    "    iso_aliased: Pair[A, String iso!], u8_tag: Pair[U8, String tag],\n"
    "    view: Pair[A, B->String ref], u8_val: Pair[U8, String val],\n"
    "    param: Pair[A, B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "iso_aliased", "u8_tag");
  OVERLAP_BOTH(MAYBE, "view", "u8_val");
  OVERLAP_BOTH(MAYBE, "param", "u8_iso");
  OVERLAP_BOTH(MAYBE, "param", "u8_val");
}

// An iso! is a tag, and a trn! is a box. Any other two capabilities make two
// different type arguments, also when an alias of the one has the other.
TEST_F(OverlapTest, CapabilitiesThatAreTheSameTypeArgument)
{
  struct
  {
    const char* caps[2];
    overlap_t expected;
  } pairs[] = {
    {{"iso!", "tag"}, OVERLAP_MAYBE}, {{"trn!", "box"}, OVERLAP_MAYBE},
    {{"iso", "tag"}, OVERLAP_NO}, {{"val", "tag"}, OVERLAP_NO},
    {{"trn", "box"}, OVERLAP_NO}, {{"iso!", "iso"}, OVERLAP_NO},
    {{"iso!", "val"}, OVERLAP_NO}, {{"trn!", "trn"}, OVERLAP_NO},
    {{"iso^", "iso"}, OVERLAP_NO}, {{"trn^", "trn"}, OVERLAP_NO}};
  const char* args[] = {"C %", "S %", "(C % | None)", "(C %, U8)",
    "(I % & J %)", "Opt[C %]"};

  for(auto& pair : pairs)
  {
    for(const char* arg : args)
    {
      std::string types[2];

      for(size_t i = 0; i < 2; i++)
      {
        types[i] = arg;
        size_t at;

        while((at = types[i].find('%')) != std::string::npos)
          types[i].replace(at, 1, pair.caps[i]);
      }

      std::string src = "class C\n"
        "interface I\n"
        "  fun i()\n"
        "interface J\n"
        "  fun j()\n"
        "type S is C\n"
        "type Opt[X: Any #any*] is (X | None)\n"
        "class Pair[X, Y: Any #any*]\n"

        "interface Test\n"
        "  fun z[A](a: Pair[A, " + types[0] + "], b: Pair[U8, " + types[1] +
        "])\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
      ast_t* a = type_of("a");
      ast_t* b = type_of("b");
      EXPECT_EQ(pair.expected, could_overlap(a, b, &opt));
      EXPECT_EQ(pair.expected, could_overlap(b, a, &opt));
    }
  }
}

// `this` in a `fun box` is a ref, a val or a box, so a view through it can
// have only some capabilities.
TEST_F(OverlapTest, CapabilitiesOfViewsInTypeArguments)
{
  const char* src =
    "class Inner\n"
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A, B: Con #read](\n"
    "    this_ref: Pair[A, this->Inner ref],\n"
    "    this_iso: Pair[A, this->Inner iso],\n"
    "    this_val: Pair[A, this->Inner val],\n"
    "    is_iso: Pair[U8, Inner iso], is_trn: Pair[U8, Inner trn],\n"
    "    is_ref: Pair[U8, Inner ref], is_val: Pair[U8, Inner val],\n"
    "    is_box: Pair[U8, Inner box], is_tag: Pair[U8, Inner tag],\n"
    "    param_ref: Pair[A, B->Inner ref])";

  TEST_COMPILE(src);

  struct
  {
    const char* view;
    overlap_t expected[6];
  } tests[] = {
    // iso, trn, ref, val, box, tag
    {"this_ref", {OVERLAP_NO, OVERLAP_NO, OVERLAP_MAYBE, OVERLAP_MAYBE,
      OVERLAP_MAYBE, OVERLAP_NO}},
    {"this_iso", {OVERLAP_MAYBE, OVERLAP_NO, OVERLAP_NO, OVERLAP_MAYBE,
      OVERLAP_NO, OVERLAP_MAYBE}},
    {"this_val", {OVERLAP_NO, OVERLAP_NO, OVERLAP_NO, OVERLAP_MAYBE,
      OVERLAP_NO, OVERLAP_NO}},
    {"param_ref", {OVERLAP_MAYBE, OVERLAP_MAYBE, OVERLAP_MAYBE, OVERLAP_MAYBE,
      OVERLAP_MAYBE, OVERLAP_MAYBE}}};
  const char* others[] = {"is_iso", "is_trn", "is_ref", "is_val", "is_box",
    "is_tag"};

  for(auto& test : tests)
  {
    for(size_t i = 0; i < 6; i++)
    {
      SCOPED_TRACE(std::string(test.view) + " " + others[i]);
      EXPECT_TRUE(both_orders(test.expected[i], test.view, others[i]));
    }
  }
}

// An alias reference's own `^` keeps two types apart, like a nominal type's.
TEST_F(OverlapTest, EphemeralAliasReference)
{
  const char* src =
    "class Wrap[X: #any*]\n"
    "type S is String\n"

    "interface Test\n"
    "  fun z(alias_eph: Wrap[S iso^], eph: Wrap[String iso^],\n"
    "    plain: Wrap[String iso], alias_plain: Wrap[S iso],\n"
    "    nested_eph: Wrap[Wrap[S iso^]],\n"
    "    nested_plain: Wrap[Wrap[String iso]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "alias_eph", "eph");
  OVERLAP_BOTH(MAYBE, "alias_plain", "plain");
  OVERLAP_BOTH(NO, "alias_eph", "plain");
  OVERLAP_BOTH(NO, "alias_eph", "alias_plain");
  OVERLAP_BOTH(NO, "nested_eph", "nested_plain");
}

// `^` inside an alias body counts like `^` written in place, also through
// another alias, and when the pair holds a type parameter elsewhere.
TEST_F(OverlapTest, EphemeralInAliasBody)
{
  const char* src =
    "class Wrap[X: #any*]\n"
    "class Box[T]\n"
    "type SE is String iso^\n"
    "type WSE is Wrap[SE]\n"

    "interface Test\n"
    "  fun z[A](wrap_se: Wrap[SE], wrap_eph: Wrap[String iso^],\n"
    "    wrap_iso: Wrap[String iso],\n"
    "    box_wse: Box[WSE], box_wrap_iso: Box[Wrap[String iso]],\n"
    "    box_se_a: Box[(A, Wrap[SE])], box_eph_a: Box[(A, Wrap[String iso^])])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "wrap_se", "wrap_eph");
  OVERLAP_BOTH(NO, "wrap_se", "wrap_iso");
  OVERLAP_BOTH(NO, "wrap_eph", "wrap_iso");
  OVERLAP_BOTH(NO, "box_wse", "box_wrap_iso");
  OVERLAP_BOTH(MAYBE, "box_se_a", "box_eph_a");
}

// A difference inside an alias that refers to itself counts, and so does one
// beside many iso types.
TEST_F(OverlapTest, OneDifferenceInRecursiveAliasOrBesideManyIsos)
{
  const char* src =
    "class C\n"
    "class Wrap[X: #any*]\n"
    "class Pair[X: #any*, Y: #any*]\n"
    "type Rec[X: #any*] is (X | Wrap[Rec[X]])\n"
    "type Same[X: #any*] is (X | Wrap[Same[X]])\n"
    "type Nine is (C iso, C iso, C iso, C iso, C iso, C iso, C iso, C iso,\n"
    "  C iso)\n"

    "interface Test\n"
    "  fun z(rec_iso: Wrap[Rec[C iso]], rec_eph: Wrap[Rec[C iso^]],\n"
    "    same_iso: Wrap[Same[C iso]],\n"
    "    nine_ref: Pair[Nine, C ref], nine_val: Pair[Nine, C val],\n"
    "    nine_iso: Pair[Nine, C iso], nine_eph: Pair[Nine, C iso^])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "rec_iso", "rec_eph");
  OVERLAP_BOTH(MAYBE, "rec_iso", "same_iso");
  OVERLAP_BOTH(NO, "rec_eph", "same_iso");
  OVERLAP_BOTH(NO, "nine_ref", "nine_val");
  OVERLAP_BOTH(NO, "nine_iso", "nine_eph");
  OVERLAP_BOTH(MAYBE, "nine_iso", "nine_iso");
}

// A type parameter constrained by a type that names it can be instantiated,
// so a binding that meets the constraint only through an occurrence under a
// type argument gives MAYBE.
TEST_F(OverlapTest, SelfReferentialConstraints)
{
  const char* src =
    "class Node[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[X: Node[Node[X]], Y: Node[Node[Y]], P: Node[P], Q: Node[Q]]\n"
    "    (box_x: Box[X], box_node_y: Box[Node[Y]], box_p: Box[P],\n"
    "     box_node_q: Box[Node[Q]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_x", "box_node_y");
  OVERLAP_BOTH(MAYBE, "box_p", "box_node_q");
}

// A sub method with an extra trailing parameter that has a default.
TEST_F(OverlapTest, TrailingDefaultParameter)
{
  const char* src =
    "class CD[A]\n"
    "  fun f(x: U8 = 0): A => error\n"
    "class CN[A]\n"
    "  fun f(x: U8): A => error\n"
    "interface ID[B]\n"
    "  fun f(): B\n"

    "interface Test\n"
    "  fun z[A, B](cd_a: CD[A], cn_a: CN[A], id_b: ID[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cd_a", "id_b");
  OVERLAP_BOTH(NO, "cn_a", "id_b");
}

// A sub method with fewer parameters, an extra parameter whose default is
// `__loc`, which the caller fills in, and an extra parameter of a bare
// method all give NO. With a trailing default, the shared parameters and the
// result are still compared.
TEST_F(OverlapTest, ParameterCounts)
{
  const char* src =
    "class CFew[A]\n"
    "  fun f(): A => error\n"
    "interface IMore[B]\n"
    "  fun f(x: U8): B\n"

    "interface val SourceLoc\n"
    "  fun file(): String\n"
    "  fun type_name(): String\n"
    "  fun method_name(): String\n"
    "  fun line(): USize\n"
    "  fun pos(): USize\n"
    "class CLoc[A]\n"
    "  fun f(loc: SourceLoc = __loc): A => error\n"
    "interface INone[B]\n"
    "  fun f(): B\n"

    "primitive PBare[A]\n"
    "  fun @f(x: U8 = 0): None => None\n"
    "interface IBare[B]\n"
    "  fun @f(): None\n"

    "class CDef[A]\n"
    "  fun f(x: U8 = 0): (A, String) => error\n"
    "interface IDef[B]\n"
    "  fun f(): (B, U8)\n"

    "interface Test\n"
    "  fun z[A, B](c_few: CFew[A], i_more: IMore[B], c_loc: CLoc[A],\n"
    "    i_none: INone[B], p_bare: PBare[A], i_bare: IBare[B],\n"
    "    c_def: CDef[A], i_def: IDef[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "c_few", "i_more");
  OVERLAP_BOTH(NO, "c_loc", "i_none");
  OVERLAP_BOTH(NO, "p_bare", "i_bare");
  OVERLAP_BOTH(NO, "c_def", "i_def");
}

// A method group matches when its default or any specialization can, and
// a guarded interface method with no default isn't compared.
TEST_F(OverlapTest, MethodGroups)
{
  const char* src =
    "class CM[A]\n"
    "  fun f(): U8 ? => error\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "interface IM[B]\n"
    "  fun f(): U8\n"

    "class CS[A]\n"
    "  fun f(): String => \"\"\n"
    "interface IL[B]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype B <: U8\n"

    "interface Test\n"
    "  fun z[A, B](cm_a: CM[A], im_b: IM[B], cs_a: CS[A], il_b: IL[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cm_a", "im_b");
  OVERLAP_BOTH(MAYBE, "cs_a", "il_b");
}

// subtype.c compares a method of the sub type with the method of an interface
// method group that the interface's type arguments pick: a specialization
// whose guard holds, or the default. So the sub type's method has to fail
// against every method of the group for a NO.
TEST_F(OverlapTest, InterfaceMethodGroups)
{
  const char* src =
    "class CN[A]\n"
    "  fun f(): None => None\n"
    "interface IW[B]\n"
    "  fun f(): (U8 | None)\n"
    "  fun f(): U8 iftype B <: U8\n"

    "class CP[A]\n"
    "  fun f(): U8 ? => error\n"
    "interface IG[B]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype B <: U8\n"

    "interface Test\n"
    "  fun z[A, B](cn_a: CN[A], iw_b: IW[B], cn_s: CN[String],\n"
    "    iw_s: IW[String], cp_a: CP[A], ig_b: IG[B], cp_u8: CP[U8],\n"
    "    ig_u8: IG[U8])";

  TEST_COMPILE(src);

  // The default is compared when the guard is false.
  ASSERT_TRUE(is_subtype_ignore_cap(type_of("cn_s"), type_of("iw_s"), NULL,
    &opt));
  OVERLAP_BOTH(MAYBE, "cn_a", "iw_b");
  OVERLAP_BOTH(MAYBE, "cn_s", "iw_s");

  ASSERT_FALSE(is_subtype_ignore_cap(type_of("cp_u8"), type_of("ig_u8"), NULL,
    &opt));
  OVERLAP_BOTH(NO, "cp_a", "ig_b");
  OVERLAP_BOTH(NO, "cp_u8", "ig_u8");
}

// Before PASS_VERIFY rejects an interface specialization whose signature
// doesn't satisfy its default's, subtype.c compares the sub type's method
// with that specialization when its guard holds. A sub type's method that
// fails against the default can satisfy the specialization, so the result
// isn't NO. The specialization differs from the default in its result, its
// partiality, its number of parameters, or its receiver capability.
TEST_F(OverlapTest, InterfaceSpecializationUnlikeDefault)
{
  const char* src =
    "interface IR[A]\n"
    "  fun f(): U8\n"
    "  fun f(): String iftype A <: U8\n"
    "class DR[X]\n"
    "  fun f(): String => \"\"\n"

    "interface IE[A]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: U8 ?\n"
    "class DE[X]\n"
    "  fun f(): U8 ? => error\n"

    "interface IP[A]\n"
    "  fun f(): U8\n"
    "  fun f(x: U8): U8 iftype A <: U8\n"
    "class DP[X]\n"
    "  fun f(x: U8): U8 => x\n"

    "interface IC[A]\n"
    "  fun f(): U8\n"
    "  fun ref f(): U8 iftype A <: U8\n"
    "class DC[X]\n"
    "  fun ref f(): U8 => 0\n"

    "interface Test\n"
    "  fun z[X, B](dr: DR[X], ir_u8: IR[U8], ir_b: IR[B], de: DE[X],\n"
    "    ie_u8: IE[U8], ie_b: IE[B], dp: DP[X], ip_u8: IP[U8], ip_b: IP[B],\n"
    "    dc: DC[X], ic_u8: IC[U8], ic_b: IC[B])";

  TEST_COMPILE(src);

  const char* pairs[][3] = {
    {"dr", "ir_u8", "ir_b"},
    {"de", "ie_u8", "ie_b"},
    {"dp", "ip_u8", "ip_b"},
    {"dc", "ic_u8", "ic_b"}
  };

  for(auto& p : pairs)
  {
    ASSERT_TRUE(is_subtype_ignore_cap(type_of(p[0]), type_of(p[1]), NULL,
      &opt)) << p[0] << " vs " << p[1];
    OVERLAP_BOTH(MAYBE, p[0], p[1]);
    OVERLAP_BOTH(MAYBE, p[0], p[2]);
  }
}

// A method can't be used in place of an interface's method if it needs a
// receiver that the interface's method doesn't. The type arguments don't
// matter.
TEST_F(OverlapTest, ReceiverCapabilities)
{
  const char* caps[] = {"ref", "box", "val", "tag"};

  // One row for each capability of C's method, and one column for each of the
  // interface's.
  bool fits[4][4] = {
    {true, false, false, false},
    {true, true, true, false},
    {false, false, true, false},
    {true, true, true, true}};

  for(size_t i = 0; i < 4; i++)
  {
    for(size_t j = 0; j < 4; j++)
    {
      std::string src = std::string("interface HasF[X]\n"
        "  fun ") + caps[j] + " f(x: X)\n"
        "class C[X]\n"
        "  fun " + caps[i] + " f(x: X) => None\n"
        "trait Other\n"

        "interface Test\n"
        "  fun z[A](c: C[A], i: HasF[A], both: (HasF[A] & Other))\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());

      if(fits[i][j])
        OVERLAP_BOTH(MAYBE, "c", "i");
      else
        OVERLAP_BOTH(NO, "c", "i");

      // C doesn't provide Other.
      OVERLAP_BOTH(NO, "c", "both");
    }
  }
}

// A constructor can be used in place of an interface's constructor if the
// object it makes has a capability that the interface's constructor allows.
TEST_F(OverlapTest, ConstructorCapabilities)
{
  const char* caps[] = {"iso", "ref", "val", "tag"};

  // One row for each capability of C's constructor, and one column for each of
  // the interface's.
  bool fits[4][4] = {
    {true, false, false, true},
    {false, true, false, true},
    {false, false, true, true},
    {false, false, false, true}};

  for(size_t i = 0; i < 4; i++)
  {
    for(size_t j = 0; j < 4; j++)
    {
      std::string src = std::string("interface HasNew[X]\n"
        "  new ") + caps[j] + " make(x: Array[X] tag)\n"
        "class C[X]\n"
        "  new " + caps[i] + " make(x: Array[X] tag) => None\n"

        "interface Test\n"
        "  fun z[A](c: C[A], i: HasNew[A])\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());

      if(fits[i][j])
        OVERLAP_BOTH(MAYBE, "c", "i");
      else
        OVERLAP_BOTH(NO, "c", "i");
    }
  }
}

// A `fun box` method can't be used in place of a behaviour, whose receiver is a
// tag, but a behaviour can be used in place of it.
TEST_F(OverlapTest, FunAndBehaviour)
{
  const char* src =
    "interface IBe\n"
    "  be f()\n"
    "class CTag[A]\n"
    "  fun tag f() => None\n"
    "class CBox[A]\n"
    "  fun box f() => None\n"
    "interface IFun\n"
    "  fun box f()\n"
    "actor ABe[X]\n"
    "  be f() => None\n"

    "interface Test\n"
    "  fun z[A](i_be: IBe tag, c_tag: CTag[A], i_fun: IFun tag,\n"
    "    a_be: ABe[A], c_box: CBox[A])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "c_tag", "i_be");
  OVERLAP_BOTH(MAYBE, "a_be", "i_fun");
  OVERLAP_BOTH(NO, "c_box", "i_be");
}

// A tuple is a subtype of an interface with no methods when each element is.
TEST_F(OverlapTest, TupleAgainstAny)
{
  const char* src =
    "struct S1\n"

    "interface Test\n"
    "  fun z[A](tuple_a: (A, U8), any: Any, tuple_s: (S1, U8))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "tuple_a", "any");
  OVERLAP_BOTH(NO, "tuple_s", "any");
}

// A method with a guard isn't a member of an interface for type arguments
// that make the guard false. So an interface whose methods all have guards
// can have no methods and hold a tuple, and an interface with a method group
// or a method that has no guard can't.
TEST_F(OverlapTest, TupleAgainstInterfaceWithGuardedMethods)
{
  // A tuple fits only an empty interface. An interface with a specialization
  // has its unguarded method too, so it is never empty.
  const char* src =
    "struct S1\n"
    "interface IE[B]\n"
    "interface IM[B]\n"
    "  fun g(): U8\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype B <: U8\n"
    "interface IMG[B]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype B <: U8\n"

    "interface Test\n"
    "  fun z[A, B](two: (U8, U8), two_a: (A, U8), tuple_s: (S1, U8),\n"
    "    aa: (A, A), ie_string: IE[String], ie_b: IE[B],\n"
    "    im_string: IM[String], im_b: IM[B], img_u8: IMG[U8],\n"
    "    img_b: IMG[B])";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype_ignore_cap(type_of("two"), type_of("ie_string"),
    NULL, &opt));
  OVERLAP_BOTH(MAYBE, "two", "ie_string");
  OVERLAP_BOTH(MAYBE, "two_a", "ie_b");
  OVERLAP_BOTH(NO, "two", "img_u8");
  OVERLAP_BOTH(NO, "tuple_s", "ie_b");
  OVERLAP_BOTH(NO, "aa", "im_b");
  OVERLAP_BOTH(NO, "aa", "im_string");
  OVERLAP_BOTH(NO, "aa", "img_b");
}

// An unbound type parameter as a sub type can be a subtype of more than its
// constraint shows: with the constraint T1, it can be `(T1 & T2)`, a subtype
// of T2. So the engine doesn't read the constraint, and gives MAYBE.
TEST_F(OverlapTest, UnboundTypeParameterAsSub)
{
  const char* src =
    "interface I1\n"
    "  fun f(): U8\n"
    "class Box[T]\n"
    "class CR[A]\n"
    "  fun f(): A => error\n"
    "interface IR\n"
    "  fun f(): I1\n"
    "interface IU\n"
    "  fun f(): (I1 | String)\n"
    "class C1\n"
    "class C2\n"
    "class CRC[A: C1]\n"
    "  fun f(): A => error\n"
    "interface IRC\n"
    "  fun f(): C2\n"

    "interface Test\n"
    "  fun z[A, R: C1](cr_a: CR[A], ir: IR, iu: IU,\n"
    "    box_union_a: Box[(A | U8)], box_union_i1: Box[(I1 | U8)],\n"
    "    crc_r: CRC[R], irc: IRC)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cr_a", "ir");
  OVERLAP_BOTH(MAYBE, "cr_a", "iu");
  OVERLAP_BOTH(MAYBE, "box_union_a", "box_union_i1");

  // No type that meets R's constraint C1 is a subtype of C2, but the engine
  // doesn't read the constraint here.
  OVERLAP_BOTH(MAYBE, "crc_r", "irc");
}

// A subtype of an unbound type parameter is a subtype of its constraint: U8
// is never a subtype of a B that is a String.
TEST_F(OverlapTest, UnboundTypeParameterAsSuper)
{
  const char* src =
    "class CU[A]\n"
    "  fun f(): U8 => 0\n"
    "interface IU[B: String val]\n"
    "  fun f(): B\n"
    "interface IA[B]\n"
    "  fun f(): B\n"

    "interface Test\n"
    "  fun z[A, B: String val, C](cu_a: CU[A], iu_b: IU[B], ia_c: IA[C])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "cu_a", "iu_b");
  OVERLAP_BOTH(MAYBE, "cu_a", "ia_c");
}

// Unifying two interfaces revisits the same pair through their methods; the
// revisit is assumed to hold.
TEST_F(OverlapTest, SameDefinitionRevisit)
{
  const char* src =
    "interface Rec1[X]\n"
    "  fun f(): Box[Rec1[X]]\n"
    "interface Rec2[X]\n"
    "  fun f(): Box[Rec2[X]]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A, B](box_rec1: Box[Rec1[A]], box_rec2: Box[Rec2[B]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_rec1", "box_rec2");
}

// Linking two type parameters that have no bindings checks no constraints, so
// type parameters constrained by different classes give MAYBE at an invariant
// position, though no type meets both constraints. A value can't be an
// instance of both classes.
TEST_F(OverlapTest, DistinctConstraintsAtInvariantPosition)
{
  const char* src =
    "class C1\n"
    "class C2\n"
    "class Box[X]\n"

    "interface Test\n"
    "  fun z[X: C1, A: C2](box_x: Box[X], box_a: Box[A], x: X, a: A)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_x", "box_a");
  OVERLAP_BOTH(NO, "x", "a");
}

// Shapes for which a proof that they never match lets an `iso` and a `ref`
// alias one object: ponylang/ponyc#7974 (`box_a` vs `box_b`), #7096 (`box_a`
// vs `box_wrap_u8`) and #7833 (`cell_c` vs `getter_c`). The engine must not
// prove them disjoint.
TEST_F(OverlapTest, MemoryHoleShapes)
{
  const char* src =
    "class Wrap[X]\n"
    "class Box[X]\n"
    "class Cell[A]\n"
    "  fun get(): A ? => error\n"
    "interface Getter[B]\n"
    "  fun get(): Wrap[B] ?\n"

    "interface Test\n"
    "  fun z[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y], C]\n"
    "    (box_a: Box[A], box_b: Box[B], box_wrap_u8: Box[Wrap[U8]],\n"
    "     cell_c: Cell[C], getter_c: Getter[C])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_b");
  OVERLAP_BOTH(MAYBE, "box_a", "box_wrap_u8");
  OVERLAP_BOTH(MAYBE, "cell_c", "getter_c");
}

// Structurally equal interfaces with different type arguments are the same
// type at an invariant position.
TEST_F(OverlapTest, PhantomInterface)
{
  const char* src =
    "interface Phantom[X]\n"
    "  fun f(): U8\n"
    "class Box[X]\n"

    "interface Test\n"
    "  fun z[A: I32 val](box_a: Box[Phantom[A]],\n"
    "    box_string: Box[Phantom[String val]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_string");
}

// A remembered result is used again only while the classes it read are in the
// same state. In the first arm, Q is linked with R and A, then A's binding
// fails its constraint, so the arm is NO. The second arm is satisfiable with
// R = Q = B = U8; if the first arm's results were used there because the
// classes looked the same, it would be NO too.
TEST_F(OverlapTest, RememberedResultNeedsSameState)
{
  const char* src =
    "class Box[T]\n"
    "class Triple[X, Y, Z]\n"

    "interface Test\n"
    "  fun z[R, Q, A: String val, B: U8 val]\n"
    "    (left: Triple[R, R, (Box[R] | Box[None])],\n"
    "     right_a_first: (Triple[Q, A, (Box[U8] | Box[None])] |\n"
    "       Triple[Q, B, (Box[U8] | Box[None])]),\n"
    "     right_b_first: (Triple[Q, B, (Box[U8] | Box[None])] |\n"
    "       Triple[Q, A, (Box[U8] | Box[None])]))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "left", "right_a_first");
  OVERLAP_BOTH(MAYBE, "left", "right_b_first");
}

// A remembered result that a query uses becomes part of what the query read.
// The two arms of `right` have the same second type argument,
// `(Box[U8] | Box[String])`, so the second arm meets results remembered in
// the first.
TEST_F(OverlapTest, RememberedResultReadsPropagate)
{
  const char* src =
    "class Box[T]\n"
    "class Box2[T]\n"
    "class Quad[W, X, Y, Z]\n"

    "interface Test\n"
    "  fun z[X]\n"
    "    (left: Quad[X, (Box[X] | Box[String] | Box[U8]),\n"
    "       (Box2[X] | Box2[String] | Box2[U8] | Box2[None]), X],\n"
    "     right: (Quad[String, (Box[U8] | Box[String]),\n"
    "         (Box2[U8] | Box2[None]), U8] |\n"
    "       Quad[U8, (Box[U8] | Box[String]),\n"
    "         (Box2[None] | Box2[U8] | Box2[String]), U8]))";

  TEST_COMPILE(src);

  // The second arm's third type argument keeps the order it is written in.
  ast_t* right = type_of("right");
  ASSERT_EQ(TK_UNIONTYPE, ast_id(right));
  ast_t* third = ast_childidx(ast_childidx(ast_childidx(right, 1), 2), 2);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(third));
  ast_t* first_member = ast_child(third);
  ASSERT_EQ(TK_NOMINAL, ast_id(first_member));
  ast_t* member_arg = ast_child(ast_childidx(first_member, 2));
  ASSERT_STREQ("None", ast_name(ast_childidx(member_arg, 1)));

  OVERLAP_BOTH(MAYBE, "left", "right");
}

// A remembered result holds only while the bindings it read are the same. In
// each pair, the first union arm binds a type parameter and finds NO through
// its binding, and the second arm binds it to another type, under which the
// same step holds. The steps read the binding at a value position, in the
// occurs check, and in a method of an intersection's member.
TEST_F(OverlapTest, BindingReadsAcrossUnionArms)
{
  const char* src =
    "class Pair[X, Y]\n"
    "interface IA[X]\n"
    "  fun a(): X\n"
    "interface I2\n"
    "  fun b(): U8\n"
    "interface J\n"
    "  fun a(): String\n"
    "  fun b(): U8\n"
    "class K[X]\n"
    "  fun f(): (IA[X] & I2) => error\n"
    "interface JJ\n"
    "  fun f(): J\n"

    "interface Test\n"
    "  fun z[A, B, X](value_left: (Pair[A, A], A),\n"
    "    value_right:\n"
    "      ((Pair[U8, U8], String) | (Pair[String, String], String)),\n"
    "    occurs_left: Pair[B, A],\n"
    "    occurs_right:\n"
    "      (Pair[(A, U8), (B, U8)] | Pair[(U8, U8), (B, U8)]),\n"
    "    member_left: (Pair[X, U8], K[X]),\n"
    "    member_right: ((Pair[U8, U8], JJ) | (Pair[String, U8], JJ)))";

  TEST_COMPILE(src);

  // A is String in the second arm.
  OVERLAP_BOTH(MAYBE, "value_left", "value_right");

  // In the first arm, B is `(A, U8)`, so `A = (B, U8)` needs an infinite
  // type. In the second, B is `(U8, U8)` and A is `((U8, U8), U8)`.
  OVERLAP_BOTH(MAYBE, "occurs_left", "occurs_right");

  // In the first arm, a in `(IA[X] & I2)` returns U8. In the second, it
  // returns String, as J's a does.
  OVERLAP_BOTH(MAYBE, "member_left", "member_right");
}

// A's binding `(IQ[B] & J)` names B, and the third position links A and B, so
// the linked class has a binding that names the class. In `right_open`, B's
// binding also has a type parameter. Each query must still end with MAYBE,
// without reaching a limit.
TEST_F(OverlapTest, SelfNamingBindingEnds)
{
  const char* src =
    "class Triple[X, Y, Z]\n"
    "interface I\n"
    "  fun f(): U8\n"
    "interface IQ[X]\n"
    "  fun f(): U8\n"
    "interface J\n"
    "  fun f(): U8\n"

    "interface Test\n"
    "  fun z[A, B, Q](left: Triple[A, B, A],\n"
    "    right: Triple[(IQ[B] & J), I, B],\n"
    "    right_open: Triple[(IQ[B] & J), IQ[Q], B])";

  TEST_COMPILE(src);

  overlap_set_work_limit(10000);

  // Each query allocates its union-find nodes again, at other addresses, so
  // a choice that depends on those addresses can differ between the repeats.
  for(size_t i = 0; i < 4; i++)
  {
    ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "left", "right", false));
    ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "left", "right_open", false));
  }
}

// Linking two bound classes merges their bindings, so whichever class is the
// root, both classes end with the same bindings, and neither the keys of the
// type parameters nor the order in which the engine meets the pairs changes
// the result. In `left`, A's class gets the bindings `(Q | U8)` and U8, and a
// value of A must also be a String, which U8 can't be. Each `_ba` spelling
// swaps the roles of A and B, and the other programs declare the type
// parameters in another order or under other names. In `cg_left` against
// `cg_right`, A's binding `(B | U8)` names B, so the linked class occurs in
// its own binding. Each binding of the class must be a subtype of U8, and B's
// binding E can't be.
TEST_F(OverlapTest, LinkMergesBindingsInEveryOrder)
{
  const char* body =
    "class Triple[X, Y, Z]\n"
    "interface E\n"
    "class CG[Z]\n"
    "  fun g(): Z ? => error\n"
    "interface IU\n"
    "  fun g(): U8 ?\n"
    "interface Test\n";
  const char* sigs[] = {"z[A, B, Q]", "z[B, A, Q]", "z[Zz, Aa, Q]"};
  const char* params =
    "(left: (Triple[A, B, A], A),\n"
    "    right: (Triple[(Q | U8), U8, B], String),\n"
    "    left_ba: (Triple[B, A, B], B),\n"
    "    right_ba: (Triple[(Q | U8), U8, A], String),\n"
    "    cg_left: (Triple[A, B, A], CG[A]),\n"
    "    cg_right: (Triple[(B | U8), E, B], IU),\n"
    "    cg_left_ba: (Triple[B, A, B], CG[B]),\n"
    "    cg_right_ba: (Triple[(A | U8), E, A], IU))\n";
  std::vector<std::string> srcs;

  for(const char* sig : sigs)
  {
    std::string p = params;

    // The third program names A Zz and B Aa, so their keys and their names
    // sort the other way.
    if(sig[2] == 'Z')
    {
      for(size_t i = 0; i < p.size(); i++)
      {
        if((p[i] == 'A') && !isalpha(p[i - 1]) && !isalpha(p[i + 1]))
          p.replace(i, 1, "Zz");
        else if((p[i] == 'B') && !isalpha(p[i - 1]) && !isalpha(p[i + 1]))
          p.replace(i, 1, "Aa");
      }
    }

    srcs.push_back(std::string(body) + "  fun " + sig + p);
  }

  DO(check_one_result(OVERLAP_NO, srcs, "left", "right", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "left_ba", "right_ba", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "cg_left", "cg_right", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "cg_left_ba", "cg_right_ba", 1));
}

// An open pair that grows through a recursive generic definition stops at the
// engine's guard (ponylang/ponyc#1216), and a closed pair stops at
// subtype.c's guard.
TEST_F(OverlapTest, ExpansiveCycleIsIndeterminate)
{
  const char* src =
    "interface Iter[A]\n"
    "  fun enum[B](): Iter[(B, A)]\n"
    "class CI[A]\n"
    "  fun enum[B](): CI[(B, A)] => CI[(B, A)]\n"

    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"

    "interface Test\n"
    "  fun z[A](ci_a: CI[A], iter_a: Iter[A], loop: (LoopI | None),\n"
    "    grow: GrowBare[P1])";

  TEST_COMPILE(src);

  // Without the guard, the chain grows until the work budget stops it.
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "ci_a", "iter_a", false));

  OVERLAP_BOTH(INDETERMINATE, "loop", "grow");
}

// A chain that grows through a type parameter's constraint. `get` compares
// `CC[A]` with Y, then with Y's constraint `K[Y]`, whose method leads to a
// larger `CC` against Y again. Each step that expands Y's constraint is
// followed by a pair of `CC` against `K[Y]`, which expands both definitions,
// so the guard stops the chain at such a pair.
TEST_F(OverlapTest, GuardStopsConstraintExpansion)
{
  const char* src =
    "class Wrap[T]\n"
    "interface K[Z]\n"
    "  fun f(): Z\n"
    "class CC[T]\n"
    "  fun f(): CC[Wrap[T]] => CC[Wrap[T]]\n"
    "interface HasY[Q]\n"
    "  fun get(): Q\n"
    "class HasCC[T]\n"
    "  fun get(): CC[T] => CC[T]\n"

    "interface Test\n"
    "  fun z[Y: K[Y], A](has_cc: HasCC[A], has_y: HasY[Y])";

  TEST_COMPILE(src);

  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "has_cc", "has_y",
    false));
}

// Unions of aliases nested `depth` deep: each level is a union of two classes
// applied to the level below.
static std::string tower_source(int depth)
{
  std::string src =
    "class W0[T]\n"
    "class V0[T]\n"
    "type T0[X] is (W0[X] | V0[X])\n";

  for(int k = 1; k <= depth; k++)
  {
    std::string ks = std::to_string(k);
    std::string prev = std::to_string(k - 1);
    src += "class W" + ks + "[T]\n";
    src += "class V" + ks + "[T]\n";
    src += "type T" + ks + "[X] is (W" + ks + "[T" + prev + "[X]] | V" + ks +
      "[T" + prev + "[X]])\n";
  }

  return src;
}

// The occurs check walks a recursive alias once for each context, so it ends,
// and it walks each distinct alias reference of a tower once.
TEST_F(OverlapTest, OccursThroughRecursiveAliases)
{
  std::string src =
    "class Box[T]\n"
    "class Pair[X, Y]\n"
    "type S is Pair[S, (S | U8)]\n"
    "type L[X] is Pair[X, (L[X] | None)]\n" + tower_source(24) +
    "interface Test\n"
    "  fun z[A, B](box_a: Box[A], box_s: Box[S], box_l: Box[L[A]],\n"
    "    box_t6: Box[T6[B]], box_t24: Box[T24[B]])";

  TEST_COMPILE(src.c_str());

  overlap_set_work_limit(20000);
  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "box_a", "box_s", false));
  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "box_a", "box_l", false));

  // The occurs visits of each order, for the tower 6 and 24 deep.
  size_t visits[2][2];
  const char* towers[2] = {"box_t6", "box_t24"};

  for(size_t t = 0; t < 2; t++)
  {
    ast_t* box_a = type_of("box_a");
    ast_t* tower = type_of(towers[t]);
    ASSERT_EQ(OVERLAP_MAYBE, could_overlap(box_a, tower, &opt));
    ASSERT_FALSE(overlap_limit_hit());
    visits[t][0] = overlap_occurs_visit_count();
    ASSERT_EQ(OVERLAP_MAYBE, could_overlap(tower, box_a, &opt));
    ASSERT_FALSE(overlap_limit_hit());
    visits[t][1] = overlap_occurs_visit_count();
  }

  for(size_t order = 0; order < 2; order++)
  {
    ASSERT_GT(visits[0][order], 0u);
    ASSERT_LE(visits[1][order], 8 * visits[0][order]);
  }
}

// Cycles through constraints and through methods that return the
// intersection being checked end with MAYBE.
TEST_F(OverlapTest, CyclesEndWithMaybe)
{
  const char* src =
    "class Box[T]\n"
    "interface IA[T]\n"
    "  fun f(): (IA[T] & IB[T])\n"
    "interface IB[T]\n"
    "  fun g(): (IA[T] & IB[T])\n"
    "interface J[T]\n"
    "  fun f(): J[T]\n"
    "  fun g(): J[T]\n"

    "interface Test\n"
    "  fun z[X: Y, Y: X, A](x: X, u8: U8, box_x: Box[X], box_u8: Box[U8],\n"
    "    box_isect: Box[(IA[A] & IB[A])], box_j: Box[J[A]])";

  TEST_COMPILE(src);

  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "x", "u8", false));
  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "box_x", "box_u8", false));
  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "box_isect", "box_j", false));
}

// A conjunct that needs a binding that a later conjunct makes runs again, and
// the engine compares an interface's methods in the order of their names.
// So for these definitions, no order of the declarations, of the methods or
// of the arguments changes the result or the work.
TEST_F(OverlapTest, OrderIndependence)
{
  const char* src =
    "class Box[T]\n"
    "class C[T]\n"
    "  fun f(): T => error\n"
    "  fun g(x: Box[T]) => None\n"
    "interface IFG\n"
    "  fun f(): U8\n"
    "  fun g(x: Box[String])\n"
    "class Box2[T]\n"
    "  fun get(): T ? => error\n"
    "interface I2\n"
    "  fun get(): U8 ?\n"
    "class K[X, Y]\n"
    "  fun m0(x: Box2[X]) => None\n"
    "  fun m1(): X ? => error\n"
    "  fun m2(x: Box2[Y]) => None\n"
    "interface J[Z]\n"
    "  fun m0(x: Box2[Box2[Z]])\n"
    "  fun m1(): I2 ?\n"
    "  fun m2(x: Box2[String])\n"
    "class Wrap[T]\n"
    "class Pair[X, Y]\n"
    "interface Test\n"
    "  fun z[A, B](c_a: C[A], i_fg: IFG, k_ba: K[B, A], j_a: J[A],\n"
    "    pair_aa: Pair[A, A], pair_wrap_a_u8: Pair[Wrap[A], U8])\n";

  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"c_a", "i_fg"}, {"k_ba", "j_a"},
    {"pair_aa", "pair_wrap_a_u8"}}, 12, {}, &first));

  for(const OverlapRun& r : first)
    ASSERT_EQ(OVERLAP_NO, r.result);
}

// Type arguments for a Box that differ in capability. The engine compares the
// capabilities of two nominal types, but not those of the members of a union:
// only subtype.c compares those. So a pair of two Boxes with the unions gives a
// NO in subtype.c and a MAYBE in the engine.
struct BoxedTypes
{
  const char* aliases;
  overlap_t in_engine;
};

static const BoxedTypes boxed_types[] = {
  {"type Val is String val\ntype Ref is String ref\n"
    "type Iso is String iso\n",
    OVERLAP_NO},
  {"type Val is (String val | None)\ntype Ref is (String ref | None)\n"
    "type Iso is (String iso | None)\n", OVERLAP_MAYBE}};

// The engine relates a pair that it reaches through a type parameter's binding
// with its own rules, whether the bindings differ in a way that those rules see
// or in one that only subtype.c sees (see boxed_types).
//
// K's methods force A to be `Box[Val]`, `Box[D]` and `Box[Ref]`. The engine
// compares J's methods in the order of their names. K2 and J2 differ from K and
// J only in a name, which makes the method that binds A to `Box[D]` come first.
//
// The intersections that constrain L and R force A to be `Box[Val]` and
// `Box[D]`, and the second elements need `Wrap[A]` to be `Wrap[Box[Ref]]`.
//
// Each query gives one result in every order of the methods and of the members.
TEST_F(OverlapTest, CapabilityCheckIndependentOfFirstBinding)
{
  const char* src =
    "class Box[T]\n"
    "class Wrap[T]\n"
    "class Pair[X, Y]\n"
    "class K[X]\n"
    "  fun p(x: Wrap[X]) => None\n"
    "  fun q(x: Wrap[X]) => None\n"
    "  fun r(x: Wrap[X]) => None\n"
    "interface J[D]\n"
    "  fun p(x: Wrap[Box[Val]])\n"
    "  fun q(x: Wrap[Box[D]])\n"
    "  fun r(x: Wrap[Box[Ref]])\n"
    "class K2[X]\n"
    "  fun p(x: Wrap[X]) => None\n"
    "  fun a(x: Wrap[X]) => None\n"
    "  fun r(x: Wrap[X]) => None\n"
    "interface J2[D]\n"
    "  fun p(x: Wrap[Box[Val]])\n"
    "  fun a(x: Wrap[Box[D]])\n"
    "  fun r(x: Wrap[Box[Ref]])\n"
    "interface Test\n"
    "  fun z[A, D, F1, F2, G, L: <<&Pair[A, F1];Pair[F2, A]>>,\n"
    "    R: <<&Pair[G, Box[Val]];Pair[Box[D], Box[D]]>>](\n"
    "    k: K[A], j: J[D], k2: K2[A], j2: J2[D],\n"
    "    left: (L, Wrap[A]), right: (R, Wrap[Box[Ref]]))\n";

  for(const BoxedTypes& types : boxed_types)
  {
    SCOPED_TRACE(types.aliases);
    std::string full = std::string(types.aliases) + src;
    std::vector<OverlapRun> first;
    DO(check_every_order(full.c_str(),
      {{"k", "j"}, {"k2", "j2"}, {"left", "right"}},
      12, {}, &first));

    ASSERT_EQ(types.in_engine, first[0].result);
    ASSERT_EQ(types.in_engine, first[1].result);
    ASSERT_EQ(types.in_engine, first[2].result);
  }
}

// Whether a K is a HasA[D] depends on whether the guard of T can hold. To find
// that out, the subtype check asks could_overlap for a Sink[M] and a PutsAny.
// The work of that call counts for the first one, and its limit is the same.
TEST_F(OverlapTest, CallsInsideACallShareItsLimit)
{
  const char* src =
    "interface Named\n"
    "  fun name(): U8\n"
    "class val Dog\n"
    "  new val create() => None\n"
    "  fun name(): U8 => 1\n"
    "interface val PutsAny\n"
    "  fun box put(t: Dog val)\n"
    "class val Sink[X: Named val]\n"
    "  fun box put(t: X) => None\n"
    "interface val T[Z: Named val]\n"
    "  fun f[M: Z, N: Any val](): (U8 | String)\n"
    "  fun f[M: Z, N: Any val](): U8\n"
    "    iftype N <: Sink[M] val and N <: PutsAny val\n"
    "primitive C\n"
    "  fun f[M: Dog val, N: Any val](): (U8 | String) => 0\n"
    "interface HasA[X: Any val]\n"
    "  fun a(): X\n"
    "  fun b(): T[Dog val] val\n"
    "class K\n"
    "  fun a(): U8 => 0\n"
    "  fun b(): C val => C\n"
    "interface Test\n"
    "  fun z[D: Any val, M: Named val](k: K val, h: HasA[D] val,\n"
    "    s: Sink[M] val, p: PutsAny val)\n";

  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"k", "h"}}, 12, {}, &first));
  ASSERT_EQ(OVERLAP_NO, first[0].result);
  ASSERT_FALSE(first[0].hit);

  ast_t* k = type_of("k");
  ast_t* h = type_of("h");
  overlap_set_work_limit(0);
  size_t inner = run_overlap(type_of("s"), type_of("p"), &opt).total();
  ASSERT_GT(first[0].total(), inner);

  size_t limits[] = {first[0].total() - 1, first[0].total() - inner};

  for(size_t limit : limits)
  {
    SCOPED_TRACE(limit);
    overlap_set_work_limit(limit);
    OverlapRun r = run_overlap(k, h, &opt);
    ASSERT_EQ(OVERLAP_INDETERMINATE, r.result) << r.describe();
    ASSERT_TRUE(r.hit);
    ASSERT_LE(r.total(), limit + 1000);
  }

  overlap_set_work_limit(0);
  ASSERT_TRUE(run_overlap(k, h, &opt) == first[0]);
}

// Each `KA` needs the next one two times, for `a` and for `b`. The last one needs
// a call of could_overlap inside the call for `k` and `h`. When the budget is
// used up there, the check stops. If it went on, the time would double with each
// `KA`, and this test wouldn't end.
TEST_F(OverlapTest, CheckInsideACallStopsWithItsBudget)
{
  const int length = 40;
  std::string src =
    "interface Named\n"
    "  fun name(): U8\n"
    "class val Dog\n"
    "  new val create() => None\n"
    "  fun name(): U8 => 1\n"
    "interface val PutsAny\n"
    "  fun box put(t: Dog val)\n"
    "class val Sink[X: Named val]\n"
    "  fun box put(t: X) => None\n"
    "interface val T[Z: Named val]\n"
    "  fun f[M: Z, N: Any val](): (U8 | String)\n"
    "  fun f[M: Z, N: Any val](): U8\n"
    "    iftype N <: Sink[M] val and N <: PutsAny val\n"
    "primitive C\n"
    "  fun f[M: Dog val, N: Any val](): (U8 | String) => 0\n";

  for(int i = 0; i < length; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    bool last = i == (length - 1);
    std::string sub = last ? "C" : "KA" + next;
    std::string super = last ? "T[Dog val]" : "IA" + next;
    src += "interface val IA" + n + "\n  fun a(): " + super + " val\n"
      "  fun b(): " + super + " val\n"
      "class val KA" + n + "\n  new val create() => None\n"
      "  fun a(): " + sub + " val => a()\n"
      "  fun b(): " + sub + " val => b()\n";
  }

  src +=
    "interface HasA[X: Any val]\n"
    "  fun a(): X\n"
    "  fun b(): IA0 val\n"
    "class K\n"
    "  fun a(): U8 => 0\n"
    "  fun b(): KA0 val => b()\n"
    "interface Test\n"
    "  fun z[D: Any val](k: K val, h: HasA[D] val)\n";

  DO(test_compile(src.c_str(), "expr"));
  ast_t* k = type_of("k");
  ast_t* h = type_of("h");
  overlap_set_work_limit(0);
  OverlapRun whole = run_overlap(k, h, &opt);
  ASSERT_FALSE(whole.hit) << whole.describe();

  // This limit is reached inside the check of `KA0` and `IA0`.
  overlap_set_work_limit(whole.total() / 2);
  OverlapRun r = run_overlap(k, h, &opt);
  overlap_set_work_limit(0);
  ASSERT_EQ(OVERLAP_INDETERMINATE, r.result) << r.describe();
  ASSERT_TRUE(r.hit);
}

// Every order of the members gives one result. The order of two lambda
// types in an intersection follows the order they are written in, and it
// decides the order in which the engine meets the pairs that bind a type
// parameter. A type parameter keeps every binding, and the engine relates
// every pair it reaches through a binding, or through a type parameter's
// constraint, with its own rules (see boxed_types). In `k` against `i`, K's
// method forces A to be `Box[Val]`, `Box[D]` and `Box[Ref]`. In `left` against
// `right`, G gets the bindings `Box[Val]` and `Box[D]`. In `kc` against `ic`,
// `Box[Iso]` must be a subtype of B's binding `Box[Ref]` and of B's constraint.
TEST_F(OverlapTest, BindingOrderKeepsTheResult)
{
  const char* src =
    "class Box[T]\n"
    "class Wrap[T]\n"
    "class Tri[L, X, Y]\n"
    "class K[X]\n"
    "  fun apply(x: Wrap[X]) => None\n"
    "class KC[X]\n"
    "  fun apply(x: Wrap[X], y: X) => None\n"
    "interface Test\n"
    "  fun z[A, B: Box[Val], D, F1, F2, G, H1, H2,\n"
    "    L: (Tri[H1, A, F1] & Tri[H2, F2, A]),\n"
    "    R: <<&Tri[{(U8): U8}, G, Box[Val]];"
    "Tri[{(U8): U8}, Box[D], Box[D]]>>](k: K[A],\n"
    "    i: <<&{(Wrap[Box[Val]])};{(Wrap[Box[D]])};"
    "{(Wrap[Box[Ref]])}>>,\n"
    "    left: (L, Wrap[A]), right: (R, Wrap[Box[Ref]]),\n"
    "    kc: KC[B],\n"
    "    ic: <<&{(Wrap[Box[Ref]], Box[Ref])};"
    "{(Wrap[B], Box[Iso])}>>)\n";

  const char* pairs[][2] = {{"k", "i"}, {"left", "right"}, {"kc", "ic"}};

  for(const BoxedTypes& types : boxed_types)
  {
    SCOPED_TRACE(types.aliases);
    std::string full = std::string(types.aliases) + src;
    std::vector<overlap_t> results[3];

    for(size_t v = 0; v < 6; v++)
    {
      std::string vs = variant_source(full.c_str(), v);
      TEST_COMPILE(vs.c_str());

      for(size_t i = 0; i < 3; i++)
      {
        results[i].push_back(could_overlap(type_of(pairs[i][0]),
          type_of(pairs[i][1]), &opt));
        results[i].push_back(could_overlap(type_of(pairs[i][1]),
          type_of(pairs[i][0]), &opt));
      }
    }

    for(size_t i = 0; i < 3; i++)
    {
      for(size_t r = 0; r < results[i].size(); r++)
        ASSERT_EQ(types.in_engine, results[i][r]) << pairs[i][0] << ", variant "
          << (r / 2) << ((r % 2) ? ", reversed" : "");
    }
  }
}

// The programs of each group differ only in the names of methods, types or
// type parameters, which decide the order in which the engine meets the pairs
// that bind a type parameter. In each group, one type parameter gets two
// bindings, such as `(Q | U8)` and U8, and a later pair needs it to be a
// String or a U16, which one binding can't be. Every program of a group gives
// NO, whichever binding the engine meets first, in every order of the
// declarations and methods and in both argument orders.
TEST_F(OverlapTest, BindingsInEveryNaming)
{
  // Two methods of one class bind A, and a third reads it.
  auto two_methods = [](const char* p, const char* q) {
    return std::string(
      "class Wrap[T]\n"
      "class K[X]\n"
      "  fun ") + p + "(x: Wrap[X]) => None\n"
      "  fun " + q + "(x: Wrap[X]) => None\n"
      "interface J[D]\n"
      "  fun " + p + "(x: Wrap[(D | U8)])\n"
      "  fun " + q + "(x: Wrap[U8])\n"
      "interface Test\n"
      "  fun z[A, D](k: (K[A], A), j: (J[D], String))\n";
  };

  DO(check_one_result(OVERLAP_NO,
    {two_methods("p", "q"), two_methods("p", "a")}, "k", "j", 3));

  // As above, with the read in a method between the two that bind.
  auto three_methods = [](const char* p) {
    return std::string(
      "class Wrap[T]\n"
      "class K[X]\n"
      "  fun ") + p + "(x: Wrap[X]) => None\n"
      "  fun q(x: X) => None\n"
      "  fun r(x: Wrap[X]) => None\n"
      "interface J[D]\n"
      "  fun " + p + "(x: Wrap[U8])\n"
      "  fun q(x: String)\n"
      "  fun r(x: Wrap[(D | U8)])\n"
      "interface Test\n"
      "  fun z[A, D](k: K[A], j: J[D])\n";
  };

  DO(check_one_result(OVERLAP_NO, {three_methods("p"), three_methods("s")},
    "k", "j", 3));

  // As above, with the read in a method's result, and with the second
  // binding `(U8 | U16)`.
  auto result_read = [](const char* q) {
    return std::string(
      "class Wrap[T]\n"
      "class K[X]\n"
      "  fun p(x: Wrap[X]) => None\n"
      "  fun ") + q + "(x: Wrap[X]) => None\n"
      "  fun r(): X ? => error\n"
      "interface J[F]\n"
      "  fun p(x: Wrap[(U8 | F)])\n"
      "  fun " + q + "(x: Wrap[(U8 | U16)])\n"
      "  fun r(): U8 ?\n"
      "interface Test\n"
      "  fun z[A, F](k: K[A], j: J[F])\n";
  };

  DO(check_one_result(OVERLAP_NO, {result_read("q"), result_read("a")}, "k",
    "j", 3));

  // Four methods link A's, B's and C's classes in an order that their names
  // decide, and a fifth reads A.
  auto links = [](const char* m1, const char* m2, const char* m3,
    const char* m4) {
    return std::string(
      "class Wrap[T]\n"
      "interface J[A, B, C, Q]\n"
      "  fun ") + m1 + "(x: Wrap[C])\n"
      "  fun " + m2 + "(x: Wrap[(Q | U8)])\n"
      "  fun " + m3 + "(x: Wrap[U8])\n"
      "  fun " + m4 + "(x: Wrap[B])\n"
      "  fun z(x: String)\n"
      "class K[A, B, C, Q]\n"
      "  fun " + m1 + "(x: Wrap[A]) => None\n"
      "  fun " + m2 + "(x: Wrap[A]) => None\n"
      "  fun " + m3 + "(x: Wrap[B]) => None\n"
      "  fun " + m4 + "(x: Wrap[C]) => None\n"
      "  fun z(x: A) => None\n"
      "interface Test\n"
      "  fun z[A, B, C, Q](k: K[A, B, C, Q], j: J[A, B, C, Q])\n";
  };

  DO(check_one_result(OVERLAP_NO,
    {links("a", "b", "c", "d"), links("d", "c", "b", "a")}, "k", "j", 3));

  // The type parameters of two methods, whose names decide which class is
  // the root of a link.
  auto two_owners = [](const char* m) {
    return std::string(
      "class Triple[X, Y, Z]\n"
      "interface Test\n"
      "  fun m1[A](a: (Triple[A, U8, A], A))\n"
      "  fun ") + m + "[B, Q](b: (Triple[(Q | U8), B, B], String))\n";
  };

  DO(check_one_result(OVERLAP_NO, {two_owners("m2"), two_owners("a2")}, "a",
    "b", 1));

  // The names of two types that own the type parameters.
  auto owners = [](const char* a, const char* b) {
    return std::string(
      "class Pair[X, Y]\n"
      "class KF[X]\n"
      "  fun f(): X ? => error\n"
      "interface IU8\n"
      "  fun f(): U8 ?\n"
      "class ") + a + "[A]\n"
      "  fun z(left: (Pair[A, (U8 | U16)], Pair[A, U8], KF[A])) => None\n"
      "class " + b + "[B, F]\n"
      "  fun z(right: (Pair[(U8 | F), B], Pair[B, U8], IU8)) => None\n";
  };

  DO(check_one_result(OVERLAP_NO,
    {owners("Foo", "Bar"), owners("Aoo", "Bar"), owners("Foo", "Zar")},
    "left", "right", 3));

  // The names of two interfaces whose methods have type parameters, which
  // the engine never binds.
  auto method_params = [](const char* name) {
    return std::string(
      "class Box[X]\n"
      "interface Ii\n"
      "  fun f[Z](x: Z): Z\n"
      "interface Jf\n"
      "  fun f[Z](x: Z): U8\n"
      "class C\n"
      "  fun f[Z](x: Z): None => None\n"
      "interface ") + name + "[A]\n"
      "  fun ma(a: (Box[A], Box[Jf], Box[A], A))\n"
      "interface BOWN[B]\n"
      "  fun mb(b: (Box[Ii], Box[B], Box[B], C))\n";
  };

  DO(check_one_result(OVERLAP_NO, {method_params("AOWN"),
    method_params("ZOWN")}, "a", "b", 3));

  // The name of an interface in an intersection, whose members bind A.
  auto isect = [](const char* name) {
    return std::string(
      "class Wrap[T]\n"
      "class K[X]\n"
      "  fun apply(x: Wrap[X]) => None\n"
      "interface ") + name + "[D]\n"
      "  fun apply(x: Wrap[(D | U8)])\n"
      "interface Lm\n"
      "  fun apply(x: Wrap[U8])\n"
      "interface Test\n"
      "  fun z[A, D](k: (K[A], A), i: ((" + name + "[D] & Lm), String))\n";
  };

  DO(check_one_result(OVERLAP_NO, {isect("La"), isect("Lz")}, "k", "i", 3));

  // The names of two interfaces in the type arguments of an intersection that
  // constrains a type parameter, one of them closed.
  auto named_members = [](const char* closed, const char* open,
    bool closed_first) {
    std::string m1 = std::string("Wrap[") + closed + "]";
    std::string m2 = std::string("Wrap[") + open + "[Q]]";

    if(!closed_first)
      std::swap(m1, m2);

    return std::string(
      "class Wrap[T]\n"
      "interface ") + closed + "\n"
      "  fun apply(x: U8): U8\n"
      "interface " + open + "[Q]\n"
      "  fun apply(x: U8): Q\n"
      "interface LS\n"
      "  fun apply(x: U8): String\n"
      "interface Test\n"
      "  fun z[A, Q, R: (" + m1 + " & " + m2 + ")](\n"
      "    left: (Wrap[A], Wrap[A]), right: (R, Wrap[LS]))\n";
  };

  DO(check_one_result(OVERLAP_NO, {named_members("LA", "LB", true),
    named_members("LA", "LB", false), named_members("LB", "LA", true)},
    "left", "right", 1));

  // With the methods named a, b and c, the first pass reads Y in a before c
  // binds X to `Wrap2[U8]`, and b binds Y to U8 only in the second pass,
  // once X is bound. So a reads Y's binding only in a third pass, where U8
  // can't be a String.
  auto three_passes = [](const char* a, const char* b, const char* c) {
    return std::string(
      "class Wrap[T]\n"
      "class Wrap2[T]\n"
      "class K[X, Y]\n"
      "  fun ") + a + "(): Y ? => error\n"
      "  fun " + b + "(): X ? => error\n"
      "  fun " + c + "(x: Wrap[X]) => None\n"
      "interface J[Q]\n"
      "  fun " + a + "(): String ?\n"
      "  fun " + b + "(): Wrap2[Q] ?\n"
      "  fun " + c + "(x: Wrap[Wrap2[U8]])\n"
      "interface Test\n"
      "  fun z[A, C](k: K[A, C], j: J[C])\n";
  };

  DO(check_one_result(OVERLAP_NO, {three_passes("a", "b", "c"),
    three_passes("c", "b", "a"), three_passes("a", "c", "b")}, "k", "j", 1));
}

// Two or more lambda types in one intersection take their order in the
// engine from the order they are written in (see the Keys comment in
// overlap.c). Here each lambda type binds A, and a later pair reads A. Every
// order of the lambda types gives NO without reaching a limit, though the
// work can differ.
TEST_F(OverlapTest, AnonymousMembersBindInEveryOrder)
{
  const char* src =
    "class Wrap[T]\n"
    "class K[X]\n"
    "  fun apply(x: Wrap[X]) => None\n"
    "  fun r(): X ? => error\n"
    "interface IR\n"
    "  fun r(): U8 ?\n"
    "interface Test\n"
    "  fun z[A, D, F, Q, R: <<&Wrap[{(U8): U8}];Wrap[{(U8): Q}]>>](\n"
    "    k: (K[A], A),\n"
    "    i: (<<&{(Wrap[(D | U8)])};{(Wrap[U8])}>>, String),\n"
    "    kr: K[A],\n"
    "    ir: <<&{(Wrap[(U8 | F)])};{(Wrap[(U8 | U16)])};IR>>,\n"
    "    left: (Wrap[A], Wrap[A]),\n"
    "    right: (R, Wrap[{(U8): String}]))\n";

  DO(check_one_result(OVERLAP_NO, {src}, "k", "i", 2));
  DO(check_one_result(OVERLAP_NO, {src}, "kr", "ir", 6));
  DO(check_one_result(OVERLAP_NO, {src}, "left", "right", 2));
}

// A step that reads a bound type parameter relates its bindings and also its
// constraints, so a NO that the constraints give before the type parameter
// is bound stays once it is bound. The engine treats the type parameters of
// the methods it compares as opaque, so Ii's f, which returns its type
// parameter, can return a U8, and Ii can be a subtype of Jf. C can't: its f
// returns a String, and Jf's a U8. In the `sub` and `value` queries, the
// first element binds the type parameter to Ii, and the second needs C to
// be a subtype or a value of it. The `2` queries put the elements in the
// other order, so the second element is read before the binding. In the
// `join` queries, A gets the bindings Ii and Ix, in either order, and Ix,
// whose f returns a String, must be a subtype of A's constraint Jf also
// when it joins a class that is already bound. Each gives NO.
TEST_F(OverlapTest, BoundReadsKeepConstraints)
{
  const char* src =
    "interface Ii\n"
    "  fun f[Z](x: Z): Z\n"
    "interface Jf\n"
    "  fun f[Z](x: Z): U8\n"
    "class C\n"
    "  fun f[Z](x: Z): String => \"\"\n"
    "class Wrap[T]\n"
    "class KB[X]\n"
    "  fun g(x: X) => None\n"
    "interface JB\n"
    "  fun g(x: C)\n"
    "interface Ix\n"
    "  fun f[Z](x: Z): String\n"
    "class Pair[X, Y]\n"
    "interface Test\n"
    "  fun z[A: Jf, B: Jf](\n"
    "    sub_left: (Wrap[B], KB[B]), sub_right: (Wrap[Ii], JB),\n"
    "    sub2_left: (KB[B], Wrap[B]), sub2_right: (JB, Wrap[Ii]),\n"
    "    value_left: (Wrap[A], A), value_right: (Wrap[Ii], C),\n"
    "    value2_left: (A, Wrap[A]), value2_right: (C, Wrap[Ii]),\n"
    "    join_left: Pair[A, A], join_right: Pair[Ii, Ix],\n"
    "    join2_right: Pair[Ix, Ii])\n";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "sub_left", "sub_right");
  OVERLAP_BOTH(NO, "sub2_left", "sub2_right");
  OVERLAP_BOTH(NO, "value_left", "value_right");
  OVERLAP_BOTH(NO, "value2_left", "value2_right");
  OVERLAP_BOTH(NO, "join_left", "join_right");
  OVERLAP_BOTH(NO, "join_left", "join2_right");
}

// A bound type parameter that a method of an intersection's member returns is
// each of its bindings, and any binding that gives NO proves NO. Here A gets
// the bindings `(I1 & I2)` and `(I1 & IF[F])`, and `(IM[A] & IX)` must be a
// subtype of JM, so A must be a subtype of J, whose g returns a String.
// Through `(I1 & I2)`, g returns U8, which gives NO. Through `(I1 & IF[F])`,
// g returns F, which gives MAYBE. The programs bind A in both orders, and
// name I2 so that its binding sorts first or second.
TEST_F(OverlapTest, IntersectionTakesEveryBinding)
{
  auto program = [](const char* i2, bool swap) {
    std::string first = std::string("(I1 & ") + i2 + ")";
    std::string second = "(I1 & IF[F])";

    if(swap)
      std::swap(first, second);

    return std::string(
      "class Pair[X, Y]\n"
      "interface IX\n"
      "interface IM[X]\n"
      "  fun m(): X\n"
      "interface I1\n"
      "  fun h(): U8\n"
      "interface ") + i2 + "\n"
      "  fun g(): U8\n"
      "interface IF[Z]\n"
      "  fun g(): Z\n"
      "interface J\n"
      "  fun g(): String\n"
      "interface JM\n"
      "  fun m(): J\n"
      "class K[X]\n"
      "  fun f(): (IM[X] & IX) ? => error\n"
      "interface JJ\n"
      "  fun f(): JM ?\n"
      "interface Test\n"
      "  fun z[A, F](left: (Pair[A, A], K[A]),\n"
      "    right: (Pair[" + first + ", " + second + "], JJ))\n";
  };

  DO(check_one_result(OVERLAP_NO, {program("I2", false),
    program("Iz2", false), program("I2", true), program("Iz2", true)},
    "left", "right", 3));
}

// The pairs force `A = Wrap[B]` and `B = Box[A]`, so each type parameter occurs
// in its own binding, through the other's. v needs `Wrap[B]` to be a U8, so
// the answer is NO, in whichever order the method names put the equations.
TEST_F(OverlapTest, RecursiveEquationsInEveryNaming)
{
  auto cycle = [](const char* m1, const char* m2) {
    return std::string(
      "class Wrap[T]\n"
      "class Box[T]\n"
      "class K[A, B]\n"
      "  fun ") + m1 + "(x: Wrap[A]) => None\n"
      "  fun " + m2 + "(x: Wrap[B]) => None\n"
      "  fun v(): A ? => error\n"
      "interface J[A, B]\n"
      "  fun " + m1 + "(x: Wrap[Wrap[B]])\n"
      "  fun " + m2 + "(x: Wrap[Box[A]])\n"
      "  fun v(): U8 ?\n"
      "interface Test\n"
      "  fun z[A, B](k: K[A, B], j: J[A, B])\n";
  };

  DO(check_one_result(OVERLAP_NO, {cycle("a", "b"), cycle("b", "a")}, "k",
    "j", 1));
}

// The pairs force `A = (B | U8)` and `A = B`, so every solution makes U8 a
// subtype of A and of B. v needs one of them to be a String, so the answer is
// NO, whether the engine binds A or links A and B first.
TEST_F(OverlapTest, RecursiveUnionInEveryNaming)
{
  auto cycle = [](const char* m1, const char* m2, const char* v) {
    return std::string(
      "class Wrap[T]\n"
      "class K[A, B]\n"
      "  fun ") + m1 + "(x: Wrap[A]) => None\n"
      "  fun " + m2 + "(x: Wrap[A]) => None\n"
      "  fun v(): " + v + " ? => error\n"
      "interface J[A, B]\n"
      "  fun " + m1 + "(x: Wrap[(B | U8)])\n"
      "  fun " + m2 + "(x: Wrap[B])\n"
      "  fun v(): String ?\n"
      "interface Test\n"
      "  fun z[A, B](k: K[A, B], j: J[A, B])\n";
  };

  for(const char* v : {"A", "B"})
  {
    SCOPED_TRACE(v);
    DO(check_one_result(OVERLAP_NO, {cycle("p", "q", v), cycle("p", "a", v)},
      "k", "j", 1));
  }
}

// c's result is a union. Its member J2 links A with B and makes C a U32, in
// the order of the method names, and the bindings of A and B come from outside
// of the union. U32 can't be a member of B's binding, and K2 isn't a U64, so
// the answer is NO in every order. Methods before c can link A with B too, at
// once or through D, and compare them again.
TEST_F(OverlapTest, LinkInAnAlternativeReadsLaterBindings)
{
  typedef std::vector<std::vector<std::string>> methods_t;

  auto program = [](const char* link, const char* a, const char* b,
    const methods_t& before)
  {
    std::string k;
    std::string j;

    for(const std::vector<std::string>& m : before)
    {
      k += "  fun " + m[0] + "(x: Wrap[" + m[1] + "]) => None\n";
      j += "  fun " + m[0] + "(x: Wrap[" + m[2] + "])\n";
    }

    return std::string(
      "class Wrap[T]\n"
      "class K2[A, B, C]\n"
      "  fun ") + link + "(x: Wrap[A]) => None\n"
      "  fun m(x: Wrap[C]) => None\n"
      "interface J2[A, B, C]\n"
      "  fun " + link + "(x: Wrap[B])\n"
      "  fun m(x: Wrap[U32])\n"
      "class K[A, B, C, D]\n"
      "  fun a(x: Wrap[A]) => None\n"
      "  fun b(x: Wrap[B]) => None\n"
      "  fun c(): K2[A, B, C] ? => error\n" + k +
      "interface J[A, B, C, D]\n"
      "  fun a(x: Wrap[" + a + "])\n"
      "  fun b(x: Wrap[" + b + "])\n"
      "  fun c(): (J2[A, B, C] | U64) ?\n" + j +
      "interface Test\n"
      "  fun z[A, B, C, D](k: K[A, B, C, D], j: J[A, B, C, D])\n";
  };

  methods_t none;
  methods_t at_once = {{"aa", "A", "B"}};
  methods_t through_d = {{"aa", "A", "D"}, {"ab", "D", "B"}, {"ac", "A", "B"}};

  // B occurs in A's binding. The second run finds this NO too.
  DO(check_one_result(OVERLAP_NO, {
    program("l", "(C | Wrap[B])", "(U16 | Wrap[D])", none),
    program("n", "(C | Wrap[B])", "(U16 | Wrap[D])", none)}, "k", "j", 1));

  // Neither occurs in the other's.
  DO(check_one_result(OVERLAP_NO, {
    program("l", "(C | U8)", "(U16 | U8)", none),
    program("n", "(C | U8)", "(U16 | U8)", none),
    program("l", "(C | U8)", "(U16 | U8)", at_once),
    program("l", "(C | U8)", "(U16 | U8)", through_d)}, "k", "j", 1));
}

// As in LinkInAnAlternativeReadsLaterBindings, with A and B linked by aa. In
// bb, F1 against IF compares A with B again, and meets E1 against IE, which
// comes back to F1 against IF. The union in c compares E1 with IE again, where
// C is a U32, so what bb found for that pair doesn't hold there.
TEST_F(OverlapTest, ResultThatRestsOnALinkInAnAlternative)
{
  auto program = [](const char* pair) {
    return std::string(
      "class Wrap[T]\n"
      "class E1[A, B]\n"
      "  fun back(): F1[A, B] ? => error\n"
      "interface IE[A, B]\n"
      "  fun back(): IF[A, B] ?\n"
      "class F1[A, B]\n"
      "  fun go(): E1[A, B] ? => error\n"
      "  fun l(x: Wrap[A]) => None\n"
      "interface IF[A, B]\n"
      "  fun go(): IE[A, B] ?\n"
      "  fun l(x: Wrap[B])\n"
      "class K2[A, B, C]\n"
      "  fun ") + pair + "(): E1[A, B] ? => error\n"
      "  fun m(x: Wrap[C]) => None\n"
      "interface J2[A, B, C]\n"
      "  fun " + pair + "(): IE[A, B] ?\n"
      "  fun m(x: Wrap[U32])\n"
      "class K[A, B, C]\n"
      "  fun a(x: Wrap[A]) => None\n"
      "  fun aa(x: Wrap[A]) => None\n"
      "  fun b(x: Wrap[B]) => None\n"
      "  fun bb(): F1[A, B] ? => error\n"
      "  fun c(): K2[A, B, C] ? => error\n"
      "interface J[A, B, C]\n"
      "  fun a(x: Wrap[(C | U8)])\n"
      "  fun aa(x: Wrap[B])\n"
      "  fun b(x: Wrap[(U16 | U8)])\n"
      "  fun bb(): IF[A, B] ?\n"
      "  fun c(): (J2[A, B, C] | U64) ?\n"
      "interface Test\n"
      "  fun z[A, B, C](k: K[A, B, C], j: J[A, B, C])\n";
  };

  DO(check_one_result(OVERLAP_NO, {program("l"), program("n")}, "k", "j", 1));
}

// As in LinkInAnAlternativeReadsLaterBindings, but B has a constraint, and no
// binding. C is a member of A's binding, so once C is a U32, A isn't a U8.
TEST_F(OverlapTest, LinkInAnAlternativeReadsConstraints)
{
  auto program = [](const char* link) {
    return std::string(
      "class Wrap[T]\n"
      "class K2[A, B: U8, C]\n"
      "  fun ") + link + "(x: Wrap[A]) => None\n"
      "  fun m(x: Wrap[C]) => None\n"
      "interface J2[A, B: U8, C]\n"
      "  fun " + link + "(x: Wrap[B])\n"
      "  fun m(x: Wrap[U32])\n"
      "class K[A, B: U8, C]\n"
      "  fun a(x: Wrap[A]) => None\n"
      "  fun c(): K2[A, B, C] ? => error\n"
      "interface J[A, B: U8, C]\n"
      "  fun a(x: Wrap[(C | U8)])\n"
      "  fun c(): (J2[A, B, C] | U64) ?\n"
      "interface Test\n"
      "  fun z[A, B: U8, C](k: K[A, B, C], j: J[A, B, C])\n";
  };

  DO(check_one_result(OVERLAP_NO, {program("l"), program("n")}, "k", "j", 1));
}

// a and b bind A through `A` and through `A!`, so A has two bindings with
// different capabilities, and `A = B = String iso` or `String trn` solves the
// equations. c's union links A with B, which relates the two bindings again.
// That must not compare their capabilities.
TEST_F(OverlapTest, LinkInAnAlternativeKeepsCapabilities)
{
  auto program = [](const char* cap, const char* alias) {
    return std::string(
      "class Wrap[T]\n"
      "class K2[A, B]\n"
      "  fun l(x: Wrap[A]) => None\n"
      "interface J2[A, B]\n"
      "  fun l(x: Wrap[B])\n"
      "class K[A, B]\n"
      "  fun a(x: Wrap[A]) => None\n"
      "  fun b(x: Wrap[A!]) => None\n"
      "  fun c(): K2[A, B] ? => error\n"
      "interface J[A, B]\n"
      "  fun a(x: Wrap[String ") + cap + "])\n"
      "  fun b(x: Wrap[String " + alias + "])\n"
      "  fun c(): (J2[A, B] | U64) ?\n"
      "interface Test\n"
      "  fun z[A, B](k: K[A, B], j: J[A, B])\n";
  };

  DO(check_one_result(OVERLAP_MAYBE, {program("iso", "tag")}, "k", "j", 1));
  DO(check_one_result(OVERLAP_MAYBE, {program("trn", "box")}, "k", "j", 1));
}

// In J's first method, F1 against IF meets E1 against IE, which comes back to
// F1 against IF. Both hold only while A isn't a String, because F1's v needs A
// to be a U8. So the result for E1 against IE can't be used again in J's third
// method after the second one makes A a String. IZ keeps the first method
// possible, so only the third one gives the NO. The names of the methods
// change the order.
TEST_F(OverlapTest, ResultThatRestsOnAFinishedPairReadsLaterBindings)
{
  auto program = [](const char* first, const char* second) {
    return std::string(
      "class Wrap[T]\n"
      "class E1[A]\n"
      "  fun back(): F1[A] ? => error\n"
      "interface IE[A]\n"
      "  fun back(): IF[A] ?\n"
      "class F1[A]\n"
      "  fun go(): E1[A] ? => error\n"
      "  fun v(): A ? => error\n"
      "interface IF[A]\n"
      "  fun go(): IE[A] ?\n"
      "  fun v(): U8 ?\n"
      "interface IZ[A]\n"
      "  fun go(): E1[A] ?\n"
      "class K[A]\n"
      "  fun ") + first + "(): F1[A] ? => error\n"
      "  fun " + second + "(x: Wrap[A]) => None\n"
      "  fun c(): E1[A] ? => error\n"
      "interface J[A]\n"
      "  fun " + first + "(): (IF[A] | IZ[A]) ?\n"
      "  fun " + second + "(x: Wrap[String])\n"
      "  fun c(): IE[A] ?\n"
      "interface Test\n"
      "  fun z[A](k: K[A], j: J[A])\n";
  };

  DO(check_one_result(OVERLAP_NO, {program("a", "b"), program("b", "a")},
    "k", "j", 1));
}

// Known to fail: ponylang/ponyc#9352. C1 against I1 leads to C2 against I2,
// whose union member X makes A a String and then comes back to C1 against I1.
// The engine takes that pair as it was before A was a String, so it doesn't
// find that C1's v needs A to be a U8. It finds it when C2 against I2 comes
// first.
TEST_F(OverlapTest, DISABLED_RevisitInAnAlternativeReadsItsBindings)
{
  auto program = [](const char* first, const char* second) {
    return std::string(
      "class Wrap[T]\n"
      "class C1[A]\n"
      "  fun q(): C2[A] ? => error\n"
      "  fun v(): A ? => error\n"
      "interface I1[A]\n"
      "  fun q(): I2[A] ?\n"
      "  fun v(): U8 ?\n"
      "class C2[A]\n"
      "  fun d(): C3[A] ? => error\n"
      "interface I2[A]\n"
      "  fun d(): (X[A] | Y) ?\n"
      "class C3[A]\n"
      "  fun e(x: Wrap[A]) => None\n"
      "  fun n(): U8 ? => error\n"
      "  fun p(): C1[A] ? => error\n"
      "interface X[A]\n"
      "  fun e(x: Wrap[String])\n"
      "  fun p(): I1[A] ?\n"
      "interface Y\n"
      "  fun n(): String ?\n"
      "class K[A]\n"
      "  fun ") + first + "(): C1[A] ? => error\n"
      "  fun " + second + "(): C2[A] ? => error\n"
      "interface J[A]\n"
      "  fun " + first + "(): I1[A] ?\n"
      "  fun " + second + "(): I2[A] ?\n"
      "interface Test\n"
      "  fun z[A](k: K[A], j: J[A])\n";
  };

  DO(check_one_result(OVERLAP_NO, {program("a", "b"), program("b", "a")},
    "k", "j", 1));
}

// `program` with `name` in place of each NAME.
static std::string with_name(std::string program, const std::string& name)
{
  for(size_t at = program.find("NAME"); at != std::string::npos;
    at = program.find("NAME"))
    program.replace(at, 4, name);

  return program;
}

// The match is inside J's or N's method m, and the types it compares name a
// type parameter of m, or a narrowing with a constraint that names one. The
// engine compares m with other type parameters, so it finds the conflict
// whether NAME comes before m or after it.
TEST_F(OverlapTest, TypesNameAComparedTypeParameter)
{
  const char* programs[] = {
    // NAME makes B a `Wrap[X]`, m makes A a `Box2[B]`, and v needs A to be a
    // U8.
    "class K[C, R, S]\n"
    "  fun NAME(x: Wrap[Wrap[C]]) => None\n"
    "  fun m[Y](x: Wrap[Box2[S]]) => None\n"
    "  fun v(): R ? => error\n"
    "interface J[A, B]\n"
    "  fun NAME(x: Wrap[B])\n"
    "  fun m[X](x: Wrap[A]) =>\n"
    "    try\n"
    "      match Mk.mk[X, A, B]()?\n"
    "      | let j: J[A, B] ref => None\n"
    "      end\n"
    "    end\n"
    "  fun v(): U8 ?\n"
    "primitive Mk\n"
    "  fun mk[X, A, B](): K[X, A, B] ref ? => error\n",

    // NAME makes B a recursive type that holds X.
    "class K[C, R, S]\n"
    "  fun NAME(x: Wrap[Pair[S, C]]) => None\n"
    "  fun m[Y](x: Wrap[Box2[S]]) => None\n"
    "  fun v(): R ? => error\n"
    "interface J[A, B]\n"
    "  fun NAME(x: Wrap[B])\n"
    "  fun m[X](x: Wrap[A]) =>\n"
    "    try\n"
    "      match Mk.mk[X, A, B]()?\n"
    "      | let j: J[A, B] ref => None\n"
    "      end\n"
    "    end\n"
    "  fun v(): U8 ?\n"
    "primitive Mk\n"
    "  fun mk[X, A, B](): K[X, A, B] ref ? => error\n",

    // m links A with B, which NAME makes a `Wrap[X]`, and makes D a `Box2[A]`.
    "class K[C, R, Q]\n"
    "  fun NAME(x: Wrap[Wrap[C]]) => None\n"
    "  fun m[Y](x: Wrap[R], y: Wrap[Box2[R]]) => None\n"
    "  fun v(): Q ? => error\n"
    "interface J[A, B, D]\n"
    "  fun NAME(x: Wrap[B])\n"
    "  fun m[X](x: Wrap[B], y: Wrap[D]) =>\n"
    "    try\n"
    "      match Mk.mk[X, A, D]()?\n"
    "      | let j: J[A, B, D] ref => None\n"
    "      end\n"
    "    end\n"
    "  fun v(): U8 ?\n"
    "primitive Mk\n"
    "  fun mk[X, A, D](): K[X, A, D] ref ? => error\n",

    // Only the constraint of the narrowed E names X.
    "class K[C, R, S]\n"
    "  fun NAME(x: Wrap[C]) => None\n"
    "  fun m[Y](x: Wrap[Box2[S]]) => None\n"
    "  fun v(): R ? => error\n"
    "interface J[A, B, E]\n"
    "  fun NAME(x: Wrap[Wrap[B]])\n"
    "  fun m[X](x: Wrap[A]) =>\n"
    "    iftype E <: Wrap[Wrap[X]] then\n"
    "      try\n"
    "        match Mk.mk[E, A, B]()?\n"
    "        | let j: J[A, B, None] ref => None\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "  fun v(): U8 ?\n"
    "primitive Mk\n"
    "  fun mk[C, A, B](): K[C, A, B] ref ? => error\n",

    // Only the pattern names X, and the method that declares X belongs to the
    // interface that n gives.
    "class K2[R, S]\n"
    "  fun m[Y](x: Wrap[Box2[S]]) => None\n"
    "class K[R, S]\n"
    "  fun NAME(x: Wrap[S]) => None\n"
    "  fun n(): K2[R, S] ? => error\n"
    "  fun v(): R ? => error\n"
    "interface J[C, A]\n"
    "  fun NAME(x: Wrap[Wrap[C]])\n"
    "  fun n(): N[A, None] ?\n"
    "  fun v(): U8 ?\n"
    "interface N[A, D]\n"
    "  fun m[X](x: Wrap[A]) =>\n"
    "    try\n"
    "      match Mk.mk[A, D]()?\n"
    "      | let j: J[X, A] ref => None\n"
    "      end\n"
    "    end\n"
    "primitive Mk\n"
    "  fun mk[A, D](): K[A, D] ref ? => error\n",

    // The types name only Y, and the constraint of Y names X.
    "class K[C, R, S]\n"
    "  fun NAME(x: Wrap[Wrap[C]]) => None\n"
    "  fun m[P, Q: Wrap[P]](x: Wrap[Box2[S]]) => None\n"
    "  fun v(): R ? => error\n"
    "interface J[A, B]\n"
    "  fun NAME(x: Wrap[B])\n"
    "  fun m[X, Y: Wrap[X]](x: Wrap[A]) =>\n"
    "    try\n"
    "      match Mk.mk[Y, A, B]()?\n"
    "      | let j: J[A, B] ref => None\n"
    "      end\n"
    "    end\n"
    "  fun v(): U8 ?\n"
    "primitive Mk\n"
    "  fun mk[C, A, B](): K[C, A, B] ref ? => error\n",

    // m makes X the same type as B, NAME makes B a U8, and v needs X to be a
    // String.
    "class K[C]\n"
    "  fun m[Y](x: Wrap[C]) => None\n"
    "  fun NAME(x: Wrap[U8]) => None\n"
    "  fun v(): C ? => error\n"
    "interface J[B]\n"
    "  fun m[X](x: Wrap[B]) =>\n"
    "    try\n"
    "      match Mk.mk[X]()?\n"
    "      | let j: J[B] ref => None\n"
    "      end\n"
    "    end\n"
    "  fun NAME(x: Wrap[B])\n"
    "  fun v(): String ?\n"
    "primitive Mk\n"
    "  fun mk[C](): K[C] ref ? => error\n"};

  for(const char* program : programs)
  {
    for(const char* name : {"b", "z"})
    {
      std::string src = "class Wrap[T]\nclass Box2[T]\nclass Pair[X, Y]\n" +
        with_name(program, name);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      const char* errs[] = {"this pattern can never match", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

// As the first program of TypesNameAComparedTypeParameter, but v lets A be the
// `Box2[B]` that m makes it, so the pattern can match.
TEST_F(OverlapTest, TypesNameAComparedTypeParameterAndCanMatch)
{
  for(const char* name : {"b", "z"})
  {
    std::string src = with_name(
      "class Wrap[T]\n"
      "class Box2[T]\n"
      "class K[C, R, S]\n"
      "  fun NAME(x: Wrap[Wrap[C]]) => None\n"
      "  fun m[Y](x: Wrap[Box2[S]]) => None\n"
      "  fun v(): R ? => error\n"
      "interface J[A, B]\n"
      "  fun NAME(x: Wrap[B])\n"
      "  fun m[X](x: Wrap[A]) =>\n"
      "    try\n"
      "      match Mk.mk[X, A, B]()?\n"
      "      | let j: J[A, B] ref => None\n"
      "      end\n"
      "    end\n"
      "  fun v(): Box2[B] ?\n"
      "primitive Mk\n"
      "  fun mk[X, A, B](): K[X, A, B] ref ? => error\n", name);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// K's m gives a K and J's m gives a J, each with the method's own type
// parameter as its type argument. The types that are compared are inside J's
// m. Each step puts a renamed copy of the type parameter in the next pair, and
// the engine comes back to a pair that it has seen.
TEST_F(OverlapTest, RecursiveInterfaceComparedInsideItsOwnMethodEnds)
{
  const char* src =
    "class K[C]\n"
    "  fun m[Y](): K[Y] ? => error\n"
    "interface J[A]\n"
    "  fun m[X](): J[X] ? =>\n"
    "    let k: K[X] = Mk.k[X]()?\n"
    "    let j: J[A] = Mk.j[A]()?\n"
    "    error\n"
    "primitive Mk\n"
    "  fun k[C](): K[C] ? => error\n"
    "  fun j[A](): J[A] ? => error\n";

  TEST_COMPILE(src);
  OverlapRun r = run_overlap(type_of("k"), type_of("j"), &opt);
  ASSERT_EQ(OVERLAP_MAYBE, r.result) << r.describe();
  ASSERT_FALSE(r.hit) << r.describe();
}

// Seeded equations that three recursive aliases solve. In every second
// program, one more method needs a type that the solution can't have. The
// other programs hold for the solution, so a NO is wrong for them. The result
// is the same whatever the names of the methods are, unless a limit stops one
// of the runs.
TEST_F(OverlapTest, SeededRecursiveEquationsInEveryNaming)
{
  const char* params[3] = {"A", "B", "C"};
  const char* aliases[3] = {"SA", "SB", "SC"};
  // Each `@` becomes a digit from 0 to 2, which stands for one of the three
  // types.
  const char* shapes[6] = {"(U8 | Wrap[@])", "(None | Box[@])",
    "(U8 | Pair[@, @])", "(None | Wrap[Box[@]])", "(U8 | (Box[@], Wrap[@]))",
    "(U8 | Wrap[(@ | None)])"};
  size_t possible = 0;
  size_t ruled_out = 0;

  for(uint32_t seed = 1; seed <= 40; seed++)
  {
    SCOPED_TRACE(seed);
    std::mt19937 rng(seed);
    auto pick = [&](uint32_t n) { return (size_t)(rng() % n); };
    std::string defs[3];

    for(std::string& def : defs)
    {
      for(const char* c = shapes[pick(6)]; *c != '\0'; c++)
        def += (*c == '@') ? (char)('0' + pick(3)) : *c;
    }

    auto is_digit = [](const std::string& s, size_t i) {
      return (s[i] >= '0') && (s[i] <= '2');
    };

    // Replaces some of the digits with what they stand for.
    auto expand = [&](const std::string& s) {
      std::string out;

      for(size_t i = 0; i < s.size(); i++)
      {
        if(is_digit(s, i) && (pick(2) == 0))
          out += defs[s[i] - '0'];
        else
          out += s[i];
      }

      return out;
    };

    auto named = [&](const std::string& s, const char* const* names) {
      std::string out;

      for(size_t i = 0; i < s.size(); i++)
      {
        if(is_digit(s, i))
          out += names[s[i] - '0'];
        else
          out += s[i];
      }

      return out;
    };

    std::vector<std::string> left;
    std::vector<std::string> right;
    std::vector<char> names;
    size_t count = 3 + pick(3);

    for(size_t i = 0; i < count; i++)
    {
      size_t x = (i < 3) ? i : pick(3);
      std::string l = (pick(3) == 0) ? expand(defs[x]) :
        std::string(1, (char)('0' + x));
      std::string r = expand(defs[x]);
      left.push_back("(x: Wrap[" + named(l, params) + "]) => None\n");
      right.push_back("(x: Wrap[" + named(r, params) + "])\n");
    }

    if((seed % 2) == 0)
    {
      left.push_back(std::string("(): ") + params[pick(3)] + " ? => error\n");
      right.push_back("(): String ?\n");
    }

    for(size_t i = 0; i < left.size(); i++)
      names.push_back((char)('a' + i));

    overlap_t first = OVERLAP_MAYBE;
    bool have_first = false;

    for(int naming = 0; naming < 4; naming++)
    {
      std::string src =
        "class Wrap[T]\nclass Box[T]\nclass Pair[X, Y]\nclass K[A, B, C]\n";

      for(size_t i = 0; i < left.size(); i++)
        src += std::string("  fun ") + names[i] + left[i];

      src += "interface J[A, B, C]\n";

      for(size_t i = 0; i < left.size(); i++)
        src += std::string("  fun ") + names[i] + right[i];

      for(size_t i = 0; i < 3; i++)
        src += std::string("type ") + aliases[i] + " is " +
          named(defs[i], aliases) + "\n";

      src +=
        "interface Test\n"
        "  fun z[A, B, C](k: K[A, B, C], j: J[A, B, C],\n"
        "    ks: K[SA, SB, SC], js: J[SA, SB, SC])\n";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));
      OverlapRun open = run_overlap(type_of("k"), type_of("j"), &opt);
      OverlapRun solved = run_overlap(type_of("ks"), type_of("js"), &opt);

      if((seed % 2) == 0)
      {
        ASSERT_EQ(OVERLAP_NO, solved.result);
      } else {
        ASSERT_NE(OVERLAP_NO, open.result);
        ASSERT_NE(OVERLAP_NO, solved.result);
      }

      seeded_shuffle(names.data(), names.size(), &rng);

      if((open.result == OVERLAP_INDETERMINATE) || open.hit)
        continue;

      if(!have_first)
      {
        have_first = true;
        first = open.result;
        continue;
      }

      ASSERT_EQ(first, open.result);

      if(first == OVERLAP_NO)
        ruled_out++;
      else
        possible++;
    }
  }

  // The seeds are fixed, so these show that the programs test something.
  ASSERT_GE(possible, 30u);
  ASSERT_GE(ruled_out, 30u);
}

// The programs for one set of three equations, one for each order in which the
// method names a, b and c can put them. Each equation is the parameter, or
// the result, of a method of K and of J, with the type parameters `tps`. `wrap`
// is the kind of the type Wrap.
static std::vector<std::string> equations_in_every_naming(const char* tps,
  const char* args, const char* const (&equations)[3][2],
  const char* wrap = "class")
{
  std::string names = "abc";
  std::vector<std::string> srcs;

  do
  {
    std::string k = std::string("class K") + tps + "\n";
    std::string j = std::string("interface J") + tps + "\n";

    for(size_t i = 0; i < 3; i++)
    {
      std::string fun = std::string("  fun ") + names[i];
      k += fun + equations[i][0] + " => compile_intrinsic\n";
      j += fun + equations[i][1] + "\n";
    }

    srcs.push_back(std::string(wrap) + " Wrap[T]\n"
      "class Box[T]\n"
      "class Pair[X, Y]\n"
      "trait Tr\n"
      "interface I1[T]\n"
      "  fun i(): T\n" + k + j +
      "interface Test\n"
      "  fun z" + tps + "(k: K" + args + ", j: J" + args + ")\n");
  } while(std::next_permutation(names.begin(), names.end()));

  return srcs;
}

// Sets of equations that no types solve, in which a type parameter occurs in
// its own binding. Every naming must give NO, whichever equation the engine
// meets last.
TEST_F(OverlapTest, RecursiveBindingsAreAllRead)
{
  // B is A, which is `(I1[B] | U8)`, and A is also `Box[A]`.
  DO(check_one_result(OVERLAP_NO, equations_in_every_naming("[A, B]",
    "[A, B]", {
      {"(x: Wrap[B])", "(x: Wrap[A])"},
      {"(x: Wrap[A])", "(x: Wrap[(I1[B] | U8)])"},
      {"(x: Wrap[Box[A]])", "(x: Wrap[Box[Box[A]]])"}}), "k", "j", 1));

  // A is `Box[B]` and `Pair[A, A]`, and B is `I1[A]`.
  DO(check_one_result(OVERLAP_NO, equations_in_every_naming("[A, B]",
    "[A, B]", {
      {"(x: Wrap[Box[B]])", "(x: Wrap[A])"},
      {"(x: Wrap[Pair[A, A]])", "(x: Wrap[A])"},
      {"(x: Wrap[I1[A]])", "(x: Wrap[B])"}}), "k", "j", 1));

  // A is `Wrap[B]`, and B is both `Pair[A, B]` and `Wrap[Wrap[A]]`.
  DO(check_one_result(OVERLAP_NO, equations_in_every_naming("[A, B]",
    "[A, B]", {
      {"(x: Wrap[Box[A]])", "(x: Wrap[Box[Wrap[B]]])"},
      {"(x: Wrap[Pair[A, B]])", "(x: Wrap[B])"},
      {"(x: Wrap[B])", "(x: Wrap[Wrap[Wrap[A]]])"}}), "k", "j", 1));

  // A is `Wrap[B]`, B is `(U8 | A)`, and B must be a Tr, which U8 isn't.
  DO(check_one_result(OVERLAP_NO, equations_in_every_naming("[A, B]",
    "[A, B]", {
      {"(x: Wrap[A])", "(x: Wrap[Wrap[B]])"},
      {"(x: Wrap[B])", "(x: Wrap[(U8 | A)])"},
      {"(): B ?", "(): Tr ?"}}), "k", "j", 1));
}

// The recursive alias `type S is (U8 | Wrap[S])` solves each of these sets of
// equations, for A and for B, so the answer is never NO. The pairs that the
// equations lead to repeat before any limit, so the answer is MAYBE.
TEST_F(OverlapTest, RecursiveBindingsWithASolution)
{
  const char* once = "(x: Wrap[(U8 | Wrap[A])])";
  const char* twice = "(x: Wrap[(U8 | Wrap[(U8 | Wrap[A])])])";
  const char* thrice =
    "(x: Wrap[(U8 | Wrap[(U8 | Wrap[(U8 | Wrap[A])])])])";
  const char* four_times =
    "(x: Wrap[(U8 | Wrap[(U8 | Wrap[(U8 | Wrap[(U8 | Wrap[A])])])])])";

  for(const char* wrap : {"class", "trait"})
  {
    SCOPED_TRACE(wrap);
    DO(check_one_result(OVERLAP_MAYBE, equations_in_every_naming("[A, B]",
      "[A, B]", {
        {"(x: Wrap[A])", once}, {"(x: Wrap[A])", twice},
        {"(x: Wrap[A])", thrice}}, wrap),
      "k", "j", 1));
    DO(check_one_result(OVERLAP_MAYBE, equations_in_every_naming("[A, B]",
      "[A, B]", {
        {four_times, "(x: Wrap[A])"}, {"(x: Wrap[A])", once},
        {"(x: Wrap[B])", twice}}, wrap),
      "k", "j", 1));
    DO(check_one_result(OVERLAP_MAYBE, equations_in_every_naming("[A, B]",
      "[A, B]", {
        {"(x: Wrap[A])", four_times}, {"(x: Wrap[B])", once},
        {"(x: Wrap[B])", "(x: Wrap[A])"}}, wrap),
      "k", "j", 1));
  }
}

// No pair that the engine reaches through a type parameter's binding or
// constraint goes to subtype.c. With the union aliases of boxed_types, only
// subtype.c gives NO for such a pair, so each query would give NO if one of its
// pairs went there. With the others, the engine's own rules give NO too:
//
// - `link_left`: linking A's and B's classes relates their bindings.
// - `value_left`: the tuple's second element is a value of A's binding.
// - `cons_left`: a value of A is a value of A's constraint.
// - `sub_left`: KR's method returns A, which must be a subtype of JR's result
//   through its binding.
// - `isect_left`: H's method gives an intersection whose member IF[A] has a
//   method that returns A, which must be a subtype of J's result through A's
//   binding.
// - `same_left` and `same2_left`: Array links D with E, before or after the
//   step that relates a value of both, which relates their constraints.
//
// In `keyed_left` and `keyed2_left`, the pair `Box[Val]` against `Box[Ref]`
// comes once through A's binding and once directly, which
// goes to subtype.c and gives NO. A remembered result of one way doesn't
// stand for the other. The two queries put the direct pair in either order,
// so one of them meets it in the order of the pair through the binding.
TEST_F(OverlapTest, BindingPairsStayInEngine)
{
  const char* src =
    "class Box[T]\n"
    "class Wrap[T]\n"
    "class Tri[X, Y, Z]\n"
    "interface IX\n"
    "interface IF[X]\n"
    "  fun f(): X\n"
    "interface J\n"
    "  fun f(): Box[Ref]\n"
    "class H[T]\n"
    "  fun get(): (IF[T] & IX) ? => error\n"
    "interface HJ\n"
    "  fun get(): J ?\n"
    "class KR[X]\n"
    "  fun f(): X ? => error\n"
    "interface JR\n"
    "  fun f(): Box[Ref] ?\n"
    "interface Test\n"
    "  fun z[A, B, C: Box[Val], D: Box[Val],\n"
    "    E: Box[Ref]](\n"
    "    link_left: Tri[A, B, A],\n"
    "    link_right: Tri[Box[Val], Box[Ref], B],\n"
    "    value_left: (Wrap[A], A),\n"
    "    value_right: (Wrap[Box[Val]], Box[Ref]),\n"
    "    cons_left: C, cons_right: Box[Ref],\n"
    "    sub_left: (Wrap[A], KR[A]),\n"
    "    sub_right: (Wrap[Box[Val]], JR),\n"
    "    isect_left: (Wrap[A], H[A]),\n"
    "    isect_right: (Wrap[Box[Val]], HJ),\n"
    "    keyed_left: (Wrap[A], A, Box[Val]),\n"
    "    keyed_right:\n"
    "      (Wrap[Box[Val]], Box[Ref], Box[Ref]),\n"
    "    keyed2_left: (Wrap[A], A, Box[Ref]),\n"
    "    keyed2_right:\n"
    "      (Wrap[Box[Val]], Box[Ref], Box[Val]),\n"
    "    same_left: (D, Array[D]), same_right: (E, Array[E]),\n"
    "    same2_left: (Array[D], D), same2_right: (Array[E], E))\n";

  for(const BoxedTypes& types : boxed_types)
  {
    SCOPED_TRACE(types.aliases);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(types.aliases) + src).c_str());

    const char* bound[][2] = {{"link_left", "link_right"},
      {"value_left", "value_right"}, {"cons_left", "cons_right"},
      {"sub_left", "sub_right"}, {"isect_left", "isect_right"},
      {"same_left", "same_right"}, {"same2_left", "same2_right"}};

    for(auto& pair : bound)
    {
      SCOPED_TRACE(pair[0]);
      ASSERT_TRUE(both_orders(types.in_engine, pair[0], pair[1]));
    }

    OVERLAP_BOTH(NO, "keyed_left", "keyed_right");
    OVERLAP_BOTH(NO, "keyed2_left", "keyed2_right");
  }
}

// The type arguments of a chain of n type parameters, each bound to a type
// that names the one before it three times (ponylang/ponyc#7098). With
// `with_none`, each link is also a union with None.
static std::string chain_source(int n, bool with_none)
{
  std::string s = std::to_string(n);
  std::string foo = "Foo" + s;
  std::string src = "class " + foo + "[";

  for(int i = 0; i <= 2 * n; i++)
    src += std::string((i == 0) ? "" : ", ") + "P" + std::to_string(i);

  src += "]\n";

  std::string params;
  std::string op = foo + "[";
  std::string pat = foo + "[";

  for(int side = 0; side < 2; side++)
  {
    std::string v = (side == 0) ? "A" : "B";

    for(int i = 1; i <= n; i++)
    {
      std::string name = v + std::to_string(i);
      params += std::string(params.empty() ? "" : ", ") + name;
      op += name + ", ";

      if(i == 1)
      {
        pat += "U8, ";
      } else {
        std::string prev = v + std::to_string(i - 1);
        std::string link = "Bar[" + prev + ", " + prev + ", " + prev + "]";

        if(with_none)
          link = "(" + link + " | None)";

        pat += link + ", ";
      }
    }
  }

  op += "A" + s + "]";
  pat += "B" + s + "]";

  return src + "interface Test" + s + "\n  fun z[" + params + "](op" + s +
    ": " + op + ", pat" + s + ": " + pat + ")\n";
}

// The complexity tests compare a workload of size n with one of size 4n.
// Linear counts grow about 4 times and are bounded at 8 times; counts that
// are quadratic by design grow about 16 times and are bounded at 32 times.
// Exponential growth exceeds both. Each larger query runs under a work limit
// of 64 times the smaller query's total, so a regression fails quickly, and
// each of its five counts must stay within 32 times the smaller query's, so
// every test bounds all five. A test adds tighter bounds for the counts that
// are linear on its workload.
//
// The check for a pair in progress scans the frames in progress with the
// same relation and heads, and nested pairs on these workloads share heads,
// so scans are quadratic by design. The node count adds the size of every
// compared pair, so it is quadratic by design wherever the pairs grow with n.
//
// Measures a query of size n under the work limit already set, then one of
// size 4n under a work limit of 64 times the first query's total. Both run in
// both argument orders, and each must give `expected` without reaching its
// limit.
#define MEASURE_PAIR(expected, small_a, small_b, large_a, large_b, small, \
  large) \
  OverlapRun small = run_overlap(type_of(small_a), type_of(small_b), &opt); \
  ASSERT_FALSE(overlap_limit_hit()); \
  OverlapRun small##_reversed = \
    run_overlap(type_of(small_b), type_of(small_a), &opt); \
  ASSERT_FALSE(overlap_limit_hit()); \
  ASSERT_EQ(OVERLAP_##expected, small.result); \
  ASSERT_EQ(OVERLAP_##expected, small##_reversed.result); \
  overlap_set_work_limit(64 * std::max(small.total(), \
    small##_reversed.total())); \
  OverlapRun large = run_overlap(type_of(large_a), type_of(large_b), &opt); \
  ASSERT_FALSE(overlap_limit_hit()); \
  OverlapRun large##_reversed = \
    run_overlap(type_of(large_b), type_of(large_a), &opt); \
  ASSERT_FALSE(overlap_limit_hit()); \
  ASSERT_EQ(OVERLAP_##expected, large.result); \
  ASSERT_EQ(OVERLAP_##expected, large##_reversed.result); \
  ASSERT_TRUE(counts_within(large, small, 32)); \
  ASSERT_TRUE(counts_within(large##_reversed, small##_reversed, 32))

// Unions of aliases nested d deep: without remembered results each level
// checks the level below four times.
TEST_F(OverlapTest, ComplexityAliasTower)
{
  std::string src = "class Box[T]\n" + tower_source(24) +
    "interface Test\n"
    "  fun z[A, B](box_a6: Box[T6[A]], box_b6: Box[T6[B]],\n"
    "    box_a24: Box[T24[A]], box_b24: Box[T24[B]])";

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(MAYBE, "box_a6", "box_b6", "box_a24", "box_b24", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.scans, 32 * small.scans);
  ASSERT_LE(large_reversed.scans, 32 * small_reversed.scans);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
}

// The #7098 chain: each link binds a type parameter to a type that names the
// previous one three times, and the last position unifies the two chains.
// Linking the chains' classes first keeps the relation steps and the memo
// validation linear. Each bind walks the chain bound so far, so occurs visits
// are quadratic by design.
TEST_F(OverlapTest, ComplexityBindingChain)
{
  std::string src = "class Bar[Q0, Q1, Q2]\n" + chain_source(10, false) +
    chain_source(40, false);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(MAYBE, "op10", "pat10", "op40", "pat40", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  ASSERT_LE(large.validations, 8 * small.validations);
  ASSERT_LE(large_reversed.validations, 8 * small_reversed.validations);
  ASSERT_LE(large.occurs_visits, 32 * small.occurs_visits);
  ASSERT_LE(large_reversed.occurs_visits, 32 * small_reversed.occurs_visits);
  ASSERT_LE(large.scans, 32 * small.scans);
  ASSERT_LE(large_reversed.scans, 32 * small_reversed.scans);
}

// The #7098 chain with each link a union with None. Unifying two unions
// checks both directions, and each direction links the chains' classes inside
// a union arm that is then restored, so the second direction needs the
// first's remembered results. Each lookup checks a read set of up to the
// whole chain, so memo validation is quadratic by design. The chains are
// short enough to stay within OVERLAP_MAX_DEPTH.
TEST_F(OverlapTest, ComplexityUnionChain)
{
  std::string src = "class Bar[Q0, Q1, Q2]\n" + chain_source(5, true) +
    chain_source(20, true);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(MAYBE, "op5", "pat5", "op20", "pat20", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  ASSERT_LE(large.validations, 32 * small.validations);
  ASSERT_LE(large_reversed.validations, 32 * small_reversed.validations);
  ASSERT_LE(large.occurs_visits, 32 * small.occurs_visits);
  ASSERT_LE(large_reversed.occurs_visits, 32 * small_reversed.occurs_visits);
  ASSERT_LE(large.scans, 32 * small.scans);
  ASSERT_LE(large_reversed.scans, 32 * small_reversed.scans);
}

// k classes and k interfaces in a cycle, each with m methods, named with
// `tag`. With `own_typeparam`, method i of each definition has its own type
// parameter B and returns the next definition of its kind applied to
// `(B, A)`, which spreads the ponylang/ponyc#1216 shape over k definitions.
// Without it, the methods have no type parameters and return the next
// definition applied to `Box[A]`. Each definition's type argument grows at
// each step, so the guard stops every chain, and each step fans out over the
// m methods.
static std::string expansive_source(const std::string& tag, int k, int m,
  bool own_typeparam)
{
  std::string src;

  for(int j = 0; j < k; j++)
  {
    std::string next = std::to_string((j + 1) % k);
    std::string c = "C" + tag + "D" + std::to_string(j);
    std::string i = "I" + tag + "D" + std::to_string(j);
    std::string c_next = "C" + tag + "D" + next;
    std::string i_next = "I" + tag + "D" + next;
    std::string arg = own_typeparam ? "[(B, A)]" : "[Box[A]]";
    std::string tps = own_typeparam ? "[B]" : "";

    src += "class " + c + "[A]\n";

    for(int n = 0; n < m; n++)
      src += "  fun e" + std::to_string(n) + tps + "(): " + c_next + arg +
        " ? => error\n";

    src += "interface " + i + "[A]\n";

    for(int n = 0; n < m; n++)
      src += "  fun e" + std::to_string(n) + tps + "(): " + i_next + arg +
        " ?\n";
  }

  return src;
}

// The expansive cycles stop at the guard. A result that rests on the guard's
// stop is remembered while the frames it rests on are in progress, so the m
// methods of a definition share one computation, and the methods' own type
// parameters count as one type in the remembered pairs. The work then grows
// with k * m: going from k to 4k definitions, or from m to 4m methods, gives
// about 4 times the steps. A type argument grows once per definition in the
// cycle before the guard stops it, so the size of each compared pair grows
// with k, and the node count, which adds the pair sizes, is quadratic in k by
// design. This sharing needs every method to grow the type argument the same
// way: methods that grow it in different ways share nothing, and the work
// budget bounds them.
TEST_F(OverlapTest, ComplexityExpansiveCycles)
{
  std::string src = "class Box[T]\n" +
    expansive_source("ka", 2, 4, true) + expansive_source("kb", 8, 4, true) +
    expansive_source("ma", 2, 4, true) + expansive_source("mb", 2, 16, true) +
    expansive_source("kc", 2, 4, false) +
    expansive_source("kd", 8, 4, false) +
    expansive_source("mc", 2, 4, false) +
    expansive_source("md", 2, 16, false) +
    "interface Test\n"
    "  fun z[A](c_ka: CkaD0[A], i_ka: IkaD0[A], c_kb: CkbD0[A],\n"
    "    i_kb: IkbD0[A], c_ma: CmaD0[A], i_ma: ImaD0[A], c_mb: CmbD0[A],\n"
    "    i_mb: ImbD0[A], c_kc: CkcD0[A], i_kc: IkcD0[A], c_kd: CkdD0[A],\n"
    "    i_kd: IkdD0[A], c_mc: CmcD0[A], i_mc: ImcD0[A], c_md: CmdD0[A],\n"
    "    i_md: ImdD0[A])";

  TEST_COMPILE(src.c_str());

  // Far above what the small workloads need with the guard, so that without
  // it they stop instead of growing forever.
  size_t small_limit = 10000;

  {
    overlap_set_work_limit(small_limit);
    MEASURE_PAIR(INDETERMINATE, "c_ka", "i_ka", "c_kb", "i_kb", small,
      large);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
    ASSERT_LE(large.scans, 8 * small.scans);
    ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
    ASSERT_LE(large.nodes, 32 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 32 * small_reversed.nodes);
  }

  {
    overlap_set_work_limit(small_limit);
    MEASURE_PAIR(INDETERMINATE, "c_ma", "i_ma", "c_mb", "i_mb", small,
      large);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
    ASSERT_LE(large.scans, 8 * small.scans);
    ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
    ASSERT_LE(large.nodes, 8 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  }

  {
    overlap_set_work_limit(small_limit);
    MEASURE_PAIR(INDETERMINATE, "c_kc", "i_kc", "c_kd", "i_kd", small,
      large);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
    ASSERT_LE(large.scans, 8 * small.scans);
    ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
    ASSERT_LE(large.nodes, 32 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 32 * small_reversed.nodes);
  }

  {
    overlap_set_work_limit(small_limit);
    MEASURE_PAIR(INDETERMINATE, "c_mc", "i_mc", "c_md", "i_md", small,
      large);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
    ASSERT_LE(large.scans, 8 * small.scans);
    ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
    ASSERT_LE(large.nodes, 8 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  }
}

// A ladder of levels 0 to d, named with `tag`. Each level has two kinds of
// definition, X and Y, each as a class and as an interface. Both forward
// methods lead to the next level's X and Y, and a back method leads to the
// previous level's definition of the same kind. No type argument grows, so
// revisits, not the guard, end every cycle.
static std::string ladder_source(const std::string& tag, int d)
{
  std::string src;

  for(int i = 0; i <= d; i++)
  {
    for(int side = 0; side < 2; side++)
    {
      for(int kind = 0; kind < 2; kind++)
      {
        std::string pre = ((side == 0) ? "C" : "J") + tag;
        std::string kn = (kind == 0) ? "X" : "Y";
        std::string tail = (side == 0) ? " ? => error\n" : " ?\n";
        src += ((side == 0) ? "class " : "interface ") + pre + kn +
          std::to_string(i) + "[A]\n";

        if(i < d)
        {
          src += "  fun nx(): " + pre + "X" + std::to_string(i + 1) + "[A]" +
            tail;
          src += "  fun ny(): " + pre + "Y" + std::to_string(i + 1) + "[A]" +
            tail;
        }

        if(i > 0)
          src += "  fun bk(): " + pre + kn + std::to_string(i - 1) + "[A]" +
            tail;

        src += "  fun id(): U8" + tail;
      }
    }
  }

  return src;
}

// A level's result rests on the frame of the level above it, through the back
// method. When that frame ends with MAYBE, the level's remembered result then
// rests on what that frame rested on, so reaching the level through its other
// parent uses it again. Each level is then compared a fixed number of times,
// against 2^d times without this rule.
TEST_F(OverlapTest, ComplexityLadder)
{
  std::string src = ladder_source("a", 8) + ladder_source("b", 32) +
    "interface Test\n"
    "  fun z[A](c8: CaX0[A], j8: JaX0[A], c32: CbX0[A], j32: JbX0[A])";

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(MAYBE, "c8", "j8", "c32", "j32", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.scans, 8 * small.scans);
  ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
}

// Two types nested d levels deep, named with `tag`. Level k of `l` is
// `P<k>[A<k>, ...]`, and level k of `r` is an alias for the union of
// `P<k>[U8, T]` and `P<k>[String, T]`, so each alternative binds A<k> another
// way. The innermost pair names every A<k> and ends in U8 against String, so
// every alternative is NO.
static std::string rebind_source(const std::string& tag, int d)
{
  std::string decls;
  std::string lb = "U8";
  std::string rb = "String";
  std::string tps;

  for(int k = d; k >= 1; k--)
  {
    std::string ks = tag + std::to_string(k);
    decls += "class B" + ks + "[X, Y]\nclass P" + ks + "[X, Y]\n" +
      "type R" + ks + "[T] is (P" + ks + "[U8, T] | P" + ks +
      "[String, T])\n";
    lb = "B" + ks + "[A" + ks + ", " + lb + "]";
    rb = "B" + ks + "[A" + ks + ", " + rb + "]";
    tps += std::string(tps.empty() ? "" : ", ") + "A" + ks;
  }

  std::string l = "Box[" + lb + "]";
  std::string r = "Box[" + rb + "]";

  for(int k = 1; k <= d; k++)
  {
    std::string ks = tag + std::to_string(k);
    l = "P" + ks + "[A" + ks + ", " + l + "]";
    r = "R" + ks + "[" + r + "]";
  }

  return decls + "interface Test" + tag + "\n  fun z[" + tps + "](l" + tag +
    ": " + l + ", r" + tag + ": " + r + ")\n";
}

// Each alternative binds A<k> another way. A step that compares a type
// parameter with itself reads how its class is linked, not the class's
// bindings, so the NO results found below the first alternative are used again
// in the second. Without that, each level doubles the work in one argument
// order.
TEST_F(OverlapTest, ComplexityRebindingAlternatives)
{
  std::string src = "class Box[T]\n" + rebind_source("a", 4) +
    rebind_source("b", 16);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(NO, "la", "ra", "lb", "rb", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.scans, 8 * small.scans);
  ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
  ASSERT_LE(large.occurs_visits, 8 * small.occurs_visits);
  ASSERT_LE(large_reversed.occurs_visits, 8 * small_reversed.occurs_visits);

  // The pairs and the read sets grow with d, so the nodes and the
  // validations are quadratic by design.
  ASSERT_LE(large.nodes, 32 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 32 * small_reversed.nodes);
  ASSERT_LE(large.validations, 32 * small.validations);
  ASSERT_LE(large_reversed.validations, 32 * small_reversed.validations);
}

// k classes and k interfaces in a cycle, named with `tag`, each with m
// methods. Method n returns the next definition of its kind applied to
// `W<n>[A]`, so each method grows the type argument another way, and no two
// methods' steps give the same pair.
static std::string growth_source(const std::string& tag, int k, int m)
{
  std::string src;

  for(int n = 0; n < m; n++)
    src += "class W" + tag + std::to_string(n) + "[T]\n";

  for(int j = 0; j < k; j++)
  {
    std::string next = std::to_string((j + 1) % k);

    for(int side = 0; side < 2; side++)
    {
      std::string pre = ((side == 0) ? "C" : "I") + tag;
      src += ((side == 0) ? "class " : "interface ") + pre +
        std::to_string(j) + "[A]\n";

      for(int n = 0; n < m; n++)
      {
        std::string ns = std::to_string(n);
        src += "  fun e" + ns + "(): " + pre + next + "[W" + tag + ns +
          "[A]] ?" + ((side == 0) ? " => error\n" : "\n");
      }
    }
  }

  return src;
}

// k classes and k interfaces in a cycle, named with `tag`, whose methods
// return the next definition of their kind applied to tuples that grow the
// type argument in different ways, as zip and enumerate do.
static std::string zip_source(const std::string& tag, int k)
{
  const char* sigs[] = {
    "[B](): NEXT[(A, B)]",
    "[B](): NEXT[(B, A)]",
    "[B, C](): NEXT[(A, B, C)]",
    "[B, C, D](): NEXT[(A, B, C, D)]",
    "(): NEXT[(USize, A)]",
    NULL
  };

  std::string src;

  for(int j = 0; j < k; j++)
  {
    for(int side = 0; side < 2; side++)
    {
      std::string pre = ((side == 0) ? "CZ" : "IZ") + tag;
      std::string next = pre + std::to_string((j + 1) % k);
      std::string tail = (side == 0) ? " ? => error\n" : " ?\n";
      src += ((side == 0) ? "class " : "interface ") + pre +
        std::to_string(j) + "[A]\n";

      for(int n = 0; sigs[n] != NULL; n++)
      {
        std::string sig = sigs[n];
        sig.replace(sig.find("NEXT"), 4, next);
        src += "  fun g" + std::to_string(n) + sig + tail;
      }
    }
  }

  return src;
}

// Each method grows the type argument another way, so the guard stops each
// chain but the chains don't share remembered results, and the work grows
// exponentially with k. The work budget stops the larger ones with
// INDETERMINATE.
TEST_F(OverlapTest, BudgetStopsGrowingCycles)
{
  std::string src = growth_source("a", 2, 2) + growth_source("b", 2, 3) +
    growth_source("c", 3, 3) + zip_source("z", 2) +
    "interface Test\n"
    "  fun z[A](ca: Ca0[A], ia: Ia0[A], cb: Cb0[A], ib: Ib0[A],\n"
    "    cc: Cc0[A], ic: Ic0[A], cz: CZz0[A], iz: IZz0[A])";

  TEST_COMPILE(src.c_str());

  // The guard stops every chain within the budget.
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "ca", "ia", false));

  // These need more than the budget.
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "cb", "ib", true));
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "cc", "ic", true));
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "cz", "iz", true));
}

// The type arguments of a chain of k levels of intersections, named with
// `tag`. A0 and B0 are bound to C, A<j> to `(L[A<j-1>] & R[B<j-1>])` and B<j>
// to A<j>, so A<k> reaches C 2^k times through the bindings. The last
// position compares A<k> with the interface I, whose m returns an I. The m of
// L[A<j-1>] returns A<j-1> and the m of R[B<j-1>] returns B<j-1>, so the
// comparison goes down the chain to C, whose m returns None.
static std::string isect_chain_source(const std::string& tag, int k)
{
  std::string foo = "Foo" + tag;
  std::string tps;
  std::string a = foo + "[A0, B0, ";
  std::string b = foo + "[C" + tag + ", C" + tag + ", ";

  for(int j = 0; j <= k; j++)
  {
    std::string js = std::to_string(j);
    tps += std::string((j == 0) ? "" : ", ") + "A" + js + ", B" + js;

    if(j > 0)
    {
      std::string prev = std::to_string(j - 1);
      a += "A" + js + ", B" + js + ", ";
      b += "(L" + tag + "[A" + prev + "] & R" + tag + "[B" + prev + "]), A" +
        js + ", ";
    }
  }

  a += "A" + std::to_string(k) + "]";
  b += "I" + tag + "]";

  std::string src = "class " + foo + "[";

  for(int i = 0; i < 2 * (k + 1) + 1; i++)
    src += std::string((i == 0) ? "" : ", ") + "X" + std::to_string(i);

  return src + "]\n"
    "interface I" + tag + "\n  fun m(): I" + tag + "\n"
    "interface L" + tag + "[X]\n  fun m(): X\n"
    "interface R" + tag + "[X]\n  fun m(): X\n"
    "class C" + tag + "\n  fun m(): None => None\n"
    "interface Test" + tag + "\n  fun z[" + tps + "](a" + tag + ": " + a +
    ", b" + tag + ": " + b + ")\n";
}

// The engine compares each class's binding with the interface once, and then
// uses the remembered result, so the work grows with k, not with 2^k. Each
// bind's occurs check walks the bindings so far, so occurs visits are quadratic
// by design, and so are the validations of the remembered results along the
// chain.
TEST_F(OverlapTest, ComplexityChainedIntersections)
{
  std::string src = isect_chain_source("a", 5) +
    isect_chain_source("b", 20);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(NO, "aa", "ba", "ab", "bb", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  ASSERT_LE(large.validations, 32 * small.validations);
  ASSERT_LE(large_reversed.validations, 32 * small_reversed.validations);
  ASSERT_LE(large.occurs_visits, 32 * small.occurs_visits);
  ASSERT_LE(large_reversed.occurs_visits, 32 * small_reversed.occurs_visits);
  ASSERT_LE(large.scans, 32 * small.scans);
  ASSERT_LE(large_reversed.scans, 32 * small_reversed.scans);
}

// n type parameters linked in a chain, named with `tag`; the last is bound to
// a tuple of w `Box[Box[U8]]`, and a union of all of them is compared with a
// union of two other classes. Every comparison of a type parameter in the
// union reaches the large tuple through the chain, mostly through
// remembered results.
static std::string wide_tuple_source(const std::string& tag, int n, int w)
{
  std::string x = "(";

  for(int i = 0; i < w; i++)
    x += std::string((i == 0) ? "" : ", ") + "Box[Box[U8]]";

  x += ")";

  std::string tps;
  std::string args_b;

  for(int i = 1; i <= n; i++)
  {
    tps += std::string((i == 1) ? "" : ", ") + "T" + std::to_string(i);

    if(i > 1)
      args_b += "T" + std::to_string(i) + ", ";
  }

  std::string src = "class Foo" + tag + "[";

  for(int i = 0; i < n; i++)
    src += std::string((i == 0) ? "" : ", ") + "X" + std::to_string(i);

  std::string tps_union = tps;
  size_t pos = 0;

  while((pos = tps_union.find(", ", pos)) != std::string::npos)
    tps_union.replace(pos, 2, " | ");

  return src + "]\nclass Y1" + tag + "\nclass Y2" + tag + "\n"
    "interface Test" + tag + "\n  fun z[" + tps + "](a" + tag + ": (Foo" +
    tag + "[" + tps + "], (" + tps_union + ")), b" + tag + ": (Foo" + tag +
    "[" + args_b + x + "], (Y1" + tag + " | Y2" + tag + ")))\n";
}

// Each relation step counts the size of its pair before it hashes the pair,
// including a step that a remembered result answers. So the count grows with
// the size of the pairs: about linearly from w = 8 to w = 32. With w = 32, the
// steps that remembered results answer hold the large tuple, so going from
// n = 10 to n = 40 about doubles the time, and the count must grow by at
// least half as well.
TEST_F(OverlapTest, ComplexityLargePairs)
{
  std::string src = "class Box[T]\n" + wide_tuple_source("p", 10, 8) +
    wide_tuple_source("q", 10, 32) + wide_tuple_source("r", 40, 32);

  TEST_COMPILE(src.c_str());

  {
    MEASURE_PAIR(NO, "ap", "bp", "aq", "bq", small, large);
    ASSERT_GE(large.nodes, 2 * small.nodes);
    ASSERT_GE(large_reversed.nodes, 2 * small_reversed.nodes);
    ASSERT_LE(large.nodes, 8 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
    ASSERT_LE(large.total(), 8 * small.total());
    ASSERT_LE(large_reversed.total(), 8 * small_reversed.total());
  }

  {
    overlap_set_work_limit(0);
    MEASURE_PAIR(NO, "aq", "bq", "ar", "br", small, large);
    ASSERT_GE(2 * large.nodes, 3 * small.nodes);
    ASSERT_GE(2 * large_reversed.nodes, 3 * small_reversed.nodes);
    ASSERT_LE(large.total(), 8 * small.total());
    ASSERT_LE(large_reversed.total(), 8 * small_reversed.total());
  }
}

// d levels of a class and an interface, named with `tag`, each with a method
// that returns its type argument. The type arguments of `a` bind T<i> to
// `Cd<i>[T<i-1>]` and S<i> to `Wd<i>[S<i-1>]`, so comparing T<d> with S<d>
// descends d levels, and each level's remembered result reads the classes
// of every level below it.
static std::string deep_source(const std::string& tag, int d)
{
  std::string src;
  std::string a;
  std::string b;
  std::string tps;

  for(int i = 1; i <= d; i++)
  {
    std::string is = std::to_string(i);
    src += "class Cd" + tag + is + "[A]\n  fun f(): A ? => error\n";
    src += "interface Wd" + tag + is + "[A]\n  fun f(): A ?\n";
  }

  for(int i = d; i >= 1; i--)
  {
    std::string is = std::to_string(i);
    std::string prev = std::to_string(i - 1);
    a += "T" + is + ", ";
    b += "Cd" + tag + is + "[T" + prev + "], ";
  }

  a += "T0, ";
  b += "U8, ";

  for(int i = d; i >= 1; i--)
  {
    std::string is = std::to_string(i);
    std::string prev = std::to_string(i - 1);
    a += "S" + is + ", ";
    b += "Wd" + tag + is + "[S" + prev + "], ";
  }

  a += "S0";
  b += "String";

  for(int i = 0; i <= d; i++)
    tps += std::string((i == 0) ? "" : ", ") + "T" + std::to_string(i);

  for(int i = 0; i <= d; i++)
    tps += ", S" + std::to_string(i);

  src += "class Foo" + tag + "[";

  for(int i = 0; i < 2 * (d + 1); i++)
    src += std::string((i == 0) ? "" : ", ") + "X" + std::to_string(i);

  std::string ds = std::to_string(d);
  return src + "]\ninterface Test" + tag + "\n  fun z[" + tps + "](a" + tag +
    ": (Foo" + tag + "[" + a + "], T" + ds + "), b" + tag + ": (Foo" + tag +
    "[" + b + "], S" + ds + "))\n";
}

// A remembered result copies the read set of its frame, which grows with the
// depth, so the validations, which count the copies, are quadratic by design.
TEST_F(OverlapTest, ComplexityDeepReadSets)
{
  std::string src = deep_source("p", 10) + deep_source("q", 40);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(NO, "ap", "bp", "aq", "bq", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  ASSERT_LE(large.validations, 32 * small.validations);
  ASSERT_LE(large_reversed.validations, 32 * small_reversed.validations);
}

// A class with m methods and an interface, named with `tag`, with the same m
// methods and one more, and a union of n instantiations of the class with
// different type arguments. Every member of the union misses the interface's
// method zlast.
static std::string missing_source(const std::string& tag, int m, int n)
{
  std::string src = "class C" + tag + "[T]\n";

  for(int i = 0; i < m; i++)
    src += "  fun m" + std::to_string(i) + "(x: U8): U8 => x\n";

  src += "interface I" + tag + "[T]\n";

  for(int i = 0; i < m; i++)
    src += "  fun m" + std::to_string(i) + "(x: U8): U8\n";

  // The interface's methods are compared in the order of their names, and
  // this name comes after the others.
  src += "  fun zlast(): U16\n";
  std::string u;

  for(int i = 0; i < n; i++)
  {
    std::string d = "D" + tag + std::to_string(i);
    src += "class " + d + "\n";
    u += std::string((i == 0) ? "" : " | ") + "C" + tag + "[(A | " + d + ")]";
  }

  return src + "interface Test" + tag + "\n  fun z[A](a" + tag + ": (" + u +
    "), b" + tag + ": I" + tag + "[A])\n";
}

// The check for a method that no provider has counts each method it
// examines, so its count grows with the number of methods. It depends only
// on the definitions, so a query runs it once for each pair of definitions:
// n members of the union with the same class cost little more than one.
TEST_F(OverlapTest, ComplexityMissingMethodChecks)
{
  std::string src = missing_source("m25", 25, 4) +
    missing_source("m100", 100, 4) + missing_source("n16", 100, 16);

  TEST_COMPILE(src.c_str());

  {
    MEASURE_PAIR(NO, "am25", "bm25", "am100", "bm100", small, large);
    ASSERT_GE(large.steps, 2 * small.steps);
    ASSERT_GE(large_reversed.steps, 2 * small_reversed.steps);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  }

  {
    overlap_set_work_limit(0);
    MEASURE_PAIR(NO, "am100", "bm100", "an16", "bn16", small, large);

    // Four times the members would be four times the work if each member
    // repeated the check.
    ASSERT_LE(large.total(), 3 * small.total());
    ASSERT_LE(large_reversed.total(), 3 * small_reversed.total());
  }
}

// A tuple of k copies of `C[D]` against k copies of `I[D]`, named with `tag`.
// C has the m methods of I, so each element pair is a subtype.
static std::string closed_tuple_source(const std::string& tag, int m, int k)
{
  std::string src = "class D" + tag + "\nclass C" + tag + "[T]\n";

  for(int i = 0; i < m; i++)
    src += "  fun m" + std::to_string(i) + "(x: U8): U8 => x\n";

  src += "interface I" + tag + "[T]\n";

  for(int i = 0; i < m; i++)
    src += "  fun m" + std::to_string(i) + "(x: U8): U8\n";

  std::string c = "C" + tag + "[D" + tag + "]";
  std::string i = "I" + tag + "[D" + tag + "]";
  std::string a = c;
  std::string b = i;

  if(k > 1)
  {
    a = "(" + c;
    b = "(" + i;

    for(int j = 1; j < k; j++)
    {
      a += ", " + c;
      b += ", " + i;
    }

    a += ")";
    b += ")";
  }

  return src + "interface Test" + tag + "\n  fun z(a" + tag + ": " + a +
    ", b" + tag + ": " + b + ")\n";
}

// Runs the query, and sets *work to the work that subtype.c reported during
// it.
static OverlapRun measure_work(ast_t* a, ast_t* b, pass_opt_t* opt,
  size_t* work)
{
  subtype_count_work(true);
  size_t before = subtype_work_count();
  OverlapRun c = run_overlap(a, b, opt);
  *work = subtype_work_count() - before;
  subtype_count_work(false);
  return c;
}

// The nodes of a type's tree.
static size_t tree_size(ast_t* t)
{
  size_t n = 1;

  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
    n += tree_size(c);

  return n;
}

// A union of closed pairs against `b` stops at the first pair after the work
// limit, when the limit lies between the work of putting the union in
// canonical form, which comes first, and the work of the whole query: its
// count passes the limit by less than two pairs' work, in both argument
// orders.
#define UNION_STOPS_AFTER_LIMIT(u, b, pair) \
  { \
    overlap_set_work_limit(1); \
    size_t start = run_overlap(type_of(u), type_of(b), &opt).total(); \
    overlap_set_work_limit(0); \
    size_t full = run_overlap(type_of(u), type_of(b), &opt).total(); \
    ASSERT_FALSE(overlap_limit_hit()); \
    ASSERT_GT(full, start + (2 * (pair))); \
    size_t limit = (start + full) / 2; \
    overlap_set_work_limit(limit); \
    ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, u, b, true)); \
    ASSERT_LT(run_overlap(type_of(u), type_of(b), &opt).total(), \
      limit + (2 * (pair))); \
    ASSERT_LT(run_overlap(type_of(b), type_of(u), &opt).total(), \
      limit + (2 * (pair))); \
    overlap_set_work_limit(0); \
  }

// The engine's counts of two closed pairs of the same shape are equal, while
// subtype.c's work on the larger is at least `factor` times its work on the
// smaller. Both pairs run in both argument orders.
#define SAME_COUNT_MORE_WORK(expected, small_a, small_b, large_a, large_b, \
  factor) \
  { \
    size_t small_work; \
    size_t large_work; \
    size_t reversed_work; \
    OverlapRun small = measure_work(type_of(small_a), type_of(small_b), \
      &opt, &small_work); \
    ASSERT_FALSE(overlap_limit_hit()); \
    OverlapRun large = measure_work(type_of(large_a), type_of(large_b), \
      &opt, &large_work); \
    ASSERT_FALSE(overlap_limit_hit()); \
    OverlapRun reversed = measure_work(type_of(large_b), \
      type_of(large_a), &opt, &reversed_work); \
    ASSERT_FALSE(overlap_limit_hit()); \
    ASSERT_EQ(OVERLAP_##expected, small.result); \
    ASSERT_EQ(OVERLAP_##expected, large.result); \
    ASSERT_EQ(OVERLAP_##expected, reversed.result); \
    ASSERT_GE(large_work, (factor) * small_work); \
    ASSERT_EQ(small.total(), large.total()); \
    ASSERT_EQ(large.total(), reversed.total()); \
  }

// A pair that holds no type parameter goes to subtype.c. The engine counts
// the pair's size, a fixed number of steps and its own check of the
// interface's method names and shapes, not the work that subtype.c does.
// subtype.c compares a definition's methods in the order they are declared
// and stops at the first one that fails, so its work depends on that order,
// and the engine's counts mustn't. Here both grow with the interface's
// methods, and the engine's count grows by less than subtype.c's work. Each
// distinct pair goes to subtype.c once per query, so k copies of a pair cost
// subtype.c no more than one, and add less than one pair's fixed steps to the
// count.
TEST_F(OverlapTest, ComplexityClosedPairs)
{
  std::string src = closed_tuple_source("m25", 25, 1) +
    closed_tuple_source("m100", 100, 1) + closed_tuple_source("k4", 25, 4);

  TEST_COMPILE(src.c_str());

  size_t small_work;
  size_t large_work;
  size_t reversed_work;
  OverlapRun small = measure_work(type_of("am25"), type_of("bm25"), &opt,
    &small_work);
  OverlapRun large = measure_work(type_of("am100"), type_of("bm100"), &opt,
    &large_work);
  OverlapRun reversed = measure_work(type_of("bm100"), type_of("am100"),
    &opt, &reversed_work);
  ASSERT_EQ(OVERLAP_MAYBE, small.result);
  ASSERT_EQ(OVERLAP_MAYBE, large.result);
  ASSERT_TRUE(large == reversed);
  ASSERT_GE(large_work, 2 * small_work);
  ASSERT_LT(large.total() - small.total(), large_work - small_work);

  size_t one_work;
  size_t four_work;
  OverlapRun one = measure_work(type_of("am25"), type_of("bm25"), &opt,
    &one_work);
  OverlapRun four = measure_work(type_of("ak4"), type_of("bk4"), &opt,
    &four_work);
  ASSERT_EQ(OVERLAP_MAYBE, one.result);
  ASSERT_EQ(OVERLAP_MAYBE, four.result);
  ASSERT_EQ(one_work, four_work);
  ASSERT_LT(four.total() - one.total(), one.steps);
}

// k classes D and k interfaces J, named with `tag`, whose methods each take
// w parameters of type U8 and return the next one, ending in U8 and String.
// n classes C each return the first D, and the interface I returns the first
// J. Each C against I is a pair that holds no type parameter, which subtype.c
// checks through the whole chain.
static std::string closed_chain_source(const std::string& tag, int n, int k,
  int w = 0)
{
  std::string f = "\n  fun f(";

  for(int p = 0; p < w; p++)
    f += std::string((p == 0) ? "" : ", ") + "p" + std::to_string(p) + ": U8";

  f += "): ";
  std::string src;

  for(int j = 0; j < k; j++)
  {
    std::string d = "D" + tag + "N" + std::to_string(j);
    std::string i = "J" + tag + "N" + std::to_string(j);
    std::string next = std::to_string(j + 1);

    if(j + 1 < k)
    {
      src += "class " + d + f + "D" + tag + "N" + next + " => D" + tag + "N" +
        next + "\n";
      src += "interface " + i + f + "J" + tag + "N" + next + "\n";
    } else {
      src += "class " + d + f + "U8 => 0\n";
      src += "interface " + i + f + "String\n";
    }
  }

  std::string first_d = "D" + tag + "N0";
  src += "interface I" + tag + f + "J" + tag + "N0\n";
  std::string u;

  for(int c = 0; c < n; c++)
  {
    std::string name = "C" + tag + "N" + std::to_string(c);
    src += "class " + name + f + first_d + " => " + first_d + "\n";
    u += ((c == 0) ? "" : " | ") + name;
  }

  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    "N0, i" + tag + ": I" + tag + ", u" + tag + ": (" + u + "))\n";
}

// k classes C and k interfaces I in a cycle, named with `tag`, each with a
// method that returns the next one of its kind applied to its type argument
// wrapped in W. `C0[U8]` against `I0[U16]` holds no type parameter, and
// subtype.c's check of it goes around the cycle with type arguments that grow
// at each step until its guard stops it.
static std::string closed_cycle_source(const std::string& tag, int k)
{
  std::string src = "class W" + tag + "[T]\n";

  for(int j = 0; j < k; j++)
  {
    std::string next = std::to_string((j + 1) % k);

    for(int side = 0; side < 2; side++)
    {
      std::string kind = (side == 0) ? "C" : "I";
      std::string name = kind + tag + "N" + std::to_string(j);
      src += std::string((side == 0) ? "class " : "interface ") + name +
        "[A]\n";
      src += "  fun e(): " + kind + tag + "N" + next + "[W" + tag + "[A]] ?" +
        ((side == 0) ? " => error\n" : "\n");
    }
  }

  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    "N0[U8], i" + tag + ": I" + tag + "N0[U16])\n";
}

// A pair that holds no type parameter can lead subtype.c through a cycle of
// definitions whose type arguments grow at each step, so subtype.c's work
// grows faster than the cycle's length. subtype.c's guard stops the
// check, which gives INDETERMINATE. The engine's count of the pair doesn't
// grow with the cycle. Each type has one method: with two, subtype.c's check
// takes time exponential in the cycle's length (ponylang/ponyc#8091).
TEST_F(OverlapTest, ComplexityClosedPairCycle)
{
  std::string src = closed_cycle_source("k5", 5) +
    closed_cycle_source("k20", 20);

  TEST_COMPILE(src.c_str());

  SAME_COUNT_MORE_WORK(INDETERMINATE, "ck5", "ik5", "ck20", "ik20", 8);
}

// A closed pair costs the engine its size, a fixed number of steps and the
// check of the interface's method names and shapes, however much work
// subtype.c does on the chain of definitions behind it, so a union of such
// pairs stops at the first pair after the work limit. subtype.c's work grows
// with the chain's length.
TEST_F(OverlapTest, ComplexityClosedPairChains)
{
  std::string src = closed_chain_source("k10", 1, 10) +
    closed_chain_source("k100", 40, 100);

  TEST_COMPILE(src.c_str());

  size_t small_work;
  size_t large_work;
  OverlapRun small = measure_work(type_of("ck10"), type_of("ik10"), &opt,
    &small_work);
  ASSERT_EQ(OVERLAP_NO, small.result);
  ASSERT_FALSE(overlap_limit_hit());
  OverlapRun large = measure_work(type_of("ck100"), type_of("ik100"),
    &opt, &large_work);
  ASSERT_EQ(OVERLAP_NO, large.result);
  ASSERT_FALSE(overlap_limit_hit());
  OverlapRun large_reversed =
    run_overlap(type_of("ik100"), type_of("ck100"), &opt);
  ASSERT_EQ(OVERLAP_NO, large_reversed.result);
  ASSERT_FALSE(overlap_limit_hit());

  // subtype.c's work grows more than ten times, and the engine's node count
  // by no more than the size of the pair.
  ASSERT_GT(large_work, 10 * small_work);
  ASSERT_LE(large.nodes,
    small.nodes + tree_size(type_of("ck100")) + tree_size(type_of("ik100")));
  ASSERT_EQ(small.total(), large.total());
  ASSERT_EQ(large.total(), large_reversed.total());

  // The union has 40 members.
  UNION_STOPS_AFTER_LIMIT("uk100", "ik100", large.total());
}

// subtype.c's work includes the nodes of each method that it reifies to
// compare two methods, so it grows with the methods' parameters. The
// engine's count of the pair doesn't.
TEST_F(OverlapTest, ComplexityClosedPairSignatures)
{
  std::string src = closed_chain_source("w1", 1, 10, 1) +
    closed_chain_source("w8", 1, 10, 8);

  TEST_COMPILE(src.c_str());

  SAME_COUNT_MORE_WORK(NO, "cw1", "iw1", "cw8", "iw8", 2);
}

// k classes D[A] and k interfaces J[A], named with `tag`, whose methods each
// take 8 parameters of type U8 and return the next one applied to A, ending
// in U8 and String. When `group` is true, each class's method is a method
// group: a default and a specialization for `A <: U8` with the same
// signature. The class C's method returns D0[U8], and the interface I's
// method returns J0[U8]. C against I is a pair that holds no type parameter,
// which subtype.c checks through the whole chain.
static std::string group_chain_source(const std::string& tag, int k,
  bool group)
{
  std::string f = "\n  fun f(";

  for(int p = 0; p < 8; p++)
    f += std::string((p == 0) ? "" : ", ") + "p" + std::to_string(p) + ": U8";

  f += "): ";
  std::string g = " iftype A <: U8";
  std::string src;

  for(int j = 0; j < k; j++)
  {
    std::string d = "D" + tag + "N" + std::to_string(j);
    std::string i = "J" + tag + "N" + std::to_string(j);
    std::string next_d = "D" + tag + "N" + std::to_string(j + 1) + "[A]";
    std::string next_i = "J" + tag + "N" + std::to_string(j + 1) + "[A]";
    std::string result = (j + 1 < k) ? next_d : "U8";
    std::string body = (j + 1 < k) ? next_d : "0";

    src += "class " + d + "[A]" + f + result + " => " + body;

    if(group)
      src += f + result + g + " => " + body;

    src += "\ninterface " + i + "[A]" + f +
      ((j + 1 < k) ? next_i : "String") + "\n";
  }

  std::string d0 = "D" + tag + "N0[U8]";
  src += "interface I" + tag + f + "J" + tag + "N0[U8]\n";
  src += "class C" + tag + f + d0 + " => " + d0 + "\n";
  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    ", i" + tag + ": I" + tag + ")\n";
}

// subtype.c's work includes the nodes of each method of a method group that
// it reifies to pick the method to compare, the specializations as well as
// the default. The engine's count of the pair doesn't.
TEST_F(OverlapTest, ComplexityClosedPairGroupSignatures)
{
  std::string src = group_chain_source("p", 10, false) +
    group_chain_source("g", 10, true);

  TEST_COMPILE(src.c_str());

  SAME_COUNT_MORE_WORK(NO, "cp", "ip", "cg", "ig", 1);
}

// k traits, named with `tag`, each of which provides the next with its type
// argument doubled: T1[A] is T2[(A, A)], and so on up to Tk. n classes C
// provide T1[U8]. Each C against `Tk[U8]` is a pair that holds no type
// parameter, and subtype.c's check of it reifies each trait in the chain, so
// it builds type arguments of up to 2^k elements. Each C against the
// unrelated trait Z gives NO without subtype.c, because no C provides Z.
static std::string doubling_chain_source(const std::string& tag, int n,
  int k)
{
  std::string t = "T" + tag + "N";
  std::string src = "trait Z" + tag + "\n";

  for(int j = 1; j < k; j++)
    src += "trait " + t + std::to_string(j) + "[A] is " + t +
      std::to_string(j + 1) + "[(A, A)]\n";

  src += "trait " + t + std::to_string(k) + "[A]\n";
  std::string u;

  for(int c = 0; c < n; c++)
  {
    std::string name = "C" + tag + "N" + std::to_string(c);
    src += "class " + name + " is " + t + "1[U8]\n";
    u += ((c == 0) ? "" : " | ") + name;
  }

  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    "N0, z" + tag + ": Z" + tag + ", t" + tag + ": " + t + std::to_string(k) +
    "[U8], u" + tag + ": (" + u + "))\n";
}

// k aliases, named with `tag`, each of which is the next applied to its type
// argument doubled: A1[X] is A2[(X, X)], and so on up to Ak[X] is X. When
// `in_super` is false, the class C's method returns A1[U8] and the interface
// I's method returns String; when it is true, C's method returns String and
// I's method returns A1[U8]. C against I is a pair that holds no type
// parameter, and subtype.c's check of it unfolds each alias in the chain, so
// it builds type arguments of up to 2^k elements.
static std::string doubling_alias_source(const std::string& tag, int k,
  bool in_super = false)
{
  std::string a = "A" + tag + "N";
  std::string src;

  for(int j = 1; j < k; j++)
    src += "type " + a + std::to_string(j) + "[X] is " + a +
      std::to_string(j + 1) + "[(X, X)]\n";

  src += "type " + a + std::to_string(k) + "[X] is X\n";

  if(in_super)
  {
    src += "class C" + tag + "\n  fun f(): String => \"\"\n";
    src += "interface I" + tag + "\n  fun f(): " + a + "1[U8]\n";
  } else {
    src += "class C" + tag + "\n  fun f(): " + a + "1[U8] => error\n";
    src += "interface I" + tag + "\n  fun f(): String\n";
  }

  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    ", i" + tag + ": I" + tag + ")\n";
}

// subtype.c's work includes the nodes of the trees that its checks build by
// reification and by unfolding aliases. Two more traits or aliases in a
// doubling chain make those trees four times as large, but the engine's
// count of the pair doesn't grow, except, for the traits, by the provides
// lists that it examines to find that a class can provide the trait, which
// grow by far less than subtype.c's work. A union of such pairs stops at the
// first pair after the work limit. The engine decides that a class doesn't
// provide a trait without subtype.c.
TEST_F(OverlapTest, ComplexityClosedPairBuiltTrees)
{
  std::string src = doubling_chain_source("k8", 1, 8) +
    doubling_chain_source("k10", 20, 10) + doubling_alias_source("a8", 8) +
    doubling_alias_source("a10", 10) + doubling_alias_source("s8", 8, true) +
    doubling_alias_source("s10", 10, true);

  TEST_COMPILE(src.c_str());

  size_t tk8_work;
  size_t tk10_work;
  size_t tk10_reversed_work;
  OverlapRun tk8 = measure_work(type_of("ck8"), type_of("tk8"), &opt,
    &tk8_work);
  OverlapRun tk10 = measure_work(type_of("ck10"), type_of("tk10"), &opt,
    &tk10_work);
  OverlapRun tk10_reversed = measure_work(type_of("tk10"), type_of("ck10"),
    &opt, &tk10_reversed_work);
  ASSERT_FALSE(tk10_reversed.hit);
  ASSERT_EQ(OVERLAP_NO, tk8.result);
  ASSERT_EQ(OVERLAP_NO, tk10.result);
  ASSERT_TRUE(tk10 == tk10_reversed);
  ASSERT_GE(tk10_work, 3 * tk8_work);
  ASSERT_LT(tk10.total() - tk8.total(), (tk10_work - tk8_work) / 100);
  SAME_COUNT_MORE_WORK(NO, "ca8", "ia8", "ca10", "ia10", 3);
  SAME_COUNT_MORE_WORK(NO, "cs8", "is8", "cs10", "is10", 3);

  // The union has 20 members.
  size_t pair = run_overlap(type_of("ck10"), type_of("tk10"), &opt).total();
  UNION_STOPS_AFTER_LIMIT("uk10", "tk10", pair);

  // No class provides Z. The engine walks the provides lists, which hold one
  // more trait each in the longer chain.
  size_t zk8_work;
  size_t zk10_work;
  OverlapRun zk8 = measure_work(type_of("ck8"), type_of("zk8"), &opt,
    &zk8_work);
  OverlapRun zk10 = measure_work(type_of("ck10"), type_of("zk10"), &opt,
    &zk10_work);
  ASSERT_EQ(OVERLAP_NO, zk8.result);
  ASSERT_EQ(OVERLAP_NO, zk10.result);
  ASSERT_EQ(0u, zk8_work);
  ASSERT_EQ(0u, zk10_work);
  ASSERT_LE(zk10.total(), 2 * zk8.total());
}

// A chain of n distinct classes and n distinct interfaces, named with `tag`,
// whose methods each return the next one. Neither a revisit nor the guard
// stops it, so each level holds one more relation step in progress.
static std::string method_chain_source(const std::string& tag, int n)
{
  std::string src;

  for(int i = 0; i < n; i++)
  {
    std::string c = "C" + tag + "N" + std::to_string(i);
    std::string next = std::to_string(i + 1);
    std::string i_name = "I" + tag + "N" + std::to_string(i);
    src += "class " + c + "[T]\n";

    if(i + 1 < n)
      src += "  fun f(): C" + tag + "N" + next + "[T] ? => error\n";
    else
      src += "  fun f(): U8 => 0\n";

    src += "interface " + i_name + "\n";

    if(i + 1 < n)
      src += "  fun f(): I" + tag + "N" + next + " ?\n";
    else
      src += "  fun f(): U16 ?\n";
  }

  return src + "interface Test" + tag + "\n  fun z[A](a" + tag + ": C" + tag +
    "N0[A], b" + tag + ": I" + tag + "N0)\n";
}

// The depth limit stops a chain longer than the limit with INDETERMINATE,
// before it can use up the C stack. A shorter chain still gives NO.
TEST_F(OverlapTest, DepthLimitStopsLongChains)
{
  std::string src = method_chain_source("p", 100) +
    method_chain_source("q", 3600);

  TEST_COMPILE(src.c_str());

  OverlapRun shorter = run_overlap(type_of("ap"), type_of("bp"), &opt);
  ASSERT_EQ(OVERLAP_NO, shorter.result);
  OverlapRun reversed = run_overlap(type_of("bp"), type_of("ap"), &opt);
  ASSERT_EQ(OVERLAP_NO, reversed.result);
  size_t limit = 64 * std::max(shorter.total(), reversed.total());
  overlap_set_work_limit(limit);

  // The longer chain stops within the work limit, so the depth limit stopped
  // it.
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "aq", "bq", true));
  ASSERT_LT(run_overlap(type_of("aq"), type_of("bq"), &opt).total(), limit);
  ASSERT_LT(run_overlap(type_of("bq"), type_of("aq"), &opt).total(), limit);
}

// Four pairs, named with `tag`, each of which nests one kind of call n deep:
// tuples nested n deep that hold no type parameter, which relate decomposes
// one level at a time; a chain of n bindings, each naming the one before it,
// which the occurs check follows; aliases of intersections nested n deep,
// which flattening the intersection unfolds; and a chain of n aliases inside
// a type argument, which the check for a type that holds no type parameter
// unfolds.
static std::string nested_source(const std::string& tag, int n)
{
  std::string src = "class Bar" + tag + "[T]\nclass Foo" + tag + "[";

  for(int i = 0; i <= n; i++)
    src += std::string((i == 0) ? "" : ", ") + "X" + std::to_string(i);

  src += "]\n";

  std::string tuple_u8 = "U8";
  std::string tuple_string = "String";

  for(int i = 0; i < n; i++)
  {
    tuple_u8 = "(" + tuple_u8 + ", U8)";
    tuple_string = "(" + tuple_string + ", U8)";
  }

  std::string params;
  std::string occ_a = "Foo" + tag + "[";
  std::string occ_b = "Foo" + tag + "[";

  for(int i = 1; i <= n; i++)
  {
    std::string a = "A" + tag + "N" + std::to_string(i);
    params += a + ", ";
    occ_a += a + ", ";

    if(i == 1)
      occ_b += "U8, ";
    else
      occ_b += "Bar" + tag + "[A" + tag + "N" + std::to_string(i - 1) + "], ";
  }

  std::string last = "A" + tag + "N" + std::to_string(n);
  occ_a += last + "]";
  occ_b += "Bar" + tag + "[(" + last + ", U8)]]";

  src += "interface I" + tag + "\n  fun i(): U8\n";
  src += "interface J" + tag + "\n  fun i(): U8\n  fun j(): U8\n";
  src += "interface Box" + tag + "[T]\n";

  for(int i = 0; i < n; i++)
  {
    src += "type X" + tag + "N" + std::to_string(i) + "[Y] is (Box" + tag +
      "[Y] & X" + tag + "N" + std::to_string(i + 1) + "[Y])\n";
  }

  src += "type X" + tag + "N" + std::to_string(n) + "[Y] is (Box" + tag +
    "[Y] & I" + tag + ")\n";
  src += "class C" + tag + "[T]\n  fun f(): X" + tag + "N0[T] ? => error\n";
  src += "interface K" + tag + "\n  fun f(): J" + tag + " ?\n";

  for(int i = 0; i < n; i++)
  {
    src += "type T" + tag + "N" + std::to_string(i) + " is (T" + tag + "N" +
      std::to_string(i + 1) + ", U8)\n";
  }

  src += "type T" + tag + "N" + std::to_string(n) + " is U8\n";
  src += "class W" + tag + "[T]\n";

  return src + "interface Test" + tag + "\n  fun z[" + params + "Q](" +
    "tuple_u8" + tag + ": " + tuple_u8 + ", tuple_string" + tag + ": " +
    tuple_string + ", occ_a" + tag + ": " + occ_a + ", occ_b" + tag + ": " +
    occ_b + ", c" + tag + ": C" + tag + "[Q], k" + tag + ": K" + tag +
    ", walk_q" + tag + ": (W" + tag + "[T" + tag + "N0], Q), walk_u8" + tag +
    ": (W" + tag + "[T" + tag + "N0], U8))\n";
}

// Relation steps, the occurs check, flattening an intersection and the check
// for a type that holds no type parameter each nest a C call for each level
// they go down, and all of them count toward the depth limit. Each pair
// nested 20 deep finishes. Each one nested 200 deep stops with INDETERMINATE
// within a work limit of 64 times the shorter pair's count, so the depth
// limit stopped it.
TEST_F(OverlapTest, DepthLimitCountsNestedCalls)
{
  std::string src = nested_source("s", 20) + nested_source("l", 200);

  TEST_COMPILE(src.c_str());

  struct Shape
  {
    const char* a;
    const char* b;
    overlap_t shorter;
  };

  const Shape shapes[] = {
    {"tuple_u8", "tuple_string", OVERLAP_NO},
    {"occ_a", "occ_b", OVERLAP_NO},
    {"c", "k", OVERLAP_NO},
    {"walk_q", "walk_u8", OVERLAP_MAYBE},
  };

  for(const Shape& shape : shapes)
  {
    std::string sa = std::string(shape.a) + "s";
    std::string sb = std::string(shape.b) + "s";
    std::string la = std::string(shape.a) + "l";
    std::string lb = std::string(shape.b) + "l";

    overlap_set_work_limit(0);
    OverlapRun shorter = run_overlap(type_of(sa.c_str()), type_of(sb.c_str()),
      &opt);
    ASSERT_EQ(shape.shorter, shorter.result) << sa;
    ASSERT_FALSE(overlap_limit_hit()) << sa;
    OverlapRun reversed = run_overlap(type_of(sb.c_str()),
      type_of(sa.c_str()), &opt);
    ASSERT_EQ(shape.shorter, reversed.result) << sa;
    ASSERT_FALSE(overlap_limit_hit()) << sa;

    size_t limit = 64 * std::max(shorter.total(), reversed.total());
    overlap_set_work_limit(limit);
    ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, la.c_str(),
      lb.c_str(), true));
    ASSERT_LT(run_overlap(type_of(la.c_str()), type_of(lb.c_str()),
      &opt).total(), limit) << la;
    ASSERT_LT(run_overlap(type_of(lb.c_str()), type_of(la.c_str()),
      &opt).total(), limit) << la;
  }
}

// The concrete runtime types in `type`: a class, actor, primitive or struct
// with any type arguments, or a tuple of those, found as `type` itself or as
// a member of its unions and intersections, with aliases unfolded. Appends
// copies, which the caller frees.
static void collect_runtime_types(ast_t* type, std::vector<ast_t*>* out)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
      {
        collect_runtime_types(unfolded, out);
        ast_free_unattached(unfolded);
      }
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        collect_runtime_types(c, out);
      return;

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return;

      switch(ast_id(def))
      {
        case TK_CLASS:
        case TK_ACTOR:
        case TK_PRIMITIVE:
        case TK_STRUCT:
          out->push_back(ast_dup(type));
          return;

        default:
          return;
      }
    }

    case TK_TUPLETYPE:
    {
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(ast_id(c) != TK_NOMINAL)
          return;

        ast_t* def = (ast_t*)ast_data(c);

        if((def == NULL) || (ast_id(def) == TK_TRAIT) ||
          (ast_id(def) == TK_INTERFACE))
          return;
      }

      out->push_back(ast_dup(type));
      return;
    }

    default:
      return;
  }
}

// Whether `type` names the type parameter `typeparam`, itself or through the
// constraint of a type parameter it names. Doesn't end if a type argument in a
// constraint names the constraint's own type parameter.
static bool names_typeparam(ast_t* type, ast_t* typeparam)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if((def != NULL) && (typeparam_root(def) == typeparam_root(typeparam)))
      return true;

    ast_t* constraint = typeparam_constraint(type);

    if((constraint != NULL) && names_typeparam(constraint, typeparam))
      return true;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(names_typeparam(c, typeparam))
      return true;
  }

  return false;
}

// Soundness: when the engine says NO for a generic pair, no substitution of
// witnesses for its type parameters lets one runtime type be a subtype of
// both sides. The witnesses include the unusual ones that make the engine's
// rules conservative: an intersection of a trait and an interface, a
// recursive alias R that is the same type as TWrap[R], a recursive alias
// through a union, structurally equal interfaces, an F-bounded class,
// `Any tag` and a tuple that a union with `Any tag` absorbs, type arguments
// with capabilities, a bare lambda type, `Pointer[None]`, a class that
// provides a trait and an interface, an alias whose body holds `^`, and an
// interface with no methods. Each pair marked to give NO reaches a rule that
// gives NO, and each pair has at least one substitution that meets the
// constraints.
TEST_F(OverlapTest, NoIsSoundForWitnessSubstitutions)
{
  const char* src =
    "class Box[T]\n"
    "class Wrap[T: #any*]\n"
    "class Pair[X, Y]\n"
    "class C1\n"
    "class C2\n"
    "trait TW\n"
    "class CTW is TW\n"
    "interface IE1\n"
    "  fun f(): U8\n"
    "interface IE2\n"
    "  fun f(): U8\n"
    "class CE\n"
    "  fun f(): U8 => 0\n"
    "interface Cmp[T]\n"
    "  fun cmp(t: T): Bool\n"
    "class FB is Cmp[FB]\n"
    "  fun cmp(t: FB): Bool => true\n"
    "trait TWrap[T]\n"
    "class CR is TWrap[(R | CR)]\n"
    "type R is TWrap[(R | CR)]\n"
    "type S is Pair[S, (S | U8)]\n"
    "class CMissing[A]\n"
    "  fun f(): A => error\n"
    "interface IMissing[B]\n"
    "  fun g(): B\n"
    "class CGet[A]\n"
    "  fun get(): A => error\n"
    "interface IGet[B]\n"
    "  fun get(): Wrap[B]\n"
    "interface JFG\n"
    "  fun f(): U8\n"
    "  fun g(): U8\n"
    "type SA is String\n"
    "class CBare[A]\n"
    "  fun f(): @{(A): None} ? => error\n"
    "interface IPtr[B]\n"
    "  fun f(): Pointer[B] ?\n"
    "trait TG[X]\n"
    "interface IG[X]\n"
    "  fun f(): X\n"
    "class CTG is TG[U8]\n"
    "  fun f(): U8 => 0\n"
    "type SE is String iso^\n"
    "interface Phantom[X]\n"
    "class CNP[A]\n"
    "  fun f(): A => error\n"
    "interface IP[B]\n"
    "  fun f(): B ?\n"
    "interface I1[X]\n"
    "  fun a(): X ?\n"
    "interface I2[X]\n"
    "  fun b(): X ?\n"
    "interface I12[X]\n"
    "  fun a(): X ?\n"
    "  fun b(): X ?\n"
    "class KU[A]\n"
    "  fun f(x: (I12[A] | U8)) => None\n"
    "interface J12[A]\n"
    "  fun f(x: (I1[A] & I2[A]))\n"
    "struct SG[X]\n"
    "  fun f(): U8 => 0\n"
    "class \\nosupertype\\ NSG[X]\n"
    "  fun f(): U8 => 0\n"
    "interface IAny\n"
    "  fun f(): Any ?\n"
    "trait TI\n"
    "interface ITI is TI\n"
    "class CITI[A] is ITI\n"
    "class CNew[A]\n"
    "  new create() => None\n"
    "interface INew[B]\n"
    "  fun create(): B\n"
    "class CParams[A]\n"
    "  fun f(x: A) => None\n"
    "interface IParams[B]\n"
    "  fun f()\n"
    "class CTypeParams[A]\n"
    "  fun f[Q](): A => error\n"
    "interface ITypeParams[B]\n"
    "  fun f(): B\n"
    "class CPart[A]\n"
    "  fun f(): A ? => error\n"
    "interface INoPart[B]\n"
    "  fun f(): B\n"
    "class CQ[A]\n"
    "  fun f(x: U8): A => error\n"
    "interface IQ[B]\n"
    "  fun f(x: (U8 | String)): B\n"
    "class CU[A]\n"
    "  fun f(): U8 => 0\n"
    "interface IU[B: String val]\n"
    "  fun f(): B\n"
    "class CN\n"
    "  fun f(): U8 => 0\n"
    "interface ITup[B]\n"
    "  fun f(): (B, U8)\n"

    "interface Witnesses\n"
    "  fun w(w_u8: U8, w_string: String, w_wrap_u8: Wrap[U8],\n"
    "    w_wrap_string: Wrap[String], w_tw: TW, w_ctw: CTW, w_ie1: IE1,\n"
    "    w_ie2: IE2, w_ce: CE, w_fb: FB, w_r: R, w_s: S,\n"
    "    w_c1: C1, w_c2: C2, w_tw_ie1: (TW & IE1), w_none: None,\n"
    "    w_any: Any tag, w_tuple_any: (Any tag, U8), w_jfg: JFG,\n"
    "    w_wrap_iso: Wrap[String iso], w_wrap_tag: Wrap[String tag],\n"
    "    w_bare: @{(): None}, w_ptr_none: Pointer[None], w_ctg: CTG,\n"
    "    w_wrap_se: Wrap[SE], w_phantom: Phantom[U8])\n"

    "interface Test\n"
    "  fun z[A, B, X: C1, Y: C2, T: String val, V: IE1, W: TW,\n"
    "    Z: IE1, VI: (IE1 & V)]\n"
    "    (box_a: Box[A], wrap_b: Wrap[B], box_b: Box[B],\n"
    "     box_tuple_a: Box[(A, U8)], box_wrap_a: Box[Wrap[A]],\n"
    "     box_twrap_a: Box[TWrap[A]], box_w: Box[W], box_z: Box[Z],\n"
    "     box_pair_a: Box[Pair[A, (A | U8)]],\n"
    "     box_wrap_tuple_a: Box[(Wrap[A], U8)],\n"
    "     c_missing_a: CMissing[A], i_missing_b: IMissing[B],\n"
    "     c_get_a: CGet[A], i_get_a: IGet[A],\n"
    "     box_wrap_t: Box[Wrap[T]], box_wrap_u8: Box[Wrap[U8]],\n"
    "     pair_aa: Pair[A, A], pair_wrap_a_u8: Pair[Wrap[A], U8],\n"
    "     box_x: Box[X], box_y: Box[Y], x: X, y: Y, a: A, b: B,\n"
    "     a_u8: (A | U8), b_string: (B | String), tuple_ab: (A, B),\n"
    "     tuple_ba: (B, A), box_any_tuple_a: Box[((A | Any tag), U8)],\n"
    "     box_b_tuple_a: Box[((A | B), U8)],\n"
    "     box_isect_tuple_a: Box[((TG[A] & TW), U8)],\n"
    "     box_ie1_v: Box[VI], box_jfg: Box[JFG],\n"
    "     wrap_iso_alias: Wrap[String iso!], wrap_tag: Wrap[String tag],\n"
    "     wrap_trn_alias: Wrap[String trn!], wrap_box: Wrap[String box],\n"
    "     wrap_sa_eph: Wrap[SA iso^], wrap_iso: Wrap[String iso],\n"
    "     c_bare_a: CBare[A], i_ptr_b: IPtr[B], tg_a: TG[A], ig_b: IG[B],\n"
    "     pair_a_wrap_se: Pair[A, Wrap[SE]], tuple_a_u8: (A, U8),\n"
    "     tuple_a_u8_u8: (A, U8, U8),\n"
    "     cn: CN, itup_a: ITup[A], pair_a_u8: Pair[A, U8],\n"
    "     pair_a_u8_string: Pair[A, (U8 | String)], w_tp: W,\n"
    "     pair_a_wrap_eph: Pair[A, Wrap[String iso^]],\n"
    "     box_a_u8: Box[(A | U8)], box_u8_string: Box[(U8 | String)],\n"
    "     cnp_a: CNP[A], ip_b: IP[B], ku_a: KU[A], j12_a: J12[A],\n"
    "     sg_a: SG[A], nsg_a: NSG[A], ie1: IE1, bare_a: @{(A): None},\n"
    "     i_any: IAny, i_ptr_u8: IPtr[U8], box_ig_a: Box[IG[A]],\n"
    "     box_tg_b: Box[TG[B]], citi_a: CITI[A], ti: TI,\n"
    "     c_new_a: CNew[A], i_new_u8: INew[U8], c_params_a: CParams[A],\n"
    "     i_params_u8: IParams[U8], c_tparams_a: CTypeParams[A],\n"
    "     i_tparams_u8: ITypeParams[U8], c_part_a: CPart[A],\n"
    "     i_nopart_u8: INoPart[U8], cq_a: CQ[A], iq_u8: IQ[U8],\n"
    "     cu_a: CU[A], iu_t: IU[T], isect_tw_tg_a: (TW & TG[A]), ctw: CTW,\n"
    "     pair_u8_iso: Pair[U8, String iso],\n"
    "     pair_u8_val: Pair[U8, String val])";

  TEST_COMPILE(src);

  const char* witness_names[] = {"w_u8", "w_string", "w_wrap_u8",
    "w_wrap_string", "w_tw", "w_ctw", "w_ie1", "w_ie2", "w_ce", "w_fb", "w_r",
    "w_s", "w_c1", "w_c2", "w_tw_ie1", "w_none", "w_any", "w_tuple_any",
    "w_jfg", "w_wrap_iso", "w_wrap_tag", "w_bare", "w_ptr_none",
    "w_ctg", "w_wrap_se", "w_phantom", NULL};

  std::vector<ast_t*> witnesses;
  std::vector<ast_t*> universe;

  for(size_t i = 0; witness_names[i] != NULL; i++)
  {
    ast_t* w = type_of(witness_names[i]);
    ASSERT_NE((ast_t*)NULL, w);
    witnesses.push_back(w);
    collect_runtime_types(w, &universe);
  }

  ast_t* method = lookup_member("Test", "z");
  ASSERT_NE((ast_t*)NULL, method);
  ast_t* typeparams = ast_childidx(method, 2);
  size_t param_count = ast_childcount(typeparams);

  struct GenericPair
  {
    const char* a;
    const char* b;
    bool expect_no;
  };

  const GenericPair pairs[] = {
    {"box_a", "wrap_b", true},
    {"box_a", "box_b", false},
    {"box_a", "box_tuple_a", true},
    {"box_a", "box_wrap_a", false},
    {"box_a", "box_twrap_a", false},
    {"box_a", "box_pair_a", false},
    {"box_a", "box_wrap_tuple_a", false},
    {"c_missing_a", "i_missing_b", true},
    {"c_get_a", "i_get_a", false},
    {"box_wrap_t", "box_wrap_u8", true},
    {"pair_aa", "pair_wrap_a_u8", true},
    {"box_x", "box_y", false},
    {"box_w", "box_z", false},
    {"x", "y", true},
    {"a", "b", false},
    {"a_u8", "b_string", false},
    {"tuple_ab", "tuple_ba", false},
    {"box_a", "box_any_tuple_a", false},
    {"box_a", "box_b_tuple_a", false},
    {"box_a", "box_isect_tuple_a", false},
    {"box_ie1_v", "box_jfg", false},
    {"wrap_iso_alias", "wrap_tag", false},
    {"wrap_trn_alias", "wrap_box", false},
    {"wrap_sa_eph", "wrap_iso", false},
    {"c_bare_a", "i_ptr_b", true},
    {"tg_a", "ig_b", false},
    {"pair_a_wrap_se", "pair_a_wrap_eph", false},
    {"box_a_u8", "box_u8_string", false},
    {"cnp_a", "ip_b", false},
    {"ku_a", "j12_a", false},
    {"sg_a", "ie1", true},
    {"nsg_a", "ie1", true},
    {"bare_a", "ie1", true},
    {"c_bare_a", "i_any", true},
    {"c_bare_a", "i_ptr_u8", true},
    {"tuple_ab", "box_a", true},
    {"tuple_ab", "tg_a", true},
    {"tuple_ab", "ig_b", true},
    {"box_ig_a", "box_tg_b", true},
    {"citi_a", "ti", true},
    {"c_new_a", "i_new_u8", true},
    {"c_params_a", "i_params_u8", true},
    {"c_tparams_a", "i_tparams_u8", true},
    {"c_part_a", "i_nopart_u8", true},
    {"cq_a", "iq_u8", true},
    {"cu_a", "iu_t", true},
    {"isect_tw_tg_a", "ctw", true},
    {"pair_u8_iso", "pair_u8_val", true},
    {"tuple_a_u8", "tuple_a_u8_u8", true},
    {"cn", "itup_a", true},
    {"pair_a_u8", "pair_a_u8_string", true},
    {"w_tp", "ctw", false},
    {NULL, NULL, false}
  };

  size_t no_count = 0;
  size_t expected_no = 0;
  size_t guard_stops = 0;
  bool box_w_z_witnessed = false;

  for(size_t p = 0; pairs[p].a != NULL; p++)
  {
    ast_t* generic_a = type_of(pairs[p].a);
    ast_t* generic_b = type_of(pairs[p].b);
    overlap_t ab = could_overlap(generic_a, generic_b, &opt);
    overlap_t ba = could_overlap(generic_b, generic_a, &opt);

    if(pairs[p].expect_no)
    {
      EXPECT_EQ(OVERLAP_NO, ab) << pairs[p].a << " vs " << pairs[p].b;
      EXPECT_EQ(OVERLAP_NO, ba) << pairs[p].b << " vs " << pairs[p].a;
      expected_no++;
    }

    if((ab == OVERLAP_NO) || (ba == OVERLAP_NO))
      no_count++;

    // Only the type parameters that the pair names, itself or through a
    // constraint, vary. Each of the others takes the first witness that meets
    // its constraint, given what the type parameters before it take.
    std::vector<size_t> varying;
    std::vector<size_t> fixed(param_count, 0);
    size_t k = 0;

    for(ast_t* tp = ast_child(typeparams); tp != NULL;
      tp = ast_sibling(tp), k++)
    {
      if(names_typeparam(generic_a, tp) || names_typeparam(generic_b, tp))
      {
        varying.push_back(k);
        continue;
      }

      for(size_t w = 0; w < witnesses.size(); w++)
      {
        fixed[k] = w;
        ast_t* typeargs = ast_from(typeparams, TK_TYPEARGS);

        for(size_t pick : fixed)
          ast_append(typeargs, ast_dup(witnesses[pick]));

        ast_t* constraint = reify(ast_childidx(tp, 1), typeparams, typeargs,
          &opt, true);
        bool meets = (ast_id(constraint) == TK_NONE) ||
          is_subtype_constraint(witnesses[w], constraint, NULL, &opt);
        ast_free_unattached(constraint);
        ast_free_unattached(typeargs);

        if(meets)
          break;
      }
    }

    // Every substitution of witnesses for the varying type parameters, as the
    // digits of a number in base witnesses.size().
    size_t combos = 1;
    size_t valid = 0;

    for(size_t v = 0; v < varying.size(); v++)
      combos *= witnesses.size();

    for(size_t combo = 0; combo < combos; combo++)
    {
      std::vector<size_t> picks = fixed;
      size_t rest = combo;

      for(size_t v : varying)
      {
        picks[v] = rest % witnesses.size();
        rest /= witnesses.size();
      }

      ast_t* typeargs = ast_from(typeparams, TK_TYPEARGS);

      for(size_t pick : picks)
        ast_append(typeargs, ast_dup(witnesses[pick]));

      if(!check_constraints(method, typeparams, typeargs, false, &opt))
      {
        ast_free_unattached(typeargs);
        continue;
      }

      valid++;

      ast_t* ra = reify(generic_a, typeparams, typeargs, &opt, true);
      ast_t* rb = reify(generic_b, typeparams, typeargs, &opt, true);
      ASSERT_NE((ast_t*)NULL, ra);
      ASSERT_NE((ast_t*)NULL, rb);

      std::vector<ast_t*> candidates;
      collect_runtime_types(ra, &candidates);
      collect_runtime_types(rb, &candidates);

      bool witnessed = false;

      for(ast_t* c : universe)
        candidates.push_back(ast_dup(c));

      for(ast_t* c : candidates)
      {
        bool stopped_a = false;
        bool stopped_b = false;

        bool sub_a = is_subtype_ignore_cap_noting_guard(c, ra, &stopped_a,
          &opt);
        bool sub_b = sub_a &&
          is_subtype_ignore_cap_noting_guard(c, rb, &stopped_b, &opt);

        if(stopped_a || stopped_b)
          guard_stops++;

        if(sub_b)
        {
          witnessed = true;

          EXPECT_TRUE((ab != OVERLAP_NO) && (ba != OVERLAP_NO))
            << pairs[p].a << " vs " << pairs[p].b << " is NO, but "
            << ast_print_type(c, opt.strtab) << " is a subtype of "
            << ast_print_type(ra, opt.strtab) << " and of "
            << ast_print_type(rb, opt.strtab);
        }
      }

      if(witnessed && (std::string(pairs[p].a) == "box_w"))
        box_w_z_witnessed = true;

      for(ast_t* c : candidates)
        ast_free_unattached(c);

      ast_free_unattached(ra);
      ast_free_unattached(rb);
      ast_free_unattached(typeargs);
    }

    EXPECT_GT(valid, 0u) << pairs[p].a << " vs " << pairs[p].b;
  }

  for(ast_t* c : universe)
    ast_free_unattached(c);

  // The pairs marked to give NO must give it, and some substitution must
  // give `Box[W]` and `Box[Z]` a common runtime type. A subtype check that
  // subtype.c's guard stopped gives no answer either way.
  ASSERT_GE(no_count, expected_no);
  ASSERT_TRUE(box_w_z_witnessed);
  ASSERT_EQ(0u, guard_stops);
}

// The orders that the language says don't change a program's meaning don't
// change the engine's result or work either: the order of the type
// declarations, of a type's methods, of the members of a union or an
// intersection, of a provides list, and of the two arguments. The engine
// sorts what it compares by the keys of the definitions, which order names
// by their length first. Each query here has work that a different order
// would change: a union whose members give different results, an interface
// whose methods do, a provides list whose entries do, an intersection that
// must be a subtype of an interface, whose members provide the interface's
// methods between them and two of which have a method of one name, and a
// chain that reaches the depth limit in one member of a union. `Ok` sorts
// before the chain's `CqN0` and `QuickMatch` after it, so one union stops at
// the depth limit and the other gives MAYBE.
TEST_F(OverlapTest, CanonicalOrderNamedTypes)
{
  std::string src = method_chain_source("q", 200) +
    "class Box[T]\n"
    "class Ok[T]\n"
    "  fun f(): IqN1 ? => error\n"
    "class QuickMatch[T]\n"
    "  fun f(): IqN1 ? => error\n"
    "trait T1[X]\n"
    "trait T2[X]\n"
    "trait T3[X]\n"
    "class CT[X] is <<&T1[X];T2[X];T3[X]>>\n"
    "class CM[T]\n"
    "  fun f(): T => error\n"
    "  fun g(): U8 => 0\n"
    "  fun h(): String => \"\"\n"
    "interface IM\n"
    "  fun f(): U8\n"
    "  fun g(): U8\n"
    "  fun h(): U8\n"
    "interface IA\n"
    "  fun a(): U8\n"
    "interface IB\n"
    "  fun a(): U16\n"
    "  fun b(): U16\n"
    "interface IC\n"
    "  fun c(): String\n"
    "interface JABC\n"
    "  fun a(): U8\n"
    "  fun b(): U8\n"
    "  fun c(): String\n"
    "interface IT[X]\n"
    "class H[T]\n"
    "  fun get(): <<&IA;IB;IC;IT[T]>> => error\n"
    "interface HJ\n"
    "  fun get(): JABC\n"
    "interface Probe\n"
    "  fun z[A, B](ok_or_deep: <<|CqN0[A];Ok[A]>>,\n"
    "    deep_or_quick: <<|CqN0[A];QuickMatch[A]>>, iq: IqN0,\n"
    "    box_alts: Box[<<|A;U8;String>>], box_two: Box[<<|String;B>>],\n"
    "    ct: CT[A], t3: T3[U8], cm: CM[A], im: IM, h: H[A], hj: HJ)\n";

  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"ok_or_deep", "iq"}, {"deep_or_quick", "iq"},
    {"box_alts", "box_two"}, {"ct", "t3"}, {"cm", "im"}, {"h", "hj"}},
    16, {}, &first));

  ASSERT_EQ(OVERLAP_MAYBE, first[0].result);
  ASSERT_FALSE(first[0].hit);
  ASSERT_EQ(OVERLAP_INDETERMINATE, first[1].result);
  ASSERT_TRUE(first[1].hit);
  ASSERT_EQ(OVERLAP_MAYBE, first[2].result);
  ASSERT_EQ(OVERLAP_MAYBE, first[3].result);
  ASSERT_EQ(OVERLAP_NO, first[4].result);
  ASSERT_EQ(OVERLAP_NO, first[5].result);
}

// Two unbound type parameters of equal rank that are linked keep the
// constraints of both, as one set sorted by cmp_type, and the root is the
// one whose key sorts first. So moving the methods that declare them changes
// neither the order in which the linked class's constraints are checked nor
// the root: U8 is a subtype of Any but not of IU, and a check that stops at
// IU first does less work.
TEST_F(OverlapTest, EqualRankLinksInEveryOrder)
{
  const char* src =
    "class Pair[X, Y]\n"
    "interface IU\n"
    "  fun u(): U8\n"
    "interface Test\n"
    "  fun first[A: Any #any](x: Pair[A, A]) => None\n"
    "  fun second[B: IU](y: Pair[B, U8]) => None\n"
    "  fun third[C: IU](w: Pair[C, C]) => None\n"
    "  fun fourth[D: Any #any](v: Pair[D, U8]) => None\n";

  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"x", "y"}, {"w", "v"}}, 12, {}, &first));

  ASSERT_EQ(OVERLAP_NO, first[0].result);
  ASSERT_EQ(OVERLAP_NO, first[1].result);
}

// The engine gives subtype.c each pair that holds no type parameter whole,
// and subtype.c compares an interface's methods in the order they are
// declared. Here one method's check stops at subtype.c's guard, as f alone
// shows, and the other fails, as g alone shows. subtype.c's answer, and so
// the engine's, must not depend on which method it checks first. In `grow`
// against `loop`, g also fails at each level of f's chain. In `split`
// against `split_loop`, f's chain is that of f alone, which stops at the
// guard.
TEST_F(OverlapTest, ClosedPairMethodOrder)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "class Grow[X]\n"
    "  fun f(): Grow[W[X]] => Grow[W[X]]\n"
    "  fun g(): String => \"\"\n"
    "interface Loop\n"
    "  fun f(): Loop\n"
    "  fun g(): U8\n"
    "class GrowF[X]\n"
    "  fun f(): GrowF[W[X]] => GrowF[W[X]]\n"
    "interface LoopF\n"
    "  fun f(): LoopF\n"
    "class GrowG[X]\n"
    "  fun g(): String => \"\"\n"
    "interface LoopG\n"
    "  fun g(): U8\n"
    "class Split[X]\n"
    "  fun f(): GrowF[W[X]] => GrowF[W[X]]\n"
    "  fun g(): String => \"\"\n"
    "interface SplitLoop\n"
    "  fun f(): LoopF\n"
    "  fun g(): U8\n"
    "interface Test\n"
    "  fun z(grow: Grow[P1], loop: Loop, grow_f: GrowF[P1], loop_f: LoopF,\n"
    "    grow_g: GrowG[P1], loop_g: LoopG, split: Split[P1],\n"
    "    split_loop: SplitLoop)\n";

  TEST_COMPILE(src);

  bool stopped = false;
  ASSERT_FALSE(is_subtype_ignore_cap_noting_guard(type_of("grow_f"),
    type_of("loop_f"), &stopped, &opt));
  ASSERT_TRUE(stopped);
  ASSERT_FALSE(is_subtype_ignore_cap_noting_guard(type_of("grow_g"),
    type_of("loop_g"), &stopped, &opt));
  ASSERT_FALSE(stopped);

  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"grow", "loop"}, {"split", "split_loop"}}, 8,
    {}, &first));
  ASSERT_EQ(OVERLAP_NO, first[0].result);
  ASSERT_EQ(OVERLAP_NO, first[1].result);
}

// The compiler names each anonymous definition, the interface of a lambda
// type or the class of an object literal, from a counter for its package, so
// the name changes when an earlier declaration moves. The engine orders an
// anonymous definition by where it was made instead. So moving the
// declarations, the FFI declarations and the methods around the places that
// make them changes neither the engine's order of the anonymous definitions
// nor its work. The places: a method's signature, a field's type, a provides
// list, an alias's body, a type parameter's constraint and default, the
// results of two FFI declarations and an FFI declaration's parameter, the
// bare lambda type of `addressof` and of an `if` whose branches are bare
// lambdas with one signature, an object literal in another object literal's
// method, two `iftype` specializations of one method, a field initializer
// copied into two constructors, and a trait's method copied into classes of
// two packages.
TEST_F(OverlapTest, AnonymousTypesInEveryOrder)
{
  add_module("other",
    "trait TD\n"
    "  fun make(): Any => object fun h(): U8 => 0 end\n"
    "class InOther is TD\n");

  const char* src =
    "use o = \"other\"\n"
    "use @take_fn[None](fn: {(U8): U8})\n"
    "use @plain[U8]()\n"
    "use @sink[None](...)\n"
    "use @get_fn[{(U32): U32}]()\n"
    "use @get_other_fn[{(U64): U64}]()\n"
    "interface Iu8\n"
    "  fun apply(x: U8): U8\n"
    "interface Iu16\n"
    "  fun apply(x: U16): U16\n"
    "interface IW[X]\n"
    "  fun w(): X\n"
    "interface IP is IW[{(U8): U8}]\n"
    "type AliasL is {(U16): U16}\n"
    "class Holder\n"
    "  let field: {(U32): U32}\n"
    "  new create(f: {(U32): U32}) => field = f\n"
    "  fun get(): U8 => 0\n"
    "interface Sig\n"
    "  fun sig(x: {(I8): I8}): {(I16): I16}\n"
    "interface Sig2\n"
    "  fun sig(x: Iu8): Iu16\n"
    "interface Ii32\n"
    "  fun apply(x: I32): I32\n"
    "class Constrained[A: {(I32): I32}]\n"
    "class Defaulted[A: Any #any = {(I64): I64}]\n"
    "primitive Bare\n"
    "  fun m(x: U32): U32 => x\n"
    "class User\n"
    "  fun take(c: Bool) =>\n"
    "    @sink(addressof Bare.m)\n"
    "    let both = if c then @{(x: U32): U32 => x} else\n"
    "      @{(y: U32): U32 => y} end\n"
    "    None\n"
    "  fun lit(): Any =>\n"
    "    let outer = object\n"
    "      fun inner(): Any => object fun g(): U8 => 0 end\n"
    "    end\n"
    "    outer\n"
    "class Spec[A]\n"
    "  fun m(x: {(U8): U8}) => None\n"
    "  fun m(x: {(U8): U8}) iftype A <: U8 => None\n"
    "class Init\n"
    "  let f: Any = object fun g(): U8 => 0 end\n"
    "  new create() => None\n"
    "  new other() => None\n"
    "class InMain is o.TD\n"
    "interface Test\n"
    "  fun z[Q](ip: IP, iu8: IW[Iu8], alias: AliasL, iu16: Iu16, sig: Sig,\n"
    "    sig2: Sig2, cons: Constrained[Ii32], held: {(U32): U32})\n";

  compare_anonymous = true;
  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"ip", "iu8"}, {"alias", "iu16"},
    {"sig", "sig2"}, {"cons", "held"}}, 12, {}, &first));

  ASSERT_EQ(OVERLAP_MAYBE, first[0].result);
  ASSERT_EQ(OVERLAP_MAYBE, first[1].result);
  ASSERT_EQ(OVERLAP_MAYBE, first[2].result);
  ASSERT_EQ(OVERLAP_NO, first[3].result);
}

// The lambda types of two FFI declarations of one name, under complementary
// guards, are made in the same place, so the order of the declarations
// decides which comes first. The language says nothing about the order of
// FFI declarations. A query that compares one of them with another type
// gives the same result and work in both orders.
TEST_F(OverlapTest, AnonymousTypesOfSharedFFIName)
{
  const char* u8_decl = "use @pick[{(U8): U8}]() if windows\n";
  const char* u16_decl = "use @pick[{(U16): U16}]() if not windows\n";
  const char* rest =
    "interface Iu8\n"
    "  fun apply(x: U8): U8\n"
    "interface Test\n"
    "  fun z(iu8: Iu8)\n";

  std::vector<OverlapRun> runs[2];

  for(size_t order = 0; order < 2; order++)
  {
    std::string src = std::string((order == 0) ? u8_decl : u16_decl) +
      ((order == 0) ? u16_decl : u8_decl) + rest;
    TEST_COMPILE(src.c_str());

    // The result types of the two declarations, first {(U8): U8}.
    ast_t* results[2] = {NULL, NULL};

    for(ast_t* use = ast_child(file); use != NULL; use = ast_sibling(use))
    {
      if(ast_id(use) != TK_USE)
        continue;

      ast_t* decl = ast_childidx(use, 1);

      if(ast_id(decl) != TK_FFIDECL)
        continue;

      ast_t* result = ast_child(ast_childidx(decl, 1));
      ast_t* def = (ast_t*)ast_data(result);
      ASSERT_NE((void*)NULL, def);
      bool u8 = strcmp(ast_nice_name(ast_child(def)), "{(U8): U8}") == 0;
      results[u8 ? 0 : 1] = result;
    }

    ASSERT_NE((void*)NULL, results[0]);
    ASSERT_NE((void*)NULL, results[1]);

    // The one declared first comes first.
    int c = overlap_cmp_type(results[0], results[1], &opt);
    ASSERT_EQ(order == 0, c < 0) << "order " << order;

    for(ast_t* result : results)
    {
      runs[order].push_back(run_overlap(result, type_of("iu8"), &opt));
      runs[order].push_back(run_overlap(type_of("iu8"), result, &opt));
    }
  }

  for(size_t i = 0; i < runs[0].size(); i++)
    ASSERT_TRUE(runs[0][i] == runs[1][i]) << i << ": "
      << runs[0][i].describe() << ", other order " << runs[1][i].describe();
}

// The time to find that two types are the same, and to compare two types that
// differ only in their innermost type argument, grows with their size, not
// with a power of two of the depth of their type arguments. At this depth,
// a query whose time doubled at each level wouldn't end.
//
// Each level is W[X], where X is the level below: as it is, in a union, or
// through an alias.
TEST_F(OverlapTest, DeepTypeArgumentsCompareInLinearTime)
{
  struct {const char* before; const char* after; int depth;} forms[] =
  {
    {"W%[", "]", 60},
    {"W%[(", " | None)]", 40},
    {"A%[", "]", 40}
  };

  for(auto& form : forms)
  {
    TearDown();
    SetUp();
    std::string decls;
    std::string u8 = "U8";
    std::string u16 = "U16";

    for(int i = 0; i < form.depth; i++)
    {
      std::string n = std::to_string(i);
      decls += "class W" + n + "[X]\ntype A" + n + "[X] is W" + n + "[X]\n";
      std::string before = form.before;
      before.replace(before.find('%'), 1, n);
      u8 = before + u8 + form.after;
      u16 = before + u16 + form.after;
    }

    std::string src = decls +
      "class H[X]\n"
      "interface Test\n"
      "  fun z(a_iso: H[" + u8 + "] iso, a_ref: H[" + u8 + "] ref, b: H[" +
      u16 + "])";

    DO(test_compile(src.c_str(), "expr"));

    OverlapRun same = run_overlap(type_of("a_iso"), type_of("a_ref"), &opt);
    EXPECT_EQ(OVERLAP_MAYBE, same.result) << same.describe();
    EXPECT_FALSE(same.hit) << form.before;

    OverlapRun differ = run_overlap(type_of("a_iso"), type_of("b"), &opt);
    EXPECT_EQ(OVERLAP_NO, differ.result) << differ.describe();
    EXPECT_FALSE(differ.hit) << form.before;
    EXPECT_EQ(0, overlap_cmp_type(type_of("a_ref"), type_of("a_ref"), &opt));
  }
}

// A correct compiler never gives two definitions in one query the same key, and
// keeps the method that an anonymous definition was made in. If either fails,
// the engine can't order the definitions by key, so a query stops with
// INDETERMINATE instead of giving a result that rests on a wrong order. Here a
// copy of a class with the class's name gives two definitions one key, and a
// method renamed after the compiler made the lambda type in its signature
// leaves the lambda type with no position.
TEST_F(OverlapTest, UnkeyedDefinitionsStop)
{
  const char* src =
    "class C\n"
    "  fun z[Q: U8, R: U8](cq: Q, cr: R) => None\n"
    "class D\n"
    "interface Test\n"
    "  fun z(c: C, d: D, l: {(U8): U8}, u: U8, s: String)\n";

  TEST_COMPILE(src);

  // A union of C and its copy against D.
  ast_t* c = type_of("c");
  ast_t* d = type_of("d");
  ast_t* def = (ast_t*)ast_data(c);
  ast_t* copy = ast_dup(def);
  ast_append(ast_parent(def), copy);
  ast_t* copy_ref = ast_dup(c);
  ast_setdata(copy_ref, copy);
  ast_t* u = ast_from(c, TK_UNIONTYPE);
  ast_append(u, ast_dup(c));
  ast_append(u, copy_ref);
  OverlapRun collision = run_overlap(u, d, &opt);
  OverlapRun reversed = run_overlap(d, u, &opt);

  // Comparing the two leaves what the last query reports as it was.
  OverlapRun plain = run_overlap(c, d, &opt);
  overlap_cmp_type(c, copy_ref, &opt);
  bool hit_after_cmp = overlap_limit_hit();
  ast_free_unattached(u);
  ast_remove(copy);

  EXPECT_FALSE(plain.hit);
  EXPECT_FALSE(hit_after_cmp);

  EXPECT_EQ(OVERLAP_INDETERMINATE, collision.result)
    << collision.describe();
  EXPECT_TRUE(collision.hit);
  EXPECT_EQ(OVERLAP_INDETERMINATE, reversed.result) << reversed.describe();
  EXPECT_TRUE(reversed.hit);

  // The lambda type's method renamed.
  ast_t* l = type_of("l");
  ast_t* u8 = type_of("u");
  const anon_key_t* k = program_anon_key((ast_t*)ast_data(l));
  ASSERT_NE((const anon_key_t*)NULL, k);
  ASSERT_EQ(ANON_SLOT_METHOD, k->slot);
  ast_t* id = ast_childidx(k->method, 1);
  const char* name = ast_name(id);
  ast_set_name(id, "renamed", opt.strtab);
  OverlapRun no_position = run_overlap(l, u8, &opt);
  ast_set_name(id, name, opt.strtab);

  EXPECT_EQ(OVERLAP_INDETERMINATE, no_position.result)
    << no_position.describe();
  EXPECT_TRUE(no_position.hit);

  // With the name back, the query ends without a stop.
  OverlapRun named = run_overlap(l, u8, &opt);
  EXPECT_EQ(OVERLAP_NO, named.result) << named.describe();
  EXPECT_FALSE(named.hit);

  // The lambda type's method replaced by C's method of the same name, as when
  // a pass frees a method and a later method takes its address. The keys of
  // Q and R find the positions of C's methods, but C's z isn't a method of
  // Test, so the lambda type has no key, in every order of a union of the
  // four types, against String.
  ast_t* str = type_of("s");
  ast_t* members[4] = {type_of("cq"), type_of("cr"), l, u8};
  ast_t* cz = ast_parent(ast_parent((ast_t*)ast_data(members[0])));
  ASSERT_TRUE(program_is_method(cz));
  anon_key_t* mk = (anon_key_t*)k;
  ast_t* saved = mk->method;
  mk->method = cz;
  std::vector<size_t> order = {0, 1, 2, 3};

  do
  {
    ast_t* un = ast_from(l, TK_UNIONTYPE);

    for(size_t i : order)
      ast_append(un, ast_dup(members[i]));

    OverlapRun ab = run_overlap(un, str, &opt);
    OverlapRun ba = run_overlap(str, un, &opt);
    ast_free_unattached(un);
    EXPECT_TRUE(ab.hit && ba.hit) << "order " << order[0] << order[1]
      << order[2] << order[3] << ": " << ab.describe() << "; "
      << ba.describe();
  } while(std::next_permutation(order.begin(), order.end()));

  mk->method = saved;
}

// The compiler checks a parameter's default argument when a call first needs
// it, which can come before it checks the method. Here Caller1's call needs
// b's default and Caller2's both, so whether the object literal of a or of b
// is made first depends on where the callers are declared. Each default has
// a slot of its own, so the engine's order of the two object literals
// doesn't change. The same holds for the bare lambda types that `addressof`
// gives in a default.
TEST_F(OverlapTest, AnonymousDefaultArgumentsInEveryOrder)
{
  const char* src =
    "class Caller1\n"
    "  fun go() => Callee.k(None)\n"
    "class Caller2\n"
    "  fun go() => Callee.k()\n"
    "class Callee\n"
    "  new create() => None\n"
    "  fun k(a: Any val = object val fun ma(): U8 => 1 end,\n"
    "    b: Any val = object val fun mb(): U16 => 2 end) => None\n"
    "interface Test\n"
    "  fun z(c: Callee, u: U8)\n";

  compare_anonymous = true;
  DO(check_every_order(src, {{"c", "u"}}, 24));

  const char* bare =
    "use @sink[None](...)\n"
    "class Caller1\n"
    "  fun go() => Callee.k(None)\n"
    "class Caller2\n"
    "  fun go() => Callee.k()\n"
    "primitive Callee\n"
    "  fun fa(): U8 => 1\n"
    "  fun fb(): U16 => 2\n"
    "  fun k(a: None = @sink(addressof Callee.fa),\n"
    "    b: None = @sink(addressof Callee.fb)) => None\n"
    "interface Test\n"
    "  fun z(c: Callee, u: U8)\n";

  DO(check_every_order(bare, {{"c", "u"}}, 24));

  // Each `iftype` specialization of a method has its own position, so the
  // object literals of the two specializations' defaults have two keys.
  const char* spec =
    "class Caller1\n"
    "  fun go() => Spec[U8].k(None)\n"
    "class Caller2\n"
    "  fun go() => Spec[U16].k()\n"
    "class Spec[A: (U8 | U16)]\n"
    "  new create() => None\n"
    "  fun k(a: Any val = object val fun ma(): U8 => 1 end) => None\n"
    "  fun k(a: Any val = object val fun mb(): U16 => 2 end)\n"
    "    iftype A <: U8 => None\n"
    "interface Test\n"
    "  fun z(c: Spec[U8], u: U8)\n";

  DO(check_every_order(spec, {{"c", "u"}}, 24));
}

#define OVERLAP_FIXTURE(name) PONY_TEST_FIXTURES_DIR "/overlap/" name

// The Pony string literal of a `use` for the package at the absolute path
// `path`. The `package:` scheme keeps a Windows drive letter, such as `C:`,
// from being taken for a scheme.
static std::string package_use(const std::string& path)
{
  std::string out = "\"package:";

  for(char c : path)
  {
    if((c == '\\') || (c == '"'))
      out += '\\';

    out += c;
  }

  return out + "\"";
}

// The package of the program that declares the type `name`, or NULL.
static ast_t* package_declaring(ast_t* program, const char* name,
  pass_opt_t* opt)
{
  const char* interned = stringtab(opt->strtab, name);

  for(ast_t* m = ast_child(program); m != NULL; m = ast_sibling(m))
  {
    if(symtab_find(ast_get_symtab(m), interned, NULL) != NULL)
      return m;
  }

  return NULL;
}

// The package that declares `name` has the key `key`.
#define EXPECT_PACKAGE_KEY(name, key) \
  { \
    ast_t* m = package_declaring(program, name, &opt); \
    ASSERT_NE((void*)NULL, m) << name; \
    EXPECT_STREQ(key, overlap_package_key(m, &opt)) << name; \
  }

// A package's key doesn't depend on which `use` loads it first. Here the
// main package uses pkgb through an absolute path before or after pkga, which
// uses it through a relative path, so pkgb's qualified name, which comes from
// the `use` that loaded it first, differs between the two orders. The key is
// the directory's name. pkgb's key sorts before pkga0's, but pkgb's qualified
// name sorts before pkga0's in one order and after it in the other, so a
// union of their types would put them in different orders.
TEST_F(OverlapTest, PackageKeyIndependentOfUseOrder)
{
  std::string use_a = "use pa = " + package_use(OVERLAP_FIXTURE("pkga")) +
    "\n";
  std::string use_b = "use pb = " +
    package_use(OVERLAP_FIXTURE("pkga") "/../pkgb") + "\n";
  std::string use_c = "use pc = " + package_use(OVERLAP_FIXTURE("pkga0")) +
    "\n";
  std::string body =
    "interface I\n"
    "  fun f(): U8\n"
    "interface Test\n"
    "  fun z(bc: (pb.Same | pc.Same), cb: (pc.Same | pb.Same),\n"
    "    abc: (pa.Same | pb.Same | pc.Same), i: I)\n";

  std::vector<OverlapRun> runs[2];
  std::string keys[2];

  for(size_t order = 0; order < 2; order++)
  {
    std::string src = (order == 0) ? (use_a + use_b + use_c + body) :
      (use_b + use_a + use_c + body);
    TEST_COMPILE(src.c_str());

    for(ast_t* m = ast_child(program); m != NULL; m = ast_sibling(m))
    {
      const char* key = overlap_package_key(m, &opt);

      if(strcmp(key, "pkgb") == 0)
        keys[order] = key;

      ASSERT_EQ((const char*)NULL, strchr(key, '/')) << key;
      ASSERT_EQ((const char*)NULL, strchr(key, '\\')) << key;
    }

    const char* names[] = {"bc", "cb", "abc"};

    for(const char* name : names)
    {
      runs[order].push_back(run_overlap(type_of(name), type_of("i"), &opt));
      runs[order].push_back(run_overlap(type_of("i"), type_of(name), &opt));
    }

    ASSERT_EQ(OVERLAP_MAYBE, runs[order][0].result);
  }

  ASSERT_EQ("pkgb", keys[0]);
  ASSERT_EQ(keys[0], keys[1]);

  for(size_t i = 0; i < runs[0].size(); i++)
    ASSERT_TRUE(runs[0][i] == runs[1][i]) << i << ": "
      << runs[0][i].describe() << ", other order " << runs[1][i].describe();
}

// A package's key is the name of its directory, whichever package the
// compiler was asked to compile and whatever the search directories are:
// `sub` has the key "sub" when it is part of the program in `progdir`, when a
// program uses it through a search directory, by either of two paths, and
// when a program uses it through an absolute path. The program's own
// package has an empty name in its key, whatever its directory's name.
TEST_F(OverlapTest, PackageKeyIsDirectoryName)
{
  module_add_magic_src("builtin", default_builtin(), &opt);
  limit_passes(&opt, "expr");
  program = program_load(
    stringtab(opt.strtab, OVERLAP_FIXTURE("progdir")), &opt);
  ASSERT_NE((void*)NULL, program);

  EXPECT_PACKAGE_KEY("ProgMain", "");
  EXPECT_PACKAGE_KEY("ProgSub", "sub");
  EXPECT_PACKAGE_KEY("U8", "builtin");

  module_add_paths(OVERLAP_FIXTURE("progdir"), &opt);
  TEST_COMPILE(
    "use \"sub\"\n"
    "interface Test\n"
    "  fun z(s: ProgSub)\n");
  EXPECT_PACKAGE_KEY("ProgSub", "sub");

  module_add_paths(OVERLAP_FIXTURE(""), &opt);
  TEST_COMPILE(
    "use \"progdir/sub\"\n"
    "interface Test\n"
    "  fun z(s: ProgSub)\n");
  EXPECT_PACKAGE_KEY("ProgSub", "sub");

  std::string src = "use " + package_use(OVERLAP_FIXTURE("progdir/sub")) +
    "\n"
    "interface Test\n"
    "  fun z(s: ProgSub)\n";
  TEST_COMPILE(src.c_str());
  EXPECT_PACKAGE_KEY("ProgSub", "sub");
}

// A package's key has the ASCII letters of its directory's name in lower
// case, so on a file system that ignores case, a path that names the
// directory `Zed` as `zed`, or `ZAb` as `zab`, gives the same key. The engine
// orders by that key: `zab` comes after `aaa`, though `ZAb` would come
// before it, as upper case ASCII letters come before lower case ones.
TEST_F(OverlapTest, PackageKeyIgnoresCase)
{
  std::string src =
    "use pd = " + package_use(OVERLAP_FIXTURE("Zed")) + "\n"
    "use pz = " + package_use(OVERLAP_FIXTURE("ZAb")) + "\n"
    "use pa = " + package_use(OVERLAP_FIXTURE("aaa")) + "\n"
    "interface Test\n"
    "  fun z(d: pd.InZed, x: pz.InZab, w: pa.Wrap[U8])\n";
  TEST_COMPILE(src.c_str());
  EXPECT_PACKAGE_KEY("InZed", "zed");
  EXPECT_PACKAGE_KEY("InZab", "zab");
  EXPECT_GT(overlap_cmp_type(type_of("x"), type_of("w"), &opt), 0);
  EXPECT_LT(overlap_cmp_type(type_of("w"), type_of("x"), &opt), 0);
}

// The program's own package has a fixed key, so the name of the directory
// that holds the program changes no key, no result and no count. Here the
// program's directory is `pm` in one compile and `programname` in the other.
// Keyed by those names, the program's package would sort before `builtin` in
// one compile and after it in the other, and the members of each union of
// `Mine` and a builtin type would swap places.
TEST_F(OverlapTest, ProgramPackageKeyIndependentOfDirectory)
{
  const char* dirs[] = {OVERLAP_FIXTURE("pm"), OVERLAP_FIXTURE("programname")};
  const char* pairs[][2] = {{"a", "b"}, {"c", "b"}, {"a", "c"}, {"d", "b"}};
  std::vector<OverlapRun> runs[2];
  module_add_magic_src("builtin", default_builtin(), &opt);
  limit_passes(&opt, "expr");

  for(size_t i = 0; i < 2; i++)
  {
    if(program != NULL)
      ast_free(program);

    program = program_load(stringtab(opt.strtab, dirs[i]), &opt);
    ASSERT_NE((void*)NULL, program) << dirs[i];
    EXPECT_PACKAGE_KEY("Mine", "");

    for(auto& pair : pairs)
    {
      runs[i].push_back(run_overlap(type_of(pair[0]), type_of(pair[1]),
        &opt));
      runs[i].push_back(run_overlap(type_of(pair[1]), type_of(pair[0]),
        &opt));
    }
  }

  EXPECT_EQ(OVERLAP_MAYBE, runs[0][0].result);
  EXPECT_EQ(OVERLAP_NO, runs[0][6].result);

  for(size_t k = 0; k < runs[0].size(); k++)
    EXPECT_TRUE(runs[0][k] == runs[1][k]) << k << ": "
      << runs[0][k].describe() << ", other directory "
      << runs[1][k].describe();
}

// The engine orders two types of one name in packages in directories of
// different names by the directories' names, whichever package was loaded
// first: here pkga's type comes first in both orders of the `use` commands.
TEST_F(OverlapTest, PackageOrderFollowsDirectoryName)
{
  std::string use_a = "use pa = " + package_use(OVERLAP_FIXTURE("pkga")) +
    "\n";
  std::string use_b = "use pb = " +
    package_use(OVERLAP_FIXTURE("pkga") "/../pkgb") + "\n";
  std::string body = "interface Test\n  fun z(a: pa.Same, b: pb.Same)\n";

  for(size_t order = 0; order < 2; order++)
  {
    std::string src = (order == 0) ? (use_a + use_b + body) :
      (use_b + use_a + body);
    TEST_COMPILE(src.c_str());
    EXPECT_LT(overlap_cmp_type(type_of("a"), type_of("b"), &opt), 0)
      << "order " << order;
    EXPECT_GT(overlap_cmp_type(type_of("b"), type_of("a"), &opt), 0)
      << "order " << order;
  }
}

// Packages in two directories of one name have the same key, and the order
// in which they were loaded tells them apart, so the engine orders two types
// of one name from those packages by the order of the `use` commands that
// load the packages.
TEST_F(OverlapTest, PackageKeySharedByTwoPackages)
{
  std::string use_1 = "use s1 = " + package_use(OVERLAP_FIXTURE("r1/shared")) +
    "\n";
  std::string use_2 = "use s2 = " + package_use(OVERLAP_FIXTURE("r2/shared")) +
    "\n";
  std::string body =
    "interface Test\n"
    "  fun z(a: s1.Shared, b: s2.Shared)\n";

  for(size_t order = 0; order < 2; order++)
  {
    std::string src = (order == 0) ? (use_1 + use_2 + body) :
      (use_2 + use_1 + body);
    TEST_COMPILE(src.c_str());

    ast_t* a = type_of("a");
    ast_t* b = type_of("b");
    ast_t* pa = ast_nearest((ast_t*)ast_data(a), TK_MODULE);
    ast_t* pb = ast_nearest((ast_t*)ast_data(b), TK_MODULE);
    ASSERT_NE(pa, pb);
    ASSERT_STREQ("shared", overlap_package_key(pa, &opt));
    ASSERT_STREQ("shared", overlap_package_key(pb, &opt));

    bool a_first = module_load_index(pa) < module_load_index(pb);
    ASSERT_EQ(order == 0, a_first);
    int c = overlap_cmp_type(a, b, &opt);
    ASSERT_EQ(a_first, c < 0) << "order " << order;
    ASSERT_EQ(-c, overlap_cmp_type(b, a, &opt)) << "order " << order;

    // The two classes have different keys, so a query that orders them
    // stops at no limit.
    OverlapRun r = run_overlap(a, b, &opt);
    ASSERT_EQ(OVERLAP_NO, r.result) << r.describe();
    ASSERT_FALSE(r.hit) << "order " << order;
  }
}

// Two packages in directories of different names give the same result. The
// name of a package's directory is its key, so it decides the order of the
// members of the intersection, which bind A.
TEST_F(OverlapTest, BindingsInEveryDirectoryName)
{
  const char* dirs[] = {"aaa", "zzzzzz"};
  std::vector<std::string> srcs;

  for(const char* dir : dirs)
  {
    srcs.push_back("use p = " +
      package_use(std::string(OVERLAP_FIXTURE("")) + dir) + "\n"
      "class K[X]\n"
      "  fun apply(x: p.Wrap[X]) => None\n"
      "interface L2\n"
      "  fun apply(x: p.Wrap[U8])\n"
      "interface Test\n"
      "  fun z[A, D](k: (K[A], A), i: ((p.L1[D] & L2), String))\n");
  }

  DO(check_one_result(OVERLAP_NO, srcs, "k", "i", 1));
}

// Inside an `iftype`, a reference to a type parameter can refer to the narrowed
// copy of its definition. The engine treats both references as one type
// parameter, and the narrowed constraint holds for it wherever it is in the two
// types: a tuple of the two references gives the same result as a tuple of two
// narrowed ones, in both argument orders, and so does a union of the two.
TEST_F(OverlapTest, NarrowedTypeParameterReferences)
{
  const char* src =
    "class Hold[A: (U8 | U16)]\n"
    "  fun f(outer: A, other: A) =>\n"
    "    iftype A <: U8 then\n"
    "      let narrowed: A = other\n"
    "      None\n"
    "    end\n"
    "interface Test\n"
    "  fun z(pair: (U16, U8), u16: U16)\n";

  TEST_COMPILE(src);

  ast_t* outer = type_of("outer");
  ast_t* narrowed = type_of("narrowed");
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(outer));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(narrowed));
  ASSERT_NE(ast_data(outer), ast_data(narrowed));
  ASSERT_EQ(typeparam_root((ast_t*)ast_data(narrowed)), ast_data(outer));

  ast_t* mixed = ast_from(outer, TK_TUPLETYPE);
  ast_append(mixed, outer);
  ast_append(mixed, narrowed);
  ast_t* roots = ast_from(outer, TK_TUPLETYPE);
  ast_append(roots, outer);
  ast_append(roots, outer);
  ast_t* either = ast_from(outer, TK_UNIONTYPE);
  ast_append(either, outer);
  ast_append(either, narrowed);
  ast_t* pair = type_of("pair");
  ast_t* u16 = type_of("u16");

  OverlapRun mixed_ab = run_overlap(mixed, pair, &opt);
  OverlapRun mixed_ba = run_overlap(pair, mixed, &opt);
  OverlapRun roots_ab = run_overlap(roots, pair, &opt);
  OverlapRun either_ab = run_overlap(either, u16, &opt);
  OverlapRun either_ba = run_overlap(u16, either, &opt);
  OverlapRun outer_ab = run_overlap(outer, u16, &opt);
  OverlapRun narrowed_ab = run_overlap(narrowed, u16, &opt);

  ast_free_unattached(mixed);
  ast_free_unattached(roots);
  ast_free_unattached(either);

  ASSERT_EQ(OVERLAP_MAYBE, roots_ab.result);
  ASSERT_EQ(OVERLAP_NO, mixed_ab.result);
  ASSERT_TRUE(mixed_ab == mixed_ba) << mixed_ab.describe() << ", reversed "
    << mixed_ba.describe();

  ASSERT_EQ(OVERLAP_MAYBE, outer_ab.result);
  ASSERT_EQ(OVERLAP_NO, narrowed_ab.result);
  ASSERT_EQ(OVERLAP_NO, either_ab.result);
  ASSERT_TRUE(either_ab == either_ba) << either_ab.describe() << ", reversed "
    << either_ba.describe();
}

// The engine's work doesn't depend on where in memory the compiler puts the
// definitions: the same program compiled twice, with other allocations
// between, gives the same results and work. The remembered results here
// hold read sets, which live in hash maps keyed by address.
TEST_F(OverlapTest, WorkIndependentOfAddresses)
{
  std::string src = "class Bar[Q0, Q1, Q2]\n" + chain_source(5, true) +
    chain_source(12, true) + tower_source(8) +
    "class Box[T]\n"
    "class Pair[X, Y]\n"
    "interface Test\n"
    "  fun z[A, B, C](left: Pair[(A | Box[B]), (B | C)],\n"
    "    right: Pair[(Box[C] | U8), (A | String)], box_a: Box[T8[A]],\n"
    "    box_b: Box[T8[B]])\n";

  const char* pairs[][2] = {{"op5", "pat5"}, {"op12", "pat12"},
    {"left", "right"}, {"box_a", "box_b"}};
  std::vector<OverlapRun> runs[2];
  std::vector<void*> held;
  std::vector<size_t> sizes;

  for(size_t compile = 0; compile < 2; compile++)
  {
    TEST_COMPILE(src.c_str());

    for(auto& p : pairs)
    {
      runs[compile].push_back(run_overlap(type_of(p[0]), type_of(p[1]),
        &opt));
      runs[compile].push_back(run_overlap(type_of(p[1]), type_of(p[0]),
        &opt));
    }

    // Allocations of many sizes that stay until the second compile ends, so
    // that its definitions and the engine's own allocations land elsewhere.
    for(size_t i = 0; (compile == 0) && (i < 4000); i++)
    {
      size_t size = 16 + ((i * 37) % 2000);
      held.push_back(ponyint_pool_alloc_size(size));
      sizes.push_back(size);
    }

    TEST_COMPILE("class Other\n  fun f(): U8 => 0\n");
  }

  for(size_t i = 0; i < held.size(); i++)
    ponyint_pool_free_size(sizes[i], held[i]);

  ASSERT_EQ(OVERLAP_MAYBE, runs[0][0].result);

  for(size_t i = 0; i < runs[0].size(); i++)
    ASSERT_TRUE(runs[0][i] == runs[1][i]) << i << ": "
      << runs[0][i].describe() << ", second compile "
      << runs[1][i].describe();
}

// Lambda types whose definitions refer to themselves through a type
// parameter's constraint, and F-bounded constraints that hold two lambda
// types (ponylang/ponyc#8111), compile, and queries on the type parameters
// end.
TEST_F(OverlapTest, SelfReferentialLambdaConstraintsEnd)
{
  const char* src =
    "class C[A: {(A, {(A): U8}, {(A): U16}): U8}]\n"
    "  fun f(a: A) => None\n"
    "class D[A: ({(A): U8} | {(A): U16})]\n"
    "  fun f(a: A) => None\n"
    "class E[A: ({(A): U8} & {(A): U16})]\n"
    "  fun f(a: A) => None\n"
    "primitive M\n"
    "  fun f[A: ({(A): U8} | {(A): U16})](a: A) => None\n"
    "type T[A: ({(A): U8} | {(A): U16})] is A\n"
    "interface Test\n"
    "  fun z(u8: U8)\n";

  TEST_COMPILE(src);

  // The parameter `a` of each class's f, then of M's, then the body of T.
  std::vector<ast_t*> types;
  ast_t* defs[] = {lookup_type("C"), lookup_type("D"), lookup_type("E"),
    lookup_type("M")};

  for(ast_t* def : defs)
  {
    ast_t* f = lookup_in(def, "f");
    ASSERT_NE((void*)NULL, f);
    types.push_back(ast_childidx(ast_child(ast_childidx(f, 3)), 1));
  }

  // The body of alias T, a reference to its type parameter.
  ast_t* alias = lookup_type("T");
  ASSERT_NE((void*)NULL, alias);
  ast_t* body = ast_child(ast_childidx(alias, 3));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(body));
  types.push_back(body);

  for(ast_t* t : types)
  {
    for(ast_t* other : types)
      run_overlap(t, other, &opt);

    run_overlap(t, type_of("u8"), &opt);
  }
}

// Known to fail: two lambda types in one union, intersection or provides
// list take ordinals in the order they are written, so the engine meets them
// in that order, and the work of a query can change with it. A work limit
// between the work of the two orders then stops one order and not the other.
// Without a limit, both orders give the same result
// (AnonymousMembersKeepTheirResult). ponylang/ponyc#8131 tracks removing the
// limits this depends on.
TEST_F(OverlapTest, DISABLED_AnonymousMembersStopAtOnePoint)
{
  const char* srcs[2] = {
    "class Iu8\n"
    "  fun apply(x: U8): U8 => x\n"
    "interface Test\n"
    "  fun z[A](u: (({(U8): U8} | {(Array[U16] val, String, U16): U16}), A),\n"
    "    iu8: (Iu8, U8))\n",

    "class Iu8\n"
    "  fun apply(x: U8): U8 => x\n"
    "interface Test\n"
    "  fun z[A](u: (({(Array[U16] val, String, U16): U16} | {(U8): U8}), A),\n"
    "    iu8: (Iu8, U8))\n"};

  size_t work[2];

  for(size_t v = 0; v < 2; v++)
  {
    TEST_COMPILE(srcs[v]);
    work[v] = run_overlap(type_of("u"), type_of("iu8"), &opt).total();
  }

  overlap_set_work_limit((work[0] + work[1]) / 2);
  OverlapRun runs[2][2];

  for(size_t v = 0; v < 2; v++)
  {
    TEST_COMPILE(srcs[v]);
    runs[v][0] = run_overlap(type_of("u"), type_of("iu8"), &opt);
    runs[v][1] = run_overlap(type_of("iu8"), type_of("u"), &opt);
  }

  for(size_t order = 0; order < 2; order++)
  {
    ASSERT_EQ(runs[0][order].result, runs[1][order].result)
      << runs[0][order].describe() << ", other order "
      << runs[1][order].describe();
    ASSERT_EQ(runs[0][order].hit, runs[1][order].hit)
      << runs[0][order].describe() << ", other order "
      << runs[1][order].describe();
  }
}

// Without a limit, queries on unions, intersections and provides lists of
// lambda types give the same result in every order of the lambda types (see
// DISABLED_AnonymousMembersStopAtOnePoint).
TEST_F(OverlapTest, AnonymousMembersKeepTheirResult)
{
  const char* src =
    "type F is <<|{(U8): U8} iso;{(U8): U8} ref>>\n"
    "interface Iu8\n"
    "  fun apply(x: U8): U8\n"
    "interface IW1[X]\n"
    "  fun w1(): X\n"
    "interface IW2[X]\n"
    "  fun w2(): X\n"
    "interface IP is <<&IW1[{(U8): U8}];IW2[{(U16): U16}]>>\n"
    "class Cu8\n"
    "  fun apply(x: U8): U8 => x\n"
    "interface Test\n"
    "  fun z[A](x: {(U8): U8} val, f: F, f2: F,\n"
    "    u: <<|{(U8): U8};{(U16): U16}>>, iu8: Iu8, ip: IP, iw: IW1[Iu8],\n"
    "    w: (<<|{(U8): U8};{(Array[U16] val, String, U16): U16}>>, A),\n"
    "    cu8: (Cu8, U8))\n";

  const char* pairs[][2] = {{"x", "f"}, {"f", "f2"}, {"u", "iu8"},
    {"ip", "iw"}, {"w", "cu8"}};
  std::vector<overlap_t> expected;

  for(size_t v = 0; v < 8; v++)
  {
    std::string vs = variant_source(src, v);
    TEST_COMPILE(vs.c_str());

    for(size_t i = 0; i < 5; i++)
    {
      overlap_t ab = could_overlap(type_of(pairs[i][0]), type_of(pairs[i][1]),
        &opt);
      overlap_t ba = could_overlap(type_of(pairs[i][1]), type_of(pairs[i][0]),
        &opt);

      if(v == 0)
        expected.push_back(ab);

      ASSERT_EQ(expected[i], ab) << pairs[i][0] << ", variant " << v;
      ASSERT_EQ(expected[i], ba) << pairs[i][0] << ", variant " << v;
    }
  }
}

// Known to fail (ponylang/ponyc#8111): when a type parameter's constraint
// holds two lambda types and one of them refers to that type parameter, the
// compiler copies the constraint before it has made the interface of the
// other lambda type, so the order of the members decides which interface
// gets an extra nested interface. The program then has different anonymous
// definitions in the two orders. One case each for a class's, a method's and
// an alias's type parameter, and one with an intersection. Each case compiles
// both orders, compares their anonymous definitions, and runs a query on the
// constrained type parameter where the case has one. Each case runs, and
// fails, on its own.
TEST_F(OverlapTest, DISABLED_FBoundedLambdaConstraintOrder)
{
  const char* sources[] = {
    "class C[A: <<|{(A): U8};{(A): U16}>>]\n"
    "  fun f(a: A) => None\n"
    "interface Test\n"
    "  fun z(u8: U8)\n",

    "primitive C\n"
    "  fun f[A: <<|{(A): U8};{(A): U16}>>](a: A) => None\n"
    "interface Test\n"
    "  fun z(u8: U8)\n",

    "type C[A: <<|{(A): U8};{(A): U16}>>] is A\n"
    "interface Test\n"
    "  fun z(u8: U8)\n",

    "class C[A: <<&{(A): U8};{(A): U16}>>]\n"
    "  fun f(a: A) => None\n"
    "interface Test\n"
    "  fun z(u8: U8)\n"};

  for(size_t i = 0; i < (sizeof(sources) / sizeof(sources[0])); i++)
  {
    SCOPED_TRACE("case " + std::to_string(i));
    std::vector<std::string> labels[2];

    for(size_t v = 0; v < 2; v++)
    {
      std::string vs = variant_source(sources[i], v);
      TEST_COMPILE(vs.c_str());
      labels[v] = anonymous_labels();

      if(i != 2)
      {
        run_overlap(type_of("a"), type_of("u8"), &opt);
        run_overlap(type_of("u8"), type_of("a"), &opt);
      }
    }

    EXPECT_TRUE(labels[0] == labels[1]);
  }
}

// A `^` in the type arguments that a definition uses keeps types apart too.
TEST_F(OverlapTest, EphemeralTypeArgumentInADefinition)
{
  const char* src =
    "class C\n"
    "class D\n"
    "class G[X: #any*]\n"
    "  new create() => None\n"
    "trait T[X: #any*]\n"
    "interface I[X]\n"
    "  fun i(x: G[X])\n"
    "type Iso is C iso^\n"
    "class Eph is T[C iso^]\n"
    "class Plain is T[C iso]\n"
    "class InAlias is T[Iso]\n"
    "class InUnion is T[(C iso^ | U8)]\n"
    "class Nested is T[G[C iso^]]\n"
    "class Bang[X: #any*] is T[X!]\n"
    "trait Sub is T[C iso^]\n"
    "class Deep is Sub\n"
    "class Fits\n"
    "  fun i(x: G[C iso^]) => None\n"
    "interface Two[X, Y: #any*]\n"
    "  fun two(): (G[X] | G[Y])\n"
    "interface Test\n"
    "  fun z(eph: Eph, plain: Plain, in_alias: InAlias, in_union: InUnion,\n"
    "    nested: Nested, bang: Bang[C iso^], deep: Deep, fits: Fits,\n"
    "    t: T[C iso], t_eph: T[C iso^], t_bang: T[C iso!], t_ref: T[C ref],\n"
    "    t_other: T[D iso], t_union: T[(C iso | U8)],\n"
    "    t_union_other: T[(C iso | U16)], t_nested: T[G[C iso]],\n"
    "    t_nested_ref: T[G[C ref]], i: I[C iso], i_ref: I[C ref],\n"
    "    g_alias: G[Iso], g_bang: G[C iso!],\n"
    "    two_a: Two[C iso, U8], two_b: Two[U8, C iso^])\n";

  TEST_COMPILE(src);
  OVERLAP_BOTH(MAYBE, "eph", "t_eph");
  OVERLAP_BOTH(MAYBE, "plain", "t");
  OVERLAP_BOTH(MAYBE, "in_alias", "t_eph");
  OVERLAP_BOTH(MAYBE, "deep", "t_eph");

  // Bang[C iso^] provides T[C iso].
  OVERLAP_BOTH(MAYBE, "bang", "t");

  OVERLAP_BOTH(NO, "eph", "t");
  OVERLAP_BOTH(NO, "plain", "t_eph");
  OVERLAP_BOTH(NO, "in_alias", "t");
  OVERLAP_BOTH(NO, "in_union", "t_union");
  OVERLAP_BOTH(NO, "nested", "t_nested");
  OVERLAP_BOTH(NO, "bang", "t_eph");
  OVERLAP_BOTH(NO, "deep", "t");
  OVERLAP_BOTH(NO, "fits", "i");

  // A method that returns only a G[U8] fits both interfaces.
  OVERLAP_BOTH(MAYBE, "two_a", "two_b");

  // In these the types differ in more than a `^`.
  OVERLAP_BOTH(NO, "eph", "t_bang");
  OVERLAP_BOTH(NO, "eph", "t_ref");
  OVERLAP_BOTH(NO, "eph", "t_other");
  OVERLAP_BOTH(NO, "in_union", "t_union_other");
  OVERLAP_BOTH(NO, "nested", "t_nested_ref");
  OVERLAP_BOTH(NO, "deep", "t_ref");
  OVERLAP_BOTH(NO, "fits", "i_ref");
  OVERLAP_BOTH(NO, "g_alias", "g_bang");
}

// A pair with a type parameter in it isn't compared with the subtype check, but
// its type arguments that hold no type parameter are.
TEST_F(OverlapTest, EphemeralTypeArgumentBesideATypeParameter)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "type Five[X: #any*] is (X, X, X, X, X)\n"
    "trait T[X, Y]\n"
    "class K[X: #any*, Y] is T[G[X!], Y]\n"
    "class Two[X: #any*, Y]\n"
    "interface Test\n"
    "  fun z[A](k: K[C iso, A], k_eph: K[C iso^, A], t: T[G[C iso], A],\n"
    "    t_alias: T[G[C iso!], A], t_ref: T[G[C ref], A],\n"
    "    k_five: K[Five[C iso^], A], t_five: T[G[Five[C iso]], A],\n"
    "    two: Two[C iso, A], two_eph: Two[C iso^, A],\n"
    "    two_a: Two[A, C iso], two_nine: Two[(Five[C iso], C iso^), A],\n"
    "    two_nine_eph: Two[(Five[C iso], C iso), A])\n";

  TEST_COMPILE(src);

  // K[C iso^, A] provides T[G[C iso], A], and K[C iso, A] provides
  // T[G[C iso!], A].
  OVERLAP_BOTH(MAYBE, "k_eph", "t");
  OVERLAP_BOTH(NO, "k", "t");
  OVERLAP_BOTH(MAYBE, "k", "t_alias");
  OVERLAP_BOTH(NO, "k_eph", "t_alias");
  OVERLAP_BOTH(NO, "k", "t_ref");
  OVERLAP_BOTH(MAYBE, "k_five", "t_five");

  OVERLAP_BOTH(NO, "two", "two_eph");
  OVERLAP_BOTH(MAYBE, "two", "two_a");
  OVERLAP_BOTH(NO, "two_nine", "two_nine_eph");
}

// The engine finds, before it compares any types, that a provider has no
// method of a name the interface has. Here no member of H's intersection has
// c, so the query gives NO whatever order the engine examines the interface's
// methods in, and does the same work in every order of the members and of the
// methods.
TEST_F(OverlapTest, MissingMethodInEveryOrder)
{
  const char* src =
    "interface IA\n"
    "  fun a(): U8\n"
    "interface IB\n"
    "  fun b(): U8\n"
    "interface JABC\n"
    "  fun a(): U8\n"
    "  fun b(): U8\n"
    "  fun c(): U8\n"
    "class H[T]\n"
    "  fun get(): <<&IA;IB;Box[T]>> => error\n"
    "trait Box[T]\n"
    "interface HJ\n"
    "  fun get(): JABC\n"
    "interface Probe\n"
    "  fun z[A](h: H[A], hj: HJ)\n";

  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"h", "hj"}}, 8, {}, &first));
  ASSERT_EQ(OVERLAP_NO, first[0].result);
}

// The engine puts every tree it relates in canonical form: a type
// parameter's constraint, an alias's body, and a union that holds another union
// once an intersection of two equal unions becomes one union. Moving the
// members changes neither the result nor the work, and a tree gives the same
// work as the canonical tree it becomes.
TEST_F(OverlapTest, CanonicalFormOfEveryTree)
{
  const char* src =
    "class Hold[A: <<|U8;U16;String>>]\n"
    "  fun f(a: A) => None\n"
    "class Box[X]\n"
    "type AU is <<|U8;U16;String>>\n"
    "interface Test\n"
    "  fun z[F: (((U8 | U16) & (U16 | U8)) | String)](u16: U16, au: AU,\n"
    "    fl: F, flat: (U8 | U16 | String), one: Box[(U8 | U16)],\n"
    "    twice: (Box[(U8 | U16)] | Box[(U16 | U8)] | U32),\n"
    "    once: (Box[(U8 | U16)] | U32))\n";

  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"a", "u16"}, {"au", "u16"}}, 6, {}, &first));
  ASSERT_EQ(OVERLAP_MAYBE, first[0].result);
  ASSERT_EQ(OVERLAP_MAYBE, first[1].result);

  std::string written = variant_source(src, 0);
  TEST_COMPILE(written.c_str());
  OverlapRun fl = run_overlap(constraint_of("fl"), type_of("u16"), &opt);
  OverlapRun flat = run_overlap(type_of("flat"), type_of("u16"), &opt);
  ASSERT_EQ(OVERLAP_MAYBE, fl.result);
  ASSERT_TRUE(fl == flat) << fl.describe() << ", flat " << flat.describe();

  // Two members that are one type in canonical form count once.
  OverlapRun twice = run_overlap(type_of("twice"), type_of("one"), &opt);
  OverlapRun once = run_overlap(type_of("once"), type_of("one"), &opt);
  ASSERT_EQ(OVERLAP_MAYBE, twice.result);
  ASSERT_EQ(once.steps, twice.steps);
}

// A method reified for a receiver whose type arguments name the method's own
// type parameters declares renamed copies of them (program_copy_typeparam), and
// the engine keys each copy by the type parameter it was copied from and the
// order in which the copies were made. Here comparing J[(A, U8)] with J[String]
// compares the results of J's method m, `J[(Y, X)]`, and so compares m with
// itself for the receiver `J[(Y, String)]`, which names m's own Y. The renamed
// copy of m has a union of two renamed type parameters, which the engine sorts
// by their keys.
TEST_F(OverlapTest, RenamedMethodTypeParametersInEveryOrder)
{
  const char* src =
    "interface J[X]\n"
    "  fun m[Z, Y](y: <<|Y;Z;None>>): J[(Y, X)] ?\n"
    "class D[T] is J[T]\n"
    "  fun m[Z, Y](y: <<|Y;Z;None>>): J[(Y, T)] ? => error\n"
    "interface Test\n"
    "  fun z[A](d: D[(A, U8)], j: J[String])\n";

  DO(check_every_order(src, {{"d", "j"}}, 6));
}

// Putting a union in canonical form counts its nodes and a sort of its
// members, which is the work of the query here: each member of `u` is a
// class that `p` can't be, which takes one step to find.
TEST_F(OverlapTest, CanonicalFormCountsTheSort)
{
  const char* src =
    "class Box[T]\n"
    "primitive P\n"
    "interface Test\n"
    "  fun z(u: (Box[U8] | Box[U16] | Box[U32] | Box[U64] | Box[I8] |\n"
    "    Box[I16] | Box[I32] | Box[I64]), p: P)\n";

  TEST_COMPILE(src);
  ast_t* u = type_of("u");
  OverlapRun r = run_overlap(u, type_of("p"), &opt);
  ASSERT_EQ(OVERLAP_NO, r.result);

  // Eight members, so a merge sort has three levels.
  size_t member_nodes = tree_size(u) - 1;
  ASSERT_GE(r.nodes, tree_size(u) + (member_nodes * 3)) << r.describe();
}

// A union alias of 1500 primitives against a primitive that isn't in it. The
// engine unfolds the alias once, sorting its members counts each one once at
// each level, and each member's definition gives NO without subtype.c, so
// the query ends far below the work budget.
TEST_F(OverlapTest, WideUnionAliasBelowBudget)
{
  std::string src;
  std::string members;

  for(int i = 1; i <= 1500; i++)
  {
    std::string name = "P" + std::to_string(i);
    src += "primitive " + name + "\n";
    members += ((i > 1) ? " | " : "") + name;
  }

  src += "primitive Q\n"
    "type U is (" + members + ")\n"
    "interface Test\n"
    "  fun z(u: U, q: Q)\n";

  TEST_COMPILE(src.c_str());

  for(size_t order = 0; order < 2; order++)
  {
    OverlapRun r = (order == 0) ?
      run_overlap(type_of("u"), type_of("q"), &opt) :
      run_overlap(type_of("q"), type_of("u"), &opt);
    ASSERT_EQ(OVERLAP_NO, r.result) << r.describe();
    ASSERT_FALSE(r.hit) << r.describe();

    // A quarter of the work budget.
    ASSERT_LT(r.total(), 62500u) << r.describe();
  }
}

// Finding the unfold of an alias reference hashes the reference, so each
// lookup counts the reference's size, also in a query whose types hold no
// type parameter, and also when the query has unfolded the reference
// before. Here each primitive of a union is compared with `Big[H]`, whose
// type argument H is a tuple of 200 elements, so 20 more primitives count
// at least 20 times 200 more.
TEST_F(OverlapTest, AliasLookupsCount)
{
  std::string src =
    "type Big[X] is (X | None)\n"
    "type Big2[X] is (X | U8)\n";
  std::string u20;
  std::string u40;

  for(int i = 1; i <= 40; i++)
  {
    std::string name = "P" + std::to_string(i);
    src += "primitive " + name + "\n";
    u40 += ((i > 1) ? " | " : "") + name;

    if(i == 20)
      u20 = u40;
  }

  std::string h = "(U8";

  for(int i = 1; i < 200; i++)
    h += ", U8";

  h += ")";
  src += "interface Test\n"
    "  fun z(u20: (" + u20 + "), u40: (" + u40 + "),\n"
    "    b1: Big[" + h + "], b2: Big2[" + h + "])\n";

  TEST_COMPILE(src.c_str());

  // A program can't write an intersection of these types.
  ast_t* big = typeexpr_of(TK_ISECTTYPE, {"b1", "b2"});
  OverlapRun small = run_overlap(type_of("u20"), big, &opt);
  OverlapRun large = run_overlap(type_of("u40"), big, &opt);
  OverlapRun reversed = run_overlap(big, type_of("u40"), &opt);
  ASSERT_EQ(OVERLAP_NO, small.result);
  ASSERT_EQ(OVERLAP_NO, large.result);
  ASSERT_TRUE(large == reversed);
  ASSERT_GE(large.total(), small.total() + (20u * 200u));
}

// A, bound to a type that holds an alias reference whose type argument is a
// tuple of w elements, is linked with each of n type parameters, and each
// link runs the occurs check over A's binding. The check searches the alias
// reference's type arguments for a type parameter, and counts the nodes it
// searches. Here n is 10, so a tuple of 200 elements counts at least 10
// times 180 more occurs-check visits than one of 20.
static std::string occurs_alias_source(int n, int w)
{
  std::string big = "(U8";

  for(int i = 1; i < w; i++)
    big += ", U8";

  big += ")";
  std::string tps;
  std::string left = "(Box[A]";
  std::string right = "(Box[Box2[Al[" + big + "]]]";

  for(int i = 1; i <= n; i++)
  {
    std::string b = "B" + std::to_string(i);
    tps += ", " + b;
    left += ", Box[A]";
    right += ", Box[" + b + "]";
  }

  return "class Box[X]\n"
    "class Box2[X]\n"
    "type Al[X] is (X | U8)\n"
    "interface Test\n"
    "  fun z[A" + tps + "](a: " + left + "), b: " + right + "))\n";
}

TEST_F(OverlapTest, OccursCountsAliasArguments)
{
  OverlapRun runs[2];
  int widths[2] = {20, 200};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = occurs_alias_source(10, widths[i]);
    TEST_COMPILE(src.c_str());
    runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
    ASSERT_EQ(OVERLAP_MAYBE, runs[i].result) << runs[i].describe();
    ASSERT_FALSE(runs[i].hit);
  }

  ASSERT_GE(runs[1].occurs_visits, runs[0].occurs_visits + (10u * 180u))
    << runs[0].describe() << "; " << runs[1].describe();
}

// The engine finds the traits a definition provides once per query, and
// counts each provides entry and each trait it finds, so the count grows
// with the provides lists, not with their square. Here each of 50 classes
// lists 100 traits, and a union of the classes against a trait that none of
// them provides gives NO far below the work budget. A class against a union
// of 50 traits that it doesn't provide walks its provides list once, so 40
// more traits count less than walking it again for each.
TEST_F(OverlapTest, ProvidesWalkCountsOnce)
{
  std::string src = "trait X\n";
  std::string traits;
  std::string classes;
  std::string missing10;
  std::string missing50;

  for(int t = 0; t < 100; t++)
  {
    std::string name = "T" + std::to_string(t);
    src += "trait " + name + "\n";
    traits += std::string((t > 0) ? " & " : "") + name;
  }

  for(int i = 0; i < 50; i++)
  {
    std::string name = "Cq" + std::to_string(i);
    src += "class " + name + " is (" + traits + ")\n";
    classes += std::string((i > 0) ? " | " : "") + name;

    std::string m = "M" + std::to_string(i);
    src += "trait " + m + "\n";
    missing50 += std::string((i > 0) ? " | " : "") + m;

    if(i == 9)
      missing10 = missing50;
  }

  src += "interface Test\n"
    "  fun z(cs: (" + classes + "), x: X, c: Cq0, m10: (" + missing10 +
    "), m50: (" + missing50 + "))\n";

  TEST_COMPILE(src.c_str());

  OverlapRun wide = run_overlap(type_of("cs"), type_of("x"), &opt);
  ASSERT_EQ(OVERLAP_NO, wide.result) << wide.describe();
  ASSERT_FALSE(wide.hit);

  // A tenth of the work budget.
  ASSERT_LT(wide.total(), 25000u) << wide.describe();

  OverlapRun m10 = run_overlap(type_of("c"), type_of("m10"), &opt);
  OverlapRun m50 = run_overlap(type_of("c"), type_of("m50"), &opt);
  ASSERT_EQ(OVERLAP_NO, m10.result) << m10.describe();
  ASSERT_EQ(OVERLAP_NO, m50.result) << m50.describe();

  // One more walk of C's list counts at least its 100 entries.
  ASSERT_LT(m50.steps, m10.steps + (40u * 100u)) << m10.describe() << "; "
    << m50.describe();
}

// Each pair that the engine gives to subtype.c counts a fixed number of
// steps, so the work budget stops a query that gives it many pairs, however
// little work subtype.c does on each. Here each member of a union of classes
// is a pair against the interface IZ, whose method f each class has with
// another result type, so only subtype.c decides the pair: a union of 100
// gives NO, and a union of 600 stops at the budget.
TEST_F(OverlapTest, BudgetBoundsClosedPairs)
{
  std::string src = "interface IZ\n  fun f(): String\n";
  std::string narrow;
  std::string wide;

  for(int i = 1; i <= 600; i++)
  {
    std::string name = "C" + std::to_string(i);
    src += "class " + name + "\n  fun f(): U8 => 0\n";

    if(i <= 100)
      narrow += ((i > 1) ? " | " : "") + name;

    wide += ((i > 1) ? " | " : "") + name;
  }

  src += "interface Test\n"
    "  fun z(narrow: (" + narrow + "), wide: (" + wide + "), iz: IZ)\n";

  TEST_COMPILE(src.c_str());

  ASSERT_TRUE(both_orders_stop(OVERLAP_NO, "narrow", "iz", false));
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "wide", "iz", true));
}

// The engine finds which traits a class provides by walking the provides
// lists, each trait's once, and its count doesn't depend on the order of the
// lists. Here T3 is in two lists, so an order that meets it first through T2
// finds T4 later than an order that meets it through T1.
TEST_F(OverlapTest, ProvidesWalkInEveryOrder)
{
  const char* src =
    "trait T3\n"
    "trait T4\n"
    "trait T1 is T3\n"
    "trait T2 is <<&T3;T4>>\n"
    "trait Z\n"
    "class C is <<&T1;T2>>\n"
    "interface Test\n"
    "  fun z(c: C, t4: T4, zz: Z)\n";

  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"c", "t4"}, {"c", "zz"}}, 12, {}, &first));
  ASSERT_EQ(OVERLAP_MAYBE, first[0].result);
  ASSERT_EQ(OVERLAP_NO, first[1].result);
}

// The engine decides a pair of two definitions that holds no type parameter
// without subtype.c when the rules that compare no types give NO, at a sub
// position and at a unify position, so a union of many such pairs doesn't
// count a pair each for subtype.c. Each query gives NO, far below the work
// budget, and gives subtype.c no pair. The shapes at a sub position: a union
// of 25 or 50 classes against a union of 10 or 20 interfaces that none of
// the classes satisfies; a union of 300 primitives that provide the trait T
// against the trait Other and against an interface with a method none of
// them has; a struct and a `\nosupertype` class against an interface whose
// method they have; a primitive that isn't bare against a bare lambda type
// whose bare method it has; and, as a method's result, an interface that
// lists a trait against that trait. At a unify position, the type
// arguments: two classes; a union of 300 pairs, each with a primitive,
// against a pair with a class; and a class against an interface with a
// method it lacks, and against U8.
TEST_F(OverlapTest, ClosedPairsDecidedWithoutSubtype)
{
  std::string src = "trait T\ntrait Other\ninterface Iface\n"
    "  fun nothere(): U8\n"
    "struct Sn\n  fun nothere(): U8 => 0\n"
    "class \\nosupertype\\ Nn\n  fun nothere(): U8 => 0\n"
    "primitive Pb\n  fun @apply(x: U8): U8 => x\n"
    "interface IT is T\n"
    "class Ci[X]\n  fun f(): IT ? => error\n"
    "interface Jt\n  fun f(): T ?\n"
    "class Pair[X, Y]\n";
  std::string prims;
  std::string pairs300;

  for(int i = 1; i <= 300; i++)
  {
    std::string n = "P" + std::to_string(i);
    src += "primitive " + n + " is T\n";
    prims += std::string((i > 1) ? " | " : "") + n;
    pairs300 += std::string((i > 1) ? " | " : "") + "Pair[A, " + n + "]";
  }

  std::string classes[2];
  std::string ifaces[2];

  for(int i = 1; i <= 50; i++)
  {
    std::string n = std::to_string(i);
    src += "class Cq" + n + "\n  fun g(): U8 => 0\n";
    classes[1] += std::string((i > 1) ? " | " : "") + "Cq" + n;

    if(i <= 25)
      classes[0] = classes[1];
  }

  for(int j = 1; j <= 20; j++)
  {
    std::string n = std::to_string(j);
    src += "interface Iq" + n + "\n  fun f" + n + "(): U8\n";
    ifaces[1] += std::string((j > 1) ? " | " : "") + "Iq" + n;

    if(j <= 10)
      ifaces[0] = ifaces[1];
  }

  src += "type U is (" + prims + ")\n"
    "interface Test\n"
    "  fun z[A](u: U, other: Other, iface: Iface, c25: (" + classes[0] +
    "), i10: (" + ifaces[0] + "), c50: (" + classes[1] + "), i20: (" +
    ifaces[1] + "), sn: Sn, nn: Nn, pb: Pb, bare: @{(U8): U8},\n"
    "    p1: Pair[A, Cq1], p2: Pair[A, Cq2], p300: (" + pairs300 + "),\n"
    "    pi: Pair[A, Iface], pu8: Pair[A, U8], ci: Ci[A], jt: Jt)\n";

  TEST_COMPILE(src.c_str());

  const char* pairs[][2] = {{"c25", "i10"}, {"c50", "i20"}, {"u", "other"},
    {"u", "iface"}, {"sn", "iface"}, {"nn", "iface"}, {"pb", "bare"},
    {"p1", "p2"}, {"p300", "p1"}, {"p1", "pi"}, {"p1", "pu8"},
    {"ci", "jt"}};

  for(auto& pair : pairs)
  {
    // A tenth of the work budget, or a third for the union of 300 pairs,
    // which would give subtype.c 300 pairs and stop at the budget.
    size_t bound = (strcmp(pair[0], "p300") == 0) ? 83000 : 25000;

    for(size_t order = 0; order < 2; order++)
    {
      ast_t* a = type_of(pair[order]);
      ast_t* b = type_of(pair[1 - order]);
      size_t work;
      OverlapRun r = measure_work(a, b, &opt, &work);
      ASSERT_EQ(OVERLAP_NO, r.result) << pair[0] << " vs " << pair[1] << ": "
        << r.describe();
      ASSERT_FALSE(r.hit) << pair[0] << " vs " << pair[1];
      ASSERT_EQ(0u, work) << pair[0] << " vs " << pair[1];

      ASSERT_LT(r.total(), bound) << pair[0] << " vs " << pair[1] << ": "
        << r.describe();
    }
  }
}

// A restore undoes a binding that went before the bindings already there.
// Wrap[A] against Wrap[Zc] binds A to Zc. The arm Pair[Ac, U8] of the union
// then adds Ac, which sorts before Zc, and gives NO, so the restore after
// the arm must take Ac out and leave Zc. The arm Pair[Zc, U8] and the last
// element, A against Zc, then give MAYBE; a restore that took out Zc would
// leave A bound to Ac, and the last element would give a false NO.
TEST_F(OverlapTest, RestoreUndoesBindingBeforeOthers)
{
  const char* src =
    "class Wrap[T]\n"
    "class Pair[X, Y]\n"
    "class Ac\n"
    "class Zc\n"
    "interface Test\n"
    "  fun z[A](l1: (Wrap[A], Pair[A, U8], A),\n"
    "    r1: (Wrap[Zc], (Pair[Ac, U8] | Pair[Zc, U8]), Zc),\n"
    "    l2: (A, Pair[A, U8], Wrap[A]),\n"
    "    r2: (Zc, (Pair[Ac, U8] | Pair[Zc, U8]), Wrap[Zc]))\n";

  TEST_COMPILE(src);
  OVERLAP_BOTH(MAYBE, "l1", "r1");
  OVERLAP_BOTH(MAYBE, "l2", "r2");
}

// The engine finds the traits that each definition provides apart from
// every other definition's, within one query. In each union, one class
// provides T and the other doesn't, in both orders of their keys: the union
// can hold a T, and a tuple of the two classes can't be a tuple of two T.
TEST_F(OverlapTest, ProvidedTraitsPerDefinition)
{
  const char* names[][2] = {{"Aprov", "Bnone"}, {"Anone", "Bprov"}};

  for(auto& n : names)
  {
    std::string first = n[0];
    std::string second = n[1];
    std::string src =
      "trait T\n"
      "class " + first + ((first == "Aprov") ? " is T\n" : "\n") +
      "class " + second + ((second == "Bprov") ? " is T\n" : "\n") +
      "interface Test\n"
      "  fun z(u: (" + first + " | " + second + "), t: T,\n"
      "    p: (" + first + ", " + second + "), tt: (T, T))\n";
    TEST_COMPILE(src.c_str());
    OVERLAP_BOTH(MAYBE, "u", "t");
    OVERLAP_BOTH(NO, "p", "tt");
  }
}

// At a unify position, closed_unify gives subtype.c each direction only
// after the rules that compare no types. Here C has I's method, so C <: I
// goes to subtype.c, and I <: C is NO by the rule for a concrete supertype,
// without subtype.c. The names put each direction first in one of the two
// programs. A query that gave subtype.c both directions would count
// CLOSED_PAIR_COST twice, 2,000 steps.
TEST_F(OverlapTest, ClosedUnifyChecksRulesEachWay)
{
  const char* names[][2] = {{"Cz", "Ia"}, {"Ca", "Iz"}};

  for(auto& n : names)
  {
    std::string c = n[0];
    std::string i = n[1];
    std::string src = "interface " + i + "\n  fun f(): U8\n"
      "class " + c + "\n  fun f(): U8 => 0\n"
      "class Pair[X, Y]\n"
      "interface Test\n"
      "  fun z[A](pc: Pair[A, " + c + "], pi: Pair[A, " + i + "])\n";
    TEST_COMPILE(src.c_str());

    for(size_t order = 0; order < 2; order++)
    {
      OverlapRun r = run_overlap(type_of(order ? "pi" : "pc"),
        type_of(order ? "pc" : "pi"), &opt);
      EXPECT_EQ(OVERLAP_NO, r.result) << c << ": " << r.describe();
      EXPECT_LT(r.steps, 2000u) << c << ": " << r.describe();
    }
  }
}

// A type parameter can occur in its own binding through another class's
// binding: Y = (X, U16) and X = ((Y | U8), Y) give X = ((Y | U8), (X, U16)),
// in which X occurs through tuple elements alone, so X would be an infinite
// type. The query gives NO with the bindings made in either order, and also
// when Y's other occurrence is under a union.
TEST_F(OverlapTest, OccursThroughAnotherBinding)
{
  const char* src =
    "class Pair[P, Q]\n"
    "interface Test\n"
    "  fun z[X, Y](l1: Pair[Y, X], r1: Pair[(X, U16), ((Y | U8), Y)],\n"
    "    l2: Pair[X, Y], r2: Pair[((Y | U8), Y), (X, U16)],\n"
    "    l3: Pair[Y, X], r3: Pair[(X, U16), (Y, U8)])\n";

  TEST_COMPILE(src);
  OVERLAP_BOTH(NO, "l1", "r1");
  OVERLAP_BOTH(NO, "l2", "r2");
  OVERLAP_BOTH(NO, "l3", "r3");
}

// The walk of provides lists examines each trait's list once: here each of
// 20 levels lists two traits that both list the level below, and a walk that
// examined a list once for each way it reaches the list would examine about
// 2^20 lists.
TEST_F(OverlapTest, ProvidesDiamondsLinear)
{
  std::string src = "trait L0\ntrait Missing\n";

  for(int i = 1; i <= 20; i++)
  {
    std::string below = "L" + std::to_string(i - 1);
    std::string level = "L" + std::to_string(i);
    src += "trait " + level + "a is " + below + "\n";
    src += "trait " + level + "b is " + below + "\n";
    src += "trait " + level + " is (" + level + "a & " + level + "b)\n";
  }

  src += "class C is L20\n"
    "interface Test\n  fun z(c: C, m: Missing)\n";
  TEST_COMPILE(src.c_str());
  OverlapRun r = run_overlap(type_of("c"), type_of("m"), &opt);
  EXPECT_EQ(OVERLAP_NO, r.result) << r.describe();
  EXPECT_FALSE(r.hit);
  EXPECT_LT(r.total(), 2000u) << r.describe();
}

// An interface that lists a trait doesn't make its implementers subtypes of
// the trait, and the engine decides that for a pair that holds no type
// parameter without subtype.c.
TEST_F(OverlapTest, ClosedInterfaceProvidesNotFollowed)
{
  const char* src =
    "trait T\n"
    "interface IT is T\n"
    "class CI is IT\n"
    "interface Test\n"
    "  fun z(ci: CI, t: T)\n";

  TEST_COMPILE(src);

  for(size_t order = 0; order < 2; order++)
  {
    size_t work;
    OverlapRun r = measure_work(type_of(order ? "t" : "ci"),
      type_of(order ? "ci" : "t"), &opt, &work);
    EXPECT_EQ(OVERLAP_NO, r.result) << r.describe();
    EXPECT_EQ(0u, work);
  }
}

// The walk of provides lists counts each entry it examines and each trait it
// finds: a class that lists 500 traits counts at least 400 more steps than
// one that lists 100. An entry counts also when it names a trait the walk
// has found already: a class whose 100 traits each list the same 10 traits
// examines 1,000 more entries, which count at least 1,000 more steps.
TEST_F(OverlapTest, ProvidesWalkCounted)
{
  OverlapRun runs[3];
  int sizes[3] = {100, 500, 100};

  for(int k = 0; k < 3; k++)
  {
    std::string src = "trait Missing\n";
    std::string list;
    std::string shared;

    for(int s = 0; s < 10; s++)
    {
      src += "trait S" + std::to_string(s) + "\n";
      shared += std::string(s ? " & " : "") + "S" + std::to_string(s);
    }

    for(int t = 0; t < sizes[k]; t++)
    {
      src += "trait T" + std::to_string(t) +
        ((k == 2) ? (" is (" + shared + ")\n") : std::string("\n"));
      list += std::string(t ? " & " : "") + "T" + std::to_string(t);
    }

    src += "class C is (" + list + ")\n"
      "interface Test\n  fun z(c: C, m: Missing)\n";
    TEST_COMPILE(src.c_str());
    runs[k] = run_overlap(type_of("c"), type_of("m"), &opt);
    ASSERT_EQ(OVERLAP_NO, runs[k].result) << runs[k].describe();
  }

  EXPECT_GE(runs[1].steps, runs[0].steps + 400u) << runs[0].describe()
    << "; " << runs[1].describe();
  EXPECT_GE(runs[2].steps, runs[0].steps + 1000u) << runs[0].describe()
    << "; " << runs[2].describe();
}

// A value of two type parameters of one class is a value of each of the
// class's constraints. Here the tuple's first element links A and B, which
// reads no constraint, and the second element then needs one value of U8
// and String, so the query gives NO, as it does with the elements the other
// way around. In the tuples of tuples, one element of F and G comes before
// the element that links them, and another comes after it, or the reverse.
TEST_F(OverlapTest, LinkedClassReadsEveryConstraint)
{
  const char* src =
    "class W[X]\n"
    "interface Test\n"
    "  fun z[A: U8, B: String, F: U8, G: U16, H, J](\n"
    "    l1: (A, Array[A]), r1: (B, Array[B]),\n"
    "    l2: (Array[A], A), r2: (Array[B], B),\n"
    "    l3: ((F, W[H]), (J, W[F])), r3: ((G, W[G]), (G, W[G])),\n"
    "    l4: ((J, W[F]), (F, W[H])), r4: ((G, W[G]), (G, W[G])))\n";

  DO(check_one_result(OVERLAP_NO, {src}, "l1", "r1", 1));
  DO(check_one_result(OVERLAP_NO, {src}, "l2", "r2", 1));
  DO(check_one_result(OVERLAP_NO, {src}, "l3", "r3", 1));
  DO(check_one_result(OVERLAP_NO, {src}, "l4", "r4", 1));

  std::vector<std::string> orders = {
    "class W[X]\n"
    "interface Test\n"
    "  fun z[F: U8, G: U16, H, J](a: ((F, W[H]), (J, W[F])),\n"
    "    b: ((G, W[G]), (G, W[G])))\n",
    "class W[X]\n"
    "interface Test\n"
    "  fun z[J, F: U8, G: U16, H](a: ((F, W[H]), (J, W[F])),\n"
    "    b: ((G, W[G]), (G, W[G])))\n"};
  DO(check_one_result(OVERLAP_NO, orders, "a", "b", 1));
}

// A step builds its list of pairs from a class's bindings and constraints
// when it starts. Here P2 against W[P3] relates P2's constraint W[P2] with
// W[P3], which links P2 with P3, whose constraint is U8, after the list was
// built. The query must run again to relate U8 with W[P3], which gives NO,
// whichever type parameter is written first. When P2 is one alternative of
// a union, the alternative must run again in the same way. The last two
// queries need both type parameters' constraints: P2 against P1 links P2
// with P3 through P1's constraint W[P3].
TEST_F(OverlapTest, StepsReadConstraintsAddedLater)
{
  std::vector<std::string> srcs = {
    "class W[X]\n"
    "interface Test\n"
    "  fun z[P1: W[P3], P2: W[P2], P3: U8](a: P2, b: P1, u: (P2 | U16),\n"
    "    w: W[P3])\n",
    "class W[X]\n"
    "interface Test\n"
    "  fun z[P2: W[P2], P1: W[P3], P3: U8](a: P2, b: P1, u: (P2 | U16),\n"
    "    w: W[P3])\n",
    "class W[X]\n"
    "interface Test\n"
    "  fun z[P3: U8, P2: W[P2], P1: W[P3]](a: P2, b: P1, u: (P2 | U16),\n"
    "    w: W[P3])\n"};

  DO(check_one_result(OVERLAP_NO, srcs, "a", "w", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "u", "w", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "a", "b", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "u", "b", 1));
}

// A value of two type parameters of different classes is a value of each
// binding and constraint of both. Here P1 against P2 reads both classes, so
// the link of P1 with P0, which one alternative of P2's constraint makes, is
// read again with P1 in the pair, and gives NO in every order of the type
// parameters. Relating only the constraints of the type parameter that comes
// first would give MAYBE in some orders.
TEST_F(OverlapTest, ValueOfTwoTypeParametersReadsBoth)
{
  std::vector<std::string> srcs = {
    "class Wa[X]\nclass Wb[X]\n"
    "interface Test\n"
    "  fun z[P0: Wa[P1], P1: Wb[P0], P2: (U16 | Wb[P1])](a: P1, b: P2)\n",
    "class Wa[X]\nclass Wb[X]\n"
    "interface Test\n"
    "  fun z[P2: (U16 | Wb[P1]), P0: Wa[P1], P1: Wb[P0]](a: P1, b: P2)\n",
    "class Wa[X]\nclass Wb[X]\n"
    "interface Test\n"
    "  fun z[P0: Wb[P1], P1: Wa[P0], P2: (U16 | Wa[P1])](a: P1, b: P2)\n"};

  DO(check_one_result(OVERLAP_NO, srcs, "a", "b", 1));
}

// The constraints of a linked class are a set, so n type parameters with
// one constraint, linked into one class, keep one copy of it, and each of
// the 10 terms unified with the class is related with one constraint, not
// with n copies. 29 more type parameters count fewer than 15 steps each.
TEST_F(OverlapTest, ComplexityLinkedConstraintsOnce)
{
  OverlapRun runs[2];
  int sizes[2] = {1, 30};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = "class Box[X]\ninterface E\n  fun e(): U8\n";
    std::string tps;
    std::string a;
    std::string b;

    for(int j = 0; j < 10; j++)
      src += "interface F" + std::to_string(j) + "\n  fun e(): U8\n";

    for(int k = 0; k < sizes[i]; k++)
    {
      std::string sep = (k > 0) ? ", " : "";
      tps += sep + "A" + std::to_string(k) + ": E";
      a += sep + "Box[A0]";
      b += sep + "Box[A" + std::to_string(k) + "]";
    }

    for(int j = 0; j < 10; j++)
    {
      a += ", Box[A0]";
      b += ", Box[F" + std::to_string(j) + "]";
    }

    src += "interface Test\n  fun z[" + tps + "](a: (" + a + "), b: (" + b +
      "))\n";
    TEST_COMPILE(src.c_str());
    runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
    ASSERT_EQ(OVERLAP_MAYBE, runs[i].result) << runs[i].describe();
    ASSERT_FALSE(runs[i].hit);
  }

  ASSERT_LT(runs[1].steps, runs[0].steps + (15u * 29u))
    << runs[0].describe() << "; " << runs[1].describe();
}

// The key of a method's type parameter holds the method's position among
// the methods of its name, which the query finds by walking the members of
// the method's type once, and counts. Here the query keys z's type
// parameters, and a type with 990 more members counts at least 990 more
// steps.
TEST_F(OverlapTest, MethodPositionWalkCounted)
{
  OverlapRun runs[2];
  int sizes[2] = {10, 1000};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = "interface Test\n";

    for(int m = 0; m < sizes[i]; m++)
      src += "  fun m" + std::to_string(m) + "(): U8\n";

    src += "  fun z[A: U8, B: U16](a: (A | U32), b: (B | U32))\n";
    TEST_COMPILE(src.c_str());
    runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
    ASSERT_EQ(OVERLAP_MAYBE, runs[i].result) << runs[i].describe();
  }

  ASSERT_GE(runs[1].steps, runs[0].steps + 990u)
    << runs[0].describe() << "; " << runs[1].describe();
}

// A query walks the members of a type once to find the positions of all of
// its methods, however many of its methods' type parameters it keys. Here a
// union of the type parameters of n methods of one type, against U8, keys
// all n, and the steps grow about tenfold from n = 20 to n = 200: a walk for
// each key would make them grow a hundredfold.
TEST_F(OverlapTest, MethodPositionWalkOncePerType)
{
  OverlapRun runs[2];
  int sizes[2] = {20, 200};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = "interface Test\n  fun z(u: U8)\n";

    for(int m = 0; m < sizes[i]; m++)
    {
      std::string n = std::to_string(m);
      src += "  fun m" + n + "[X: U8](x" + n + ": X)\n";
    }

    TEST_COMPILE(src.c_str());
    ast_t* u8 = type_of("u");
    ast_t* un = ast_from(u8, TK_UNIONTYPE);

    for(int m = 0; m < sizes[i]; m++)
      ast_append(un, ast_dup(type_of(("x" + std::to_string(m)).c_str())));

    runs[i] = run_overlap(un, u8, &opt);
    ast_free_unattached(un);
    ASSERT_EQ(OVERLAP_MAYBE, runs[i].result) << runs[i].describe();
    ASSERT_FALSE(runs[i].hit) << runs[i].describe();
  }

  ASSERT_LE(runs[1].steps, 20 * runs[0].steps)
    << runs[0].describe() << "; " << runs[1].describe();
}

// Each lookup of a method in a provider counts a step, whether it finds the
// method or not. Here an intersection of n interfaces, each with one method,
// meets an interface with all n methods, so each of its methods is looked up
// in each of the n members: 1,600 lookups for n = 40 against 400 for 20.
TEST_F(OverlapTest, MethodLookupsCounted)
{
  OverlapRun runs[2];
  int sizes[2] = {20, 40};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = "class Box[X]\n";
    std::string members;

    for(int k = 0; k < sizes[i]; k++)
    {
      std::string n = std::to_string(k);
      src += "interface J" + n + "\n  fun j" + n + "(): U8\n";
      members += std::string((k > 0) ? " & " : "") + "J" + n;
    }

    src += "interface I[X]\n";

    for(int k = 0; k < sizes[i]; k++)
      src += "  fun j" + std::to_string(k) + "(): U8\n";

    src += "interface Test\n  fun z[T](a: Box[(" + members +
      ")], b: Box[I[T]])\n";
    TEST_COMPILE(src.c_str());
    runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
    ASSERT_EQ(OVERLAP_MAYBE, runs[i].result) << runs[i].describe();
  }

  ASSERT_GE(runs[1].steps, runs[0].steps + 1200u)
    << runs[0].describe() << "; " << runs[1].describe();
}

// The check for methods that no member has, which runs before any method's
// types are compared, also counts a step for each lookup. Here I has a
// method `missing` as well, so the check gives NO before any method is
// compared, after about n * n / 2 lookups of the methods that the members
// have and n of `missing`: about 600 more for n = 40 than for 20.
TEST_F(OverlapTest, AvailableLookupsCounted)
{
  OverlapRun runs[2];
  int sizes[2] = {20, 40};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = "class Box[X]\n";
    std::string members;

    for(int k = 0; k < sizes[i]; k++)
    {
      std::string n = std::to_string(k);
      src += "interface J" + n + "\n  fun j" + n + "(): U8\n";
      members += std::string((k > 0) ? " & " : "") + "J" + n;
    }

    src += "interface I[X]\n  fun missing(): U8\n";

    for(int k = 0; k < sizes[i]; k++)
      src += "  fun j" + std::to_string(k) + "(): U8\n";

    src += "interface Test\n  fun z[T](a: Box[(" + members +
      ")], b: Box[I[T]])\n";
    TEST_COMPILE(src.c_str());
    runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
    ASSERT_EQ(OVERLAP_NO, runs[i].result) << runs[i].describe();
  }

  ASSERT_GE(runs[1].steps, runs[0].steps + 600u)
    << runs[0].describe() << "; " << runs[1].describe();
}

// The key of a method's type parameter holds the method's position among
// the methods of its name, so the type parameters of two `iftype`
// specializations of one method have two keys. Here B of the first
// specialization and B of the second, with the constraints U8 and U16, give
// NO without a stop.
TEST_F(OverlapTest, SpecializationTypeParametersKeyed)
{
  const char* src =
    "class Spec[A]\n"
    "  fun m[B: U8](x1: B) => None\n"
    "  fun m[B: U16](x2: B) iftype A <: U8 => None\n"
    "interface Test\n"
    "  fun z(u8: U8)\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(both_orders_stop(OVERLAP_NO, "x1", "x2", false));
}

// A conjunction runs again until a pass adds no binding or link. Here each
// element of the tuple, read from the right, binds the type parameter that
// the element to its left needs: X1 to Wrap[Wrap[Wrap[Wrap[String]]]], then
// X2 to Wrap[Wrap[Wrap[String]]], and so on to X5 = String, which the first
// element needs to be U8. Each pass binds one more, so the NO needs six
// passes.
TEST_F(OverlapTest, ConjunctionRunsUntilNoBinding)
{
  const char* src =
    "class Wrap[T]\n"
    "class Box[T]\n"
    "interface Test\n"
    "  fun z[X1, X2, X3, X4, X5](\n"
    "    a: (X5, Wrap[X5], Wrap[X4], Wrap[X3], Wrap[X2], Box[X1]),\n"
    "    b: (U8, X4, X3, X2, X1, Box[Wrap[Wrap[Wrap[Wrap[String]]]]]))\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(both_orders_stop(OVERLAP_NO, "a", "b", false));
}

// A value of two type parameters constrained by intersections has each member
// of both as its type. Here one value must be a Box[U8] or None, an Ig[U16],
// an Emp and a Tg[U8] or None. Box[U8] isn't a Tg[U8], and None has no method
// g, so the query gives
// NO. In the second list of programs, B's constraint takes the place of
// Ig[U16]. Each program is written with the names Box and Tg and with two
// other names, which put the members of the intersections in other orders.
TEST_F(OverlapTest, IntersectionsShareOneValue)
{
  const char* names[][2] = {{"Box", "Tg"}, {"Ka", "Tg"}, {"Box", "Tgg"}};
  std::vector<std::string> plain;
  std::vector<std::string> constrained;

  for(auto& n : names)
  {
    std::string box = n[0];
    std::string tg = n[1];
    std::string defs =
      "class " + box + "[T]\n"
      "trait " + tg + "[X]\n"
      "interface Emp\n"
      "interface Ig[X]\n"
      "  fun g(): X ?\n"
      "interface Test\n";
    std::string q1 = ",\n    Q1: (Emp & (" + tg +
      "[U8] | None))](q0: Q0, q1: Q1)\n";
    plain.push_back(defs + "  fun z[Q0: ((" + box + "[U8] | None) & "
      "Ig[U16])" + q1);
    constrained.push_back(defs + "  fun z[B: Ig[U16], Q0: ((" + box +
      "[U8] | None) & B)" + q1);
  }

  DO(check_one_result(OVERLAP_NO, plain, "q0", "q1", 4));
  DO(check_one_result(OVERLAP_NO, constrained, "q0", "q1", 4));
}

// A value of a linked class has each binding and constraint of the class as
// its type. Here the tuples link B with C and A with B, and one value of A
// and B must be a U8 or a String, a U8 or a Bool, and a String or a Bool,
// which no value is. The query gives NO whether the step that relates the
// value comes before the links or after them.
TEST_F(OverlapTest, LinkedValueSplitsUnionConstraints)
{
  const char* src =
    "class Wrap[T]\n"
    "interface N\n"
    "interface Test\n"
    "  fun z[A: (U8 | String val), B: (U8 | Bool), C: (String val | Bool)](\n"
    "    x: ((Wrap[B], A, N), (N, N, Wrap[A])),\n"
    "    x_reversed: ((N, N, Wrap[A]), (Wrap[B], A, N)),\n"
    "    y: ((Wrap[C], B, Wrap[B]), (Wrap[C], B, Wrap[B])),\n"
    "    x1: (Wrap[B], A, Wrap[A]), y1: (Wrap[C], B, Wrap[B]),\n"
    "    x2: (Wrap[B], Wrap[A], A), y2: (Wrap[C], Wrap[B], B))\n";

  DO(check_one_result(OVERLAP_NO, {src}, "x", "y", 2));
  DO(check_one_result(OVERLAP_NO, {src}, "x_reversed", "y", 2));
  DO(check_one_result(OVERLAP_NO, {src}, "x1", "y1", 2));
  DO(check_one_result(OVERLAP_NO, {src}, "x2", "y2", 2));
}

// A comparison of an intersection's members with an interface can link type
// parameters while it compares their methods, and the other methods read the
// linked class. Here K[A]'s f gives (N[A] & H) against JJ[B]'s J[B]. The
// method of N compares Box[A] with Box[B], which links A with B, and h needs
// U8 to be a subtype of B. A's binding IF[F] has a method g that U8 doesn't,
// so the link gives NO. K[Q] against JJ[B] links Q with B, which have no
// bindings, and gives MAYBE. The programs declare A and B in both orders, and
// name N's method so that it comes before or after h.
TEST_F(OverlapTest, IntersectionMembersReadLinkedClass)
{
  std::vector<std::string> srcs;

  for(const char* tps : {"B, A, F, G, Q", "A, B, F, G, Q"})
  {
    for(const char* link : {"a", "z"})
    {
      srcs.push_back(std::string(
        "class Pair[X, Y]\n"
        "class Box[T]\n"
        "interface IF[Z]\n"
        "  fun g(): Z\n"
        "interface N[T]\n"
        "  fun ") + link + "(): Box[T]\n"
        "interface H\n"
        "  fun h(): U8\n"
        "class K[X]\n"
        "  fun f(): (N[X] & H) ? => error\n"
        "interface J[T]\n"
        "  fun " + link + "(): Box[T]\n"
        "  fun h(): T\n"
        "interface JJ[T]\n"
        "  fun f(): J[T] ?\n"
        "interface Test\n"
        "  fun z[" + tps + "](left: (Pair[A, A], K[A]),\n"
        "    right: (Pair[IF[F], IF[G]], JJ[B]),\n"
        "    free: K[Q], jj: JJ[B])\n");
    }
  }

  DO(check_one_result(OVERLAP_NO, srcs, "left", "right", 2));

  for(const std::string& src : srcs)
  {
    TEST_COMPILE(src.c_str());
    OVERLAP_BOTH(MAYBE, "free", "jj");
  }
}

// The program's own package comes before every other package, so a class of
// the program sorts before U8 and String, which builtin declares.
TEST_F(OverlapTest, ProgramPackageSortsFirst)
{
  const char* src =
    "class Zz\n"
    "interface Test\n"
    "  fun z(m: Zz, u: U8, s: String)\n";

  TEST_COMPILE(src);
  EXPECT_LT(overlap_cmp_type(type_of("m"), type_of("u"), &opt), 0);
  EXPECT_LT(overlap_cmp_type(type_of("m"), type_of("s"), &opt), 0);
  EXPECT_GT(overlap_cmp_type(type_of("u"), type_of("m"), &opt), 0);
}

// A value of a class with several union constraints relates each member of
// each union with every other term of the class, so its work grows with the
// number and the width of the unions. A work limit stops such a query with
// INDETERMINATE, never with NO. Here the tuples link A, B, C and D, whose
// constraints share no value in `l` against `r`, and share U32 in `l`
// against `m`. At every limit below the work that each query takes with no
// limit, the query gives INDETERMINATE at the limit, or the result that it
// gives with no limit.
TEST_F(OverlapTest, SharedValueStopsCleanly)
{
  const char* src =
    "class Box[X]\n"
    "interface Test\n"
    "  fun z[A: (U8 | U16 | U32 | String val), B: (U16 | U32 | U64 | Bool),\n"
    "    C: (U32 | U64 | String val | Bool), D: (U64 | U8 | Bool | None),\n"
    "    E: (U64 | U32 | Bool | None)](\n"
    "    l: (Box[A], Box[B], Box[C], A), r: (Box[B], Box[C], Box[D], D),\n"
    "    m: (Box[B], Box[C], Box[E], E))\n";

  TEST_COMPILE(src);
  const char* others[] = {"r", "m"};
  overlap_t results[] = {OVERLAP_NO, OVERLAP_MAYBE};

  for(size_t i = 0; i < 2; i++)
  {
    ast_t* a = type_of("l");
    ast_t* b = type_of(others[i]);
    overlap_set_work_limit(0);
    OverlapRun full = run_overlap(a, b, &opt);
    ASSERT_EQ(results[i], full.result) << full.describe();
    ASSERT_FALSE(full.hit) << full.describe();
    size_t stops = 0;

    for(size_t limit = 1; limit < full.total(); limit += 7)
    {
      overlap_set_work_limit(limit);
      OverlapRun r = run_overlap(a, b, &opt);

      if(r.hit)
      {
        stops++;
        ASSERT_EQ(OVERLAP_INDETERMINATE, r.result) << "limit " << limit
          << ": " << r.describe();
      } else {
        ASSERT_EQ(full.result, r.result) << "limit " << limit << ": "
          << r.describe();
      }
    }

    overlap_set_work_limit(0);
    ASSERT_GT(stops, 10u) << others[i];
  }
}

// A type that a value step reaches both as a part of its own types and through
// a constraint is related as a part of its own types, so the constraint doesn't
// change how the step relates it. Here the intersection's `Box[Val]` against
// `Box[Ref]` goes to subtype.c, which gives NO for both kinds of boxed_types.
// In `x`, the step reaches A's constraint before the intersection's own
// `Box[Val]`, and in `y` after it: both give NO.
TEST_F(OverlapTest, SharedValueKeepsDirectPairs)
{
  const char* src =
    "class Box[T]\n"
    "interface Test\n"
    "  fun z[A: Box[Val], X: (Box[Val] & A), Y: (A & Box[Val])](\n"
    "    x: X, y: Y, r: Box[Ref], a: A)\n";

  for(const BoxedTypes& types : boxed_types)
  {
    SCOPED_TRACE(types.aliases);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(types.aliases) + src).c_str());
    ast_t* r = type_of("r");

    for(ast_t* l : {constraint_of("x"), constraint_of("y")})
    {
      ASSERT_EQ(OVERLAP_NO, could_overlap(l, r, &opt));
      ASSERT_EQ(OVERLAP_NO, could_overlap(r, l, &opt));
    }

    // The constraint alone is related with the engine's own rules.
    ASSERT_TRUE(both_orders(types.in_engine, "a", "r"));
  }
}

// One value of X, constrained by `(A & N1)`, and of Y, constrained by
// `(B & N2)`, is an N1 and an N2, which no value is. A's and B's constraints
// each have the member T, which both classes provide, so the members of the
// unions overlap everything else, and only the pair of N1 and N2 gives NO.
TEST_F(OverlapTest, SharedValueRelatesEveryPair)
{
  const char* src =
    "trait T\n"
    "class N1 is T\n"
    "class N2 is T\n"
    "interface Test\n"
    "  fun z[A: (T | U8), B: (T | U16), X: (A & N1), Y: (B & N2)](\n"
    "    x: X, y: Y)\n";

  TEST_COMPILE(src);
  OVERLAP_BOTH(NO, "x", "y");
}

// A bound type parameter as a subtype is its bindings, and its constraints
// give no condition: a subtype of a constraint can be a subtype of a type
// that the constraint isn't. Here the tuple binds A to U8, and K[A]'s f
// returns A, which must be a subtype of I's U8. A's constraint `(U8 | U16)`
// isn't a subtype of U8, but U8 is, so the query gives MAYBE in both orders
// of the tuple's elements.
TEST_F(OverlapTest, BoundSubtypeReadsNoConstraint)
{
  const char* src =
    "class Wrap[T]\n"
    "class K[X]\n"
    "  fun f(): X ? => error\n"
    "interface I\n"
    "  fun f(): U8 ?\n"
    "interface Test\n"
    "  fun z[A: (U8 | U16)](l1: (Wrap[A], K[A]), r1: (Wrap[U8], I),\n"
    "    l2: (K[A], Wrap[A]), r2: (I, Wrap[U8]))\n";

  TEST_COMPILE(src);
  OVERLAP_BOTH(MAYBE, "l1", "r1");
  OVERLAP_BOTH(MAYBE, "l2", "r2");
}

// A type parameter that occurs in its own binding must still meet its
// constraint. In q0 vs q1, the methods force A = Wrap[B] and B = Box[A], and
// A: U16 rules out A = Wrap[B]. In r0 vs r1, they force A = (A | String), and
// A: U8 rules it out. In s0 vs s1, they force A = Wrap[B] and A = B, and
// B: U8 rules out Wrap[B], whether the engine binds A or links A and B first.
// t0 vs t1 forces the same equations as s0 vs s1, with the class and the
// interface swapped.
TEST_F(OverlapTest, RecursiveBindingMeetsConstraint)
{
  std::vector<std::string> srcs;

  for(const char* second : {"q", "a"})
  {
    std::string m(second);
    srcs.push_back(
      "class Wrap[T]\n"
      "class Box[T]\n"
      "class K[A: U16, B]\n"
      "  fun p(x: Wrap[A]) => None\n"
      "  fun " + m + "(x: Wrap[B]) => None\n"
      "interface J[A: U16, B]\n"
      "  fun p(x: Wrap[Wrap[B]])\n"
      "  fun " + m + "(x: Wrap[Box[A]])\n"
      "class L[A: U8]\n"
      "  fun p(x: Wrap[A]) => None\n"
      "interface M[A: U8]\n"
      "  fun p(x: Wrap[(A | String)])\n"
      "class N[A, B: U8]\n"
      "  fun p(x: Wrap[A]) => None\n"
      "  fun " + m + "(x: Wrap[A]) => None\n"
      "interface O[A, B: U8]\n"
      "  fun p(x: Wrap[Wrap[B]])\n"
      "  fun " + m + "(x: Wrap[B])\n"
      "interface P[A, B: U8]\n"
      "  fun p(x: Wrap[A]) => None\n"
      "  fun " + m + "(x: Wrap[A]) => None\n"
      "class Q[A, B: U8]\n"
      "  fun p(x: Wrap[Wrap[B]]) => None\n"
      "  fun " + m + "(x: Wrap[B]) => None\n"
      "interface Test\n"
      "  fun z[A: U16, B, C: U8, D, E: U8, F, G: U8](q0: K[A, B],\n"
      "    q1: J[A, B], r0: L[C], r1: M[C], s0: N[D, E], s1: O[D, E],\n"
      "    t0: P[F, G], t1: Q[F, G])\n");
  }

  DO(check_one_result(OVERLAP_NO, srcs, "q0", "q1", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "r0", "r1", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "s0", "s1", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "t0", "t1", 1));
}

// A: Cmp[A], so a value of A that is a Wrap[A] needs Wrap[A] <: Cmp[A], whose
// methods c give A = Wrap[Wrap[A]]. That binding must meet Cmp[A] too, which
// gives A = Wrap[Wrap[Wrap[A]]], and so on. The guard stops the chain:
// INDETERMINATE, not MAYBE, and sound. The limit on recursive bindings ends
// the passes before the work budget does. K[A] against J[A] grows in the same
// way through p, and the methods of the second name (U8 against String) give
// NO whether that name comes before or after p.
TEST_F(OverlapTest, RecursiveBindingsThatGrow)
{
  std::vector<std::string> srcs;

  for(const char* second : {"a", "z"})
  {
    std::string m(second);
    srcs.push_back(
      "class Box[T]\n"
      "class Wrap[T]\n"
      "  fun c(x: Box[Wrap[Wrap[T]]]) => None\n"
      "interface Cmp[T]\n"
      "  fun c(x: Box[T])\n"
      "class K[A: Cmp[A]]\n"
      "  fun p(x: Box[A]) => None\n"
      "  fun " + m + "(): U8 => 0\n"
      "interface J[A: Cmp[A]]\n"
      "  fun p(x: Box[Wrap[A]])\n"
      "  fun " + m + "(): String\n"
      "interface Test\n"
      "  fun y[A: Cmp[A]](a1: A, a2: Wrap[A], k: K[A], j: J[A])\n");
  }

  DO(check_one_result(OVERLAP_INDETERMINATE, srcs, "a1", "a2", 1));
  DO(check_one_result(OVERLAP_NO, srcs, "k", "j", 1));
}

// In a, A is a Wrap[A, I[U8]]. For each such binding, b needs one more with a
// deeper second type argument, which holds no type parameter. The limit on
// recursive bindings ends that series before it reaches the work budget. The
// last method, U8 against String, gives the NO: `aa` comes before b, and `z`
// after it.
TEST_F(OverlapTest, RecursiveBindingsThatGrowWhereNoTypeParameterIs)
{
  std::vector<std::string> srcs;

  for(const char* last : {"aa", "z"})
  {
    std::string m(last);
    srcs.push_back(
      "class Box[T]\n"
      "interface I[X]\n"
      "class Wrap[T, X]\n"
      "  fun c(x: Box[Wrap[T, I[X]]]) => None\n"
      "interface Z[T]\n"
      "  fun c(x: Box[T])\n"
      "class K[A]\n"
      "  fun a(x: Box[A]) => None\n"
      "  fun b(): A ? => error\n"
      "  fun " + m + "(): U8 => 0\n"
      "interface J[A]\n"
      "  fun a(x: Box[Wrap[A, I[U8]]])\n"
      "  fun b(): Z[A] ?\n"
      "  fun " + m + "(): String\n"
      "interface Test\n"
      "  fun t[A](k: K[A], j: J[A])\n");
  }

  DO(check_one_result(OVERLAP_NO, srcs, "k", "j", 1));
}

// The nine unions that `(U8 | Pair[x, y])` gives, where x and y are A, or
// `type S is (U8 | Pair[S, S])` unfolded once or twice with A in place of S. S
// solves each of `A = (U8 | Pair[x, y])`. The engine keeps eight recursive
// bindings of A. With nine, a MAYBE could miss a NO, so the answer is
// INDETERMINATE. The last method can still rule out the pair.
TEST_F(OverlapTest, RecursiveBindingLeftOut)
{
  std::vector<std::string> args = {"A", "(U8 | Pair[A, A])",
    "(U8 | Pair[A, (U8 | Pair[A, A])])"};

  for(size_t count = 8; count <= 9; count++)
  {
    for(bool ruled_out : {false, true})
    {
      SCOPED_TRACE(count);
      std::string k = "class K[A]\n";
      std::string j = "interface J[A]\n";

      for(size_t i = 0; i < count; i++)
      {
        std::string fun = std::string("  fun ") + (char)('a' + i);
        k += fun + "(x: Wrap[A]) => None\n";
        j += fun + "(x: Wrap[(U8 | Pair[" + args[i / 3] + ", " +
          args[i % 3] + "])])\n";
      }

      if(ruled_out)
      {
        k += "  fun z(): A ? => error\n";
        j += "  fun z(): String ?\n";
      }

      overlap_t open = (count > 8) ? OVERLAP_INDETERMINATE : OVERLAP_MAYBE;
      DO(check_one_result(ruled_out ? OVERLAP_NO : open, {
        "class Wrap[T]\nclass Pair[X, Y]\n" + k + j +
        "interface Test\n  fun z[A](k: K[A], j: J[A])\n"}, "k", "j", 1));
    }
  }
}

// The first eight equations give A as many bindings as the engine keeps (see
// RecursiveBindingLeftOut). The ninth union has a String in place of the U8.
// The engine leaves out that binding, but relates it with the ones that it
// keeps, which gives the NO.
TEST_F(OverlapTest, RecursiveBindingLeftOutIsStillRelated)
{
  std::vector<std::string> args = {"A", "(U8 | Pair[A, A])",
    "(U8 | Pair[A, (U8 | Pair[A, A])])"};
  std::string k = "class K[A]\n";
  std::string j = "interface J[A]\n";

  for(size_t i = 0; i < 9; i++)
  {
    std::string fun = std::string("  fun ") + (char)('a' + i);
    k += fun + "(x: Wrap[A]) => None\n";
    j += fun + "(x: Wrap[(" + ((i == 8) ? "String" : "U8") + " | Pair[" +
      args[i / 3] + ", " + args[i % 3] + "])])\n";
  }

  DO(check_one_result(OVERLAP_NO, {
    "class Wrap[T]\nclass Pair[X, Y]\n" + k + j +
    "interface Test\n  fun z[A](k: K[A], j: J[A])\n"}, "k", "j", 1));
}

// With its recursive bindings, the first program needs more nested calls than
// the depth limit allows, and the second more work than the budget allows. So
// the first run stops before it compares y and z. The second run leaves those
// bindings out, but keeps y's binding of B, which isn't recursive. That B is a
// U8, so z gives the NO. A work limit applies to each run by itself.
TEST_F(OverlapTest, StoppedRecursiveQueryRunsWithoutRecursiveBindings)
{
  auto nest = [](const char* before, const char* after, int depth) {
    std::string term = "A";

    for(int i = 0; i < depth; i++)
      term = before + term + after;

    return term;
  };

  auto program = [](const std::vector<std::string>& terms) {
    std::string k = "class K[A, B]\n";
    std::string j = "interface J[A, B]\n";

    for(size_t i = 0; i < terms.size(); i++)
    {
      std::string fun = std::string("  fun ") + (char)('a' + i);
      k += fun + "(x: Wrap[A]) => None\n";
      j += fun + "(x: Wrap[" + terms[i] + "])\n";
    }

    return "class Wrap[T]\n" + k +
      "  fun y(x: Wrap[B]) => None\n"
      "  fun z(): B ? => error\n" + j +
      "  fun y(x: Wrap[U8])\n"
      "  fun z(): String ?\n"
      "interface Test\n"
      "  fun z[A, B](k: K[A, B], j: J[A, B])\n";
  };

  std::vector<std::string> series;

  for(int depth = 8; depth > 0; depth--)
    series.push_back(nest("(U8 | Wrap[", "])", depth));

  std::pair<std::string, size_t> cases[] = {
    {program({nest("Wrap[", "]", 19), nest("Wrap[", "]", 20)}), 0},
    {program(series), 250000}};

  for(auto& c : cases)
  {
    const std::string& src = c.first;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
    OverlapRun r = run_overlap(type_of("k"), type_of("j"), &opt);
    ASSERT_EQ(OVERLAP_NO, r.result);
    ASSERT_TRUE(r.hit) << r.describe();
    ASSERT_GE(r.total(), c.second) << r.describe();

    if(c.second > 0)
    {
      // Enough operations for the second run, but not for the first.
      overlap_set_work_limit(100000);
      r = run_overlap(type_of("k"), type_of("j"), &opt);
      overlap_set_work_limit(0);
      ASSERT_EQ(OVERLAP_NO, r.result) << r.describe();
      ASSERT_TRUE(r.hit) << r.describe();
    }

    // Too few operations for a NO in either run.
    overlap_set_work_limit(300);
    r = run_overlap(type_of("k"), type_of("j"), &opt);
    overlap_set_work_limit(0);
    ASSERT_EQ(OVERLAP_INDETERMINATE, r.result);
    ASSERT_TRUE(r.hit) << r.describe();
  }
}

// In the first run, C is a recursive union that holds A, so the union of t
// holds A too, through C. A has eight bindings by then, so t's is left out,
// and v, which A's other bindings allow, gives no proof. No work limit stops
// the run. The second run leaves out C's binding. So t's binding isn't
// recursive, and v reads it: A can't be a U8 or a String, because it must hold
// a Box.
TEST_F(OverlapTest, SecondRunReadsABindingThatTheFirstLeftOut)
{
  std::string tps = "A, C";
  std::string k = "  fun a(x: Wrap[C]) => None\n";
  std::string j = "  fun a(x: Wrap[(U8 | Pair[C, A])])\n";

  for(char name = '1'; name < '9'; name++)
  {
    std::string tp = std::string("P") + name;
    std::string fun = std::string("  fun b") + name;
    tps += ", " + tp;
    k += fun + "(x: Wrap[A]) => None\n";
    j += fun + "(x: Wrap[(U8 | " + tp + ")])\n";
  }

  DO(check_one_result(OVERLAP_NO, {
    "class Wrap[T]\nclass Box[T]\nclass Pair[X, Y]\n"
    "class K[" + tps + "]\n" + k +
    "  fun t(x: Wrap[A]) => None\n"
    "  fun v(): A ? => error\n"
    "interface J[" + tps + "]\n" + j +
    "  fun t(x: Wrap[(U8 | Box[C])])\n"
    "  fun v(): (U8 | String) ?\n"
    "interface Test\n"
    "  fun z[" + tps + "](k: K[" + tps + "],\n"
    "    j: J[" + tps + "])\n"}, "k", "j", 1));
}

// A generic definition `def` with four methods, which return `other` with four
// larger type arguments. Comparing two pairs of these that refer to each other
// needs more work than the budget allows.
static std::string growing(const std::string& def, const std::string& other,
  const char* body)
{
  std::string r = def;

  for(char c = '0'; c < '4'; c++)
    r += std::string("  fun e") + c + "(): " + other + "[W" + c + "[T]] ?" +
      body + "\n";

  return r;
}

static std::string growing_defs()
{
  return "class Wrap[T]\n"
    "class W0[T]\nclass W1[T]\nclass W2[T]\nclass W3[T]\n" +
    growing("class C0[T]\n", "C1", " => error") +
    growing("class C1[T]\n", "C0", " => error") +
    growing("interface I0[T]\n", "I1", "") +
    growing("interface I1[T]\n", "I0", "");
}

// One method binds A to `C0[B]`, and another links A and B. If the binding
// comes first, the link makes it recursive, and c then needs more work than
// the budget allows. If the link comes first, the binding is recursive when it
// is made. The second run leaves out the one that comes second, so it reaches
// z, which gives the NO.
TEST_F(OverlapTest, SecondRunLeavesOutARecursiveLink)
{
  auto program = [&](const std::string& bind, const std::string& link) {
    return growing_defs() +
      "class K[A, B]\n"
      "  fun " + bind + "(x: Wrap[A]) => None\n"
      "  fun " + link + "(x: Wrap[A]) => None\n"
      "  fun c(): B ? => error\n"
      "  fun z(): U8 ? => error\n"
      "interface J[A, B]\n"
      "  fun " + bind + "(x: Wrap[C0[B]])\n"
      "  fun " + link + "(x: Wrap[B])\n"
      "  fun c(): I0[U8] ?\n"
      "  fun z(): String ?\n"
      "interface Test\n"
      "  fun z[A, B](k: K[A, B], j: J[A, B])\n";
  };

  for(const std::string& src : {program("a", "b"), program("b", "a")})
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
    OverlapRun r = run_overlap(type_of("k"), type_of("j"), &opt);
    ASSERT_EQ(OVERLAP_NO, r.result) << r.describe();
    ASSERT_TRUE(r.hit) << r.describe();
  }
}

// K2's equations with A2, the first member of c's union, leave a recursive
// binding out of the second run. That gives MAYBE, which ends the union, so
// the run reaches z, which gives the NO. Comparing K2 with I0, the other
// member, would use up the budget first.
TEST_F(OverlapTest, SecondRunEndsAUnionAtALeftOutBinding)
{
  std::string deep = "A";

  for(int i = 0; i < 19; i++)
    deep = "Wrap[" + deep + "]";

  std::string src = growing_defs() +
    "interface A2[A]\n"
    "  fun a(x: Wrap[" + deep + "])\n"
    "  fun b(x: Wrap[Wrap[" + deep + "]])\n" +
    growing("class K2[T]\n"
      "  fun a(x: Wrap[T]) => None\n"
      "  fun b(x: Wrap[T]) => None\n", "C1", " => error") +
    "class K[A]\n"
    "  fun c(): K2[A] ? => error\n"
    "  fun z(): U8 ? => error\n"
    "interface J[A]\n"
    "  fun c(): (A2[A] | I0[U8]) ?\n"
    "  fun z(): String ?\n"
    "interface Test\n"
    "  fun z[A](k: K[A], j: J[A])\n";

  DO(test_compile(src.c_str(), "expr"));
  OverlapRun r = run_overlap(type_of("k"), type_of("j"), &opt);
  ASSERT_EQ(OVERLAP_NO, r.result) << r.describe();
  ASSERT_TRUE(r.hit) << r.describe();
}

// a links A and B, so the result for D0 and E0, at the end of their chain,
// rests on two linked type parameters. Inside the union of c, the first run
// compares that chain again, at the end of the chain of C0 and CI0. The two
// together pass the depth limit. The second run uses the result again, and z
// gives the NO.
TEST_F(OverlapTest, SecondRunReusesAResultInsideAnAlternative)
{
  auto chain = [](const std::string& def, const std::string& iface,
    const std::string& last_def, const std::string& last_iface) {
    std::string r;

    for(int i = 0; i < 70; i++)
    {
      std::string n = std::to_string(i);
      std::string next = std::to_string(i + 1);
      r += "class " + def + n + "[A, B]\n";
      r += (i == 69) ? last_def :
        "  fun m(): " + def + next + "[A, B] ? => error\n";
      r += "interface " + iface + n + "[A, B]\n";
      r += (i == 69) ? last_iface :
        "  fun m(): " + iface + next + "[A, B] ?\n";
    }

    return r;
  };

  std::string src = "class Wrap[T]\n" +
    chain("D", "E", "  fun l(x: Wrap[A]) => None\n",
      "  fun l(x: Wrap[B])\n") +
    chain("C", "CI", "  fun m(): D0[A, B] ? => error\n",
      "  fun m(): E0[A, B] ?\n") +
    "class K[A, B]\n"
    "  fun a(x: Wrap[A]) => None\n"
    "  fun b(): D0[A, B] ? => error\n"
    "  fun c(): C0[A, B] ? => error\n"
    "  fun z(): U8 ? => error\n"
    "interface J[A, B]\n"
    "  fun a(x: Wrap[B])\n"
    "  fun b(): E0[A, B] ?\n"
    "  fun c(): (CI0[A, B] | U64) ?\n"
    "  fun z(): String ?\n"
    "interface Test\n"
    "  fun z[A, B](k: K[A, B], j: J[A, B])\n";

  DO(test_compile(src.c_str(), "expr"));
  OverlapRun r = run_overlap(type_of("k"), type_of("j"), &opt);
  ASSERT_EQ(OVERLAP_NO, r.result) << r.describe();
  ASSERT_TRUE(r.hit) << r.describe();
}

// Each level of the nested unions compares two linked type parameters inside
// its first alternative, which adds a binding to their class. The first run
// compares the types below that level again for the second alternative, so its
// work doubles with each level. The second run remembers their NO.
TEST_F(OverlapTest, SecondRunReusesResultsInNestedAlternatives)
{
  std::string as;
  std::string cs;
  std::string ka = "U8";
  std::string jc = "String";
  std::string kp;
  std::string jr;
  std::string end;

  for(int i = 12; i > 0; i--)
  {
    std::string n = std::to_string(i);
    std::string sep = as.empty() ? "" : ", ";
    as = "A" + n + sep + as;
    cs = "C" + n + sep + cs;
    ka = "Q[A" + n + ", " + ka + "]";
    jc = "Q[C" + n + ", " + jc + "]";
  }

  for(int i = 1; i <= 12; i++)
  {
    kp += "P[A" + std::to_string(i) + ", ";
    jr += "R[";
    end += "]";
  }

  std::string src =
    "class Wrap[T]\nclass P[X, Y]\nclass Q[X, Y]\n"
    "type R[T] is (P[U8, T] | P[String, T])\n"
    "class K[" + as + "]\n"
    "  fun a(x: Wrap[(" + as + ")]) => None\n"
    "  fun z(): Wrap[" + kp + "Wrap[" + ka + "]" + end + "] ? => error\n"
    "interface J[" + cs + "]\n"
    "  fun a(x: Wrap[(" + cs + ")])\n"
    "  fun z(): Wrap[" + jr + "Wrap[" + jc + "]" + end + "] ?\n"
    "interface Test\n"
    "  fun z[" + as + ", " + cs + "](k: K[" + as + "], j: J[" + cs + "])\n";

  DO(test_compile(src.c_str(), "expr"));
  OverlapRun r = run_overlap(type_of("k"), type_of("j"), &opt);
  ASSERT_EQ(OVERLAP_NO, r.result) << r.describe();
  ASSERT_TRUE(r.hit) << r.describe();
}

// K2 is a Z2, so c gives no proof. In the first run, the equations of A2, the
// other member of c's union, reach the depth limit. The second run finds no
// proof either, so the call gives the first run's INDETERMINATE.
TEST_F(OverlapTest, SecondRunWithoutAProofStaysIndeterminate)
{
  std::string deep = "A";

  for(int i = 0; i < 19; i++)
    deep = "Wrap[" + deep + "]";

  std::string src =
    "class Wrap[T]\n"
    "interface A2[A]\n"
    "  fun a(x: Wrap[" + deep + "])\n"
    "  fun b(x: Wrap[Wrap[" + deep + "]])\n"
    "trait Z2\n"
    "class K2[A] is Z2\n"
    "  fun a(x: Wrap[A]) => None\n"
    "  fun b(x: Wrap[A]) => None\n"
    "class K[A]\n"
    "  fun c(): K2[A] ? => error\n"
    "interface J[A]\n"
    "  fun c(): (A2[A] | Z2) ?\n"
    "interface Test\n"
    "  fun z[A](k: K[A], j: J[A])\n";

  TEST_COMPILE(src.c_str());
  OverlapRun r = run_overlap(type_of("k"), type_of("j"), &opt);
  ASSERT_EQ(OVERLAP_INDETERMINATE, r.result);
  ASSERT_TRUE(r.hit) << r.describe();
}

// K[A] can't be a J[A], because of z, so its box doesn't matter to the match.
// The first run for the two stops at the depth limit, and the program must
// still compile.
TEST_F(OverlapTest, StoppedRecursiveQueryKeepsAValidMatch)
{
  std::string deep = "A";

  for(int i = 0; i < 19; i++)
    deep = "Wrap[" + deep + "]";

  std::string a = "  fun a(x: Wrap[" + deep + "])";
  std::string b = "  fun b(x: Wrap[Wrap[" + deep + "]])";
  std::string src =
    "class Wrap[T]\n"
    "class K[A]\n"
    "  fun a(x: Wrap[A]) => None\n"
    "  fun b(x: Wrap[A]) => None\n"
    "  fun z(): U8 ? => error\n"
    "interface J[A]\n" + a + "\n" + b + "\n"
    "  fun z(): String ?\n"
    "class D[A] is J[A]\n" + a + " => None\n" + b + " => None\n"
    "  fun z(): String ? => error\n"
    "primitive Matches\n"
    "  fun f[A](x: (K[A] box | D[A] ref)) =>\n"
    "    match x\n"
    "    | let y: J[A] ref => None\n"
    "    end\n"
    "interface Test\n"
    "  fun z[A](k: K[A], j: J[A])\n";

  TEST_COMPILE(src.c_str());
  OverlapRun r = run_overlap(type_of("k"), type_of("j"), &opt);
  ASSERT_TRUE(r.hit) << r.describe();
}

// Each equation makes A a union that holds A and one more type than the one
// before it. The engine keeps them all, and v, which has no U64, gives NO in
// both orders of the names.
TEST_F(OverlapTest, WideRecursiveUnionsAreAllKept)
{
  std::vector<std::string> srcs;

  for(const char* names : {"abcd", "dcba"})
  {
    std::string k = "class K[A]\n";
    std::string j = "interface J[A]\n";
    std::string term = "A";
    size_t i = 0;

    for(const char* member : {"U8", "U16", "U32", "U64"})
    {
      term += std::string(" | ") + member;
      std::string fun = std::string("  fun ") + names[i++];
      k += fun + "(x: Wrap[A]) => None\n";
      j += fun + "(x: Wrap[(" + term + ")])\n";
    }

    srcs.push_back("class Wrap[T]\n" + k + "  fun v(): A ? => error\n" + j +
      "  fun v(): (U8 | U16 | U32) ?\n"
      "interface Test\n  fun z[A](k: K[A], j: J[A])\n");
  }

  DO(check_one_result(OVERLAP_NO, srcs, "k", "j", 1));
}

// Each binding of A holds A, and a deeper member than the one before it. The
// first run keeps them all. v's union has no member for the last one, wherever
// its method comes in the order. The second run keeps none of them, so it
// gives no NO.
TEST_F(OverlapTest, RecursiveBindingsWithDeeperClosedMembersAreAllKept)
{
  auto program = [](const char* last) {
    return std::string(
      "class Wrap[T]\n"
      "class Box[T]\n"
      "class K[A, P]\n"
      "  fun a(x: Wrap[A]) => None\n"
      "  fun c(x: Wrap[A]) => None\n"
      "  fun d(x: Wrap[A]) => None\n"
      "  fun ") + last + "(x: Wrap[A]) => None\n"
      "  fun v(): A ? => error\n"
      "interface J[A, P]\n"
      "  fun a(x: Wrap[(Box[A] | P)])\n"
      "  fun c(x: Wrap[(Box[A] | P | Wrap[None])])\n"
      "  fun d(x: Wrap[(Box[A] | P | Wrap[Wrap[None]])])\n"
      "  fun " + last + "(x: Wrap[(Box[A] | P | Wrap[Wrap[Wrap[U64]]])])\n"
      "  fun v(): (Box[A] | Wrap[None] | Wrap[Wrap[None]]) ?\n"
      "interface Test\n"
      "  fun z[A, P](k: K[A, P], j: J[A, P])\n";
  };

  DO(check_one_result(OVERLAP_NO, {program("e"), program("aa")}, "k", "j",
    1));
}

// Each equation makes A a deeper type that holds A, but of another interface
// than the ones before it. The engine keeps them all.
TEST_F(OverlapTest, RecursiveBindingsOfOtherTypesAreAllKept)
{
  std::string types = "class Wrap[T]\n";
  std::string k = "class K[A]\n";
  std::string j = "interface J[A]\n";
  std::string term = "A";

  for(char name = 'a'; name < 'f'; name++)
  {
    std::string type = std::string("I") + name;
    types += "interface " + type + "[T]\n";
    std::string fun = std::string("  fun ") + name;
    k += fun + "(x: Wrap[A]) => None\n";
    j += fun + "(x: Wrap[" + type + "[" + term + "]])\n";
    term = "Wrap[" + term + "]";
  }

  DO(check_one_result(OVERLAP_MAYBE, {types + k + j +
    "interface Test\n  fun z[A](k: K[A], j: J[A])\n"}, "k", "j", 1));
}

// A gets ten bindings, more than the limit on recursive ones, and occurs in
// none of them. So the engine keeps them all, and the answer is MAYBE.
TEST_F(OverlapTest, BindingsWithoutACycleAreAllKept)
{
  std::string tps = "A";
  std::string k;
  std::string j;

  for(char name = '0'; name <= '9'; name++)
  {
    std::string tp = std::string("P") + name;
    tps += ", " + tp;
    std::string fun = std::string("  fun b") + name;
    k += fun + "(x: Wrap[A]) => None\n";
    j += fun + "(x: Wrap[(U8 | Wrap[" + tp + "])])\n";
  }

  DO(check_one_result(OVERLAP_MAYBE, {"class Wrap[T]\n"
    "class K[" + tps + "]\n" + k + "interface J[" + tps + "]\n" + j +
    "interface Test\n"
    "  fun z[" + tps + "](k: K[" + tps + "],\n"
    "    j: J[" + tps + "])\n"}, "k", "j", 1));
}

// A type parameter of a method in progress stands for any type, so unify_var
// adds no binding that names it. Here m makes A equal to a type that names X.
// In two of the types, A occurs too, before or after X. v, which needs A to be
// a U8, has no binding to read.
TEST_F(OverlapTest, NoBindingNamesAMethodTypeParameter)
{
  for(const char* term : {"Wrap[X]", "Pair[A, X]", "Pair[X, A]"})
  {
    SCOPED_TRACE(term);
    DO(check_one_result(OVERLAP_MAYBE, {std::string(
      "class Wrap[T]\n"
      "class Pair[X, Y]\n"
      "class K[A]\n"
      "  fun m[X](x: Wrap[A]) => None\n"
      "  fun v(): A ? => error\n"
      "interface J[A]\n"
      "  fun m[X](x: Wrap[") + term + "])\n"
      "  fun v(): U8 ?\n"
      "interface Test\n"
      "  fun z[A](k: K[A], j: J[A])\n"}, "k", "j", 1));
  }
}

// The match is inside J's method m, so the types it compares name m's own type
// parameter X. b binds J's B to `Wrap[X]`, and m links B with A, which gives A
// that binding. v compares A with a type that isn't a Wrap, and rules out the
// pattern.
TEST_F(OverlapTest, LinkCopiesABindingThatNamesAMethodTypeParameter)
{
  auto program = [](const char* k, const char* j) {
    return std::string(
      "class Wrap[T]\n"
      "class K[C, R, S]\n"
      "  fun b(x: Wrap[Wrap[C]]) => None\n"
      "  fun m[Y](x: Wrap[R]) => None\n") + k +
      "interface J[A, B]\n"
      "  fun b(x: Wrap[B])\n"
      "  fun m[X](x: Wrap[B]) =>\n"
      "    try\n"
      "      match Mk.mk[X, A, B]()?\n"
      "      | let j: J[A, B] ref => None\n"
      "      end\n"
      "    end\n" + j +
      "primitive Mk\n"
      "  fun mk[X, A, B](): K[X, A, B] ref ? => error\n";
  };

  std::string open = program("", "");
  TEST_COMPILE(open.c_str());

  std::string ruled_out = program("  fun v(): R ? => error\n",
    "  fun v(): U16 ?\n");
  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(ruled_out.c_str(), "expr", errs));
}

// An interface can be a subtype of itself with other type arguments, so a pair
// of one interface expands its methods, and the guard has to end a chain of
// such pairs.
TEST_F(OverlapTest, OneInterfaceWithTwoTypeArgumentsReachesTheGuard)
{
  DO(check_one_result(OVERLAP_INDETERMINATE, {
    "class Wrap[T]\n"
    "interface Iter[T]\n"
    "  fun enum(): Iter[(U8, T)] ?\n"
    "interface Test\n"
    "  fun z[A, B](a: Wrap[Iter[(A, U8)]], b: Wrap[Iter[(B, String)]])\n"},
    "a", "b", 1));
}

// A is `Wrap[B]`, B is `Box[A]`, and J's v needs A to be a U8 or a String. L
// has no v. The order of the declarations, methods and members changes neither
// the result nor the work.
TEST_F(OverlapTest, RecursiveBindingsInEveryOrder)
{
  const char* src =
    "class Wrap[T]\n"
    "class Box[T]\n"
    "class K[A, B]\n"
    "  fun m(x: Wrap[A]) => None\n"
    "  fun n(x: Wrap[B]) => None\n"
    "  fun v(): A ? => error\n"
    "interface J[A, B]\n"
    "  fun m(x: Wrap[Wrap[B]])\n"
    "  fun n(x: Wrap[Box[A]])\n"
    "  fun v(): <<|U8;String>> ?\n"
    "interface L[A, B]\n"
    "  fun m(x: Wrap[Wrap[B]])\n"
    "  fun n(x: Wrap[Box[A]])\n"
    "interface Test\n"
    "  fun z[A, B](k: K[A, B], j: J[A, B], l: L[A, B])\n";

  std::vector<OverlapRun> first;
  DO(check_every_order(src, {{"k", "j"}, {"k", "l"}}, 6, {}, &first));
  ASSERT_EQ(2u, first.size());
  ASSERT_TRUE((first[0].result == OVERLAP_NO) && !first[0].hit);
  ASSERT_TRUE((first[1].result == OVERLAP_MAYBE) && !first[1].hit);
}

// One equation is enough to reach the guard: v then compares `Box[A]` with
// `Iter[A]`, and enum gives larger types at each step. Without v, as in J2,
// nothing stops the check.
TEST_F(OverlapTest, RecursiveBindingCanReachTheGuard)
{
  std::vector<std::string> srcs = {
    "class Wrap[T]\n"
    "class Box[T]\n"
    "  fun enum(): Box[(U8, T)] ? => error\n"
    "interface Iter[T]\n"
    "  fun enum(): Iter[(U8, T)] ?\n"
    "class K[A]\n"
    "  fun p(x: Wrap[A]) => None\n"
    "  fun v(): A ? => error\n"
    "interface J[A]\n"
    "  fun p(x: Wrap[Box[A]])\n"
    "  fun v(): Iter[A] ?\n"
    "interface J2[A]\n"
    "  fun p(x: Wrap[Box[A]])\n"
    "interface Test\n"
    "  fun z[A](k: K[A], j: J[A], j2: J2[A])\n"};

  DO(check_one_result(OVERLAP_INDETERMINATE, srcs, "k", "j", 1));
  DO(check_one_result(OVERLAP_MAYBE, srcs, "k", "j2", 1));
}

// A class can be an interface only if its method has a default argument of the
// same kind wherever the interface's method has one.
TEST_F(OverlapTest, DefaultArgumentsOfAnotherKind)
{
  struct { const char* own; const char* needed; overlap_t expect; }
    cases[] = {
      {"", " = __loc", OVERLAP_NO}, {"", " = L.loc()", OVERLAP_NO},
      {" = L.loc()", " = __loc", OVERLAP_NO},
      {" = __loc", " = L.loc()", OVERLAP_NO},
      {" = L.loc()", "", OVERLAP_MAYBE}, {" = __loc", "", OVERLAP_MAYBE},
      {" = L.loc()", " = L.loc()", OVERLAP_MAYBE}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string("own") + c.own + ", needed" + c.needed);
    TearDown();
    SetUp();
    add_source_loc_to_builtin();
    std::string src =
      "primitive L\n"
      "  fun loc(l: SourceLoc = __loc): SourceLoc => l\n"
      "class C[T]\n"
      "  fun f(l: SourceLoc" + std::string(c.own) + "): T ? => error\n"
      "interface I\n"
      "  fun f(l: SourceLoc" + std::string(c.needed) + "): String ?\n"
      "interface Test\n"
      "  fun z[A](a: C[A], b: I)\n";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(c.expect, run_overlap(type_of("a"), type_of("b"), &opt).result);
  }
}

// The engine compares only the kinds of default arguments, not their
// expressions, which a later pass can change. Two methods whose default
// arguments differ only in the expression, and one method before and after the
// expression pass, give the same counts.
TEST_F(OverlapTest, DefaultArgumentsNotCounted)
{
  const char* defaults[] = {"0",
    "U8(1).add(U8(2)).add(U8(3)).add(U8(4)).add(U8(5))"};
  OverlapRun runs[2];

  for(size_t i = 0; i < 2; i++)
  {
    std::string src =
      "class C[T]\n"
      "  fun f(x: U8 = " + std::string(defaults[i]) + "): T ? => error\n"
      "interface I\n"
      "  fun f(x: U8 = 0): String ?\n"
      "interface Test\n"
      "  fun z[A](a: C[A], b: I)\n";
    TEST_COMPILE(src.c_str());
    runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
  }

  ASSERT_EQ(OVERLAP_MAYBE, runs[0].result);
  ASSERT_TRUE(runs[0] == runs[1]) << runs[0].describe() << ", "
    << runs[1].describe();

  const char* lambda =
    "class C[T]\n"
    "  fun f(x: {(U8): U8} val = {(y: U8): U8 => (y + 1) * 2}): T ? =>\n"
    "    error\n"
    "interface I\n"
    "  fun f(x: {(U8): U8} val = {(y: U8): U8 => y}): String ?\n"
    "interface Test\n"
    "  fun z[A](a: C[A], b: I)\n";
  const char* passes[] = {"traits", "expr"};

  for(size_t i = 0; i < 2; i++)
  {
    DO(test_compile(lambda, passes[i]));
    runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
  }

  ASSERT_EQ(OVERLAP_MAYBE, runs[0].result);
  ASSERT_TRUE(runs[0] == runs[1]) << runs[0].describe() << " after traits, "
    << runs[1].describe() << " after expr";
}

// A nominal type records the package name that the source wrote before its
// name. The engine treats two spellings of one type as one type, so the
// spelling changes neither the order nor the work.
TEST_F(OverlapTest, SpelledPackageNameIgnored)
{
  std::string pkg = package_use(OVERLAP_FIXTURE("pkga0"));
  OverlapRun runs[2];
  const char* seconds[] = {"pa", "pz"};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src =
      "use pa = " + pkg + "\n"
      "use pz = " + pkg + "\n"
      "class Box[T]\n"
      "class Pair[X, Y]\n"
      "interface Test\n"
      "  fun z[A](a: Pair[A, A], b: Pair[Box[pa.Same], Box[" +
      std::string(seconds[i]) + ".Same]],\n"
      "    c: pa.Same, d: pz.Same)\n";
    TEST_COMPILE(src.c_str());
    ASSERT_EQ(0, overlap_cmp_type(type_of("c"), type_of("d"), &opt));
    runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
    ASSERT_TRUE(runs[i] == run_overlap(type_of("b"), type_of("a"), &opt));
  }

  ASSERT_EQ(OVERLAP_MAYBE, runs[0].result);
  ASSERT_TRUE(runs[0] == runs[1]) << runs[0].describe() << ", "
    << runs[1].describe();
}

// The unfold of an alias to a private type marks the type with the alias.
// The engine treats the marked and the unmarked type as one type.
TEST_F(OverlapTest, PrivateTypeMarkIgnored)
{
  const char* src =
    "type Al is _P\n"
    "class _P\n"
    "interface Test\n"
    "  fun z(a: Al, b: _P)\n";

  TEST_COMPILE(src);
  ast_t* unfolded = typealias_unfold(type_of("a"));
  size_t marked = ast_childcount(unfolded);
  int ab = overlap_cmp_type(unfolded, type_of("b"), &opt);
  int ba = overlap_cmp_type(type_of("b"), unfolded, &opt);
  ast_free_unattached(unfolded);
  ASSERT_GT(marked, ast_childcount(type_of("b")));
  ASSERT_EQ(0, ab);
  ASSERT_EQ(0, ba);
}

// n type parameters, each constrained to a class of its own, linked into one
// class by the pairs Box[Ai] and Box[Aj] of two tuples, and then a union of
// m of them against A1. A value of A1 is an instance of every constraint,
// which no value is.
static std::string linked_union_source(int n, int m, bool alternatives)
{
  std::string src = "class Box[X]\n";
  std::string tps;
  std::string a;
  std::string b;

  for(int i = 0; i < n; i++)
  {
    src += "class C" + std::to_string(i) + "\n";
    tps += std::string((i > 0) ? ", " : "") + "A" + std::to_string(i) +
      ": C" + std::to_string(i);
  }

  for(int step = 1; step < n; step *= 2)
  {
    for(int i = 0; (i + step) < n; i += 2 * step)
    {
      a += "Box[A" + std::to_string(i) + "], ";
      b += "Box[A" + std::to_string(i + step) + "], ";
    }
  }

  std::string u = alternatives ? "<<|" : "(";

  for(int j = 0; j < m; j++)
  {
    std::string sep = alternatives ? ";" : " | ";
    u += std::string((j > 0) ? sep : "") + "A" + std::to_string(2 * j);
  }

  u += alternatives ? ">>" : ")";
  return src + "interface Test\n  fun z[" + tps + "](a: (" + a + u +
    "), b: (" + b + "A1))\n";
}

// n type parameters A0 to An-1, linked into one class as in
// linked_union_source, with k bindings Box[Xj] of the class, and a pair of
// two types that reach the union or intersection u of m of the type
// parameters. The pair of `shape` reaches one site that splits u:
//
// - "union_left": K[u] <: J[A1] needs u <: A1, a conjunction over u's
//   members.
// - "union_right": K[U16] <: J[u] needs U16 <: u, a disjunction.
// - "isect_right": K[Box[U16]] <: J[V], where u constrains V, needs
//   Box[U16] <: u, a conjunction.
// - "row": one value of V, constrained by (Tt & u), where u is a union, and
//   of U8 needs the row of u in the set of the value's types (see
//   shared_value), a disjunction.
//
// With `alternatives`, u is written as `<<|...>>` or `<<&...>>` (see
// check_every_order).
static std::string split_site_source(const std::string& shape, int n, int m,
  int k, bool alternatives = false)
{
  std::string src = "class Box[X]\nclass K[T]\n  fun f(): T ? => error\n"
    "interface J[T]\n  fun f(): T ?\ninterface Tt\n";
  std::string tps;
  std::string a;
  std::string b;

  for(int i = 0; i < n; i++)
    tps += std::string((i > 0) ? ", " : "") + "A" + std::to_string(i);

  for(int j = 0; j < k; j++)
    tps += ", X" + std::to_string(j);

  for(int step = 1; step < n; step *= 2)
  {
    for(int i = 0; (i + step) < n; i += 2 * step)
    {
      a += "Box[A" + std::to_string(i) + "], ";
      b += "Box[A" + std::to_string(i + step) + "], ";
    }
  }

  for(int j = 0; j < k; j++)
  {
    a += "Box[A0], ";
    b += "Box[Box[X" + std::to_string(j) + "]], ";
  }

  bool isect = shape == "isect_right";
  std::string sep = alternatives ? ";" : (isect ? " & " : " | ");
  std::string u = alternatives ? (isect ? "<<&" : "<<|") : "(";

  for(int j = 0; j < m; j++)
    u += std::string((j > 0) ? sep : "") + "A" + std::to_string(2 * j);

  u += alternatives ? ">>" : ")";

  if(shape == "union_left")
  {
    a += "K[" + u + "]";
    b += "J[A1]";
  } else if(shape == "union_right") {
    a += "K[U16]";
    b += "J[" + u + "]";
  } else if(shape == "isect_right") {
    tps += ", V: " + u;
    a += "K[Box[U16]]";
    b += "J[V]";
  } else {
    tps += ", V: (Tt & " + u + ")";
    a += "V";
    b += "U8";
  }

  return src + "interface Test\n  fun z[" + tps + "](a: (" + a + "), b: (" +
    b + "))\n";
}

// A split of a union or an intersection relates one member for each class
// whose type parameters are members. So a union of m type parameters of one
// class adds to the work only its size and a step for each member, and a
// union of 100 of 1000 linked type parameters gives NO. A program with 8
// type parameters and a union of 4 of them gives one result and one set of
// counts in 24 variants of the order of the union's members and of the
// declarations, and so do the "isect_right" and "row" programs of
// split_site_source with 8 type parameters and 4 of them in u.
// At each other site that splits a union or an intersection, a split of 60
// type parameters of one class with four bindings counts fewer than four more
// steps for each further member than a split of 2: a step for each member
// each time a pass builds the split. Relating each member would read the
// class's terms for each of them.
TEST_F(OverlapTest, SplitKeepsOneMemberPerClass)
{
  std::string src = linked_union_source(1000, 100, false);
  TEST_COMPILE(src.c_str());
  OverlapRun r = run_overlap(type_of("a"), type_of("b"), &opt);
  ASSERT_EQ(OVERLAP_NO, r.result) << r.describe();
  ASSERT_FALSE(r.hit);
  ASSERT_TRUE(r == run_overlap(type_of("b"), type_of("a"), &opt));

  src = linked_union_source(1000, 2, false);
  TEST_COMPILE(src.c_str());
  OverlapRun two = run_overlap(type_of("a"), type_of("b"), &opt);
  ASSERT_EQ(OVERLAP_NO, two.result) << two.describe();
  ASSERT_LT(r.total(), two.total() + (50 * 100)) << r.describe()
    << ", two " << two.describe();
  ASSERT_GE(r.steps, two.steps + 98) << r.describe() << ", two "
    << two.describe();

  DO(check_every_order(linked_union_source(8, 4, true), {{"a", "b"}}, 24));

  for(const char* shape : {"isect_right", "row"})
  {
    DO(check_every_order(split_site_source(shape, 8, 4, 2, true),
      {{"a", "b"}}, 24));
  }

  struct
  {
    const char* shape;
    overlap_t expected;
  } sites[] = {{"union_left", OVERLAP_MAYBE}, {"union_right", OVERLAP_NO},
    {"isect_right", OVERLAP_MAYBE},
    {"row", OVERLAP_NO}};

  for(const auto& site : sites)
  {
    OverlapRun runs[2];
    int ms[2] = {2, 60};
    size_t further = (size_t)(ms[1] - ms[0]);

    for(size_t i = 0; i < 2; i++)
    {
      src = split_site_source(site.shape, 128, ms[i], 4);
      TEST_COMPILE(src.c_str());
      runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
      ASSERT_EQ(site.expected, runs[i].result) << site.shape << " m = "
        << ms[i] << ": " << runs[i].describe();
      ASSERT_FALSE(runs[i].hit);
    }

    ASSERT_LT(runs[1].steps, runs[0].steps + (4 * further)) << site.shape
      << ": " << runs[0].describe() << ", " << runs[1].describe();
  }
}

// A method type parameter of a comparison in progress has no class, so a
// split keeps it: C[A] <: I needs U16 <: (M | U8), which M = U16 meets.
TEST_F(OverlapTest, SplitKeepsMethodTypeParameters)
{
  const char* src =
    "class C[T]\n"
    "  fun f[M](x: T): U16 => 0\n"
    "interface I\n"
    "  fun f[M](x: U8): (M | U8)\n"
    "interface Test\n"
    "  fun z[A](c: C[A], i: I)\n";

  TEST_COMPILE(src);
  OVERLAP_BOTH(MAYBE, "c", "i");
}

// At a site where a split gives a disjunction, the type parameter that the
// split keeps can be the only member whose pair holds, so a split that left
// it out would give a false NO. K[U8] <: J[(A | String)] needs
// U8 <: (A | String), which A = U8 meets. In l against m, Box[A0] against
// Box[A1] links A0 and A1, the split keeps one of them, and A0 = A1 = U8 meets
// U8 <: (A0 | A1 | String). One value of V, constrained by (Tt & (A | U16)),
// and of U8 needs U8 in the row of (A | U16), which A = U8 meets.
TEST_F(OverlapTest, SplitKeepsTheMemberThatHolds)
{
  const char* src =
    "class Box[X]\n"
    "class K[T]\n"
    "  fun f(): T ? => error\n"
    "interface J[T]\n"
    "  fun f(): T ?\n"
    "interface Tt\n"
    "interface Test\n"
    "  fun z[A, A0, A1, V: (Tt & (A | U16))](k: K[U8], j: J[(A | String)],\n"
    "    l: (Box[A0], K[U8]), m: (Box[A1], J[(A0 | A1 | String)]),\n"
    "    v: V, u8: U8)\n";

  TEST_COMPILE(src);
  OVERLAP_BOTH(MAYBE, "k", "j");
  OVERLAP_BOTH(MAYBE, "l", "m");
  OVERLAP_BOTH(MAYBE, "v", "u8");
}

// A value of two type parameters, X and Y, that are each constrained by an
// intersection of the same n type parameters, each of those constrained to a
// Box of a type parameter of its own: each relation of two Box constraints
// links two classes, after which the set of the value's types is made again.
// Finding whether the set holds a class takes a step, so the
// work grows about as n squared, not n cubed.
TEST_F(OverlapTest, SharedValueClassesOncePerBuild)
{
  OverlapRun runs[2];
  int sizes[2] = {20, 40};

  for(size_t i = 0; i < 2; i++)
  {
    std::string tps;
    std::string x;
    std::string bs;

    for(int k = 0; k < sizes[i]; k++)
    {
      std::string n = std::to_string(k);
      tps += "A" + n + ": Box[B" + n + "], ";
      bs += std::string((k > 0) ? ", " : "") + "B" + n;
      x += std::string((k > 0) ? " & " : "") + "A" + n;
    }

    std::string src = "class Box[T]\ninterface Test\n  fun z[" + tps + bs +
      ", X: (" + x + "), Y: (" + x + ")](x: X, y: Y)\n";
    TEST_COMPILE(src.c_str());
    runs[i] = run_overlap(type_of("x"), type_of("y"), &opt);
    ASSERT_EQ(OVERLAP_MAYBE, runs[i].result) << runs[i].describe();
    ASSERT_FALSE(runs[i].hit);
  }

  ASSERT_LE(runs[1].total(), 5 * runs[0].total()) << runs[0].describe()
    << ", " << runs[1].describe();
}

// A class's pairs are counted as they are built, so a list of pairs whose
// first gives NO still counts the rest. Each of m alternatives unifies a
// class of n linked type parameters with distinct class constraints with a
// class of k bindings, which builds k * n pairs of a binding and a
// constraint.
static std::string class_pairs_source(int n, int k, int m)
{
  std::string src = "class Box[X]\nclass E\nclass F\n";
  std::string tps;
  std::string a;
  std::string b;

  for(int i = 0; i < n; i++)
  {
    src += "class C" + std::to_string(i) + "\n";
    tps += "A" + std::to_string(i) + ": C" + std::to_string(i) + ", ";
  }

  for(int step = 1; step < n; step *= 2)
  {
    for(int i = 0; (i + step) < n; i += 2 * step)
    {
      a += "Box[A" + std::to_string(i) + "], ";
      b += "Box[A" + std::to_string(i + step) + "], ";
    }
  }

  for(int j = 0; j < k; j++)
  {
    a += "Box[B0], ";
    b += "Box[Box[X" + std::to_string(j) + "]], ";
    tps += "X" + std::to_string(j) + ", ";
  }

  a += "(";

  for(int j = 0; j < m; j++)
    a += std::string((j > 0) ? " | " : "") + "(Box[A" + std::to_string(2 * j) +
      "], E)";

  return src + "interface Test\n  fun z[" + tps + "B0](a: (" + a +
    ")), b: (" + b + "(Box[B0], F)))\n";
}

TEST_F(OverlapTest, ClassPairsCountedWhenBuilt)
{
  OverlapRun runs[2];
  int ks[2] = {1, 20};

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = class_pairs_source(20, ks[i], 5);
    TEST_COMPILE(src.c_str());
    runs[i] = run_overlap(type_of("a"), type_of("b"), &opt);
    ASSERT_EQ(OVERLAP_NO, runs[i].result) << runs[i].describe();
  }

  ASSERT_GE(runs[1].steps, runs[0].steps + (19u * 20u * 5u))
    << runs[0].describe() << ", " << runs[1].describe();
}

TEST_F(OverlapTest, SubtypeWorkCountedOnlyWhenOn)
{
  const char* src =
    "class C\n"
    "  fun f(): U8 => 0\n"
    "interface I\n"
    "  fun f(): U8\n"
    "interface Test\n"
    "  fun z(c: C, i: I)\n";

  TEST_COMPILE(src);
  size_t before = subtype_work_count();
  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(type_of("c"), type_of("i"), &opt));
  ASSERT_EQ(before, subtype_work_count());

  size_t work = 0;
  OverlapRun r = measure_work(type_of("c"), type_of("i"), &opt, &work);
  ASSERT_EQ(OVERLAP_MAYBE, r.result);
  ASSERT_GT(work, 0u);
}

// K <: JJ[A] needs the result I of K's g to be a subtype of A, and so of
// A's constraint, the class C. An interface is never a subtype of a class,
// so the query gives NO. C and I overlap, so relating the constraint as a
// value would give MAYBE.
TEST_F(OverlapTest, SubtypeOfTypeParameterMeetsConstraint)
{
  const char* src =
    "class C\n"
    "  fun f(): U8 => 0\n"
    "interface I\n"
    "  fun f(): U8\n"
    "class K\n"
    "  fun g(): I ? => error\n"
    "interface JJ[T]\n"
    "  fun g(): T ?\n"
    "interface Test\n"
    "  fun z[A: C](a: K, b: JJ[A])\n";

  TEST_COMPILE(src);
  OVERLAP_BOTH(NO, "a", "b");
}

// One value of X, constrained by (A & T), and of B is a C1 or a C2 that is a T
// and an I1 or a U8. C1 is a T but neither an I1 nor a U8, and C2 is no T. The
// row of (I1 | U8) gives MAYBE; in the row of (C1 | C2), C1 fails only against
// the other union, which comes before it or after it in the two namings.
TEST_F(OverlapTest, UnionRowReadsEveryOtherUnion)
{
  std::vector<std::string> srcs;

  for(int k = 0; k < 2; k++)
  {
    std::string i1 = (k == 0) ? "I1" : "Ai";
    std::string c1 = (k == 0) ? "C1" : "Zc";
    std::string c2 = (k == 0) ? "C2" : "Zd";
    srcs.push_back(
      "trait T\n"
      "interface " + i1 + "\n"
      "  fun f(): U8\n"
      "class " + c1 + " is T\n"
      "class " + c2 + "\n"
      "  fun f(): U8 => 0\n"
      "interface Test\n"
      "  fun z[A: (" + i1 + " | U8), B: (" + c1 + " | " + c2 +
      "),\n    X: (A & T)](x: X, y: B)\n");
  }

  DO(check_one_result(OVERLAP_NO, srcs, "x", "y", 1));
}

// As BindingPairsStayInEngine's value_left, with the type that came through
// a binding sorting before the step's own type in the set of the value's
// types: the pair of the two Box types still stays in the engine.
TEST_F(OverlapTest, BindingFirstPairStaysInEngine)
{
  const char* src =
    "class Box[T]\n"
    "class Wrap[T]\n"
    "interface Test\n"
    "  fun z[A](l: (Wrap[A], A), r: (Wrap[Box[Ref]], Box[Val]),\n"
    "    l2: (Wrap[A], A), r2: (Wrap[Box[Val]], Box[Ref]))\n";

  for(const BoxedTypes& types : boxed_types)
  {
    SCOPED_TRACE(types.aliases);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(types.aliases) + src).c_str());
    ASSERT_TRUE(both_orders(types.in_engine, "l", "r"));
    ASSERT_TRUE(both_orders(types.in_engine, "l2", "r2"));
  }
}

// A value of a type parameter constrained by an intersection of n type
// parameters with no terms puts each in the set of the value's types and finds
// that each has no terms, which counts at least two steps for each.
TEST_F(OverlapTest, SharedValueCounted)
{
  OverlapRun runs[2];
  int sizes[2] = {2, 120};

  for(size_t i = 0; i < 2; i++)
  {
    std::string tps;
    std::string x;

    for(int k = 0; k < sizes[i]; k++)
    {
      tps += std::string((k > 0) ? ", " : "") + "A" + std::to_string(k);
      x += std::string((k > 0) ? " & " : "") + "A" + std::to_string(k);
    }

    std::string src = "interface Test\n  fun z[" + tps + ", X: (" + x +
      ")](x: X, y: U8)\n";
    TEST_COMPILE(src.c_str());
    runs[i] = run_overlap(type_of("x"), type_of("y"), &opt);
    ASSERT_EQ(OVERLAP_MAYBE, runs[i].result) << runs[i].describe();
  }

  ASSERT_GE(runs[1].steps, runs[0].steps + (2u * 118u)) << runs[0].describe()
    << ", " << runs[1].describe();
}

// A type of a program that SeededPrograms generates.
struct GenType
{
  enum Kind
  {
    PARAM,
    WRAP_A,
    WRAP_B,
    BOX,
    TUPLE,
    ISECT,
    UNION,
    PRIM,
    IFACE,
    MARKER
  };

  Kind kind;
  int index;
  std::vector<GenType> args;
};

// The names a generated program gives its classes, its empty interface
// Mk and its type parameters, and the start of the names it gives the type
// parameters that intersections constrain.
struct GenNames
{
  std::string wrap_a;
  std::string wrap_b;
  std::string box;
  std::string marker;
  std::vector<std::string> params;
  std::string isect;
};

// A program with type parameters whose constraints are unions that name each
// other, and four parameters whose types hold those type parameters in
// unions, intersections, tuples and type arguments. An intersection is the
// constraint of a type parameter of its own, because its members can be
// classes, type parameters and unions, and a tuple in it is replaced by the
// tuple's first element, because a constraint can't have a tuple. Every class
// and interface is val, as the primitives are, so that every constraint has a
// valid capability. For five seeds in six, two or three of the parameters take
// one of the shapes that `shape` lists.
// Unions and intersections are written as `<<|a;b>>` and `<<&a;b>>`, so
// that a variant of the program (see check_every_order) can put their
// members in another order. A random union holds no intersection and no
// interface, but it can hold two tuples that are subtypes of each other, which
// the compiler joins into one.
class GenProgram
{
public:
  int params;
  std::vector<int> cons_kind;
  std::vector<int> cons_arg;
  std::vector<GenType> queries;

  explicit GenProgram(uint32_t seed) : rng(seed)
  {
    int family = (int)(seed % 6);
    params = (family == 0) ? (2 + rnd(3)) : (3 + rnd(2));

    for(int i = 0; i < params; i++)
    {
      cons_kind.push_back(rnd(10));
      cons_arg.push_back(rnd(params));
    }

    for(int q = 0; q < 4; q++)
      queries.push_back(gen(0, false));

    if(family != 0)
      shape(family);
  }

  // The text of `t`. Adds the constraint of the type parameter of each
  // intersection to `isects`. With `in_isect`, `t` is in an intersection, so
  // an intersection in it is part of the same constraint.
  std::string render(const GenType& t, const GenNames& n,
    std::vector<std::string>* isects, bool in_isect = false) const
  {
    switch(t.kind)
    {
      case GenType::PARAM:
        return n.params[t.index];

      case GenType::WRAP_A:
        return n.wrap_a + "[" + render(t.args[0], n, isects) + "] val";

      case GenType::WRAP_B:
        return n.wrap_b + "[" + render(t.args[0], n, isects) + "] val";

      case GenType::BOX:
        return n.box + "[" + render(t.args[0], n, isects) + "] val";

      case GenType::TUPLE:
      {
        if(in_isect)
          return render(t.args[0], n, isects, true);

        std::string out = "(";

        for(size_t i = 0; i < t.args.size(); i++)
          out += ((i > 0) ? ", " : "") + render(t.args[i], n, isects);

        return out + ")";
      }

      case GenType::UNION:
      {
        std::string a = render(t.args[0], n, isects, in_isect);
        std::string b = render(t.args[1], n, isects, in_isect);
        return "<<|" + a + ";" + b + ">>";
      }

      case GenType::ISECT:
      {
        std::string a = render(t.args[0], n, isects, true);
        std::string b = render(t.args[1], n, isects, true);
        std::string isect = "<<&" + a + ";" + b + ">>";

        if(in_isect)
          return isect;

        isects->push_back(isect);
        return n.isect + std::to_string(isects->size());
      }

      case GenType::PRIM:
      {
        const char* prims[] = {"U8", "U16", "None", "String val", "Bool"};
        return prims[t.index];
      }

      case GenType::IFACE:
      {
        const char* ifaces[] = {"Emp val", "Ig[U8] val", "Tg[U8] val",
          "Ig[U16] val"};
        return ifaces[t.index];
      }

      case GenType::MARKER:
        return n.marker + " val";
    }

    return "";
  }

  // The program, with the type parameters in `order`, and after them the ones
  // that intersections constrain. With `witnesses`, an interface Wit lists the
  // types that gen_witness_types names.
  std::string source(const GenNames& n, const std::vector<int>& order,
    bool witnesses) const
  {
    std::string s =
      "class " + n.wrap_a + "[X]\n"
      "class " + n.wrap_b + "[X]\n"
      "class " + n.box + "[X]\n"
      "interface Emp\n"
      "interface " + n.marker + "\n"
      "interface Ig[X]\n"
      "  fun g(): X ?\n"
      "trait Tg[X]\n"
      "class Cg[X] is Tg[X]\n"
      "  fun g(): X ? => error\n"
      "interface Test\n"
      "  fun z[";

    for(size_t k = 0; k < order.size(); k++)
    {
      int i = order[k];
      s += ((k > 0) ? ", " : "") + n.params[i] + constraint(i, n);
    }

    std::string qs;
    std::vector<std::string> isects;

    for(size_t q = 0; q < queries.size(); q++)
    {
      qs += ((q > 0) ? ", " : "") + std::string("q") + std::to_string(q) +
        ": " + render(queries[q], n, &isects);
    }

    for(size_t k = 0; k < isects.size(); k++)
      s += ", " + n.isect + std::to_string(k + 1) + ": " + isects[k];

    s += "](" + qs + ")\n";

    if(witnesses)
    {
      s += "interface Wit\n  fun w(w0: U8, w1: U16, w2: String val, w3: Bool,\n"
        "    w4: None, w5: " + n.wrap_a + "[U8] val,\n"
        "    w6: " + n.wrap_b + "[U16] val, w7: " + n.box + "[U8] val,\n"
        "    w8: Cg[U8] val, w9: " + n.wrap_a + "[U16] val)\n";
    }

    return s;
  }

private:
  std::mt19937 rng;

  int rnd(int n)
  {
    return (int)(rng() % (uint32_t)n);
  }

  GenType leaf(GenType::Kind kind, int index)
  {
    GenType t;
    t.kind = kind;
    t.index = index;
    return t;
  }

  GenType node(GenType::Kind kind, GenType a)
  {
    GenType t = leaf(kind, 0);
    t.args.push_back(a);
    return t;
  }

  GenType node(GenType::Kind kind, GenType a, GenType b)
  {
    GenType t = node(kind, a);
    t.args.push_back(b);
    return t;
  }

  // Each draw is a statement of its own: the order in which a call's
  // arguments are evaluated differs between compilers.
  GenType gen(int depth, bool in_union)
  {
    switch(rnd((depth >= 2) ? 4 : 10))
    {
      case 0:
      case 1:
      case 2:
        return leaf(GenType::PARAM, rnd(params));

      case 3:
        return leaf(GenType::PRIM, rnd(5));

      case 4:
      case 5:
      {
        GenType::Kind kind = (GenType::Kind)(GenType::WRAP_A + rnd(3));
        GenType a = gen(depth + 1, false);
        return node(kind, a);
      }

      case 6:
      {
        GenType a = gen(depth + 1, in_union);
        GenType b = gen(depth + 1, in_union);
        return node(GenType::TUPLE, a, b);
      }

      case 7:
      {
        if(in_union)
          return leaf(GenType::PARAM, rnd(params));

        GenType a = isect_member(depth + 1);
        GenType b = isect_member(depth + 1);
        return node(GenType::ISECT, a, b);
      }

      default:
      {
        GenType a = gen(depth + 1, true);
        GenType b = gen(depth + 1, true);
        return node(GenType::UNION, a, b);
      }
    }
  }

  GenType param(int i)
  {
    return leaf(GenType::PARAM, i);
  }

  GenType wrap(int kind, GenType a)
  {
    return node((GenType::Kind)(GenType::WRAP_A + kind), a);
  }

  // A tuple of the three elements in `e`, in the order `order`.
  GenType tuple3(const GenType* e, const int* order)
  {
    GenType t = leaf(GenType::TUPLE, 0);

    for(int i = 0; i < 3; i++)
      t.args.push_back(e[order[i]]);

    return t;
  }

  // Puts in q0 and q1, and for some shapes q2, one of these shapes, whose
  // result in every order and naming needs every term of a class, and every
  // member of each intersection, read in every pass, with the type
  // parameters, wrappers, element orders and alternatives chosen at random:
  //
  // 1. Three linked type parameters whose union constraints share no value,
  //    reached through a tuple of two tuples, in either order.
  // 2. An intersection against an intersection whose members are unions.
  // 3. A link that one alternative of a union makes, after the step that
  //    reads the linked class's constraints.
  // 4. Two type parameters with conflicting constraints, linked before or
  //    after a value of both.
  // 5. Two type parameters, each bound to a type, then linked.
  void shape(int family)
  {
    std::vector<int> ps;

    for(int i = 0; i < params; i++)
      ps.push_back(i);

    seeded_shuffle(ps.data(), ps.size(), &rng);
    int a = ps[0];
    int b = ps[1];
    int c = ps[2];
    int w = rnd(3);
    int order[3] = {0, 1, 2};
    seeded_shuffle(order, 3, &rng);

    switch(family)
    {
      case 1:
      {
        cons_kind[a] = 6;
        cons_kind[b] = 11;
        cons_kind[c] = 8;
        GenType mk = leaf(GenType::MARKER, 0);
        GenType x[3] = {wrap(w, param(b)), param(a), mk};
        GenType y[3] = {mk, mk, wrap(w, param(a))};
        GenType z[3] = {wrap(w, param(c)), param(b), wrap(w, param(b))};
        GenType tx = tuple3(x, order);
        GenType ty = tuple3(y, order);
        GenType tz = tuple3(z, order);

        if(rnd(2) == 0)
          std::swap(tx, ty);

        queries[0] = node(GenType::TUPLE, tx, ty);
        queries[1] = node(GenType::TUPLE, tz, tz);
        queries[2] = tuple3(x, order);
        break;
      }

      case 2:
      {
        GenType ig = leaf(GenType::IFACE, 3);

        if(rnd(2) == 0)
        {
          cons_kind[a] = 12;
          ig = param(a);
        }

        queries[0] = node(GenType::ISECT,
          node(GenType::UNION, wrap(2, leaf(GenType::PRIM, 0)),
            leaf(GenType::PRIM, 2)), ig);
        queries[1] = node(GenType::ISECT, leaf(GenType::IFACE, 0),
          node(GenType::UNION, leaf(GenType::IFACE, 2),
            leaf(GenType::PRIM, 2)));
        break;
      }

      case 3:
        cons_kind[a] = 3;
        cons_arg[a] = a;
        cons_kind[b] = 3;
        cons_arg[b] = c;
        cons_kind[c] = 1;
        queries[0] = node(GenType::UNION, param(a), leaf(GenType::PRIM, 1));
        queries[1] = wrap(0, param(c));
        queries[2] = param(b);
        break;

      case 4:
        cons_kind[a] = 1;
        cons_kind[b] = 10;
        queries[0] = node(GenType::TUPLE, param(a), wrap(w, param(a)));
        queries[1] = node(GenType::TUPLE, param(b), wrap(w, param(b)));

        if(rnd(2) == 0)
        {
          std::swap(queries[0].args[0], queries[0].args[1]);
          std::swap(queries[1].args[0], queries[1].args[1]);
        }
        break;

      default:
      {
        GenType x[3] = {param(a), param(b), wrap(w, param(a))};
        GenType y[3] = {wrap(w, leaf(GenType::PRIM, rnd(2))),
          wrap(w, leaf(GenType::PRIM, 3)), wrap(w, param(b))};
        queries[0] = tuple3(x, order);
        queries[1] = tuple3(y, order);
        break;
      }
    }
  }

  GenType isect_member(int depth)
  {
    if(rnd(4) == 0)
      return leaf(GenType::IFACE, rnd(3));

    return gen(depth, false);
  }

  std::string constraint(int i, const GenNames& n) const
  {
    const std::string& p = n.params[cons_arg[i]];

    switch(cons_kind[i])
    {
      case 0: return "";
      case 1: return ": U8";
      case 2: return ": U16";
      case 3: return ": " + n.wrap_a + "[" + p + "] val";
      case 4: return ": <<|U8;" + n.wrap_b + "[" + p + "] val>>";
      case 5: return ": <<|U16;" + n.wrap_a + "[" + p + "] val>>";
      case 6: return ": <<|U8;String val>>";
      case 7: return ": <<|U16;Bool>>";
      case 8: return ": <<|String val;Bool>>";
      case 9: return ": <<|" + n.box + "[" + p + "] val;U8>>";
      case 10: return ": String val";
      case 11: return ": <<|U8;Bool>>";
      default: return ": Ig[U16] val";
    }
  }
};

// For each type parameter of `method`, the positions of the witnesses that
// meet its constraint when the type parameter that the constraint names, if
// it names another, is one of the witnesses. A substitution that meets every
// constraint takes each type parameter from its list.
static std::vector<std::vector<size_t>> gen_candidates(ast_t* method,
  const std::vector<ast_t*>& witnesses, pass_opt_t* opt)
{
  ast_t* typeparams = ast_childidx(method, 2);
  size_t n = ast_childcount(typeparams);
  std::vector<std::vector<size_t>> out(n);
  size_t i = 0;

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp), i++)
  {
    ast_t* constraint = ast_childidx(tp, 1);

    for(size_t w = 0; w < witnesses.size(); w++)
    {
      bool meets = ast_id(constraint) == TK_NONE;

      for(size_t v = 0; !meets && (v < witnesses.size()); v++)
      {
        ast_t* typeargs = ast_from(typeparams, TK_TYPEARGS);

        for(size_t k = 0; k < n; k++)
          ast_append(typeargs, ast_dup(witnesses[(k == i) ? w : v]));

        ast_t* r = reify(constraint, typeparams, typeargs, opt, true);
        meets = (r != NULL) && is_subtype_ignore_cap(witnesses[w], r, NULL,
          opt);

        if(r != NULL)
          ast_free_unattached(r);

        ast_free_unattached(typeargs);
      }

      if(meets)
        out[i].push_back(w);
    }
  }

  return out;
}

// Whether some substitution of the witnesses w0 to w9 for the type
// parameters of Test.z that meets their constraints gives `a` and `b` a
// common runtime type: one of the witnesses' or one that the substituted
// types name. Each type parameter takes the witnesses that gen_candidates
// gives it. Checks every substitution of those, or `limit` of them drawn
// with `rng` when there are more. Sets *valid to the number that met the
// constraints.
static bool gen_witnessed(ast_t* method, ast_t* a, ast_t* b,
  const std::vector<ast_t*>& witnesses, size_t limit, std::mt19937* rng,
  size_t* valid, pass_opt_t* opt)
{
  ast_t* typeparams = ast_childidx(method, 2);
  std::vector<std::vector<size_t>> candidates =
    gen_candidates(method, witnesses, opt);
  size_t n = candidates.size();
  size_t combos = 1;

  for(size_t i = 0; i < n; i++)
    combos *= candidates[i].size();

  std::vector<ast_t*> universe;

  for(ast_t* w : witnesses)
    collect_runtime_types(w, &universe);

  bool found = false;
  *valid = 0;

  for(size_t c = 0; (c < std::min(combos, limit)) && !found; c++)
  {
    size_t rest = (combos <= limit) ? c : ((*rng)() % combos);
    ast_t* typeargs = ast_from(typeparams, TK_TYPEARGS);

    for(size_t i = 0; i < n; i++)
    {
      size_t pick = candidates[i][rest % candidates[i].size()];
      ast_append(typeargs, ast_dup(witnesses[pick]));
      rest /= candidates[i].size();
    }

    if(check_constraints(method, typeparams, typeargs, false, opt))
    {
      (*valid)++;
      ast_t* ra = reify(a, typeparams, typeargs, opt, true);
      ast_t* rb = reify(b, typeparams, typeargs, opt, true);
      std::vector<ast_t*> types;
      collect_runtime_types(ra, &types);
      collect_runtime_types(rb, &types);

      for(ast_t* u : universe)
        types.push_back(ast_dup(u));

      for(ast_t* x : types)
      {
        if(!found && is_subtype_ignore_cap(x, ra, NULL, opt) &&
          is_subtype_ignore_cap(x, rb, NULL, opt))
          found = true;

        ast_free_unattached(x);
      }

      ast_free_unattached(ra);
      ast_free_unattached(rb);
    }

    ast_free_unattached(typeargs);
  }

  for(ast_t* u : universe)
    ast_free_unattached(u);

  return found;
}

// The type t with the members of each union and intersection sorted by their
// own text, so that two variants of a generated program have the same text
// for a parameter exactly when the compiler gave the parameter the same type.
static std::string gen_signature(ast_t* t)
{
  switch(ast_id(t))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      std::vector<std::string> members;

      for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
        members.push_back(gen_signature(c));

      std::sort(members.begin(), members.end());
      std::string out = (ast_id(t) == TK_UNIONTYPE) ? "U(" : "I(";

      for(const std::string& m : members)
        out += m + ",";

      return out + ")";
    }

    case TK_NOMINAL:
    {
      std::string out = std::string(ast_name(ast_childidx(t, 1))) + "[";

      for(ast_t* c = ast_child(ast_childidx(t, 2)); c != NULL;
        c = ast_sibling(c))
        out += gen_signature(c) + ",";

      return out + "]";
    }

    case TK_TYPEPARAMREF:
      return ast_name(ast_child(t));

    case TK_TUPLETYPE:
    {
      std::string out = "(";

      for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
        out += gen_signature(c) + ",";

      return out + ")";
    }

    default:
      return "?";
  }
}

// Programs from a generator with fixed seeds (see GenProgram), each queried
// on every pair of its four parameters:
//
// - Four variants of the order of the declarations and of the members of
//   each union and intersection (see check_every_order), each with both
//   orders of the two arguments, give one result and one set of counts,
//   also at a third and two thirds of the work. The compiler gives the engine
//   the same types in each variant.
// - Two other namings, which rename the classes and the type parameters and
//   put the type parameters in another order, give the same result wherever
//   neither query stops at a limit.
// - No substitution of witnesses that meets the constraints gives the two
//   types of a NO a common runtime type. The check tries up to 200
//   substitutions for each NO, and enough NO results must have a
//   substitution that meets the constraints.
// - A NO stays NO when the pair is the first or the second element of a
//   tuple whose other element is another pair of the program, which can
//   bind or link before or after the pair is related.
TEST_F(OverlapTest, SeededPrograms)
{
  const GenNames names[] = {
    {"Wa", "Wb", "Box", "Mk", {"P0", "P1", "P2", "P3"}, "Is"},
    {"Wb", "Wa", "Ab", "Zk", {"Za", "Y", "Xq", "W"}, "Ai"},
    {"Zw", "Aw", "Mb", "Ak", {"Q", "Ab", "Cz", "B"}, "Zi"}};

  size_t no_results = 0;
  size_t witnessed_nos = 0;
  size_t witness_checks = 0;

  for(uint32_t seed = 1; seed <= 24; seed++)
  {
    GenProgram g(seed);
    std::vector<int> order;

    for(int i = 0; i < g.params; i++)
      order.push_back(i);

    std::string src = g.source(names[0], order, true);
    std::vector<std::pair<std::string, std::string>> pairs;

    for(int i = 0; i < 4; i++)
    {
      for(int j = i + 1; j < 4; j++)
        pairs.push_back({"q" + std::to_string(i), "q" + std::to_string(j)});
    }

    std::vector<OverlapRun> first(pairs.size());
    std::vector<std::vector<OverlapRun>> expected(pairs.size(),
      std::vector<OverlapRun>(3));
    std::string base_signature;

    for(size_t v = 0; v < 4; v++)
    {
      std::string vs = variant_source(src, v);
      DO(test_compile(vs.c_str(), "expr"));
      std::string signature;

      for(int q = 0; q < 4; q++)
        signature += gen_signature(type_of(("q" + std::to_string(q)).c_str()))
          + ";";

      ast_t* method = lookup_member("Test", "z");
      ASSERT_NE((ast_t*)NULL, method);

      for(ast_t* tp = ast_child(ast_childidx(method, 2)); tp != NULL;
        tp = ast_sibling(tp))
        signature += gen_signature(ast_childidx(tp, 1)) + ";";

      if(v == 0)
        base_signature = signature;

      ASSERT_EQ(base_signature, signature) << "seed " << seed << ", variant "
        << v << "\nsource:\n" << vs;

      for(size_t p = 0; p < pairs.size(); p++)
      {
        ast_t* a = type_of(pairs[p].first.c_str());
        ast_t* b = type_of(pairs[p].second.c_str());

        if(v == 0)
        {
          overlap_set_work_limit(0);
          first[p] = run_overlap(a, b, &opt);
        }

        size_t limits[3] = {0, first[p].total() / 3,
          (2 * first[p].total()) / 3};

        for(size_t l = 0; l < 3; l++)
        {
          if((l > 0) && (limits[l] == 0))
            continue;

          overlap_set_work_limit(limits[l]);

          for(size_t dir = 0; dir < 2; dir++)
          {
            OverlapRun r = (dir == 0) ? run_overlap(a, b, &opt) :
              run_overlap(b, a, &opt);

            if((v == 0) && (dir == 0))
              expected[p][l] = r;

            ASSERT_TRUE(r == expected[p][l]) << "seed " << seed
              << ", variant " << v << ", " << pairs[p].first << " vs "
              << pairs[p].second << ", limit " << limits[l]
              << ((dir == 0) ? "" : ", reversed") << ": " << r.describe()
              << ", variant 0 gave " << expected[p][l].describe()
              << "\nvariant source:\n" << vs;
          }
        }
      }
    }

    overlap_set_work_limit(0);

    for(size_t k = 1; k < 3; k++)
    {
      std::vector<int> o = order;
      std::mt19937 shuffle(seed * 31 + (uint32_t)k);
      seeded_shuffle(o.data(), o.size(), &shuffle);
      std::string vs = variant_source(g.source(names[k], o, false), 0);
      DO(test_compile(vs.c_str(), "expr"));

      for(size_t p = 0; p < pairs.size(); p++)
      {
        OverlapRun r = run_overlap(type_of(pairs[p].first.c_str()),
          type_of(pairs[p].second.c_str()), &opt);

        if(!r.hit && !first[p].hit)
          ASSERT_EQ(first[p].result, r.result) << "seed " << seed
            << ", naming " << k << ", " << pairs[p].first << " vs "
            << pairs[p].second << ": " << r.describe() << ", first "
            << first[p].describe() << "\nsource:\n" << vs;
      }
    }

    std::string vs = variant_source(src, 0);
    DO(test_compile(vs.c_str(), "expr"));
    ast_t* method = lookup_member("Test", "z");
    ASSERT_NE((ast_t*)NULL, method);
    std::vector<ast_t*> witnesses;

    for(int w = 0; w < 10; w++)
      witnesses.push_back(type_of(("w" + std::to_string(w)).c_str()));

    std::mt19937 rng(seed);

    for(size_t p = 0; p < pairs.size(); p++)
    {
      if(first[p].result != OVERLAP_NO)
        continue;

      no_results++;
      ast_t* a = type_of(pairs[p].first.c_str());
      ast_t* b = type_of(pairs[p].second.c_str());
      size_t valid = 0;
      ASSERT_FALSE(gen_witnessed(method, a, b, witnesses, 200, &rng, &valid,
        &opt)) << "seed " << seed << ", " << pairs[p].first << " vs "
        << pairs[p].second << " is NO\nsource:\n" << vs;
      witness_checks += valid;

      if(valid > 0)
        witnessed_nos++;

      for(size_t p2 = 0; p2 < pairs.size(); p2++)
      {
        if(p2 == p)
          continue;

        for(size_t side = 0; side < 2; side++)
        {
          ast_t* x = ast_from(a, TK_TUPLETYPE);
          ast_t* y = ast_from(a, TK_TUPLETYPE);
          ast_t* xs[2] = {ast_dup(a),
            ast_dup(type_of(pairs[p2].first.c_str()))};
          ast_t* ys[2] = {ast_dup(b),
            ast_dup(type_of(pairs[p2].second.c_str()))};
          ast_append(x, xs[side]);
          ast_append(x, xs[1 - side]);
          ast_append(y, ys[side]);
          ast_append(y, ys[1 - side]);
          OverlapRun r = run_overlap(x, y, &opt);
          ast_free_unattached(x);
          ast_free_unattached(y);

          ASSERT_TRUE((r.result == OVERLAP_NO) || r.hit) << "seed " << seed
            << ", " << pairs[p].first << " vs " << pairs[p].second
            << " with " << pairs[p2].first << " vs " << pairs[p2].second
            << ", side " << side << ": " << r.describe() << "\nsource:\n"
            << vs;
        }
      }
    }
  }

  // The generator must reach the rules that give NO often enough to test
  // them, enough NO results must have a substitution of witnesses that meets
  // the constraints, and enough substitutions in all must meet the constraints.
  ASSERT_GE(no_results, 95u);
  ASSERT_GE(witnessed_nos, 55u);
  ASSERT_GE(witness_checks, 650u);
}

// sub_isect_or_union does not split an intersection memberwise when it can
// reach a union through a type parameter's bindings, a type alias, or an
// unopenable viewpoint arrow, so could_overlap agrees with subtype.c's
// distributed_isect_sub_x.
TEST_F(OverlapTest, IsectReachingUnionThroughTypeparamAndAlias)
{
  const char* src =
    "trait val T1\n"
    "trait val T2\n"
    "class val C is (T1 & T2)\n"
    "class val D is T1\n"
    "type CD is (C | D)\n"
    "class val Box[T: Any val]\n"
    "interface HasCreate\n"
    "  new create()\n"
    "class Holder[A: Any val, X: (A & T2 val), V: HasCreate #read, Y: C val,\n"
    "  U: (C val | D val), XU: (U & T2 val)]\n"
    "  let x_val: X\n"
    "  let xu_val: XU\n"
    "  let v_val: V\n"
    "  let u_val: (C val | D val)\n"
    "  let d_val: D val\n"
    "  let t2_val: T2 val\n"
    "  let a_box: Box[A]\n"
    "  let tp_u: (Box[(C val | D val)], Box[Y])\n"
    "  let tp_a: (Box[CD], Box[Y])\n"
    "  let y_box: Box[Y]\n"
    "  new create(x': X, xu': XU, v': V, u': (C val | D val), d': D val,\n"
    "    t2': T2 val, ab: Box[A], u: (Box[(C val | D val)], Box[Y]),\n"
    "    a: (Box[CD], Box[Y]), yb: Box[Y])\n"
    "  =>\n"
    "    x_val = x'; xu_val = xu'; v_val = v'; u_val = u'; d_val = d'\n"
    "    t2_val = t2'; a_box = ab; tp_u = u; tp_a = a; y_box = yb\n";

  TEST_COMPILE(src);

  auto make_box = [&](ast_t* arg) -> ast_t*
  {
    ast_t* box = ast_dup(type_of("a_box"));
    ast_t* targs = ast_childidx(box, 2);
    ast_t* cur = ast_child(targs);
    ast_replace(&cur, arg);
    return box;
  };

  ast_t* x_tp = (ast_t*)ast_data(type_of("x_val"));
  ast_t* x_constraint = ast_childidx(x_tp, 1);

  // Build (Box[A], Box[(A & T2 val)]) (the constraint AST shape guard.c passes
  // to could_overlap). Unifying against (Box[(C | D)], Box[Y]) or
  // (Box[CD], Box[Y]) binds A to the union and runs REL_SUB((A & T2 val), C).
  ast_t* tp_l = ast_from(type_of("tp_u"), TK_TUPLETYPE);
  ast_append(tp_l, ast_dup(type_of("a_box")));
  ast_append(tp_l, make_box(ast_dup(x_constraint)));

  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(tp_l, type_of("tp_u"), &opt));
  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(type_of("tp_u"), tp_l, &opt));
  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(tp_l, type_of("tp_a"), &opt));
  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(type_of("tp_a"), tp_l, &opt));
  ast_free_unattached(tp_l);

  // Also test a type parameter whose union comes from its constraint rather
  // than a binding: bind U to non-union D val (REL_SUB(D val, C val) == NO)
  // while comparing Box[(U & T2 val)] vs Box[Y], so isect_reaches_union must
  // walk U's constraint (C val | D val) to return OVERLAP_MAYBE.
  ast_t* xu_tp = (ast_t*)ast_data(type_of("xu_val"));
  ast_t* xu_constraint = ast_childidx(xu_tp, 1);
  ast_t* u_ref = ast_child(xu_constraint);
  ast_t* xu_l = ast_from(type_of("tp_u"), TK_TUPLETYPE);
  ast_append(xu_l, make_box(ast_dup(u_ref)));
  ast_append(xu_l, make_box(ast_dup(xu_constraint)));
  ast_t* xu_r = ast_from(type_of("tp_u"), TK_TUPLETYPE);
  ast_append(xu_r, make_box(ast_dup(type_of("d_val"))));
  ast_append(xu_r, ast_dup(type_of("y_box")));
  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(xu_l, xu_r, &opt));
  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(xu_r, xu_l, &opt));
  ast_free_unattached(xu_l);
  ast_free_unattached(xu_r);

  // Build Box[(V->(C val | D val) & T2 val)] and unify against Box[Y]
  // (Y: C val), running REL_SUB((V->(C val | D val) & T2 val), C val). V has
  // cap set #read, so the arrow cannot open; isect_reaches_union must still
  // walk its right side to find the union.
  ast_t* arrow = ast_from(type_of("u_val"), TK_ARROW);
  ast_append(arrow, ast_dup(type_of("v_val")));
  ast_append(arrow, ast_dup(type_of("u_val")));
  ast_t* arrow_isect = ast_from(type_of("u_val"), TK_ISECTTYPE);
  ast_append(arrow_isect, arrow);
  ast_append(arrow_isect, ast_dup(type_of("t2_val")));
  ast_t* arrow_box = make_box(arrow_isect);

  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(arrow_box, type_of("y_box"), &opt));
  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(type_of("y_box"), arrow_box, &opt));
  ast_free_unattached(arrow_box);

  // Precision: when the unopenable arrow's right side has no union
  // (V->D val & T2 val), memberwise splitting still proves OVERLAP_NO.
  ast_t* arrow_no = ast_from(type_of("d_val"), TK_ARROW);
  ast_append(arrow_no, ast_dup(type_of("v_val")));
  ast_append(arrow_no, ast_dup(type_of("d_val")));
  ast_t* arrow_no_isect = ast_from(type_of("d_val"), TK_ISECTTYPE);
  ast_append(arrow_no_isect, arrow_no);
  ast_append(arrow_no_isect, ast_dup(type_of("t2_val")));
  ast_t* arrow_no_box = make_box(arrow_no_isect);

  ASSERT_EQ(OVERLAP_NO, could_overlap(arrow_no_box, type_of("y_box"), &opt));
  ASSERT_EQ(OVERLAP_NO, could_overlap(type_of("y_box"), arrow_no_box, &opt));
  ast_free_unattached(arrow_no_box);

  // Openable viewpoint arrow inside an intersection: val->(C val | D val)
  // opens directly to (C val | D val) so isect_reaches_union returns true.
  ast_t* open_arrow = ast_from(type_of("u_val"), TK_ARROW);
  ast_append(open_arrow, ast_from(type_of("u_val"), TK_VAL));
  ast_append(open_arrow, ast_dup(type_of("u_val")));
  ast_t* open_isect = ast_from(type_of("u_val"), TK_ISECTTYPE);
  ast_append(open_isect, open_arrow);
  ast_append(open_isect, ast_dup(type_of("t2_val")));
  ast_t* open_box = make_box(open_isect);

  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(open_box, type_of("y_box"), &opt));
  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(type_of("y_box"), open_box, &opt));
  ast_free_unattached(open_box);
}
