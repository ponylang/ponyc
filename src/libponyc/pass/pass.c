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
#include "../type/typealias.h"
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


static int compare_alias_names(const void* a, const void* b)
{
  ast_t* def_a = (*(alias_t* const*)a)->def;
  ast_t* def_b = (*(alias_t* const*)b)->def;
  ast_t* module_a = ast_nearest(def_a, TK_MODULE);
  ast_t* module_b = ast_nearest(def_b, TK_MODULE);
  int order = strcmp(module_qualified_name(module_a),
    module_qualified_name(module_b));

  // Different paths can give two packages the same qualified name.
  if(order == 0)
    order = strcmp(module_path(module_a), module_path(module_b));

  if(order != 0)
    return order;

  return strcmp(ast_name(ast_child(def_a)), ast_name(ast_child(def_b)));
}


static size_t count_union_members(ast_t* type)
{
  size_t count = (ast_id(type) == TK_UNIONTYPE) ? ast_childcount(type) : 0;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    count += count_union_members(child);

  return count;
}


// Fold the unions in the bodies of the aliases. Whether a member is redundant
// can depend on the body of any alias that its type or its methods name, so
// fold what was written again until no body changes. Then each fold agrees with
// the bodies that the rest of the compiler sees.
//
// Two members, also of different aliases, can depend on each other so that
// either one is redundant, but not both. The first one that is folded goes, and
// the first round removes members one at a time so that the other one stays. Go
// through the aliases by name, so that the order of their declarations doesn't
// decide which one that is.
static bool fold_aliases(alias_t* aliases, pass_opt_t* options)
{
  size_t count = 0;
  size_t max_rounds = 1;

  for(alias_t* a = aliases; a != NULL; a = a->next)
  {
    count++;
    max_rounds += count_union_members(typealias_body(a->written));
  }

  if(count == 0)
    return true;

  size_t size = count * sizeof(alias_t*);
  alias_t** by_name = (alias_t**)ponyint_pool_alloc_size(size);
  alias_t** end = by_name;

  for(alias_t* a = aliases; a != NULL; a = a->next)
    *end++ = a;

  qsort(by_name, count, sizeof(alias_t*), compare_alias_names);
  ast_t* changed = NULL;

  for(size_t i = 0; i < count; i++)
  {
    ast_t* body = typealias_body(by_name[i]->def);
    fold_unions(&body, options);

    if(!type_same_tree(body, typealias_body(by_name[i]->written)))
      changed = by_name[i]->def;
  }

  // If the members depend on each other in a chain, each round settles at least
  // one more of them, and the last round changes nothing.
  for(size_t round = 0; (changed != NULL) && (round < max_rounds); round++)
  {
    changed = NULL;

    for(size_t i = 0; i < count; i++)
    {
      ast_t* body = typealias_body(by_name[i]->def);
      ast_t* folded = ast_dup(typealias_body(by_name[i]->written));
      fold_unions(&folded, options);

      if(type_same_tree(body, folded))
      {
        ast_free_unattached(folded);
      } else {
        ast_replace(&body, folded);
        changed = by_name[i]->def;
      }
    }
  }

  ponyint_pool_free_size(size, by_name);

  if(changed == NULL)
    return true;

  // Any other error could come from a body that isn't settled.
  ast_error(options->check.errors, changed,
    "can't decide which members of the unions in type alias '%s' are "
    "redundant: the answer depends on itself", ast_name(ast_child(changed)));
  options->check.expr_fatal = true;
  return false;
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
  bool ok = fold_aliases(aliases, options);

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


// Peform the AST passes on the given AST up to the specified last pass
static bool ast_passes_run(ast_t** astp, pass_opt_t* options, pass_id last)
{
  pony_assert(astp != NULL);
  bool r;
  bool is_program = ast_id(*astp) == TK_PROGRAM;
  size_t errors_before = errors_get_count(options->check.errors);

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_SYNTAX);

  if(!visit_pass(astp, options, last, &r, PASS_SUGAR, pass_sugar,
    pass_sugar_post))
    return r;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_SUGAR);

  if(options->check_tree)
    check_tree(*astp, options);

  if(!visit_pass(astp, options, last, &r, PASS_SCOPE, pass_scope, NULL))
    return r;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_SCOPE);

  if(!visit_pass(astp, options, last, &r, PASS_IMPORT, pass_import, NULL))
    return r;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_IMPORT);

  if(!visit_pass(astp, options, last, &r, PASS_NAME_RESOLUTION,
    pre_pass_names, pass_names))
    return r;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_NAME_RESOLUTION);

  if(!visit_pass(astp, options, last, &r, PASS_TYPEALIAS_RECURSION,
    pass_typealias_recursion, NULL))
    return r;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_TYPEALIAS_RECURSION);

  if(!visit_pass(astp, options, last, &r, PASS_FLATTEN, pre_pass_flatten,
    pass_flatten))
    return r;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_FLATTEN);

  if(!visit_pass(astp, options, last, &r, PASS_TRAITS, pass_traits, NULL))
    return r;

  if((last >= PASS_TRAITS) && (options->limit >= PASS_TRAITS) &&
    !simplify_inherited_methodgroups(*astp, options))
    return false;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_TRAITS);

  if(!visit_pass(astp, options, last, &r, PASS_REFER, pass_pre_refer,
    pass_refer))
    return r;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_REFER);

  bool aliases_ok = true;

  if(is_program && (last >= PASS_EXPR) && (options->limit >= PASS_EXPR))
  {
    pass_timers_start(options->timers, PASS_TIMERS_PROGRAM_MOD, "aliases");
    aliases_ok = check_aliases(*astp, options);
    pass_timers_stop(options->timers, PASS_TIMERS_PROGRAM_MOD, "aliases");

    if(options->check.expr_fatal)
      return false;
  }

  bool deferred_ok = (last < PASS_EXPR) || (options->limit < PASS_EXPR) ||
    flatten_check_deferred_types(options);

  if(!visit_pass(astp, options, last, &r, PASS_EXPR, pass_pre_expr, pass_expr))
    return r && deferred_ok;

  if(!aliases_ok)
    return false;

  if(!deferred_ok)
    return false;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_EXPR);

  // An error in an argument that a call visits early (expr_pre_call), or in a
  // right side that an assignment does (expr_pre_assign), doesn't always fail
  // the visit, so check the error count.
  if(is_program && (errors_get_count(options->check.errors) > errors_before))
    return false;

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

  size_t errors_before_flow = errors_get_count(options->check.errors);

  if(!visit_pass(astp, options, last, &r, PASS_FLOW, pass_pre_flow,
    pass_flow))
    return r;

  // An error that the flow pass records doesn't fail its visit
  // (pass_flow), so verify still runs on the same code. Record the
  // failure on the program: a later run skips the nodes this run visited.
  bool flow_failed = false;

  if(is_program)
  {
    if(errors_get_count(options->check.errors) > errors_before_flow)
      program_set_flow_failed(*astp);

    flow_failed = program_flow_failed(*astp);
    plugin_visit_ast(*astp, options, PASS_FLOW);
  }

  if(!visit_pass(astp, options, last, &r, PASS_VERIFY, pass_pre_verify,
    pass_verify))
    return r && !flow_failed &&
      (errors_get_count(options->check.errors) == errors_before);

  // An error that verify reports in a provided method doesn't fail the visit
  // (pass_pre_verify), so check the error count, or the flow failure
  // recorded above, instead.
  if(flow_failed || (errors_get_count(options->check.errors) > errors_before))
    return false;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_VERIFY);

  if(!check_limit(astp, options, PASS_FINALISER, last))
    return true;

  if(!pass_finalisers(*astp, options))
    return false;

  if(is_program)
    plugin_visit_ast(*astp, options, PASS_FINALISER);

  // Freezing the AST is the last step of the AST passes. Tools that limit
  // compilation to the finaliser pass inspect and mutate the AST afterwards,
  // so it must stay unfrozen unless compilation proceeds into reach.
  if(!check_limit(astp, options, PASS_REACH, last))
    return true;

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
  ast_t* outer = NULL;

  if(nested)
    outer = flatten_take_deferred_types(options);
  else if((pass_id)ast_checkflag(*astp, AST_FLAG_PASS_MASK) < PASS_FLATTEN)
    flatten_discard_deferred_types(options);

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
      r = false;
  }

  return r;
}


bool ast_passes_program(ast_t* ast, pass_opt_t* options)
{
  if(!ast_passes(&ast, options, PASS_ALL))
    return false;

  if(options->limit >= PASS_C)
  {
    if(!genexport_header(ast, options))
      return false;
  }

  // PASS_C is not an AST pass: it compiles each module's C shim sources
  // with the embedded clang, recording the objects on the program for the
  // link. It runs here, on the shared side of the REACH boundary, so both
  // real builds and the test harness reach it through this single call
  // site, and so clang errors fail the build before codegen starts.
  // Front-end tools stop at limit <= PASS_FINALISER and never invoke clang.
  if(options->limit >= PASS_C)
    return gencshim(ast, options);

  return true;
}


bool ast_passes_type(ast_t** astp, pass_opt_t* options, pass_id last_pass)
{
  ast_t* ast = *astp;

  pony_assert(ast_id(ast) == TK_ACTOR || ast_id(ast) == TK_CLASS ||
    ast_id(ast) == TK_STRUCT || ast_id(ast) == TK_PRIMITIVE ||
    ast_id(ast) == TK_TRAIT || ast_id(ast) == TK_INTERFACE);

  // We don't have the right frame stack for an entity, set up appropriate
  // frames
  ast_t* file = ast_parent(ast);
  ast_t* module = ast_parent(file);

  frame_push(&options->check, NULL);
  frame_push(&options->check, module);
  frame_push(&options->check, file);

  bool ok = ast_passes(astp, options, last_pass);

  frame_pop(&options->check);
  frame_pop(&options->check);
  frame_pop(&options->check);

  return ok;
}


static bool passes_types(ast_t* first, pass_opt_t* options, pass_id last_pass)
{
  for(pass_id pass = PASS_SUGAR; pass <= last_pass; pass = pass_next(pass))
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
      return false;
  }

  return true;
}


bool ast_passes_types(ast_t* first, pass_opt_t* options, pass_id last_pass)
{
  pony_assert(last_pass < PASS_ALL);

  ast_t* outer = flatten_take_deferred_types(options);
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

  return codegen(program, options);
}


void ast_pass_record(ast_t* ast, pass_id pass)
{
  pony_assert(ast != NULL);

  if(pass == PASS_ALL)
    return;

  ast_clearflag(ast, AST_FLAG_PASS_MASK);
  ast_setflag(ast, (int)pass);
}


ast_result_t ast_visit(ast_t** ast, ast_visit_t pre, ast_visit_t post,
  pass_opt_t* options, pass_id pass)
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
      switch(ast_visit(&child, pre, post, options, pass))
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
