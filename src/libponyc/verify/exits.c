#include "exits.h"
#include "../expr/call.h"
#include "../pass/sugar.h"
#include "../pass/traits.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

#define EXITS_OF_LOOP (EXIT_BREAK | EXIT_BREAK_VALUE | EXIT_CONTINUE)

typedef struct exits_entry_t
{
  ast_t* ast;
  // Whether `exits` is set.
  bool known;
  uint32_t exits;
  // Set by exits_of for the expression around `ast`.
  bool never_runs;
} exits_entry_t;

static size_t entry_hash(exits_entry_t* e)
{
  return ponyint_hash_ptr(e->ast);
}

static bool entry_cmp(exits_entry_t* a, exits_entry_t* b)
{
  return a->ast == b->ast;
}

static void entry_free(exits_entry_t* e)
{
  POOL_FREE(exits_entry_t, e);
}

DECLARE_HASHMAP(exits_map, exits_map_t, exits_entry_t);

DEFINE_HASHMAP(exits_map, exits_map_t, exits_entry_t, entry_hash, entry_cmp,
  entry_free);

struct exits_memo_t
{
  exits_map_t map;
};

void exits_memo_free(exits_memo_t** memo)
{
  if(*memo == NULL)
    return;

  exits_map_destroy(&(*memo)->map);
  POOL_FREE(exits_memo_t, *memo);
  *memo = NULL;
}

static exits_entry_t* find_entry(exits_ctx_t* ctx, ast_t* ast, bool add)
{
  if(*ctx->memo == NULL)
  {
    *ctx->memo = POOL_ALLOC(exits_memo_t);
    memset(*ctx->memo, 0, sizeof(exits_memo_t));
  }

  exits_entry_t key;
  key.ast = ast;
  size_t index = HASHMAP_UNKNOWN;
  exits_entry_t* e = exits_map_get(&(*ctx->memo)->map, &key, &index);

  if((e == NULL) && add)
  {
    e = POOL_ALLOC(exits_entry_t);
    memset(e, 0, sizeof(exits_entry_t));
    e->ast = ast;
    exits_map_putindex(&(*ctx->memo)->map, e, index);
  }

  return e;
}

// The exits of `part` if it runs. Otherwise records that it never does, and
// returns no exits.
static uint32_t exits_if(exits_ctx_t* ctx, bool runs, ast_t* part)
{
  if(runs)
    return exits_of(ctx, part);

  find_entry(ctx, part, true)->never_runs = true;
  return 0;
}

// Adds `part`, which runs after the code that can end with `exits`.
static void exits_then(exits_ctx_t* ctx, uint32_t* exits, ast_t* part)
{
  bool runs = (*exits & EXIT_COMPLETES) != 0;
  uint32_t next = exits_if(ctx, runs, part);

  if(runs)
    *exits = (*exits & ~(uint32_t)EXIT_COMPLETES) | next;
}

static uint32_t exits_in_order(exits_ctx_t* ctx, ast_t* ast)
{
  uint32_t exits = EXIT_COMPLETES;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    exits_then(ctx, &exits, child);

  return exits;
}

// An expression that ends with `exit` after its value.
static uint32_t exits_jump(exits_ctx_t* ctx, ast_t* ast, uint32_t exit)
{
  uint32_t exits = exits_in_order(ctx, ast);

  if((exits & EXIT_COMPLETES) != 0)
    exits = (exits & ~(uint32_t)EXIT_COMPLETES) | exit;

  return exits;
}

// The order must match codegen/gencall.c (gen_call_maybe_narrow and
// special_case_operator) and sc_walk_call in shortcircuit.c. If it doesn't,
// code that runs can count as code that never does, and ponyc accepts a use of
// a consumed field.
static uint32_t exits_call(exits_ctx_t* ctx, ast_t* ast)
{
  AST_GET_CHILDREN(ast, lhs, positional, named);
  strtable_t* strtab = ctx->opt->strtab;
  ast_t* receiver = is_method_ref(lhs) ?
    ast_child(method_ref_unqualified(lhs)) : lhs;
  uint32_t exits = EXIT_COMPLETES;

  if(ast_has_annotation(ast, SHORT_CIRCUIT_ANNOTATION, strtab))
  {
    // The call can complete without its right operand.
    exits_then(ctx, &exits, receiver);
    uint32_t skipped = exits;
    exits_then(ctx, &exits, ast_child(positional));
    return exits | skipped;
  }

  bool infix = ast_has_annotation(ast, INFIX_BINOP_ANNOTATION, strtab);

  if(infix)
    exits_then(ctx, &exits, receiver);

  if(ast_id(named) == TK_ARGORDER)
  {
    for(ast_t* ord = ast_child(named); ord != NULL; ord = ast_sibling(ord))
      exits_then(ctx, &exits,
        ast_childidx(positional, (size_t)ast_int(ord)->low));
  }
  else
  {
    for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
    {
      if(!arg_is_omitted(arg, strtab))
        exits_then(ctx, &exits, arg);
    }
  }

  if(!infix)
    exits_then(ctx, &exits, receiver);

  // The default arguments run last.
  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    if(arg_is_omitted(arg, strtab))
      exits_then(ctx, &exits, arg);
  }

  if(is_error_point(ast) && ((exits & EXIT_COMPLETES) != 0))
    exits |= EXIT_ERROR;

  return exits;
}

static uint32_t exits_match(exits_ctx_t* ctx, ast_t* ast)
{
  AST_GET_CHILDREN(ast, operand, cases, else_clause);
  uint32_t exits = exits_of(ctx, operand);
  bool reached = (exits & EXIT_COMPLETES) != 0;
  exits &= ~(uint32_t)EXIT_COMPLETES;

  for(ast_t* c = ast_child(cases); c != NULL; c = ast_sibling(c))
  {
    if(!reached)
    {
      find_entry(ctx, c, true)->never_runs = true;
      continue;
    }

    AST_GET_CHILDREN(c, pattern, guard, body);
    uint32_t case_exits = exits_of(ctx, pattern);
    exits_then(ctx, &case_exits, guard);

    // A case with a pattern can fail before its guard runs, or partway through
    // its pattern.
    if(ast_id(pattern) == TK_NONE)
      reached = (ast_id(guard) != TK_NONE) &&
        ((case_exits & EXIT_COMPLETES) != 0);

    exits_then(ctx, &case_exits, body);
    exits |= case_exits;
  }

  uint32_t else_exits = exits_if(ctx, reached, else_clause);

  // Without an else clause, the cases cover every value.
  if(ast_id(else_clause) != TK_NONE)
    exits |= else_exits;

  return exits;
}

static uint32_t exits_try(exits_ctx_t* ctx, ast_t* ast)
{
  AST_GET_CHILDREN(ast, body, else_clause, then_clause);
  uint32_t exits = exits_of(ctx, body);
  bool raises = (exits & EXIT_ERROR) != 0;
  exits = (exits & ~(uint32_t)EXIT_ERROR) |
    exits_if(ctx, raises, else_clause);

  // The then clause runs before each exit. If it doesn't complete, its own
  // exits replace that exit.
  uint32_t then_exits = exits_if(ctx, exits != 0, then_clause);

  if((then_exits & EXIT_COMPLETES) == 0)
    return then_exits;

  return exits | (then_exits & ~(uint32_t)EXIT_COMPLETES);
}

static uint32_t exits_disposing(exits_ctx_t* ctx, ast_t* ast)
{
  AST_GET_CHILDREN(ast, body, dispose);
  uint32_t exits = exits_of(ctx, body);
  uint32_t dispose_exits = exits_if(ctx, exits != 0, dispose);

  if((dispose_exits & EXIT_COMPLETES) == 0)
    return dispose_exits;

  return exits | (dispose_exits & ~(uint32_t)EXIT_COMPLETES);
}

// The exits of a loop. `in_loop` is the exits of its body and its condition
// other than EXIT_COMPLETES. `ends` is whether the condition can end the loop
// after the body ran. `has_else` is whether the else clause runs.
static uint32_t exits_loop(exits_ctx_t* ctx, uint32_t in_loop, bool ends,
  bool has_else, ast_t* else_clause)
{
  uint32_t exits = in_loop & ~(uint32_t)EXITS_OF_LOOP;

  if(ends || ((in_loop & EXIT_BREAK_VALUE) != 0))
    exits |= EXIT_COMPLETES;

  // A break or a continue in the else clause is for an outer loop.
  return exits | exits_if(ctx, has_else, else_clause);
}

static uint32_t exits_while(exits_ctx_t* ctx, ast_t* ast)
{
  AST_GET_CHILDREN(ast, cond, body, else_clause);
  uint32_t cond_exits = exits_of(ctx, cond);
  bool cond_ends = (cond_exits & EXIT_COMPLETES) != 0;
  uint32_t body_exits = exits_if(ctx, cond_ends, body);
  uint32_t in_loop = (cond_exits | body_exits) & ~(uint32_t)EXIT_COMPLETES;

  // After a continue, a false condition runs the else clause.
  return exits_loop(ctx, in_loop,
    cond_ends && ((body_exits & EXIT_COMPLETES) != 0),
    cond_ends || ((in_loop & EXIT_BREAK) != 0), else_clause);
}

static uint32_t exits_repeat(exits_ctx_t* ctx, ast_t* ast)
{
  AST_GET_CHILDREN(ast, body, cond, else_clause);
  uint32_t body_exits = exits_of(ctx, body);
  uint32_t cond_exits = exits_if(ctx,
    (body_exits & (EXIT_COMPLETES | EXIT_CONTINUE)) != 0, cond);
  bool cond_ends = (cond_exits & EXIT_COMPLETES) != 0;
  uint32_t in_loop = (cond_exits | body_exits) & ~(uint32_t)EXIT_COMPLETES;

  // After a continue, also one in the condition, a true condition runs the else
  // clause.
  return exits_loop(ctx, in_loop,
    cond_ends && ((body_exits & EXIT_COMPLETES) != 0),
    ((in_loop & EXIT_BREAK) != 0) ||
      (((in_loop & EXIT_CONTINUE) != 0) && cond_ends), else_clause);
}

static uint32_t find_exits(exits_ctx_t* ctx, ast_t* ast)
{
  switch(ast_id(ast))
  {
    // The code in a method runs when something calls it.
    case TK_FUN:
    case TK_NEW:
    case TK_BE:
      return EXIT_COMPLETES;

    case TK_ERROR:
      return exits_jump(ctx, ast, EXIT_ERROR);

    case TK_RETURN:
      return exits_jump(ctx, ast, EXIT_RETURN);

    case TK_CONTINUE:
      return exits_jump(ctx, ast, EXIT_CONTINUE);

    case TK_BREAK:
      return exits_jump(ctx, ast, (ast_id(ast_child(ast)) == TK_NONE) ?
        EXIT_BREAK : EXIT_BREAK_VALUE);

    case TK_COMPILE_ERROR:
      return 0;

    case TK_CALL:
      return exits_call(ctx, ast);

    case TK_FFICALL:
    {
      uint32_t exits = EXIT_COMPLETES;

      for(ast_t* arg = ast_child(ast_childidx(ast, 2)); arg != NULL;
        arg = ast_sibling(arg))
        exits_then(ctx, &exits, arg);

      return exits;
    }

    case TK_ASSIGN:
    {
      AST_GET_CHILDREN(ast, left, right);
      uint32_t exits = exits_of(ctx, right);
      exits_then(ctx, &exits, left);
      return exits;
    }

    // Both branches count. The expr pass turns each ifdef into an `if`, so this
    // is also for those.
    case TK_IF:
    {
      AST_GET_CHILDREN(ast, cond, left, right);
      uint32_t exits = exits_of(ctx, cond);
      bool runs = (exits & EXIT_COMPLETES) != 0;
      return (exits & ~(uint32_t)EXIT_COMPLETES) | exits_if(ctx, runs, left) |
        exits_if(ctx, runs, right);
    }

    case TK_IFTYPE_SET:
    {
      ast_t* first = NULL;
      ast_t* second = NULL;
      ctx->pick_branches(ast, &first, &second, ctx->arg);
      pony_assert((first != NULL) || (second != NULL));
      return ((first != NULL) ? exits_of(ctx, first) : 0) |
        ((second != NULL) ? exits_of(ctx, second) : 0);
    }

    case TK_MATCH:
      return exits_match(ctx, ast);

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      return exits_try(ctx, ast);

    case TK_DISPOSING_BLOCK:
      return exits_disposing(ctx, ast);

    case TK_WHILE:
      return exits_while(ctx, ast);

    case TK_REPEAT:
      return exits_repeat(ctx, ast);

    default:
      // The expr pass replaces a TK_AS, so no other node raises an error.
      pony_assert(!is_error_point(ast));
      return exits_in_order(ctx, ast);
  }
}

uint32_t exits_of(exits_ctx_t* ctx, ast_t* ast)
{
  if((ast_child(ast) == NULL) && (ast_id(ast) != TK_ERROR) &&
    (ast_id(ast) != TK_CONTINUE) && (ast_id(ast) != TK_COMPILE_ERROR))
    return EXIT_COMPLETES;

  exits_entry_t* e = find_entry(ctx, ast, true);

  if(!e->known)
  {
    e->exits = find_exits(ctx, ast);
    e->known = true;
  }

  return e->exits;
}

bool exits_part_runs(exits_ctx_t* ctx, ast_t* part)
{
  ast_t* whole = ast_parent(part);

  // Go up to the expression that decides whether `part` runs.
  while(whole != NULL)
  {
    ast_t* parent = ast_parent(whole);

    switch(ast_id(whole))
    {
      case TK_POSITIONALARGS:
      case TK_CASES:
      case TK_CASE:
      case TK_IFTYPE:
        break;

      default:
        // The call decides whether the receiver in its method reference runs.
        if((parent == NULL) || !is_method_ref(whole) ||
          ((ast_id(parent) != TK_CALL) && !is_method_ref(parent)))
        {
          exits_of(ctx, whole);
          exits_entry_t* e = find_entry(ctx, part, false);
          return (e == NULL) || !e->never_runs;
        }
    }

    whole = parent;
  }

  return true;
}
