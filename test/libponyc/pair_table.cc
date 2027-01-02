#include <gtest/gtest.h>
#include <platform.h>
#include <type/pair_table.h>
#include <type/type_assume.h>

#include <algorithm>
#include <random>
#include <vector>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

class PairTableTest : public PassTest
{
protected:
  pair_table_t* table = nullptr;

  virtual void SetUp()
  {
    PassTest::SetUp();
    table = pair_table_new();
  }

  virtual void TearDown()
  {
    pair_table_free(table);
    PassTest::TearDown();
  }

  // Take the pairs that need a check, in the order the table gives them.
  std::vector<size_t> take_all()
  {
    std::vector<size_t> taken;
    size_t pair;

    while(pair_table_next(table, &pair))
      taken.push_back(pair);

    return taken;
  }

  // Add `count` pairs that differ only in their context.
  void add_pairs(uint32_t count)
  {
    for(uint32_t i = 0; i < count; i++)
      ASSERT_EQ(i, pair_table_add(table, type_of("a"), type_of("b"), i));
  }
};

static const char* TYPES =
  "class C[A]\n"
  "interface Test\n"
  "  fun z(a: C[U8], b: C[U16], b_val: C[U16] val, u: C[(U8 | U16)],\n"
  "    u_swapped: C[(U16 | U8)])\n";

TEST_F(PairTableTest, SamePairHasOneNumber)
{
  TEST_COMPILE(TYPES);

  ASSERT_EQ(0u, pair_table_add(table, type_of("a"), type_of("b"), 0));
  ASSERT_EQ(1u, pair_table_add(table, type_of("b"), type_of("a"), 0));
  ASSERT_EQ(2u, pair_table_add(table, type_of("a"), type_of("b_val"), 0));
  ASSERT_EQ(3u, pair_table_add(table, type_of("a"), type_of("b"), 1));
  ASSERT_EQ(4u, pair_table_add(table, type_of("a"), type_of("u"), 0));

  ASSERT_EQ(0u, pair_table_add(table, type_of("a"), type_of("b"), 0));
  ASSERT_EQ(1u, pair_table_add(table, type_of("b"), type_of("a"), 0));
  ASSERT_EQ(2u, pair_table_add(table, type_of("a"), type_of("b_val"), 0));
  ASSERT_EQ(3u, pair_table_add(table, type_of("a"), type_of("b"), 1));
  ASSERT_EQ(4u, pair_table_add(table, type_of("a"), type_of("u_swapped"), 0));
  ASSERT_EQ(5u, pair_table_size(table));
}

TEST_F(PairTableTest, PairKeepsItsTypesAndContext)
{
  TEST_COMPILE(TYPES);

  size_t pair = pair_table_add(table, type_of("a"), type_of("b_val"), 7);
  ast_t* sub;
  ast_t* super;
  uint32_t context;
  pair_table_get(table, pair, &sub, &super, &context);

  ASSERT_STREQ("C[U8 val] ref", ast_print_type(sub, opt.strtab));
  ASSERT_STREQ("C[U16 val] val", ast_print_type(super, opt.strtab));
  ASSERT_EQ(7u, context);
}

TEST_F(PairTableTest, TypesAreInTheModuleOfADefinition)
{
  const char* src =
    "type Alias is (C[U8] | None)\n"
    "class C[A]\n"
    "interface Test\n"
    "  fun z[X](nominal: C[U8], alias: Alias, param: X,\n"
    "    in_union: (U8 | U16))\n";
  TEST_COMPILE(src);
  ast_t* module = ast_nearest((ast_t*)ast_data(type_of("nominal")), TK_MODULE);
  ast_t* builtin = ast_nearest((ast_t*)ast_data(ast_child(type_of("in_union"))),
    TK_MODULE);
  ASSERT_NE((void*)NULL, module);
  ASSERT_NE((void*)NULL, builtin);
  ASSERT_NE(module, builtin);
  ASSERT_ID(TK_TYPEALIASREF, type_of("alias"));
  ASSERT_ID(TK_TYPEPARAMREF, type_of("param"));

  for(const char* name : {"nominal", "alias", "param", "in_union"})
  {
    SCOPED_TRACE(name);
    ast_t* type = ast_dup(type_of(name));
    ast_t* def_copy = NULL;

    if(ast_id(type) == TK_TYPEPARAMREF)
    {
      // A check can copy the type parameter, and then the copy isn't in a
      // module.
      ast_t* def = (ast_t*)ast_data(type);
      def_copy = ast_dup(def);
      ast_setdata(def_copy, def);
      ast_set_scope(def_copy, NULL);
      ast_setdata(type, def_copy);
    }

    // The tree that a copied type comes from can be gone.
    ast_set_scope(type, NULL);
    size_t pair = pair_table_add(table, type, type, 0);
    ast_t* sub;
    ast_t* super;
    uint32_t context;
    pair_table_get(table, pair, &sub, &super, &context);
    ast_t* expected = (ast_id(type) == TK_UNIONTYPE) ? builtin : module;
    EXPECT_EQ(expected, ast_nearest(sub, TK_MODULE));

    // The table compares its types with the next ones.
    pair_table_free(table);
    table = pair_table_new();
    ast_free_unattached(type);
    ast_free_unattached(def_copy);
  }
}

TEST_F(PairTableTest, FindDoesntAddThePair)
{
  TEST_COMPILE(TYPES);

  ASSERT_EQ(SIZE_MAX, pair_table_find(table, type_of("a"), type_of("b"), 0));
  ASSERT_EQ(0u, pair_table_add(table, type_of("a"), type_of("b"), 0));
  ASSERT_EQ(1u, pair_table_add(table, type_of("a"), type_of("u"), 0));

  ASSERT_EQ(0u, pair_table_find(table, type_of("a"), type_of("b"), 0));
  ASSERT_EQ(1u, pair_table_find(table, type_of("a"), type_of("u_swapped"), 0));
  ASSERT_EQ(SIZE_MAX, pair_table_find(table, type_of("b"), type_of("a"), 0));
  ASSERT_EQ(SIZE_MAX, pair_table_find(table, type_of("a"), type_of("b"), 1));
  ASSERT_EQ(SIZE_MAX,
    pair_table_find(table, type_of("a"), type_of("b_val"), 0));
  ASSERT_EQ(2u, pair_table_size(table));
}

TEST_F(PairTableTest, NodesOfATypeCountOnce)
{
  TEST_COMPILE(TYPES);

  ASSERT_EQ(0u, pair_table_node_count(table));
  pair_table_add(table, type_of("a"), type_of("u"), 0);
  size_t nodes = type_assume_size(type_of("a")) +
    type_assume_size(type_of("u"));
  ASSERT_EQ(nodes, pair_table_node_count(table));

  pair_table_add(table, type_of("u"), type_of("a"), 0);
  pair_table_add(table, type_of("a"), type_of("u_swapped"), 1);
  ASSERT_EQ(nodes, pair_table_node_count(table));
}

TEST_F(PairTableTest, TypeThatOnlyHasAKindIsTheSameAsItsCopy)
{
  // If it weren't, a check would add the pair again each time it needs it.
  TEST_COMPILE(TYPES);

  for(token_id id : {TK_NONE, TK_BOOL_TRUE, TK_BOOL_FALSE, TK_DONTCARETYPE,
    TK_ERRORTYPE, TK_INFERTYPE})
  {
    SCOPED_TRACE(token_id_desc(id));
    ast_t* type = ast_dup(type_of("a"));
    ast_t* arg = ast_child(ast_childidx(type, 2));
    ast_replace(&arg, ast_from(arg, id));
    size_t pair = pair_table_add(table, type, type_of("b"), 0);
    ASSERT_EQ(pair, pair_table_add(table, type, type_of("b"), 0));
    ASSERT_EQ(pair, pair_table_find(table, type, type_of("b"), 0));
    ast_free_unattached(type);
  }

  ASSERT_EQ(6u, pair_table_size(table));
}

TEST_F(PairTableTest, EachPairIsTakenOnce)
{
  TEST_COMPILE(TYPES);
  DO(add_pairs(3));

  ASSERT_EQ((std::vector<size_t>{0, 1, 2}), take_all());
  ASSERT_EQ((std::vector<size_t>{}), take_all());
}

TEST_F(PairTableTest, FailedPairBringsBackOnlyThePairsThatReliedOnIt)
{
  TEST_COMPILE(TYPES);
  DO(add_pairs(4));
  take_all();
  pair_table_rely(table, 0, 2);
  pair_table_rely(table, 1, 2);
  pair_table_rely(table, 3, 1);

  pair_table_fail(table, 2);
  std::vector<size_t> taken = take_all();
  std::sort(taken.begin(), taken.end());
  ASSERT_EQ((std::vector<size_t>{0, 1}), taken);

  ASSERT_FALSE(pair_table_holds(table, 2));
  ASSERT_TRUE(pair_table_holds(table, 0));
}

TEST_F(PairTableTest, SecondFailureChangesNothing)
{
  TEST_COMPILE(TYPES);
  DO(add_pairs(2));
  take_all();
  pair_table_rely(table, 0, 1);
  pair_table_fail(table, 1);
  take_all();

  pair_table_fail(table, 1);
  ASSERT_EQ((std::vector<size_t>{}), take_all());
  ASSERT_FALSE(pair_table_holds(table, 1));
}

TEST_F(PairTableTest, PairThatFailedNeedsNoOtherCheck)
{
  TEST_COMPILE(TYPES);
  DO(add_pairs(1));
  take_all();
  pair_table_rely(table, 0, 0);

  pair_table_fail(table, 0);
  ASSERT_EQ((std::vector<size_t>{}), take_all());
}

TEST_F(PairTableTest, FailedPairsAreNumberedInOrder)
{
  TEST_COMPILE(TYPES);
  DO(add_pairs(4));
  take_all();
  pair_table_fail(table, 2);
  pair_table_fail(table, 0);
  pair_table_fail(table, 2);

  ASSERT_EQ(0u, pair_table_fail_order(table, 2));
  ASSERT_EQ(1u, pair_table_fail_order(table, 0));
  ASSERT_EQ(SIZE_MAX, pair_table_fail_order(table, 1));
  ASSERT_EQ(SIZE_MAX, pair_table_fail_order(table, 3));
}

TEST_F(PairTableTest, PairIsMarkedOnce)
{
  TEST_COMPILE(TYPES);
  DO(add_pairs(2));

  ASSERT_TRUE(pair_table_mark(table, 1));
  ASSERT_FALSE(pair_table_mark(table, 1));
  ASSERT_TRUE(pair_table_mark(table, 0));
}

TEST_F(PairTableTest, ResultsAreTheSameInEveryOrder)
{
  TEST_COMPILE(TYPES);

  // A pair holds if all of its needs do, and a need holds if one of its
  // alternatives does. A few pairs fail for a reason of their own.
  typedef std::vector<std::vector<uint32_t>> needs_t;
  std::mt19937 random(7555);
  size_t roots[2] = {0, 0};

  for(int round = 0; round < 200; round++)
  {
    uint32_t count = 1 + (random() % 150);
    std::vector<needs_t> needs(count);
    std::vector<bool> own(count, true);

    for(uint32_t i = 0; i < count; i++)
    {
      own[i] = (random() % 15) != 0;

      needs[i].resize(random() % 4);

      for(auto& alternatives : needs[i])
      {
        for(uint32_t n = 1 + (random() % 3); n > 0; n--)
          alternatives.push_back(random() % count);
      }
    }

    // The expected results: let pairs fail until nothing changes.
    std::vector<bool> expected(count, true);

    for(bool changed = true; changed; )
    {
      changed = false;

      for(uint32_t i = 0; i < count; i++)
      {
        bool holds = own[i];

        for(auto& alternatives : needs[i])
        {
          bool any = false;

          for(uint32_t other : alternatives)
            any = any || expected[other];

          holds = holds && any;
        }

        changed = changed || (holds != expected[i]);
        expected[i] = holds;
      }
    }

    for(int order = 0; order < 3; order++)
    {
      pair_table_free(table);
      table = pair_table_new();
      ASSERT_EQ(0u, pair_table_add(table, type_of("a"), type_of("b"), 0));
      size_t pair;

      while(pair_table_next(table, &pair))
      {
        ast_t* sub;
        ast_t* super;
        uint32_t i;
        pair_table_get(table, pair, &sub, &super, &i);
        seeded_shuffle(needs[i].data(), needs[i].size(), &random);
        bool holds = own[i];

        for(auto& alternatives : needs[i])
        {
          seeded_shuffle(alternatives.data(), alternatives.size(), &random);
          bool any = false;

          for(uint32_t other : alternatives)
          {
            size_t used = pair_table_add(table, type_of("a"), type_of("b"),
              other);
            pair_table_rely(table, pair, used);
            any = pair_table_holds(table, used);

            // A check stops at the first alternative that holds.
            if(any)
              break;
          }

          holds = holds && any;
        }

        if(!holds)
          pair_table_fail(table, pair);
      }

      for(size_t i = 0; i < pair_table_size(table); i++)
      {
        ast_t* sub;
        ast_t* super;
        uint32_t number;
        pair_table_get(table, i, &sub, &super, &number);
        ASSERT_EQ(expected[number], pair_table_holds(table, i));
      }
    }

    roots[expected[0] ? 1 : 0]++;
  }

  ASSERT_LT(0u, roots[0]);
  ASSERT_LT(0u, roots[1]);
}
