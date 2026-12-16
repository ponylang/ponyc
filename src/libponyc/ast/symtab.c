#include "symtab.h"
#include "stringtab.h"
#include "ast.h"
#include "id.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

static size_t sym_hash(symbol_t* sym)
{
  return ponyint_hash_ptr(sym->name);
}

static bool sym_cmp(symbol_t* a, symbol_t* b)
{
  return a->name == b->name;
}

static symbol_t* sym_dup(symbol_t* sym)
{
  symbol_t* s = POOL_ALLOC(symbol_t);
  memcpy(s, sym, sizeof(symbol_t));
  return s;
}

static void sym_free(symbol_t* sym)
{
  POOL_FREE(symbol_t, sym);
}

DEFINE_HASHMAP(symtab, symtab_t, symbol_t, sym_hash, sym_cmp, sym_free);

static const char* name_without_case(const char* name, strtable_t* strtab)
{
  if(is_name_ffi(name))
    return stringtab(strtab, name);

  size_t len = strlen(name) + 1;
  char* buf = (char*)ponyint_pool_alloc_size(len);

  if(is_name_type(name))
  {
    for(size_t i = 0; i < len; i++)
      buf[i] = (char)toupper(name[i]);
  } else {
    for(size_t i = 0; i < len; i++)
      buf[i] = (char)tolower(name[i]);
  }

  return stringtab_consume(strtab, buf, len);
}

symtab_t* symtab_new()
{
  symtab_t* symtab = POOL_ALLOC(symtab_t);
  symtab_init(symtab, 8);
  return symtab;
}

symtab_t* symtab_dup(symtab_t* symtab)
{
  symtab_t* n = POOL_ALLOC(symtab_t);
  symtab_init(n, symtab_size(symtab));

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
    symtab_put(n, sym_dup(sym));

  return n;
}

static void symtab_remove_matching(symtab_t* symtab, ast_t* target, bool within)
{
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if((sym->def != NULL) &&
      (within ? ast_is_within(sym->def, target) : (sym->def == target)))
    {
      sym->def = NULL;
      sym->status = SYM_NONE;
      sym->branch_count = 0;
    }

    if((sym->nocase_def != NULL) &&
      (within ? ast_is_within(sym->nocase_def, target) :
        (sym->nocase_def == target)))
      sym->nocase_def = NULL;

    if((sym->def == NULL) && (sym->nocase_def == NULL) &&
      (sym->status == SYM_NONE))
    {
      // Removing an entry shifts a later one into its slot, so look at the
      // same slot again.
      symtab_removeindex(symtab, i);
      i--;
      sym_free(sym);
    }
  }
}

void symtab_remove_def(symtab_t* symtab, ast_t* def)
{
  symtab_remove_matching(symtab, def, false);
}

void symtab_remove_within(symtab_t* symtab, ast_t* root)
{
  symtab_remove_matching(symtab, root, true);
}

void symtab_free(symtab_t* symtab)
{
  if(symtab == NULL)
    return;

  symtab_destroy(symtab);
  POOL_FREE(symtab_t, symtab);
}

const char* symtab_name_without_case(const char* name, strtable_t* strtab)
{
  return name_without_case(name, strtab);
}

bool symtab_add(symtab_t* symtab, const char* name, ast_t* def,
  sym_status_t status, strtable_t* strtab)
{
  const char* no_case = name_without_case(name, strtab);

  // Check both exact and case-folded keys before mutating so a failed add
  // leaves the table unchanged. Status-only entries (def == NULL and
  // nocase_def == NULL) belong to outer-scope variables and do not collide.
  if(no_case != name)
  {
    symbol_t s1 = {no_case, NULL, NULL, SYM_NONE, 0};
    size_t nc_index = HASHMAP_UNKNOWN;
    symbol_t* s2 = symtab_get(symtab, &s1, &nc_index);

    if((s2 != NULL) && ((s2->def != NULL) || (s2->nocase_def != NULL)))
      return false;
  }

  symbol_t ex_key = {name, NULL, NULL, SYM_NONE, 0};
  size_t ex_index = HASHMAP_UNKNOWN;
  symbol_t* ex = symtab_get(symtab, &ex_key, &ex_index);

  if((ex != NULL) && ((ex->def != NULL) || (ex->nocase_def != NULL)))
    return false;

  if(no_case != name)
  {
    symbol_t s1 = {no_case, NULL, def, SYM_NONE, 0};
    size_t nc_index = HASHMAP_UNKNOWN;
    symbol_t* s2 = symtab_get(symtab, &s1, &nc_index);

    if(s2 != NULL)
      s2->nocase_def = def;
    else
      symtab_putindex(symtab, sym_dup(&s1), nc_index);

    // Re-lookup exact slot in case inserting no_case resized the map.
    ex_index = HASHMAP_UNKNOWN;
    ex = symtab_get(symtab, &ex_key, &ex_index);
  }

  if(ex != NULL)
  {
    ex->def = def;
    ex->status = status;
    ex->branch_count = 0;
  }
  else
  {
    symbol_t s1 = {name, def, NULL, status, 0};
    symtab_putindex(symtab, sym_dup(&s1), ex_index);
  }

  return true;
}

bool symtab_replace(symtab_t* symtab, const char* name, ast_t* def,
  strtable_t* strtab)
{
  symbol_t s1 = {name, NULL, NULL, SYM_NONE, 0};
  size_t index = HASHMAP_UNKNOWN;
  symbol_t* s2 = symtab_get(symtab, &s1, &index);

  if((s2 == NULL) || (s2->def == NULL))
    return false;

  ast_t* old_def = s2->def;
  s2->def = def;

  const char* no_case = name_without_case(name, strtab);

  if(no_case != name)
  {
    symbol_t nc_key = {no_case, NULL, NULL, SYM_NONE, 0};
    size_t nc_index = HASHMAP_UNKNOWN;
    symbol_t* nc = symtab_get(symtab, &nc_key, &nc_index);

    if((nc != NULL) && (nc->nocase_def == old_def))
      nc->nocase_def = def;
  }

  return true;
}

ast_t* symtab_find(symtab_t* symtab, const char* name, sym_status_t* status)
{
  symbol_t s1 = {name, NULL, NULL, SYM_NONE, 0};
  size_t index = HASHMAP_UNKNOWN;
  symbol_t* s2 = symtab_get(symtab, &s1, &index);

  if(s2 != NULL)
  {
    if(status != NULL)
      *status = s2->status;

    return s2->def;
  }

  if(status != NULL)
    *status = SYM_NONE;

  return NULL;
}

ast_t* symtab_find_case(symtab_t* symtab, const char* name,
  sym_status_t* status, strtable_t* strtab)
{
  // Like symtab_find, but matches via name_without_case and returns
  // case-folded definitions with SYM_NOCASE.
  symbol_t s1 = {name, NULL, NULL, SYM_NONE, 0};
  size_t index = HASHMAP_UNKNOWN;
  symbol_t* s2 = symtab_get(symtab, &s1, &index);

  if(s2 != NULL)
  {
    if(s2->def != NULL)
    {
      if(status != NULL)
        *status = s2->status;

      return s2->def;
    }

    if(s2->nocase_def != NULL)
    {
      if(status != NULL)
        *status = SYM_NOCASE;

      return s2->nocase_def;
    }
  }

  const char* no_case = name_without_case(name, strtab);

  if(no_case != name)
    return symtab_find_case(symtab, no_case, status, strtab);

  if(status != NULL)
    *status = SYM_NONE;

  return NULL;
}

void symtab_set_status(symtab_t* symtab, const char* name, sym_status_t status)
{
  symbol_t s1 = {name, NULL, NULL, status, 0};
  size_t index = HASHMAP_UNKNOWN;
  symbol_t* s2 = symtab_get(symtab, &s1, &index);

  if(s2 != NULL)
  {
    // A branch count from an earlier merge doesn't describe the new status.
    s2->status = status;
    s2->branch_count = 0;
  }
  else
  {
    // didn't find it in the map but index is where we can put the
    // new one without another search
    symtab_putindex(symtab, sym_dup(&s1), index);
  }
}

void symtab_set_status_def(symtab_t* symtab, const char* name, ast_t* def,
  sym_status_t status)
{
  symbol_t s1 = {name, def, NULL, status, 0};
  size_t index = HASHMAP_UNKNOWN;
  symbol_t* s2 = symtab_get(symtab, &s1, &index);

  if(s2 != NULL)
  {
    s2->def = def;
    s2->status = status;
    s2->branch_count = 0;
  }
  else
  {
    symtab_putindex(symtab, sym_dup(&s1), index);
  }
}

void symtab_inherit_status(symtab_t* dst, symtab_t* src)
{
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;
  size_t index = HASHMAP_UNKNOWN;

  while((sym = symtab_next(src, &i)) != NULL)
  {
    // Only inherit statuses for symbols that were declared in an outer scope.
    if((sym->def != NULL) || (sym->status == SYM_NONE))
      continue;

    symbol_t* dsym = symtab_get(dst, sym, &index);

    if(dsym != NULL)
    {
      dsym->status = sym->status;
      dsym->branch_count = 0;
    } else {
      dsym = sym_dup(sym);
      dsym->nocase_def = NULL;
      symtab_putindex(dst, dsym, index);
    }
  }
}

void symtab_inherit_branch(symtab_t* dst, symtab_t* src)
{
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;
  size_t index = HASHMAP_UNKNOWN;

  while((sym = symtab_next(src, &i)) != NULL)
  {
    // Only inherit statuses for symbols that were declared in an outer scope.
    if((sym->def != NULL) || (sym->status == SYM_NONE))
      continue;

    symbol_t* dsym = symtab_get(dst, sym, &index);

    if((dsym != NULL) && (dsym->status != SYM_NONE))
    {
      if(sym->status == SYM_DEFINED)
      {
        // Treat defined as adding one to the undefined branch count.
        if(dsym->status == SYM_UNDEFINED)
          dsym->branch_count++;
      } else if(sym->status == SYM_CONSUMED) {
        // Consumed overrides everything.
        dsym->status = SYM_CONSUMED;
        dsym->branch_count = 0;
      } else if(sym->status == SYM_CONSUMED_SAME_EXPR) {
        // Consumed overrides everything.
        dsym->status = SYM_CONSUMED_SAME_EXPR;
        dsym->branch_count = 0;
      }
    } else if(dsym != NULL) {
      // Existing nocase_def-only entry with no status yet.
      if(sym->status == SYM_DEFINED)
      {
        dsym->status = SYM_UNDEFINED;
        dsym->branch_count = 1;
      } else {
        dsym->status = sym->status;
        dsym->branch_count = 0;
      }
    } else {
      dsym = sym_dup(sym);
      dsym->nocase_def = NULL;

      if(dsym->status == SYM_DEFINED)
      {
        // Treat defined as undefined with a branch count of one.
        dsym->status = SYM_UNDEFINED;
        dsym->branch_count = 1;
      }

      // didn't find it in the map but index is where we can put the
      // new one without another search
      symtab_putindex(dst, dsym, index);
    }
  }
}

void symtab_consolidate_branch(symbol_t* sym, size_t count,
  sym_status_t outer_status)
{
  pony_assert(sym != NULL);
  pony_assert(sym->status == SYM_UNDEFINED);
  pony_assert(sym->branch_count <= count);

  if(sym->def != NULL)
  {
    // Require count > 0 so an unassigned local declared in this scope stays
    // SYM_UNDEFINED when all branches jump away.
    if((count > 0) && (sym->branch_count == count))
      sym->status = SYM_DEFINED;
    else
      sym->branch_count = 0;

    return;
  }

  if((outer_status == SYM_DEFINED) || (sym->branch_count == count))
    sym->status = SYM_DEFINED;
  else
    sym->branch_count = 0;
}

bool symtab_can_merge_public(symtab_t* dst, symtab_t* src, strtable_t* strtab)
{
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(src, &i)) != NULL)
  {
    if((sym->def == NULL) ||
      is_name_private(sym->name) ||
      !strcmp(sym->name, "Main"))
      continue;

    if(symtab_find_case(dst, sym->name, NULL, strtab) != NULL)
      return false;
  }

  return true;
}

bool symtab_merge_public(symtab_t* dst, symtab_t* src, strtable_t* strtab)
{
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(src, &i)) != NULL)
  {
    if((sym->def == NULL) ||
      is_name_private(sym->name) ||
      !strcmp(sym->name, "Main"))
      continue;

    if(!symtab_add(dst, sym->name, sym->def, sym->status, strtab))
      return false;
  }

  return true;
}

bool symtab_check_all_defined(symtab_t* symtab, errors_t* errors)
{
  bool r = true;
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    // Ignore entries with a NULL def field, that means it was not declared in
    // this scope
    if(sym->def != NULL && sym->status == SYM_UNDEFINED)
    {
      ast_error(errors, sym->def,
        "Local variable %s is not assigned a value in all code paths", sym->name);
      r = false;
    }
  }

  return r;
}

void symtab_print(symtab_t* symtab)
{
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    printf("%s", sym->name);

    switch(sym->status)
    {
      case SYM_UNDEFINED:
        printf(": undefined\n");
        break;

      case SYM_DEFINED:
        printf(": defined\n");
        break;

      case SYM_CONSUMED:
        printf(": consumed\n");
        break;

      case SYM_CONSUMED_SAME_EXPR:
        printf(": consumed same expression\n");
        break;

      default:
        printf(": UNKNOWN\n");
        break;
    }
  }
}
