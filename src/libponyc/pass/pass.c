#include "pass.h"
#include "../ponyc.h"
#include "syntax.h"
#include "sugar.h"
#include "scope.h"
#include "import.h"
#include "names.h"
#include "typealias_recursion.h"
#include "flatten.h"
#include "traits.h"
#include "refer.h"
#include "expr.h"
#include "flow.h"
#include "verify.h"
#include "finalisers.h"
#include "timing.h"
#include "../ast/ast.h"
#include "../ast/parser.h"
#include "../ast/treecheck.h"
#include "../codegen/codegen.h"
#include "../codegen/gencshim.h"
#include "../codegen/genexport.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../pkg/buildflagset.h"
#include "../plugin/plugin.h"
#include "../type/alias.h"
#include "../type/reify.h"
#include "../type/cap.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/union_fold.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"

#include <stdlib.h>
#include <string.h>
#include <stdbool.h>


bool limit_passes(pass_opt_t* opt, const char* pass)
{
  pass_id i = PASS_PARSE;

  while(true)
  {
    if(strcmp(pass, pass_name(i)) == 0)
    {
      opt->limit = i;
      return true;
    }

    if(i == PASS_ALL)
      return false;

    i = pass_next(i);
  }
}


const char* pass_name(pass_id pass)
{
  switch(pass)
  {
    case PASS_PARSE: return "parse";
    case PASS_SYNTAX: return "syntax";
    case PASS_SUGAR: return "sugar";
    case PASS_SCOPE: return "scope";
    case PASS_IMPORT: return "import";
    case PASS_NAME_RESOLUTION: return "name";
    case PASS_TYPEALIAS_RECURSION: return "typealias_recursion";
    case PASS_FLATTEN: return "flatten";
    case PASS_TRAITS: return "traits";
    case PASS_REFER: return "refer";
    case PASS_EXPR: return "expr";
    case PASS_FLOW: return "flow";
    case PASS_VERIFY: return "verify";
    case PASS_FINALISER: return "final";
    case PASS_C: return "c";
    case PASS_REACH: return "reach";
    case PASS_PAINT: return "paint";
    case PASS_LLVM_IR: return "ir";
    case PASS_BITCODE: return "bitcode";
    case PASS_ALL: return "all";
    default: return "error";
  }
}


pass_id pass_next(pass_id pass)
{
  if(pass == PASS_ALL)  // Limit end of list
    return PASS_ALL;

  return (pass_id)(pass + 1);
}


pass_id pass_prev(pass_id pass)
{
  if(pass == PASS_PARSE)  // Limit start of list
    return PASS_PARSE;

  return (pass_id)(pass - 1);
}


void pass_opt_init(pass_opt_t* options)
{
  // Start with an empty typechecker frame.
  memset(options, 0, sizeof(pass_opt_t));
  options->limit = PASS_ALL;
  options->verbosity = VERBOSITY_INFO;
  // The interned-string table must exist before anything that interns into it.
  options->strtab = stringtab_new();
  options->check.errors = errors_alloc();
  options->ast_print_width = 80;
  options->fat_lto = true;
  options->mutate_operators = MUTATE_OP_ALL;
  options->user_flags = userflags_create(options->strtab);
  frame_push(&options->check, NULL);
}


void pass_opt_done(pass_opt_t* options)
{
  ponyc_abandon_link(ponyc_take_pending_link(options));

  plugin_unload(options);

  // free userflags if any
  userflags_free(options->user_flags);
  options->user_flags = NULL;

  flatten_discard_deferred_types(options);
  typecheck_reset(&options->check);

  // Free the error collection.
  errors_free(options->check.errors);
  options->check.errors = NULL;

  // Pop the initial typechecker frame.
  frame_pop(&options->check);
  pony_assert(options->check.frame == NULL);

  if(options->print_stats)
  {
    fprintf(stderr,
      "\nStats:"
      "\n  Names: " __zu
      "\n  Default caps: " __zu
      "\n",
      options->check.stats.names_count,
      options->check.stats.default_caps_count
      );
  }

  // Free the timing context if it survived to here. This covers the early-exit
  // option paths, which never start LLVM; reaching it after LLVM teardown would
  // be a bug (timing.h gives the reason), and the compiler's main frees it
  // before then.
  if(options->timers != NULL)
  {
    pass_timers_free(options->timers);
    options->timers = NULL;
  }

  if(options->mutate_scopes != NULL)
  {
    for(size_t i = 0; i < options->mutate_scope_count; i++)
      ponyint_pool_free_size(
        strlen(options->mutate_scopes[i].file) + 1,
        (void*)options->mutate_scopes[i].file);
    ponyint_pool_free_size(
      options->mutate_scope_count * sizeof(mutate_scope_t),
      options->mutate_scopes);
    options->mutate_scopes = NULL;
    options->mutate_scope_count = 0;
  }

  // Free the interned-string table last: every interned pointer handed out
  // during this compilation (including those inside the AST) dangles after
  // this, so nothing that holds one may be used past here.
  stringtab_free(options->strtab);
  options->strtab = NULL;
}


pass_opt_t* pass_opt_new(void)
{
  pass_opt_t* options = POOL_ALLOC(pass_opt_t);
  pass_opt_init(options);
  return options;
}


void pass_opt_free(pass_opt_t* options)
{
  pass_opt_done(options);
  POOL_FREE(pass_opt_t, options);
}


void pass_opt_set_limit(pass_opt_t* options, pass_id limit)
{
  options->limit = limit;
}


void pass_opt_set_verbosity(pass_opt_t* options, verbosity_level verbosity)
{
  options->verbosity = verbosity;
}


void pass_opt_set_release(pass_opt_t* options, bool release)
{
  options->release = release;
}


userflags_t* pass_opt_user_flags(pass_opt_t* options)
{
  return options->user_flags;
}


errors_t* pass_opt_errors(pass_opt_t* options)
{
  return options->check.errors;
}


strtable_t* pass_opt_strtab(pass_opt_t* options)
{
  return options->strtab;
}


strtable_t* pass_opt_take_strtab(pass_opt_t* options)
{
  strtable_t* strtab = options->strtab;
  options->strtab = NULL;
  return strtab;
}


// Check whether we have reached the maximum pass we should currently perform.
// We check against both the specified last pass and the limit set in the
// options, if any.
// Returns true if we should perform the specified pass, false if we shouldn't.
static bool check_limit(ast_t** astp, pass_opt_t* options, pass_id pass,
  pass_id last_pass)
{
  pony_assert(astp != NULL);
  pony_assert(*astp != NULL);
  pony_assert(options != NULL);

  if(last_pass < pass || options->limit < pass)
    return false;

  if(ast_id(*astp) == TK_PROGRAM) // Update pass for catching up to
    options->program_pass = pass;

  return true;
}


// Perform an ast_visit pass, after checking the pass limits.
// Returns true to continue, false to stop processing and return the value in
// out_r.
static bool visit_pass(ast_t** astp, pass_opt_t* options, pass_id last_pass,
  bool* out_r, pass_id pass, ast_visit_t pre_fn, ast_visit_t post_fn)
{
  pony_assert(out_r != NULL);

  if(!check_limit(astp, options, pass, last_pass))
  {
    *out_r = true;
    return false;
  }

  //fprintf(stderr, "Pass %s (last %s) on %s\n", pass_name(pass),
  //  pass_name(last_pass), ast_get_print(*astp));

  if(ast_visit(astp, pre_fn, post_fn, options, pass) != AST_OK)
  {
    *out_r = false;
    return false;
  }

  return true;
}


bool file_passes(ast_t* module, pass_opt_t* options, source_t* source)
{
  // file_passes runs once per file, and the timers accumulate by
  // (module, pass), so a module's files fold into one row per pass.
  const char* mod = module_qualified_name(module);

  pass_timers_start(options->timers, mod, pass_name(PASS_PARSE));
  bool parsed = pass_parse(module, source, options->check.errors,
    options->strtab, options->allow_test_symbols, options->parse_trace);
  pass_timers_stop(options->timers, mod, pass_name(PASS_PARSE));

  if(!parsed)
    return false;

  if(options->limit < PASS_SYNTAX)
    return true;

  ast_t* file = ast_child(module);

  pass_timers_start(options->timers, mod, pass_name(PASS_SYNTAX));
  ast_result_t r = ast_visit(&file, pass_syntax, NULL, options, PASS_SYNTAX);
  pass_timers_stop(options->timers, mod, pass_name(PASS_SYNTAX));

  if(r != AST_OK)
    return false;

  if(options->check_tree)
    check_tree(file, options);
  return true;
}


typedef struct alias_t
{
  ast_t* def;
  ast_t* written; // A copy from before any fold.
  struct alias_t* next;
} alias_t;


// Add the type aliases that aren't checked yet to the end of a list, in the
// order of the program. Returns the new end.
static alias_t** find_aliases(ast_t* ast, alias_t** end)
{
  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if((ast_id(child) == TK_MODULE) || (ast_id(child) == TK_FILE))
    {
      end = find_aliases(child, end);
    } else if((ast_id(child) == TK_TYPE) &&
      (ast_checkflag(child, AST_FLAG_PASS_MASK) < PASS_EXPR)) {
      alias_t* alias = POOL_ALLOC(alias_t);
      alias->def = child;
      alias->written = ast_dup(child);
      alias->next = NULL;
      *end = alias;
      end = &alias->next;
    }
  }

  return end;
}


// Fold the unions in the bodies of the aliases, which joins two equivalent
// tuples if they admit the same types. A reference to the alias applies a
// capability to both of them, and a single capability replaces a viewpoint
// (apply_cap_to_type in typealias.c). A capability set keeps the viewpoint, but
// that's an error. So folding doesn't change what an alias admits, and the
// order of the aliases doesn't matter.
static void fold_aliases(alias_t* aliases, pass_opt_t* options)
{
  size_t count = 0;

  for(alias_t* a = aliases; a != NULL; a = a->next)
    count++;

  size_t size = count * sizeof(ast_t*);
  ast_t** defs = (ast_t**)ponyint_pool_alloc_size(size);
  size_t i = 0;

  for(alias_t* a = aliases; a != NULL; a = a->next)
    defs[i++] = a->def;

  // Do this first, so that folding doesn't open an alias without a tuple.
  mark_aliases_without_tuples(defs, count);

  for(alias_t* a = aliases; a != NULL; a = a->next)
  {
    ast_t* body = typealias_body(a->def);
    fold_unions(&body, options);

    if(!type_same_tree(typealias_body(a->def), typealias_body(a->written)))
    {
      program_set_alias_written_body(a->def, typealias_body(a->written));
      program_alias_body_changed(a->def);
    }
  }

  mark_related_aliases(defs, count, options);
  ponyint_pool_free_size(size, defs);
}


static ast_result_t mark_done(ast_t** astp, pass_opt_t* options)
{
  (void)astp;
  (void)options;
  return AST_OK;
}


// Check each type alias in the program before the code that names it, because
// all code has to see the folded body. Checking an alias can read any other
// alias, also through a class that it names, so fold them all first.
static bool check_aliases(ast_t* program, pass_opt_t* options)
{
  alias_t* aliases = NULL;
  find_aliases(program, &aliases);
  fold_aliases(aliases, options);

  bool ok = true;

  while(aliases != NULL)
  {
    alias_t* a = aliases;
    aliases = a->next;

    // An error in a member that the fold removed is still an error, so check
    // the body in the copy. Check the rest of the alias in the program.
    ast_t* body = typealias_body(a->def);
    ast_t* typeparams = ast_childidx(a->written, 1);
    ast_visit_scope(&body, mark_done, NULL, options, PASS_EXPR);
    ast_visit_scope(&typeparams, mark_done, NULL, options, PASS_EXPR);

    if(ast_visit_scope(&a->def, pass_pre_expr, pass_expr, options,
      PASS_EXPR) != AST_OK)
      ok = false;

    if(ast_visit_scope(&a->written, pass_pre_expr, pass_expr, options,
      PASS_EXPR) != AST_OK)
      ok = false;

    ast_free_unattached(a->written);
    POOL_FREE(alias_t, a);
  }

  return ok;
}


// Re-reduce deferred arrows and fold unions in the signature of `method`, which
// its type gets from a trait or interface. The types are checked there. Only
// the type arguments for the trait can put equivalent tuples in a union, so
// this reports an error and returns false if ponyc can't tell whether tuples
// are equivalent.
static bool fold_provided_signature(ast_t* method, pass_opt_t* options)
{
  bool pop = frame_push(&options->check, method);
  ast_t* undecided = NULL;

  for(ast_t* typeparam = ast_child(ast_childidx(method, 2)); typeparam != NULL;
    typeparam = ast_sibling(typeparam))
  {
    ast_t* constraint = ast_childidx(typeparam, 1);
    flatten_re_reduce_arrows_in_tree(options, &constraint);

    if(!fold_unions(&constraint, options))
      undecided = constraint;

    ast_t* defarg = ast_childidx(typeparam, 2);
    flatten_re_reduce_arrows_in_tree(options, &defarg);

    if(!fold_unions(&defarg, options))
      undecided = defarg;
  }

  ast_t* params = ast_childidx(method, 3);
  bool pop_params = frame_push(&options->check, params);

  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    ast_t* type = ast_childidx(param, 1);
    flatten_re_reduce_arrows_in_tree(options, &type);

    if(!fold_unions(&type, options))
      undecided = type;

    ast_settype(param, type);
  }

  if(pop_params)
    frame_pop(&options->check);

  ast_t* result = ast_childidx(method, 4);

  if(ast_id(result) != TK_NONE)
  {
    bool pop_res = frame_push(&options->check, result);
    flatten_re_reduce_arrows_in_tree(options, &result);

    if(!fold_unions(&result, options))
      undecided = result;

    if(pop_res)
      frame_pop(&options->check);
  }

  if(pop)
    frame_pop(&options->check);

  // If the trait or the interface has such a union without the type arguments,
  // there is an error for that already.
  if((undecided != NULL) &&
    report_undecided_tuples_once(options, method, undecided))
  {
    ast_t* entity = ast_parent(ast_parent(method));
    ast_error_continue(options->check.errors, entity, "%s gets this method",
      ast_name(ast_child(entity)));
  }

  return undecided == NULL;
}

// Whether the arguments of `method` have to be sendable. A behaviour and the
// constructor of an actor can get them from another actor. A constructor of an
// iso, a trn or a val could keep an alias of an argument in it.
static bool needs_sendable_params(ast_t* method, pass_opt_t* options)
{
  if(ast_id(method) == TK_BE)
    return true;

  if(ast_id(method) != TK_NEW)
    return false;

  switch(ast_id(options->check.frame->type))
  {
    case TK_ACTOR:
      return true;

    case TK_CLASS:
    case TK_STRUCT:
    {
      token_id cap = ast_id(ast_child(method));
      return (cap == TK_ISO) || (cap == TK_TRN) || (cap == TK_VAL);
    }

    default:
      return false;
  }
}

// Check the types in the signatures, provides clauses, and fields under `ast`.
// This re-reduces deferred arrows and folds the unions in them. Also reports
// each parameter that has to be sendable and isn't, and sets `unsendable` then.
static bool check_signature_types(ast_t* ast, pass_opt_t* options,
  bool* unsendable)
{
  ast_t* last = NULL;
  bool ok = true;

  switch(ast_id(ast))
  {
    case TK_NOMINAL:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      return ast_visit(&ast, pass_pre_expr, pass_expr, options, PASS_EXPR) ==
        AST_OK;

    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      if(is_provided_method(ast, options))
      {
        return fold_provided_signature(ast, options);
      }

      last = ast_childidx(ast, 6);
      break;

    case TK_PARAM:
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      last = ast_childidx(ast, 2);
      break;

    case TK_PROGRAM:
    case TK_MODULE:
    case TK_FILE:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
    case TK_TRAIT:
    case TK_INTERFACE:
    case TK_PROVIDES:
    case TK_MEMBERS:
    case TK_METHODGROUP:
    case TK_TYPEPARAMS:
    case TK_TYPEPARAM:
    case TK_PARAMS:
      break;

    default:
      return true;
  }

  bool pop = frame_push(&options->check, ast);
  ast_t* next;

  for(ast_t* child = ast_child(ast); child != last; child = next)
  {
    next = ast_sibling(child);

    if(!check_signature_types(child, options, unsendable))
      ok = false;
  }

  if(!ok && (ast_id(ast) == TK_PROVIDES))
    ast_setflag(ast, AST_FLAG_PROVIDES_REPORTED);

  if(ok && (ast_id(ast) == TK_PARAM) &&
    needs_sendable_params(options->check.frame->method, options) &&
    !sendable(ast_childidx(ast, 1), options))
  {
    ast_error(options->check.errors, ast,
      "this parameter must be sendable (iso, val or tag)");
    *unsendable = true;
    ok = false;
  }

  if(pop)
    frame_pop(&options->check);

  return ok;
}


// Whether `ast` is the class of a lambda or an object literal, and the expr pass
// hasn't visited it. The pass can come to a named trait early, for a literal
// that provides it.
static bool is_unchecked_literal(ast_t* ast)
{
  return ((ast_id(ast) == TK_CLASS) || (ast_id(ast) == TK_ACTOR) ||
    (ast_id(ast) == TK_PRIMITIVE)) &&
    ast_checkflag(ast, AST_FLAG_OBJECT_LITERAL) &&
    ((pass_id)ast_checkflag(ast, AST_FLAG_PASS_MASK) < PASS_EXPR);
}


// Fold the type of a field, a parameter or a method's result.
static void fold_declared_type(ast_t* type, ast_t* typed, pass_opt_t* options)
{
  if((ast_id(type) != TK_NONE) && fold_value(&type, NULL, options) &&
    (typed != NULL) && (ast_type(typed) != NULL))
    ast_settype(typed, type);
}

// Fold the declared types of the fields, the parameters and the results under
// `ast` as types of values. A union with a redundant member can be stored
// differently from the type that it is equal to. A call of one method can run
// another one whose types are equal, so both have to store their values the
// same way. The signatures of a bare type and a bare lambda stay as they are,
// because folding would make two types look the same that aren't, such as
// `@{(C box)}` and `@{((C val | C box))}`. They don't need it: only statically
// equivalent signatures fit each other, and type_use_storage gives those types
// one form.
static void fold_declared_types(ast_t* ast, pass_opt_t* options)
{
  switch(ast_id(ast))
  {
    case TK_PROGRAM:
    case TK_MODULE:
    case TK_FILE:
    case TK_MEMBERS:
    case TK_METHODGROUP:
    case TK_PARAMS:
      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
        fold_declared_types(child, options);
      break;

    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
    case TK_TRAIT:
    case TK_INTERFACE:
      if(!is_bare_def(ast))
        fold_declared_types(ast_childidx(ast, 4), options);
      break;

    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      fold_declared_types(ast_childidx(ast, 3), options);
      fold_declared_type(ast_childidx(ast, 4), NULL, options);
      break;

    case TK_PARAM:
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      fold_declared_type(ast_childidx(ast, 1), ast, options);
      break;

    default: {}
  }
}

static __pony_thread_local pass_opt_t* active_pass_opt = NULL;

pass_opt_t* pass_active_opt(void)
{
  return active_pass_opt;
}

pass_opt_t* pass_active_opt_push(pass_opt_t* options)
{
  pass_opt_t* prev = active_pass_opt;
  active_pass_opt = options;
  return prev;
}

void pass_active_opt_pop(pass_opt_t* prev)
{
  active_pass_opt = prev;
}

static void record_pass_done(ast_t* program, pass_id pass)
{
  if(pass > program_last_pass_done(program))
    program_set_last_pass_done(program, pass);
}

// Give the program to the plugins after `pass`, and record that the pass
// succeeded.
static void program_pass_succeeded(ast_t* program, pass_opt_t* options,
  pass_id pass)
{
  plugin_visit_ast(program, options, pass);
  record_pass_done(program, pass);
}

// Peform the AST passes on the given AST up to the specified last pass
static bool ast_passes_run(ast_t** astp, pass_opt_t* options, pass_id last)
{
  pony_assert(astp != NULL);
  bool r;
  bool is_program = ast_id(*astp) == TK_PROGRAM;
  size_t errors_before = errors_get_count(options->check.errors);

  // file_passes ran the syntax pass on each file, unless the limit was lower
  // when the program was loaded.
  if(is_program && (options->limit >= PASS_SYNTAX))
  {
    if(ast_visit(astp, pass_syntax, NULL, options, PASS_SYNTAX) != AST_OK)
      return false;

    record_pass_done(*astp, PASS_SYNTAX);
  }

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_SYNTAX);

  if(!visit_pass(astp, options, last, &r, PASS_SUGAR, pass_sugar,
    pass_sugar_post))
    return r;

  if(is_program)
    program_pass_succeeded(*astp, options, PASS_SUGAR);

  if(options->check_tree)
    check_tree(*astp, options);

  if(!visit_pass(astp, options, last, &r, PASS_SCOPE, pass_scope, NULL))
    return r;

  if(is_program)
    program_pass_succeeded(*astp, options, PASS_SCOPE);

  if(!visit_pass(astp, options, last, &r, PASS_IMPORT, pass_import, NULL))
    return r;

  if(is_program)
    program_pass_succeeded(*astp, options, PASS_IMPORT);

  bool prev_in_names = options->in_names_pass;
  options->in_names_pass = true;
  bool names_ok = visit_pass(astp, options, last, &r, PASS_NAME_RESOLUTION,
    pre_pass_names, pass_names);
  options->in_names_pass = prev_in_names;

  if(!names_ok)
    return r;

  if(is_program)
    program_pass_succeeded(*astp, options, PASS_NAME_RESOLUTION);

  if(!visit_pass(astp, options, last, &r, PASS_TYPEALIAS_RECURSION,
    pass_typealias_recursion, NULL))
    return r;

  if(is_program)
    program_pass_succeeded(*astp, options, PASS_TYPEALIAS_RECURSION);

  if((last >= PASS_FLATTEN) && (options->limit >= PASS_FLATTEN) &&
    ((pass_id)ast_checkflag(*astp, AST_FLAG_PASS_MASK) < PASS_FLATTEN) &&
    program_has_deferred_defaults(*astp) &&
    !reify_resolve_deferred_defaults_fixpoint(*astp,
      REIFY_DEFERRED_SKIP_NARROWINGS, options))
    return false;

  if(!visit_pass(astp, options, last, &r, PASS_FLATTEN, pre_pass_flatten,
    pass_flatten))
    return r;

  if(is_program)
  {
    // Only a full-program pass clears this flag, so sibling and outer
    // PASS_FLATTEN runs still resolve deferred defaults.
    program_clear_has_deferred_defaults(*astp);
    program_pass_succeeded(*astp, options, PASS_FLATTEN);
  }

  traits_phase_t prev_traits_phase = options->traits_phase;
  bool needs_traits =
    ((pass_id)ast_checkflag(*astp, AST_FLAG_PASS_MASK) < PASS_TRAITS);
  ast_t* program = ast_nearest(*astp, TK_PROGRAM);
  options->traits_phase = TRAITS_PHASE_VISIT;
  program_push_suppress_cap_canon(program);

  bool traits_ok = visit_pass(astp, options, last, &r, PASS_TRAITS,
    pass_traits, NULL);

  options->traits_phase = TRAITS_PHASE_SIMPLIFY;

  if(traits_ok && (last >= PASS_TRAITS) && (options->limit >= PASS_TRAITS) &&
    !simplify_inherited_methodgroups(*astp, options))
  {
    traits_ok = false;
    r = false;
  }

  program_pop_suppress_cap_canon(program);
  options->traits_phase = prev_traits_phase;

  if(!traits_ok)
    return r;

  if(needs_traits && (prev_traits_phase == TRAITS_PHASE_NONE) &&
    (last >= PASS_TRAITS) && (options->limit >= PASS_TRAITS))
  {
    if(!canonicalize_declared_caps(*astp, options))
      return false;

    if(!flatten_finalize_deferred_arrows(*astp, options))
      return false;
  }

  if(is_program)
    program_pass_succeeded(*astp, options, PASS_TRAITS);

  if(!visit_pass(astp, options, last, &r, PASS_REFER, pass_pre_refer,
    pass_refer))
    return r;

  if(is_program)
    program_pass_succeeded(*astp, options, PASS_REFER);

  bool aliases_ok = true;
  bool signatures_ok = true;
  bool unsendable = false;

  if(is_program && (last >= PASS_EXPR) && (options->limit >= PASS_EXPR))
  {
    pass_timers_start(options->timers, PASS_TIMERS_PROGRAM_MOD, "aliases");
    aliases_ok = check_aliases(*astp, options);
    pass_timers_stop(options->timers, PASS_TIMERS_PROGRAM_MOD, "aliases");

    if(options->check.expr_fatal)
      return false;

    pass_timers_start(options->timers, PASS_TIMERS_PROGRAM_MOD, "signatures");
    signatures_ok = check_signature_types(*astp, options, &unsendable);

    pass_timers_stop(options->timers, PASS_TIMERS_PROGRAM_MOD, "signatures");

    if(options->check.expr_fatal)
      return false;
  }

  // The expr pass of the program makes the class of an object literal, so the
  // step above didn't see it.
  if(is_unchecked_literal(*astp) && (last >= PASS_EXPR) &&
    (options->limit >= PASS_EXPR))
  {
    signatures_ok = check_signature_types(*astp, options, &unsendable);

    // A capture can give a lambda or an object literal a parameter that isn't
    // sendable. An error in a body that uses it would only repeat this one.
    if(unsendable)
      return false;
  }

  bool deferred_ok = (last < PASS_EXPR) || (options->limit < PASS_EXPR) ||
    flatten_check_deferred_types(options);

  // The definitions of type aliases are final from here on. ast_passes_program
  // calls typeparam_kept_stop.
  if(is_program)
    typeparam_kept_start();

  if(!visit_pass(astp, options, last, &r, PASS_EXPR, pass_pre_expr, pass_expr))
    return r && deferred_ok;

  if(!aliases_ok || !signatures_ok)
    return false;

  if(!deferred_ok)
    return false;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_EXPR);

  // An error in an argument that a call visits early (expr_pre_call), or in a
  // right side that an assignment does (expr_pre_assign), doesn't always fail
  // the visit, so check the error count.
  if(is_program)
  {
    if(errors_get_count(options->check.errors) > errors_before)
      return false;

    record_pass_done(*astp, PASS_EXPR);
  }

  // Provided methods have no checked bodies or signatures until this step
  // attaches them, so no later pass can run without it.
  if(is_program && (last >= PASS_FLOW) && (options->limit >= PASS_FLOW))
  {
    pass_timers_start(options->timers, PASS_TIMERS_PROGRAM_MOD,
      "attach bodies");
    bool attached = attach_provided_bodies(*astp, options);
    pass_timers_stop(options->timers, PASS_TIMERS_PROGRAM_MOD,
      "attach bodies");

    if(!attached)
      return false;
  }

  if(!visit_pass(astp, options, last, &r, PASS_FLOW, pass_pre_flow,
    pass_flow))
    return r;

  // An error that the flow pass records doesn't fail its visit
  // (pass_flow), so verify still runs on the same code.
  if(is_program)
  {
    plugin_visit_ast(*astp, options, PASS_FLOW);

    if(errors_get_count(options->check.errors) == errors_before)
      record_pass_done(*astp, PASS_FLOW);
  }

  if(!visit_pass(astp, options, last, &r, PASS_VERIFY, pass_pre_verify,
    pass_verify))
    return r && (errors_get_count(options->check.errors) == errors_before);

  // An error in the flow pass, or one that verify reports in a provided method
  // (pass_pre_verify), doesn't fail the visit, so check the error count.
  if(errors_get_count(options->check.errors) > errors_before)
    return false;

  if(is_program)
    program_pass_succeeded(*astp, options, PASS_VERIFY);

  if(!check_limit(astp, options, PASS_FINALISER, last))
    return true;

  if(!pass_finalisers(*astp, options))
    return false;

  if(is_program)
    program_pass_succeeded(*astp, options, PASS_FINALISER);

  // Freezing the AST is the last step of the AST passes. Tools that limit
  // compilation to the finaliser pass inspect and mutate the AST afterwards,
  // so it must stay unfrozen unless compilation proceeds into reach.
  if(!check_limit(astp, options, PASS_REACH, last))
    return true;

  // The tools look up the names that the source has, so the aliases in declared
  // types stay until here, except in a union whose equivalent tuples are
  // joined.
  fold_declared_types(*astp, options);

  if(options->check_tree)
    check_tree(*astp, options);

  ast_freeze(*astp);

  if(is_program)
  {
    if(options->verbosity >= VERBOSITY_TOOL_INFO)
      program_dump(*astp);
  }

  return true;
}

static bool ast_passes(ast_t** astp, pass_opt_t* options, pass_id last)
{
  // A run can start inside another run's passes, while the outer run's
  // flattened types aren't ready to check. Such a run checks only the types
  // it flattens, and hands back any it didn't check. A top-level run checks
  // what an earlier top-level run of the same program left, and drops what a
  // run of another program left.
  bool nested = options->pass_run_depth > 0;
  deferred_types_t* outer = NULL;

  if(nested)
    outer = flatten_take_deferred_types(options);
  else if((pass_id)ast_checkflag(*astp, AST_FLAG_PASS_MASK) <
    PASS_NAME_RESOLUTION)
    flatten_discard_deferred_types(options);

  bool is_program = ast_id(*astp) == TK_PROGRAM;
  pass_id done_before = is_program ? program_last_pass_done(*astp) : PASS_PARSE;

  pass_opt_t* prev_active_opt = pass_active_opt_push(options);
  options->pass_run_depth++;
  bool r = ast_passes_run(astp, options, last);
  options->pass_run_depth--;

  if(nested)
  {
    flatten_restore_deferred_types(options, outer);
  } else if(r && (last >= PASS_EXPR) && (options->limit >= PASS_EXPR)) {
    // A nested run that stopped early can hand back types after this run's
    // check.
    if(!flatten_check_deferred_types(options))
    {
      r = false;

      // These checks come before the expr pass, so this run didn't get past the
      // refer pass.
      if(is_program)
        program_set_last_pass_done(*astp,
          (done_before > PASS_REFER) ? done_before : PASS_REFER);
    }
  }

  pass_active_opt_pop(prev_active_opt);
  return r;
}


// Generate the C headers and compile the C code of the packages.
//
// PASS_C is not an AST pass: it compiles each module's C shim sources
// with the embedded clang, recording the objects on the program for the
// link. It runs here, on the shared side of the REACH boundary, so both
// real builds and the test harness reach it through ast_passes_program,
// and so clang errors fail the build before codegen starts.
// Front-end tools stop at limit <= PASS_FINALISER and never invoke clang.
static bool c_pass(ast_t* program, pass_opt_t* options)
{
  if(options->limit < PASS_C)
    return true;

  pass_opt_t* saved_opt = pass_active_opt_push(options);
  bool ok = genexport_header(program, options) && gencshim(program, options);
  pass_active_opt_pop(saved_opt);
  return ok;
}


bool ast_passes_program(ast_t* ast, pass_opt_t* options)
{
  if(program_passes_failed(ast))
    return options->limit <= program_last_pass_done(ast);

  program_record_alias_answers(ast, true);
  bool ok = ast_passes(&ast, options, PASS_ALL) && c_pass(ast, options);
  program_record_alias_answers(ast, false);
  typeparam_kept_stop();
  typecheck_reset(&options->check);

  if(!ok)
    program_set_passes_failed(ast);

  return ok;
}


// Push the frames that `entity`, which isn't being visited, needs around it.
static void push_entity_frames(ast_t* entity, pass_opt_t* options)
{
  ast_t* file = ast_parent(entity);
  ast_t* module = ast_parent(file);

  frame_push(&options->check, NULL);
  frame_push(&options->check, module);
  frame_push(&options->check, file);
}

static void pop_entity_frames(pass_opt_t* options)
{
  frame_pop(&options->check);
  frame_pop(&options->check);
  frame_pop(&options->check);
}

bool ast_passes_type(ast_t** astp, pass_opt_t* options, pass_id last_pass)
{
  ast_t* ast = *astp;

  pony_assert(ast_id(ast) == TK_ACTOR || ast_id(ast) == TK_CLASS ||
    ast_id(ast) == TK_STRUCT || ast_id(ast) == TK_PRIMITIVE ||
    ast_id(ast) == TK_TRAIT || ast_id(ast) == TK_INTERFACE);

  push_entity_frames(ast, options);
  bool ok = ast_passes(astp, options, last_pass);
  pop_entity_frames(options);
  return ok;
}

bool ast_check_signatures(ast_t* entity, pass_opt_t* options)
{
  pass_opt_t* prev_active_opt = pass_active_opt_push(options);
  push_entity_frames(entity, options);
  bool unsendable = false;
  bool ok = check_signature_types(entity, options, &unsendable);
  pop_entity_frames(options);
  pass_active_opt_pop(prev_active_opt);
  return ok;
}


static bool passes_types(ast_t* first, pass_opt_t* options, pass_id last_pass)
{
  pass_opt_t* prev_active_opt = pass_active_opt_push(options);
  bool all_ok = true;

  for(pass_id pass = PASS_SUGAR; all_ok && (pass <= last_pass);
    pass = pass_next(pass))
  {
    // Flatten leaves some checks for just before the expr pass. A run that ends
    // earlier hands them back, so do the ones for all of these types here.
    bool deferred_ok = (pass != PASS_EXPR) || (options->limit < PASS_EXPR) ||
      flatten_check_deferred_types(options);

    // Sugaring a type can add more types to the file, and catches them up to
    // program_pass. They can name these types, so they have to wait for them.
    pass_id program_pass = options->program_pass;

    if(pass == PASS_SUGAR)
      options->program_pass = PASS_SUGAR;

    bool ok = true;

    for(ast_t* type = first; ok && (type != NULL); type = ast_sibling(type))
      ok = ast_passes_type(&type, options, pass);

    options->program_pass = program_pass;

    if(!ok || !deferred_ok)
      all_ok = false;
  }

  pass_active_opt_pop(prev_active_opt);
  return all_ok;
}


bool ast_passes_types(ast_t* first, pass_opt_t* options, pass_id last_pass)
{
  pony_assert(last_pass < PASS_ALL);

  deferred_types_t* outer = flatten_take_deferred_types(options);
  bool ok = passes_types(first, options, last_pass);
  flatten_restore_deferred_types(options, outer);
  return ok;
}


bool ast_passes_subtree(ast_t** astp, pass_opt_t* options, pass_id last_pass)
{
  return ast_passes(astp, options, last_pass);
}


bool generate_passes(ast_t* program, pass_opt_t* options)
{
  if(options->limit < PASS_REACH)
    return true;

  pass_opt_t* saved_opt = pass_active_opt_push(options);
  program_record_alias_answers(program, true);
  bool ok = codegen(program, options);
  program_record_alias_answers(program, false);
  pass_active_opt_pop(saved_opt);
  return ok;
}


void ast_pass_record(ast_t* ast, pass_id pass)
{
  pony_assert(ast != NULL);

  if(pass == PASS_ALL)
    return;

  ast_clearflag(ast, AST_FLAG_PASS_MASK);
  ast_setflag(ast, (int)pass);
}


static ast_result_t ast_visit_rec(ast_t** ast, ast_visit_t pre,
  ast_visit_t post, pass_opt_t* options, pass_id pass)
{
  pony_assert(ast != NULL);
  pony_assert(*ast != NULL);

  pass_id ast_pass = (pass_id)ast_checkflag(*ast, AST_FLAG_PASS_MASK);

  if(ast_pass >= pass)  // This pass already done for this AST node
    return AST_OK;

  // Do not process this subtree
  if((pass > PASS_SYNTAX) && ast_checkflag(*ast, AST_FLAG_PRESERVE))
    return AST_OK;

  typecheck_t* t = &options->check;
  bool pop = frame_push(t, *ast);

  // Per-module front-end timing. A module subtree is entered once per pass,
  // so wrapping its whole visit attributes that pass's work on the module. The
  // span is inclusive rather than exclusive: use_module loads a dependency
  // from the scope pass, so the dependency's parse and syntax run inside this
  // module's scope span and are counted in both rows.
  //
  // The context is tested before the node id because this runs on every AST
  // node and ast_id is an out-of-line call, so a build without --pass-timings
  // pays one predictable branch.
  //
  // The name is captured here because pre/post may replace *ast;
  // module_qualified_name returns an interned pointer that outlives this call.
  bool time_mod = (options->timers != NULL) && (ast_id(*ast) == TK_MODULE);
  const char* mod_qname = time_mod ? module_qualified_name(*ast) : NULL;

  if(time_mod)
    pass_timers_start(options->timers, mod_qname, pass_name(pass));

  ast_result_t ret = AST_OK;
  bool ignore = false;

  if(pre != NULL)
  {
    switch(pre(ast, options))
    {
      case AST_OK:
        break;

      case AST_IGNORE:
        ignore = true;
        break;

      case AST_ERROR:
        ret = AST_ERROR;
        break;

      case AST_FATAL:
        goto fatal;
    }
  }

  if(!ignore && ((pre != NULL) || (post != NULL)))
  {
    ast_t* child = ast_child(*ast);

    while(child != NULL)
    {
      switch(ast_visit_rec(&child, pre, post, options, pass))
      {
        case AST_OK:
          break;

        case AST_IGNORE:
          // Can never happen
          pony_assert(0);
          break;

        case AST_ERROR:
          ret = AST_ERROR;
          break;

        case AST_FATAL:
          goto fatal;
      }

      child = ast_sibling(child);
    }
  }

  if(!ignore && post != NULL)
  {
    switch(post(ast, options))
    {
      case AST_OK:
      case AST_IGNORE:
        break;

      case AST_ERROR:
        ret = AST_ERROR;
        break;

      case AST_FATAL:
        goto fatal;
    }
  }

  if(time_mod)
    pass_timers_stop(options->timers, mod_qname, pass_name(pass));

  if(pop)
    frame_pop(t);

  ast_pass_record(*ast, pass);
  return ret;

  // Shared by the three fatal arms above, so that stopping the timer cannot be
  // missed by a return added later.
fatal:
  if(time_mod)
    pass_timers_stop(options->timers, mod_qname, pass_name(pass));

  ast_pass_record(*ast, pass);

  if(pop)
    frame_pop(t);

  return AST_FATAL;
}


ast_result_t ast_visit(ast_t** ast, ast_visit_t pre, ast_visit_t post,
  pass_opt_t* options, pass_id pass)
{
  pass_opt_t* saved_opt = pass_active_opt_push(options);
  ast_result_t ret = ast_visit_rec(ast, pre, post, options, pass);
  pass_active_opt_pop(saved_opt);
  return ret;
}


ast_result_t ast_visit_scope(ast_t** ast, ast_visit_t pre, ast_visit_t post,
  pass_opt_t* options, pass_id pass)
{
  typecheck_t* t = &options->check;
  ast_t* file = ast_nearest(*ast, TK_FILE);
  ast_t* module = ast_parent(file);
  pony_assert(file != NULL);
  pony_assert(module != NULL);

  frame_push(t, NULL);
  frame_push(t, module);
  frame_push(t, file);

  ast_result_t ret = ast_visit(ast, pre, post, options, pass);

  frame_pop(t);
  frame_pop(t);
  frame_pop(t);

  return ret;
}
