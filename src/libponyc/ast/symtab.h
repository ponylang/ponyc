#ifndef SYMTAB_H
#define SYMTAB_H

#include <platform.h>
#include "../../libponyrt/ds/hash.h"

PONY_EXTERN_C_BEGIN

typedef struct ast_t ast_t;
typedef struct errors_t errors_t;
typedef struct strtable_t strtable_t;

// SymStati (tools/lib/ponylang/pony_compiler/pony_compiler/_symtab.pony) has
// the same values. If the two differ, its names are wrong for a status from
// here.
typedef enum
{
  SYM_NONE,
  SYM_NOCASE,
  SYM_DEFINED,
  SYM_UNDEFINED,
  SYM_CONSUMED,
  SYM_CONSUMED_SAME_EXPR,
  SYM_FFIDECL,
  SYM_ERROR,
  SYM_UNDEFINED_CONSUMED,
  SYM_UNDEFINED_CONSUMED_SAME_EXPR
} sym_status_t;

typedef struct symbol_t
{
  const char* name;
  ast_t* def;
  ast_t* nocase_def;
  sym_status_t status;
} symbol_t;

DECLARE_HASHMAP(symtab, symtab_t, symbol_t);

const char* symbol_name(symbol_t* symbol);

/** The definition of the name, or NULL if the table doesn't define this exact
 * name. Such an entry can record a status, or mark that the name is defined
 * with different case: the entry `FOO` when `Foo` is defined.
 */
ast_t* symbol_def(symbol_t* symbol);

typedef enum
{
  SYM_CONSUME_NONE = 0,
  SYM_CONSUME_SAME_EXPR = 1,
  SYM_CONSUME_FULL = 2
} sym_consume_level_t;

bool is_type_name(const char* name);

bool sym_status_is_undefined(sym_status_t status);

bool sym_status_is_consumed(sym_status_t status);

sym_status_t sym_status_make(bool undefined,
  sym_consume_level_t consume_level);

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

void symtab_set_status(symtab_t* symtab, const char* name,
  sym_status_t status);

bool symtab_can_merge_public(symtab_t* dst, symtab_t* src, strtable_t* strtab);

bool symtab_merge_public(symtab_t* dst, symtab_t* src, strtable_t* strtab);

PONY_EXTERN_C_END

#endif
