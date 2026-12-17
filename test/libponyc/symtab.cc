#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>
#include <ast/symtab.h>
#include <ast/stringtab.h>

#include <stdio.h>

class SymtabTest: public testing::Test
{
protected:
  strtable_t* tab;

  void SetUp() override { tab = stringtab_new(); }
  void TearDown() override { stringtab_free(tab); }
};


TEST_F(SymtabTest, AddGet)
{
  symtab_t* symtab = symtab_new();

  ASSERT_TRUE(symtab_add(symtab, stringtab(tab, "foo"), (ast_t*)14, SYM_NONE, tab));
  ASSERT_EQ((ast_t*)14, symtab_find(symtab, stringtab(tab, "foo"), NULL));

  symtab_free(symtab);
}


TEST_F(SymtabTest, InitiallyNotPresent)
{
  symtab_t* symtab = symtab_new();

  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab, stringtab(tab, "foo"), NULL));

  symtab_free(symtab);
}


TEST_F(SymtabTest, RepeatAddBlocked)
{
  symtab_t* symtab = symtab_new();

  ASSERT_TRUE(symtab_add(symtab, stringtab(tab, "foo"), (ast_t*)14, SYM_NONE, tab));
  ASSERT_FALSE(symtab_add(symtab, stringtab(tab, "foo"), (ast_t*)15, SYM_NONE, tab));
  ASSERT_EQ((ast_t*)14, symtab_find(symtab, stringtab(tab, "foo"), NULL));

  symtab_free(symtab);
}


TEST_F(SymtabTest, AddAfterGetFail)
{
  symtab_t* symtab = symtab_new();

  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab, stringtab(tab, "foo"), NULL));
  ASSERT_TRUE(symtab_add(symtab, stringtab(tab, "foo"), (ast_t*)14, SYM_NONE, tab));
  ASSERT_EQ((ast_t*)14, symtab_find(symtab, stringtab(tab, "foo"), NULL));

  symtab_free(symtab);
}


TEST_F(SymtabTest, Multiple)
{
  symtab_t* symtab = symtab_new();

  ASSERT_TRUE(symtab_add(symtab, stringtab(tab, "foo"), (ast_t*)14, SYM_NONE, tab));
  ASSERT_TRUE(symtab_add(symtab, stringtab(tab, "bar"), (ast_t*)15, SYM_NONE, tab));
  ASSERT_TRUE(symtab_add(symtab, stringtab(tab, "wombat"), (ast_t*)16, SYM_NONE, tab));
  ASSERT_FALSE(symtab_add(symtab, stringtab(tab, "foo"), (ast_t*)17, SYM_NONE, tab));
  ASSERT_EQ((ast_t*)14, symtab_find(symtab, stringtab(tab, "foo"), NULL));
  ASSERT_EQ((ast_t*)15, symtab_find(symtab, stringtab(tab, "bar"), NULL));
  ASSERT_EQ((ast_t*)16, symtab_find(symtab, stringtab(tab, "wombat"), NULL));
  ASSERT_EQ((ast_t*)14, symtab_find(symtab, stringtab(tab, "foo"), NULL));

  symtab_free(symtab);
}


TEST_F(SymtabTest, TwoTables)
{
  symtab_t* symtab1 = symtab_new();
  symtab_t* symtab2 = symtab_new();

  ASSERT_TRUE(symtab_add(symtab1, stringtab(tab, "foo"), (ast_t*)14, SYM_NONE, tab));
  ASSERT_TRUE(symtab_add(symtab2, stringtab(tab, "bar"), (ast_t*)15, SYM_NONE, tab));

  ASSERT_EQ((ast_t*)14, symtab_find(symtab1, stringtab(tab, "foo"), NULL));
  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab1, stringtab(tab, "bar"), NULL));

  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab2, stringtab(tab, "foo"), NULL));
  ASSERT_EQ((ast_t*)15, symtab_find(symtab2, stringtab(tab, "bar"), NULL));

  symtab_free(symtab1);
  symtab_free(symtab2);
}


TEST_F(SymtabTest, Merge)
{
  symtab_t* symtab1 = symtab_new();
  symtab_t* symtab2 = symtab_new();

  ASSERT_TRUE(symtab_add(symtab1, stringtab(tab, "foo"), (ast_t*)14, SYM_NONE, tab));
  ASSERT_TRUE(symtab_add(symtab2, stringtab(tab, "bar"), (ast_t*)15, SYM_NONE, tab));

  ASSERT_EQ((ast_t*)14, symtab_find(symtab1, stringtab(tab, "foo"), NULL));
  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab1, stringtab(tab, "bar"), NULL));

  ASSERT_TRUE(symtab_merge_public(symtab1, symtab2, tab));

  ASSERT_EQ((ast_t*)14, symtab_find(symtab1, stringtab(tab, "foo"), NULL));
  ASSERT_EQ((ast_t*)15, symtab_find(symtab2, stringtab(tab, "bar"), NULL));

  ASSERT_FALSE(symtab_merge_public(symtab1, symtab2, tab));

  symtab_free(symtab1);
  symtab_free(symtab2);
}


// Interning into the same table is stable: equal strings get one canonical
// pointer. This underpins the symtab's pointer-identity comparisons.
TEST_F(SymtabTest, StringtabSameTableInternsStable)
{
  ASSERT_EQ(stringtab(tab, "foo"), stringtab(tab, "foo"));
  ASSERT_NE(stringtab(tab, "foo"), stringtab(tab, "bar"));
}


// Each table is independent: interning the same content into two different
// tables yields distinct pointers. This is the core property of the move off a
// process-global table (issue #5273) — a regression to a shared/global table
// would make these pointers equal.
TEST_F(SymtabTest, StringtabTablesAreIndependent)
{
  strtable_t* tab2 = stringtab_new();

  ASSERT_NE(stringtab(tab, "foo"), stringtab(tab2, "foo"));
  ASSERT_EQ(stringtab(tab2, "foo"), stringtab(tab2, "foo"));

  stringtab_free(tab2);
}


TEST_F(SymtabTest, RemoveDefRemovesEveryName)
{
  // Many names share one definition, so removing them shifts entries into
  // slots the removal has already passed. Every name must still go, and
  // names with another definition must stay.
  symtab_t* symtab = symtab_new();
  char name[16];

  for(int i = 0; i < 200; i++)
  {
    snprintf(name, sizeof(name), "n%d", i);
    ASSERT_TRUE(symtab_add(symtab, stringtab(tab, name), (ast_t*)14, SYM_NONE,
      tab));
  }

  for(int i = 0; i < 20; i++)
  {
    snprintf(name, sizeof(name), "k%d", i);
    ASSERT_TRUE(symtab_add(symtab, stringtab(tab, name), (ast_t*)15, SYM_NONE,
      tab));
  }

  symtab_remove_def(symtab, (ast_t*)14);

  for(int i = 0; i < 200; i++)
  {
    snprintf(name, sizeof(name), "n%d", i);
    ASSERT_EQ((ast_t*)NULL, symtab_find(symtab, stringtab(tab, name), NULL))
      << name;
    ASSERT_TRUE(symtab_add(symtab, stringtab(tab, name), (ast_t*)16, SYM_NONE,
      tab)) << name;
  }

  for(int i = 0; i < 20; i++)
  {
    snprintf(name, sizeof(name), "k%d", i);
    ASSERT_EQ((ast_t*)15, symtab_find(symtab, stringtab(tab, name), NULL))
      << name;
  }

  symtab_free(symtab);
}


TEST_F(SymtabTest, FfiNamesAreExactCase)
{
  symtab_t* symtab = symtab_new();
  const char* upper = stringtab(tab, "@FOO");
  const char* mixed = stringtab(tab, "@Foo");
  const char* lower = stringtab(tab, "@foo");
  const char* bare = stringtab(tab, "@");

  // Verify symtab_name_without_case interns uninterned FFI literals with exact
  // case, while folding non-FFI type and value names.
  ASSERT_EQ(mixed, symtab_name_without_case("@Foo", tab));
  ASSERT_EQ(lower, symtab_name_without_case("@foo", tab));
  ASSERT_EQ(upper, symtab_name_without_case("@FOO", tab));
  ASSERT_EQ(bare, symtab_name_without_case("@", tab));
  ASSERT_EQ(stringtab(tab, "FOO"), symtab_name_without_case("Foo", tab));
  ASSERT_EQ(stringtab(tab, "foobar"), symtab_name_without_case("fooBar", tab));

  ASSERT_TRUE(symtab_add(symtab, mixed, (ast_t*)14, SYM_FFIDECL, tab));

  sym_status_t status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab, lower, &status));
  ASSERT_EQ(SYM_NONE, status);

  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find_case(symtab, lower, &status, tab));
  ASSERT_EQ(SYM_NONE, status);

  ASSERT_TRUE(symtab_add(symtab, lower, (ast_t*)15, SYM_FFIDECL, tab));

  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find_case(symtab, upper, &status, tab));
  ASSERT_EQ(SYM_NONE, status);

  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)14, symtab_find_case(symtab, mixed, &status, tab));
  ASSERT_EQ(SYM_FFIDECL, status);

  ASSERT_TRUE(symtab_add(symtab, upper, (ast_t*)16, SYM_FFIDECL, tab));
  ASSERT_TRUE(symtab_add(symtab, bare, (ast_t*)17, SYM_FFIDECL, tab));
  ASSERT_FALSE(symtab_add(symtab, mixed, (ast_t*)18, SYM_FFIDECL, tab));

  ASSERT_EQ((ast_t*)14, symtab_find(symtab, mixed, &status));
  ASSERT_EQ(SYM_FFIDECL, status);
  ASSERT_EQ((ast_t*)15, symtab_find(symtab, lower, &status));
  ASSERT_EQ(SYM_FFIDECL, status);
  ASSERT_EQ((ast_t*)16, symtab_find(symtab, upper, &status));
  ASSERT_EQ(SYM_FFIDECL, status);
  ASSERT_EQ((ast_t*)17, symtab_find(symtab, bare, &status));
  ASSERT_EQ(SYM_FFIDECL, status);

  ASSERT_TRUE(symtab_add(symtab, stringtab(tab, "Foo"), (ast_t*)20, SYM_NONE,
    tab));
  ASSERT_FALSE(symtab_add(symtab, stringtab(tab, "FOO"), (ast_t*)21, SYM_NONE,
    tab));
  ASSERT_TRUE(symtab_add(symtab, stringtab(tab, "fooBar"), (ast_t*)22, SYM_NONE,
    tab));
  ASSERT_FALSE(symtab_add(symtab, stringtab(tab, "foobar"), (ast_t*)23,
    SYM_NONE, tab));

  symtab_free(symtab);
}


TEST_F(SymtabTest, NocaseCoexistsWithStatusAndReplaceAndRemoveWithin)
{
  symtab_t* symtab = symtab_new();
  const char* lower = stringtab(tab, "foo");
  const char* mixed = stringtab(tab, "fOo");

  // Outer status entry on "foo" coexists with local declaration "fOo".
  symtab_set_status(symtab, lower, SYM_CONSUMED);
  ASSERT_TRUE(symtab_add(symtab, mixed, (ast_t*)10, SYM_DEFINED, tab));

  sym_status_t status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab, lower, &status));
  ASSERT_EQ(SYM_CONSUMED, status);

  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)10, symtab_find_case(symtab, lower, &status, tab));
  ASSERT_EQ(SYM_NOCASE, status);

  // symtab_replace updates both exact def and companion nocase_def.
  ASSERT_TRUE(symtab_replace(symtab, mixed, (ast_t*)11, tab));
  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)11, symtab_find(symtab, mixed, &status));
  ASSERT_EQ(SYM_DEFINED, status);
  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)11, symtab_find_case(symtab, lower, &status, tab));
  ASSERT_EQ(SYM_NOCASE, status);

  // symtab_remove_def clears both exact and nocase_def while keeping status.
  symtab_remove_def(symtab, (ast_t*)11);
  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab, mixed, NULL));
  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find_case(symtab, lower, &status, tab));
  ASSERT_EQ(SYM_NONE, status);
  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab, lower, &status));
  ASSERT_EQ(SYM_CONSUMED, status);

  // symtab_remove_within removes both exact and nocase_def inside a subtree.
  ast_t* root = ast_blank(TK_SEQ);
  ast_t* inside = ast_blank(TK_LET);
  ast_t* outside = ast_blank(TK_LET);
  ast_add(root, inside);
  const char* bar_mixed = stringtab(tab, "bAr");
  const char* bar_lower = stringtab(tab, "bar");
  const char* baz_mixed = stringtab(tab, "bAz");
  const char* baz_lower = stringtab(tab, "baz");
  ASSERT_TRUE(symtab_add(symtab, bar_mixed, inside, SYM_DEFINED, tab));
  ASSERT_TRUE(symtab_add(symtab, baz_mixed, outside, SYM_DEFINED, tab));

  symtab_remove_within(symtab, root);
  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab, bar_mixed, NULL));
  ASSERT_EQ((ast_t*)NULL, symtab_find_case(symtab, bar_lower, NULL, tab));
  ASSERT_EQ(outside, symtab_find(symtab, baz_mixed, NULL));
  ASSERT_EQ(outside, symtab_find_case(symtab, baz_lower, NULL, tab));

  // symtab_inherit_branch promotes a nocase_def-only entry (status == SYM_NONE)
  // across two defining branches.
  symtab_t* dst = symtab_new();
  symtab_t* br1 = symtab_new();
  symtab_t* br2 = symtab_new();
  ASSERT_TRUE(symtab_add(dst, mixed, outside, SYM_DEFINED, tab));
  symtab_set_status(br1, lower, SYM_DEFINED);
  symtab_set_status(br2, lower, SYM_DEFINED);
  symtab_inherit_branch(dst, br1);
  symtab_inherit_branch(dst, br2);

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;
  bool found_lower = false;
  while((sym = symtab_next(dst, &i)) != NULL)
  {
    if(sym->name == lower)
    {
      found_lower = true;
      ASSERT_EQ((ast_t*)NULL, sym->def);
      ASSERT_EQ(outside, sym->nocase_def);
      ASSERT_EQ(SYM_UNDEFINED, sym->status);
      ASSERT_EQ((size_t)2, sym->branch_count);
    }
  }
  ASSERT_TRUE(found_lower);

  symtab_free(br1);
  symtab_free(br2);
  symtab_free(dst);

  // symtab_inherit_status and symtab_inherit_branch clear nocase_def when
  // copying a status-bearing entry from src.
  symtab_t* src_both = symtab_new();
  symtab_t* dst_status = symtab_new();
  symtab_t* dst_branch = symtab_new();
  symtab_set_status(src_both, lower, SYM_CONSUMED);
  ASSERT_TRUE(symtab_add(src_both, mixed, outside, SYM_DEFINED, tab));

  symtab_inherit_status(dst_status, src_both);
  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find(dst_status, lower, &status));
  ASSERT_EQ(SYM_CONSUMED, status);
  ASSERT_EQ((ast_t*)NULL, symtab_find_case(dst_status, lower, NULL, tab));

  symtab_inherit_branch(dst_branch, src_both);
  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find(dst_branch, lower, &status));
  ASSERT_EQ(SYM_UNDEFINED_CONSUMED, status);
  ASSERT_EQ((ast_t*)NULL, symtab_find_case(dst_branch, lower, NULL, tab));

  symtab_free(src_both);
  symtab_free(dst_status);
  symtab_free(dst_branch);

  // symtab_inherit_branch with SYM_CONSUMED into a nocase_def-only dst entry
  // preserves nocase_def and records SYM_UNDEFINED_CONSUMED (branch_count 1).
  symtab_t* dst_cons = symtab_new();
  symtab_t* src_cons = symtab_new();
  ASSERT_TRUE(symtab_add(dst_cons, mixed, outside, SYM_DEFINED, tab));
  symtab_set_status(src_cons, lower, SYM_CONSUMED);
  symtab_inherit_branch(dst_cons, src_cons);
  status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find(dst_cons, lower, &status));
  ASSERT_EQ(SYM_UNDEFINED_CONSUMED, status);
  ASSERT_EQ(outside, symtab_find_case(dst_cons, lower, NULL, tab));
  symbol_t cons_probe = {lower, NULL, NULL, SYM_NONE, 0};
  size_t cons_idx = HASHMAP_UNKNOWN;
  symbol_t* cons_sym = symtab_get(dst_cons, &cons_probe, &cons_idx);
  ASSERT_NE((symbol_t*)NULL, cons_sym);
  ASSERT_EQ((size_t)1, cons_sym->branch_count);
  symtab_consolidate_branch(cons_sym, 2, SYM_DEFINED);
  ASSERT_EQ(SYM_CONSUMED, cons_sym->status);
  ASSERT_EQ((size_t)0, cons_sym->branch_count);
  symtab_free(dst_cons);
  symtab_free(src_cons);

  // symtab_add updates an existing status-only entry on exact and mixed-case
  // keys, and symtab_replace returns false on status-only or nocase-only keys.
  symtab_t* st2 = symtab_new();
  symtab_set_status(st2, lower, SYM_CONSUMED);
  ASSERT_FALSE(symtab_replace(st2, lower, outside, tab));
  ASSERT_TRUE(symtab_add(st2, lower, outside, SYM_DEFINED, tab));
  status = SYM_ERROR;
  ASSERT_EQ(outside, symtab_find(st2, lower, &status));
  ASSERT_EQ(SYM_DEFINED, status);

  symtab_t* st_mixed = symtab_new();
  symtab_set_status(st_mixed, mixed, SYM_CONSUMED);
  ASSERT_TRUE(symtab_add(st_mixed, mixed, outside, SYM_DEFINED, tab));
  status = SYM_ERROR;
  ASSERT_EQ(outside, symtab_find(st_mixed, mixed, &status));
  ASSERT_EQ(SYM_DEFINED, status);
  ASSERT_EQ(outside, symtab_find_case(st_mixed, lower, NULL, tab));
  symtab_free(st_mixed);

  symtab_t* st3 = symtab_new();
  ASSERT_TRUE(symtab_add(st3, mixed, outside, SYM_DEFINED, tab));
  ASSERT_FALSE(symtab_replace(st3, lower, (ast_t*)12, tab));
  ASSERT_EQ(outside, symtab_find_case(st3, lower, NULL, tab));
  symtab_free(st2);
  symtab_free(st3);

  // ast_dup_closed remaps sym->nocase_def onto the copied declaration so the
  // copy does not dangle after the original subtree is freed.
  ast_t* orig_seq = ast_blank(TK_SEQ);
  ast_scope(orig_seq);
  ast_t* orig_let = ast_blank(TK_LET);
  ast_add(orig_seq, orig_let);
  ASSERT_TRUE(symtab_add(ast_get_symtab(orig_seq), mixed, orig_let,
    SYM_DEFINED, tab));
  ast_t* copy_seq = ast_dup_closed(orig_seq);
  ast_t* copy_let = ast_child(copy_seq);
  ASSERT_NE(orig_let, copy_let);
  ast_free_unattached(orig_seq);
  status = SYM_ERROR;
  ASSERT_EQ(copy_let,
    symtab_find_case(ast_get_symtab(copy_seq), lower, &status, tab));
  ASSERT_EQ(SYM_NOCASE, status);
  ast_free_unattached(copy_seq);

  ast_free_unattached(root);
  ast_free_unattached(outside);
  symtab_free(symtab);
}

TEST_F(SymtabTest, BranchConsolidateUndefinedAndConsumed)
{
  const char* k = stringtab(tab, "k");

  // Partial consume on outer SYM_UNDEFINED.
  {
    symtab_t* dst = symtab_new();
    symtab_t* br = symtab_new();
    symtab_set_status(br, k, SYM_CONSUMED);
    symtab_inherit_branch(dst, br);

    symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
    size_t idx = HASHMAP_UNKNOWN;
    symbol_t* sym = symtab_get(dst, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, sym);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym->status);
    ASSERT_EQ((size_t)1, sym->branch_count);

    symtab_consolidate_branch(sym, 2, SYM_UNDEFINED);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym->status);
    ASSERT_EQ((size_t)0, sym->branch_count);

    symtab_free(br);
    symtab_free(dst);
  }

  // Partial consume on outer SYM_DEFINED or SYM_NONE.
  {
    sym_status_t outers[] = {SYM_DEFINED, SYM_NONE};

    for(size_t j = 0; j < 2; j++)
    {
      symtab_t* dst = symtab_new();
      symtab_t* br = symtab_new();
      symtab_set_status(br, k, SYM_CONSUMED);
      symtab_inherit_branch(dst, br);

      symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
      size_t idx = HASHMAP_UNKNOWN;
      symbol_t* sym = symtab_get(dst, &probe, &idx);
      ASSERT_NE((symbol_t*)NULL, sym);

      symtab_consolidate_branch(sym, 2, outers[j]);
      ASSERT_EQ(SYM_CONSUMED, sym->status);
      ASSERT_EQ((size_t)0, sym->branch_count);

      symtab_free(br);
      symtab_free(dst);
    }
  }

  // All branches assign with one consuming on outer SYM_UNDEFINED.
  {
    symtab_t* dst = symtab_new();
    symtab_t* br1 = symtab_new();
    symtab_t* br2 = symtab_new();
    symtab_set_status(br1, k, SYM_CONSUMED);
    symtab_set_status(br2, k, SYM_DEFINED);
    symtab_inherit_branch(dst, br1);
    symtab_inherit_branch(dst, br2);

    symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
    size_t idx = HASHMAP_UNKNOWN;
    symbol_t* sym = symtab_get(dst, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, sym);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym->status);
    ASSERT_EQ((size_t)2, sym->branch_count);

    symtab_consolidate_branch(sym, 2, SYM_UNDEFINED);
    ASSERT_EQ(SYM_CONSUMED, sym->status);
    ASSERT_EQ((size_t)0, sym->branch_count);

    symtab_free(br1);
    symtab_free(br2);
    symtab_free(dst);
  }

  // SYM_CONSUMED_SAME_EXPR merged first, then combined and consolidated.
  {
    symtab_t* dst = symtab_new();
    symtab_t* br1 = symtab_new();
    symtab_t* br2 = symtab_new();
    symtab_set_status(br1, k, SYM_CONSUMED_SAME_EXPR);
    symtab_set_status(br2, k, SYM_CONSUMED);
    symtab_inherit_branch(dst, br1);

    symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
    size_t idx = HASHMAP_UNKNOWN;
    symbol_t* sym = symtab_get(dst, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, sym);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED_SAME_EXPR, sym->status);
    ASSERT_TRUE(sym_status_is_undefined(sym->status));
    ASSERT_TRUE(sym_status_is_consumed(sym->status));
    ASSERT_FALSE(sym_status_is_consumed_full(sym->status));
    ASSERT_EQ(SYM_CONSUME_SAME_EXPR, sym_status_consume_level(sym->status));
    ASSERT_EQ((size_t)1, sym->branch_count);

    symtab_inherit_branch(dst, br2);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym->status);
    ASSERT_TRUE(sym_status_is_consumed_full(sym->status));
    ASSERT_EQ(SYM_CONSUME_FULL, sym_status_consume_level(sym->status));
    ASSERT_EQ((size_t)2, sym->branch_count);

    symtab_consolidate_branch(sym, 2, SYM_UNDEFINED);
    ASSERT_EQ(SYM_CONSUMED, sym->status);
    ASSERT_EQ((size_t)0, sym->branch_count);

    symtab_free(br1);
    symtab_free(br2);
    symtab_free(dst);
  }

  // Partial SYM_UNDEFINED_CONSUMED_SAME_EXPR against outer statuses.
  {
    sym_status_t outers[] = {
      SYM_UNDEFINED, SYM_UNDEFINED_CONSUMED, SYM_CONSUMED
    };
    sym_status_t expected[] = {
      SYM_UNDEFINED_CONSUMED_SAME_EXPR, SYM_UNDEFINED_CONSUMED, SYM_CONSUMED
    };

    for(size_t j = 0; j < 3; j++)
    {
      symtab_t* dst = symtab_new();
      symtab_t* br = symtab_new();
      symtab_set_status(br, k, SYM_CONSUMED_SAME_EXPR);
      symtab_inherit_branch(dst, br);

      symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
      size_t idx = HASHMAP_UNKNOWN;
      symbol_t* sym = symtab_get(dst, &probe, &idx);
      ASSERT_NE((symbol_t*)NULL, sym);
      ASSERT_EQ(SYM_UNDEFINED_CONSUMED_SAME_EXPR, sym->status);

      symtab_consolidate_branch(sym, 2, outers[j]);
      ASSERT_EQ(expected[j], sym->status);
      ASSERT_EQ((size_t)0, sym->branch_count);

      symtab_free(br);
      symtab_free(dst);
    }

    // All branches assign with same-expr consume: outer full consume must not
    // leak into merged_cons when all_branches is true.
    {
      symtab_t* dst = symtab_new();
      symtab_t* br1 = symtab_new();
      symtab_t* br2 = symtab_new();
      symtab_set_status(br1, k, SYM_CONSUMED_SAME_EXPR);
      symtab_set_status(br2, k, SYM_DEFINED);
      symtab_inherit_branch(dst, br1);
      symtab_inherit_branch(dst, br2);

      symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
      size_t idx = HASHMAP_UNKNOWN;
      symbol_t* sym = symtab_get(dst, &probe, &idx);
      ASSERT_NE((symbol_t*)NULL, sym);
      ASSERT_EQ(SYM_UNDEFINED_CONSUMED_SAME_EXPR, sym->status);
      ASSERT_EQ((size_t)2, sym->branch_count);

      symtab_consolidate_branch(sym, 2, SYM_UNDEFINED_CONSUMED);
      ASSERT_EQ(SYM_CONSUMED_SAME_EXPR, sym->status);
      ASSERT_EQ((size_t)0, sym->branch_count);

      symtab_free(br1);
      symtab_free(br2);
      symtab_free(dst);
    }
  }

  // Partial assign with outer SYM_UNDEFINED_CONSUMED preserves consume level.
  {
    symtab_t* dst = symtab_new();
    symtab_t* br = symtab_new();
    symtab_set_status(br, k, SYM_DEFINED);
    symtab_inherit_branch(dst, br);

    symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
    size_t idx = HASHMAP_UNKNOWN;
    symbol_t* sym = symtab_get(dst, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, sym);

    symtab_consolidate_branch(sym, 2, SYM_UNDEFINED_CONSUMED);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym->status);
    ASSERT_EQ((size_t)0, sym->branch_count);

    symtab_free(br);
    symtab_free(dst);
  }

  // Incoming undefined branch statuses do not increment branch_count.
  {
    symtab_t* dst = symtab_new();
    const char* mixed = stringtab(tab, "K");
    ast_t* nocase_def = ast_blank(TK_LET);
    ASSERT_TRUE(symtab_add(dst, mixed, nocase_def, SYM_DEFINED, tab));

    symtab_merge_branch_status(dst, k, SYM_UNDEFINED);
    symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
    size_t idx = HASHMAP_UNKNOWN;
    symbol_t* sym = symtab_get(dst, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, sym);
    ASSERT_EQ(SYM_UNDEFINED, sym->status);
    ASSERT_EQ((size_t)0, sym->branch_count);

    symtab_merge_branch_status(dst, k, SYM_UNDEFINED_CONSUMED);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym->status);
    ASSERT_EQ((size_t)0, sym->branch_count);

    symtab_t* dst_empty = symtab_new();
    symtab_merge_branch_status(dst_empty, k, SYM_UNDEFINED_CONSUMED);
    idx = HASHMAP_UNKNOWN;
    symbol_t* sym_empty = symtab_get(dst_empty, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, sym_empty);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym_empty->status);
    ASSERT_EQ((size_t)0, sym_empty->branch_count);

    symtab_free(dst_empty);
    symtab_free(dst);
    ast_free_unattached(nocase_def);
  }

  // Local (def != NULL) consolidation for pre-branch defined vs undefined.
  {
    ast_t* local_def = ast_blank(TK_VAR);
    symtab_t* dst_def = symtab_new();
    symtab_t* br_cons = symtab_new();
    symtab_t* br_def = symtab_new();
    ASSERT_TRUE(symtab_add(dst_def, k, local_def, SYM_DEFINED, tab));
    symtab_set_status(br_cons, k, SYM_CONSUMED);
    symtab_set_status(br_def, k, SYM_DEFINED);
    symtab_inherit_branch(dst_def, br_cons);

    symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
    size_t idx = HASHMAP_UNKNOWN;
    symbol_t* sym_def = symtab_get(dst_def, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, sym_def);
    ASSERT_EQ(SYM_CONSUMED, sym_def->status);
    ASSERT_EQ((size_t)0, sym_def->branch_count);

    symtab_t* dst_undef = symtab_new();
    ASSERT_TRUE(symtab_add(dst_undef, k, local_def, SYM_UNDEFINED, tab));
    symtab_inherit_branch(dst_undef, br_cons);
    idx = HASHMAP_UNKNOWN;
    symbol_t* sym_undef = symtab_get(dst_undef, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, sym_undef);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym_undef->status);
    ASSERT_EQ((size_t)1, sym_undef->branch_count);
    symtab_consolidate_branch(sym_undef, 2, SYM_NONE);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym_undef->status);
    ASSERT_EQ((size_t)0, sym_undef->branch_count);

    symtab_consolidate_branch(sym_undef, 0, SYM_NONE);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym_undef->status);
    ASSERT_EQ((size_t)0, sym_undef->branch_count);

    symtab_t* dst_all = symtab_new();
    ASSERT_TRUE(symtab_add(dst_all, k, local_def, SYM_UNDEFINED, tab));
    symtab_inherit_branch(dst_all, br_cons);
    symtab_inherit_branch(dst_all, br_def);
    idx = HASHMAP_UNKNOWN;
    symbol_t* sym_all = symtab_get(dst_all, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, sym_all);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, sym_all->status);
    ASSERT_EQ((size_t)2, sym_all->branch_count);
    symtab_consolidate_branch(sym_all, 2, SYM_NONE);
    ASSERT_EQ(SYM_CONSUMED, sym_all->status);
    ASSERT_EQ((size_t)0, sym_all->branch_count);

    symtab_free(br_cons);
    symtab_free(br_def);
    symtab_free(dst_def);
    symtab_free(dst_undef);
    symtab_free(dst_all);
    ast_free_unattached(local_def);
  }

  // symtab_inherit_status zeroes branch_count on insert and update.
  {
    symtab_t* src = symtab_new();
    symtab_t* dst = symtab_new();
    symtab_merge_branch_status(src, k, SYM_DEFINED);

    symbol_t probe = {k, NULL, NULL, SYM_NONE, 0};
    size_t idx = HASHMAP_UNKNOWN;
    symbol_t* src_sym = symtab_get(src, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, src_sym);
    ASSERT_EQ((size_t)1, src_sym->branch_count);

    symtab_inherit_status(dst, src);
    idx = HASHMAP_UNKNOWN;
    symbol_t* dst_sym = symtab_get(dst, &probe, &idx);
    ASSERT_NE((symbol_t*)NULL, dst_sym);
    ASSERT_EQ((size_t)0, dst_sym->branch_count);

    symtab_merge_branch_status(dst, k, SYM_DEFINED);
    ASSERT_EQ((size_t)1, dst_sym->branch_count);
    symtab_inherit_status(dst, src);
    ASSERT_EQ((size_t)0, dst_sym->branch_count);

    symtab_free(src);
    symtab_free(dst);
  }
}

TEST_F(SymtabTest, ConsolidateZeroBranchesOuterScope)
{
  const char* k = stringtab(tab, "k");

  {
    const sym_status_t outers[] = {
      SYM_UNDEFINED,
      SYM_UNDEFINED_CONSUMED,
      SYM_UNDEFINED_CONSUMED_SAME_EXPR,
      SYM_DEFINED,
      SYM_CONSUMED,
      SYM_CONSUMED_SAME_EXPR,
      SYM_NONE
    };
    const sym_status_t expected[] = {
      SYM_UNDEFINED,
      SYM_UNDEFINED_CONSUMED,
      SYM_UNDEFINED_CONSUMED_SAME_EXPR,
      SYM_DEFINED,
      SYM_CONSUMED,
      SYM_CONSUMED_SAME_EXPR,
      SYM_UNDEFINED
    };

    for(size_t i = 0; i < sizeof(outers) / sizeof(outers[0]); i++)
    {
      symbol_t sym = {k, NULL, NULL, SYM_UNDEFINED, 0};
      symtab_consolidate_branch(&sym, 0, outers[i]);
      ASSERT_EQ(expected[i], sym.status) << "outer index " << i;
      ASSERT_EQ((size_t)0, sym.branch_count);
    }
  }

  {
    symbol_t s1 = {k, NULL, NULL, SYM_UNDEFINED_CONSUMED_SAME_EXPR, 0};
    symtab_consolidate_branch(&s1, 0, SYM_UNDEFINED);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED_SAME_EXPR, s1.status);

    symbol_t s2 = {k, NULL, NULL, SYM_UNDEFINED_CONSUMED_SAME_EXPR, 0};
    symtab_consolidate_branch(&s2, 0, SYM_UNDEFINED_CONSUMED);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, s2.status);

    symbol_t s3 = {k, NULL, NULL, SYM_UNDEFINED_CONSUMED_SAME_EXPR, 0};
    symtab_consolidate_branch(&s3, 0, SYM_DEFINED);
    ASSERT_EQ(SYM_CONSUMED_SAME_EXPR, s3.status);

    symbol_t s4 = {k, NULL, NULL, SYM_UNDEFINED_CONSUMED_SAME_EXPR, 0};
    symtab_consolidate_branch(&s4, 0, SYM_CONSUMED);
    ASSERT_EQ(SYM_CONSUMED, s4.status);

    symbol_t s5 = {k, NULL, NULL, SYM_UNDEFINED_CONSUMED_SAME_EXPR, 0};
    symtab_consolidate_branch(&s5, 0, SYM_NONE);
    ASSERT_EQ(SYM_CONSUMED_SAME_EXPR, s5.status);

    symbol_t s6 = {k, NULL, NULL, SYM_UNDEFINED_CONSUMED, 0};
    symtab_consolidate_branch(&s6, 0, SYM_UNDEFINED);
    ASSERT_EQ(SYM_UNDEFINED_CONSUMED, s6.status);

    symbol_t s7 = {k, NULL, NULL, SYM_UNDEFINED_CONSUMED, 0};
    symtab_consolidate_branch(&s7, 0, SYM_DEFINED);
    ASSERT_EQ(SYM_CONSUMED, s7.status);

    symbol_t s8 = {k, NULL, NULL, SYM_UNDEFINED_CONSUMED, 0};
    symtab_consolidate_branch(&s8, 0, SYM_CONSUMED_SAME_EXPR);
    ASSERT_EQ(SYM_CONSUMED, s8.status);

    symbol_t s9 = {k, NULL, NULL, SYM_UNDEFINED_CONSUMED, 0};
    symtab_consolidate_branch(&s9, 0, SYM_NONE);
    ASSERT_EQ(SYM_CONSUMED, s9.status);
  }

  {
    symbol_t p1 = {k, NULL, NULL, SYM_UNDEFINED, 1};
    symtab_consolidate_branch(&p1, 2, SYM_CONSUMED);
    ASSERT_EQ(SYM_UNDEFINED, p1.status);
    ASSERT_EQ((size_t)0, p1.branch_count);

    symbol_t p2 = {k, NULL, NULL, SYM_UNDEFINED, 1};
    symtab_consolidate_branch(&p2, 2, SYM_CONSUMED_SAME_EXPR);
    ASSERT_EQ(SYM_UNDEFINED, p2.status);
    ASSERT_EQ((size_t)0, p2.branch_count);
  }
}
