#ifndef SYMTAB_H
#define SYMTAB_H

#include <platform.h>
#include "../../libponyrt/ds/hash.h"

PONY_EXTERN_C_BEGIN

typedef struct ast_t ast_t;
typedef struct errors_t errors_t;
typedef struct strtable_t strtable_t;

typedef enum
{
  SYM_NONE,
  SYM_NOCASE,
  SYM_DEFINED,
  SYM_UNDEFINED,
  SYM_CONSUMED,
  SYM_CONSUMED_SAME_EXPR,
  SYM_FFIDECL,
  SYM_ERROR
} sym_status_t;

// Layout mirrored by `struct _Symbol` in
// tools/lib/ponylang/pony_compiler/pony_compiler/_symtab.pony; keep field
// order and types in sync or FFI reads in tools will corrupt memory.
typedef struct symbol_t
{
  const char* name;
  ast_t* def;
  ast_t* nocase_def;
  sym_status_t status;
  size_t branch_count;
} symbol_t;

DECLARE_HASHMAP(symtab, symtab_t, symbol_t);

bool is_type_name(const char* name);

symtab_t* symtab_new();

symtab_t* symtab_dup(symtab_t* symtab);

void symtab_free(symtab_t* symtab);

/** Remove every definition and case-folding reference pointing to `def`.
 */
void symtab_remove_def(symtab_t* symtab, ast_t* def);

/** Remove every definition and case-folding reference pointing inside `root`.
 */
void symtab_remove_within(symtab_t* symtab, ast_t* root);

bool symtab_add(symtab_t* symtab, const char* name, ast_t* def,
  sym_status_t status, strtable_t* strtab);

bool symtab_replace(symtab_t* symtab, const char* name, ast_t* def,
  strtable_t* strtab);

ast_t* symtab_find(symtab_t* symtab, const char* name, sym_status_t* status);

/** Canonical comparison key for `name`: type names in uppercase, FFI names
 * (`@name`) with exact case, and other names in lowercase. `symtab_add` uses
 * this key to block case-colliding spellings when it differs from `name`.
 * Always returns a string interned in `strtab`.
 */
const char* symtab_name_without_case(const char* name, strtable_t* strtab);

ast_t* symtab_find_case(symtab_t* symtab, const char* name,
  sym_status_t* status, strtable_t* strtab);

sym_status_t symtab_get_status(symtab_t* symtab, const char* name);

void symtab_set_status(symtab_t* symtab, const char* name,
  sym_status_t status);

/** Store an exact-key `(def, status)` entry without collision checks or
 * `nocase_def` maintenance. Use only on status/snapshot tables, not lexical
 * scope tables.
 */
void symtab_set_status_def(symtab_t* symtab, const char* name, ast_t* def,
  sym_status_t status);

void symtab_inherit_status(symtab_t* dst, symtab_t* src);

void symtab_inherit_branch(symtab_t* dst, symtab_t* src);

/** Consolidate a SYM_UNDEFINED symbol after merging `count` non-jumping
 * branches (`sym->branch_count <= count`). For locals declared in this scope
 * (`sym->def != NULL`), ignores `outer_status` and requires `count > 0` so
 * all-jumping branches do not mark an unassigned local defined.
 */
void symtab_consolidate_branch(symbol_t* sym, size_t count,
  sym_status_t outer_status);

bool symtab_can_merge_public(symtab_t* dst, symtab_t* src, strtable_t* strtab);

bool symtab_merge_public(symtab_t* dst, symtab_t* src, strtable_t* strtab);

bool symtab_check_all_defined(symtab_t* symtab, errors_t* errors);

PONY_EXTERN_C_END

#endif
