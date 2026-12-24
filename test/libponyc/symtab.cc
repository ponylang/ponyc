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

  // An entry on "foo" that only has a status coexists with the declaration
  // "fOo". SYM_FFIDECL is only a value that differs from the others here.
  symtab_set_status(symtab, lower, SYM_FFIDECL);
  ASSERT_TRUE(symtab_add(symtab, mixed, (ast_t*)10, SYM_DEFINED, tab));

  sym_status_t status = SYM_ERROR;
  ASSERT_EQ((ast_t*)NULL, symtab_find(symtab, lower, &status));
  ASSERT_EQ(SYM_FFIDECL, status);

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
  ASSERT_EQ(SYM_FFIDECL, status);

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

  // symtab_add updates an existing status-only entry on exact and mixed-case
  // keys, and symtab_replace returns false on status-only or nocase-only keys.
  symtab_t* st2 = symtab_new();
  symtab_set_status(st2, lower, SYM_FFIDECL);
  ASSERT_FALSE(symtab_replace(st2, lower, outside, tab));
  ASSERT_TRUE(symtab_add(st2, lower, outside, SYM_DEFINED, tab));
  status = SYM_ERROR;
  ASSERT_EQ(outside, symtab_find(st2, lower, &status));
  ASSERT_EQ(SYM_DEFINED, status);

  symtab_t* st_mixed = symtab_new();
  symtab_set_status(st_mixed, mixed, SYM_FFIDECL);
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
