#include "consumed_field.h"
#include "exits.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "../expr/match.h"
#include "../pass/traits.h"
#include "../reach/reach.h"
#include "../type/guard.h"
#include "../type/lookup.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// The check of a call has two runs. The first run reads each method as it is
// written, where a type parameter can be any type. If that finds an error, the
// second run reads each method with the type arguments that it's called with.
// If both find an error, both run again and leave out types that no value can
// have (only_possible). If any run finds no error, the call is safe.
//
// An instance is a method that the second run reads, with its type arguments.
// The code that the second run starts in has one as well, without a method or
// type arguments. The first run has none.
typedef struct instance_t
{
  ast_t* method;
  // NULL for the code that the second run starts in; otherwise `thistype` is
  // NULL.
  deferred_reification_t* reify;
  // Whether the type arguments can have open type parameters of the calling
  // code: they are as written there, without the caller's own type arguments,
  // or the caller's instance has this set. A result then has to hold for all
  // type arguments, as in the first run. Only set if they mention a type
  // parameter that typeparam_can_be_bare accepts, because only an argument of
  // an FFI call depends on it.
  bool as_written;
} instance_t;

static size_t instance_hash(instance_t* i)
{
  return ponyint_hash_ptr(i->method);
}

static bool instance_cmp(instance_t* a, instance_t* b)
{
  return (a->method == b->method) &&
    (a->as_written == b->as_written) &&
    guard_typeargs_same(a->reify->type_typeargs, b->reify->type_typeargs) &&
    guard_typeargs_same(a->reify->method_typeargs, b->reify->method_typeargs);
}

static void instance_free(instance_t* i)
{
  deferred_reify_free(i->reify);
  POOL_FREE(instance_t, i);
}

DECLARE_HASHMAP(instance_map, instance_map_t, instance_t);

DEFINE_HASHMAP(instance_map, instance_map_t, instance_t, instance_hash,
  instance_cmp, instance_free);

// The most instances that one second run reads. This doesn't count those that
// have only program-declared type parameters as type arguments, or none. A
// program has a limited number of those, however its methods call each other.
#define MAX_INSTANCES 500

typedef enum checked_status_t
{
  CHECKED_NOT_YET,
  // The code has no error, as long as the code assumed safe in the same pass
  // has none. Recursion makes a pass assume that a method or a default argument
  // is safe before it has checked all of it.
  CHECKED_ASSUMED_SAFE,
  CHECKED_SAFE,
  CHECKED_ERROR
} checked_status_t;

// The result for a method, a method reference, a default argument, an argument
// that a call omits, the argument that the call in a partial application's
// lambda gets from a parameter of the lambda, or an argument of an FFI call.
typedef struct checked_t
{
  ast_t* ast;
  // What `ast` is read for, or NULL in the first run.
  instance_t* instance;
  checked_status_t status;
  consumed_field_error_t error;
  // For CHECKED_ASSUMED_SAFE: the pass that assumes it, whether that pass is
  // still checking the code, and whether other code relied on the assumption
  // while it was.
  size_t pass;
  bool open;
  bool relied_on;
  // The next one that the same pass assumes safe.
  struct checked_t* next;
} checked_t;

static size_t checked_hash(checked_t* c)
{
  return ponyint_hash_ptr(c->ast) ^ ponyint_hash_ptr(c->instance);
}

static bool checked_cmp(checked_t* a, checked_t* b)
{
  return (a->ast == b->ast) && (a->instance == b->instance);
}

static void checked_free(checked_t* c)
{
  POOL_FREE(checked_t, c);
}

DECLARE_HASHMAP(checked_map, checked_map_t, checked_t);

DEFINE_HASHMAP(checked_map, checked_map_t, checked_t, checked_hash,
  checked_cmp, checked_free);

struct consumed_field_t
{
  const char* name;
  // The entity that defines the field, or NULL when it isn't known.
  ast_t* type_def;
  // The last `var` field reference before the field on the path to it, or NULL.
  ast_t* parent;
  // The reference to a local, a parameter or `this` that the path starts at.
  ast_t* root;

  // Whether to leave out types that no value can have. A call that is an error
  // without this can be safe with it.
  bool only_possible;
  // The first run's results without and with `only_possible`.
  checked_map_t checked;
  checked_map_t checked_possible;
  // The second run's results for a call, and the instances that they are for.
  checked_map_t checked_instances;
  instance_map_t instances;
  instance_t start;
  // How the code that's being checked can end: one body or default argument,
  // with one set of type arguments.
  exits_memo_t* exits;
  // How many of the instances count for MAX_INSTANCES.
  size_t instance_count;
  size_t pass;
  checked_t* assumed;
  // The current pass relied on a method being safe that has an error.
  bool wrong_assumption;
  // The error that the current pass stopped at.
  consumed_field_error_t error;
  guard_this_pool_t this_pool;
};

static const char* field_ref_name(ast_t* ref)
{
  return ast_name(ast_childidx(ref, 1));
}

// What the field or tuple element `ref` is read from.
static ast_t* path_origin(ast_t* ref)
{
  return unwrap_single_seq_expr(ast_child(ref));
}

static bool is_path_step(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    case TK_TUPLEELEMREF:
      return true;

    default:
      return false;
  }
}

consumed_field_t* consumed_field_new(ast_t* field)
{
  pony_assert(ast_id(field) == TK_FVARREF);

  consumed_field_t* f = POOL_ALLOC(consumed_field_t);
  memset(f, 0, sizeof(consumed_field_t));
  f->name = field_ref_name(field);
  f->type_def = typeparam_nominal_def(ast_type(ast_child(field)));

  ast_t* p = path_origin(field);

  while(is_path_step(p))
  {
    if((ast_id(p) == TK_FVARREF) && (f->parent == NULL))
      f->parent = p;

    p = path_origin(p);
  }

  f->root = p;

  // The refer pass rejects a consume of a field that is reached any other way
  // (generate_multi_dot_name).
  pony_assert((ast_id(f->root) == TK_VARREF) ||
    (ast_id(f->root) == TK_LETREF) || (ast_id(f->root) == TK_PARAMREF) ||
    (ast_id(f->root) == TK_THIS));
  return f;
}

static void free_instances(consumed_field_t* f)
{
  checked_map_destroy(&f->checked_instances);
  memset(&f->checked_instances, 0, sizeof(checked_map_t));
  instance_map_destroy(&f->instances);
  memset(&f->instances, 0, sizeof(instance_map_t));
  f->instance_count = 0;
}

void consumed_field_free(consumed_field_t* f)
{
  checked_map_destroy(&f->checked);
  checked_map_destroy(&f->checked_possible);
  free_instances(f);
  POOL_FREE(consumed_field_t, f);
}

// Whether the objects of two field references can have the same type. `a` and
// `b` are what typeparam_nominal_def gives for the types of the objects. NULL
// means that the type isn't known. For example, a type parameter constrained
// by an interface can stand for any class that fits. A type that is itself an
// interface or a trait is different from every class. It has no fields, so a
// field reference on it is in an iftype branch that can't run.
static bool can_be_same_type(ast_t* a, ast_t* b)
{
  return (a == NULL) || (b == NULL) || (a == b);
}

// Sets `error`. Always returns true.
static bool set_error(consumed_field_error_t* error, ast_t* at,
  consumed_field_error_kind_t kind)
{
  error->at = at;
  error->kind = kind;
  return true;
}

// Whether the `var` field `fvar` can be the consumed field.
static bool can_be_consumed(const consumed_field_t* f, ast_t* fvar)
{
  pony_assert(ast_id(fvar) == TK_FVARREF);

  return (field_ref_name(fvar) == f->name) && can_be_same_type(f->type_def,
    typeparam_nominal_def(ast_type(ast_child(fvar))));
}

bool consumed_field_use_error(const consumed_field_t* f, ast_t* fvar,
  consumed_field_error_t* error)
{
  return can_be_consumed(f, fvar) &&
    set_error(error, fvar, CONSUMED_FIELD_USE);
}

// Whether the `var` field `fvar` can be one that the consumed field was reached
// through: it has the name of such a field, and its object can have the same
// type.
static bool is_parent_field(const consumed_field_t* f, ast_t* fvar)
{
  pony_assert(ast_id(fvar) == TK_FVARREF);

  if(f->parent == NULL)
    return false;

  const char* name = field_ref_name(fvar);
  ast_t* def = typeparam_nominal_def(ast_type(ast_child(fvar)));

  for(ast_t* p = f->parent; p != f->root; p = path_origin(p))
  {
    if((ast_id(p) == TK_FVARREF) && (field_ref_name(p) == name) &&
      can_be_same_type(def, typeparam_nominal_def(ast_type(ast_child(p)))))
      return true;
  }

  return false;
}

// Whether `ref`, in the method that consumed the field, is the local, the
// parameter or the `this` that the consumed field was reached through.
static bool is_root(const consumed_field_t* f, ast_t* ref)
{
  if(ast_id(ref) != ast_id(f->root))
    return false;

  return (ast_id(ref) == TK_THIS) ||
    ((ast_data(ref) != NULL) && (ast_data(ref) == ast_data(f->root)));
}

bool consumed_field_write_error(const consumed_field_t* f, ast_t* target,
  consumed_field_error_t* error)
{
  bool is_parent = false;

  switch(ast_id(target))
  {
    case TK_FVARREF:
      if(consumed_field_use_error(f, target, error))
        return true;

      is_parent = is_parent_field(f, target);
      break;

    case TK_VARREF:
      is_parent = is_root(f, target);
      break;

    default: {}
  }

  return is_parent && set_error(error, target, CONSUMED_FIELD_PARENT_WRITE);
}

bool consumed_field_consume_error(const consumed_field_t* f, ast_t* consume,
  consumed_field_error_t* error)
{
  pony_assert(ast_id(consume) == TK_CONSUME);
  ast_t* term = unwrap_single_seq_expr(ast_childidx(consume, 1));
  bool is_var_field = ast_id(term) == TK_FVARREF;

  if(is_var_field ? is_parent_field(f, term) : is_root(f, term))
    return set_error(error, consume, CONSUMED_FIELD_PARENT_CONSUME);

  return is_var_field && consumed_field_use_error(f, term, error);
}

// Records the error that the current pass stops at. Always returns false.
static bool found_error(consumed_field_t* f, ast_t* at,
  consumed_field_error_kind_t kind)
{
  set_error(&f->error, at, kind);
  return false;
}

static bool unresolved_method(consumed_field_t* f, ast_t* method_ref)
{
  return found_error(f, method_ref, CONSUMED_FIELD_UNRESOLVED_METHOD);
}

static bool typeargs_over_limit(ast_t* typeargs)
{
  for(ast_t* arg = (typeargs != NULL) ? ast_child(typeargs) : NULL;
    arg != NULL; arg = ast_sibling(arg))
  {
    if(reach_type_over_limit(arg))
      return true;
  }

  return false;
}

// The instance of `method` with the type arguments in `reify`, which this takes
// over. Returns NULL at a limit.
static instance_t* get_instance(consumed_field_t* f, ast_t* method,
  deferred_reification_t* reify, bool as_written)
{
  instance_t key = {method, reify, as_written};
  size_t index = HASHMAP_UNKNOWN;
  instance_t* i = instance_map_get(&f->instances, &key, &index);

  if(i != NULL)
  {
    deferred_reify_free(reify);
    return i;
  }

  if((guard_this_pool_typeargs_limited(&f->this_pool, reify->type_typeargs) ||
    guard_this_pool_typeargs_limited(&f->this_pool, reify->method_typeargs)) &&
    (typeargs_over_limit(reify->type_typeargs) ||
    typeargs_over_limit(reify->method_typeargs) ||
    (++f->instance_count > MAX_INSTANCES)))
  {
    deferred_reify_free(reify);
    return NULL;
  }

  i = POOL_ALLOC(instance_t);
  *i = key;
  instance_map_putindex(&f->instances, i, index);
  return i;
}

// What code is checked for. Also the argument of the callbacks.
typedef struct callee_ctx_t
{
  consumed_field_t* f;
  pass_opt_t* opt;
  instance_t* in;
  ast_t* indeterminate_iftype;
} callee_ctx_t;

// Selects the branches of `iftype_set` that can run. Pass false for
// `record_indeterminate` when probing branches without reporting an
// indeterminate iftype.
static void select_iftype_branches(callee_ctx_t* c, ast_t* iftype_set,
  ast_t** first, ast_t** second, bool record_indeterminate)
{
  AST_GET_CHILDREN(iftype_set, left_control, right);
  ast_t* left = ast_childidx(left_control, 2);
  bool has_reify = (c->in != NULL) && (c->in->reify != NULL);
  iftype_eval_t eval = guard_eval_iftype_reified(left_control,
    has_reify ? c->in->reify : NULL, c->opt);

  if(eval == IFTYPE_TRUE)
  {
    *first = left;
    *second = NULL;
    return;
  }

  if(eval == IFTYPE_FALSE)
  {
    *first = right;
    *second = NULL;
    return;
  }

  if(record_indeterminate && (eval == IFTYPE_INDETERMINATE) &&
    (c->indeterminate_iftype == NULL))
    c->indeterminate_iftype = iftype_set;

  *first = left;
  *second = right;
}

static void pick_iftype_branches(ast_t* iftype_set, ast_t** first,
  ast_t** second, void* arg)
{
  select_iftype_branches((callee_ctx_t*)arg, iftype_set, first, second, true);
}

static void pick_exits_iftype_branches(ast_t* iftype_set, ast_t** first,
  ast_t** second, void* arg)
{
  select_iftype_branches((callee_ctx_t*)arg, iftype_set, first, second, false);
}

static void pick_all_iftype_branches(ast_t* iftype_set, ast_t** first,
  ast_t** second, void* arg)
{
  (void)arg;
  AST_GET_CHILDREN(iftype_set, left_control, right);
  *first = ast_childidx(left_control, 2);
  *second = right;
}

static exits_ctx_t exits_context(callee_ctx_t* c)
{
  exits_ctx_t ctx = {c->opt, &c->f->exits, pick_exits_iftype_branches, c};
  return ctx;
}

// Whether `part` can run if the expression around it does.
static bool part_runs(ast_t* part, void* arg)
{
  exits_ctx_t ctx = exits_context((callee_ctx_t*)arg);
  return exits_part_runs(&ctx, part);
}

// Whether `expr` can complete. A call only runs its method, and an FFI call
// only calls C, if the call can complete.
static bool can_complete(ast_t* expr, void* arg)
{
  exits_ctx_t ctx = exits_context((callee_ctx_t*)arg);
  return (exits_of(&ctx, expr) & EXIT_COMPLETES) != 0;
}

static checked_t* get_checked(consumed_field_t* f, instance_t* in, ast_t* ast)
{
  checked_map_t* map = &f->checked_instances;

  if(in == NULL)
    map = f->only_possible ? &f->checked_possible : &f->checked;

  checked_t key;
  key.ast = ast;
  key.instance = in;
  size_t index = HASHMAP_UNKNOWN;
  checked_t* c = checked_map_get(map, &key, &index);

  if(c == NULL)
  {
    c = POOL_ALLOC(checked_t);
    memset(c, 0, sizeof(checked_t));
    c->ast = ast;
    c->instance = in;
    c->status = CHECKED_NOT_YET;
    checked_map_putindex(map, c, index);
  }

  return c;
}

// The check_ functions below return false at the first error that they find,
// after found_error records it. `in` is what they read the code for, or NULL in
// the first run.

typedef bool (*check_fn_t)(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* ast);

static bool check_callee_code(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* ast);

// Runs `check` on `ast` with its own results for how code can end.
static bool check_separately(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, check_fn_t check, ast_t* ast)
{
  exits_memo_t* outer = f->exits;
  f->exits = NULL;
  bool ok = check(f, opt, in, ast);
  exits_memo_free(&f->exits);
  f->exits = outer;
  return ok;
}

// Runs `check` on `ast` at most once in a pass for each `key` and `in`, and
// returns its result.
static bool check_once(consumed_field_t* f, pass_opt_t* opt, instance_t* in,
  ast_t* key, check_fn_t check, ast_t* ast)
{
  checked_t* c = get_checked(f, in, key);

  switch(c->status)
  {
    case CHECKED_NOT_YET:
      break;

    case CHECKED_SAFE:
      return true;

    case CHECKED_ERROR:
      f->error = c->error;
      return false;

    case CHECKED_ASSUMED_SAFE:
      if(c->pass == f->pass)
      {
        if(c->open)
          c->relied_on = true;

        return true;
      }
      break;
  }

  c->status = CHECKED_ASSUMED_SAFE;
  c->pass = f->pass;
  c->open = true;
  c->relied_on = false;
  c->next = f->assumed;
  f->assumed = c;

  bool ok = check_separately(f, opt, in, check, ast);
  c->open = false;

  if(!ok)
  {
    c->status = CHECKED_ERROR;
    c->error = f->error;

    if(c->relied_on)
      f->wrong_assumption = true;
  }

  return ok;
}

// Checks the body of `method`, a method of a concrete type.
static bool check_body(consumed_field_t* f, pass_opt_t* opt, instance_t* in,
  ast_t* method)
{
  // A behaviour or an actor's constructor runs asynchronously. The current
  // actor runs it after the assignment has written the field. Another actor can
  // run it before that, but it can't reach the field, because the code that
  // consumed the field can write to the field's object.
  if((ast_id(method) == TK_BE) || ((ast_id(method) == TK_NEW) &&
    (ast_id(method_entity(method)) == TK_ACTOR)))
    return true;

  // The default arguments that a call uses are checked at the call
  // (check_omitted_arg), so this checks only the body.
  return check_once(f, opt, in, method, check_callee_code,
    ast_childidx(method, 7));
}

static bool check_omitted_arg(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* arg);

// Checks the default argument of the parameter at `index` of `method`, a method
// of a concrete type, for a call that has no argument for it.
static bool check_param_default(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* method, size_t index)
{
  // Not every method that a call can run has the parameter or gives it a
  // default.
  ast_t* param = ast_childidx(ast_childidx(method, 3), index);
  ast_t* def_arg = (param != NULL) ? ast_childidx(param, 2) : NULL;

  if((def_arg == NULL) || (ast_id(def_arg) == TK_NONE))
    return true;

  if(is_passed_on_default(def_arg))
  {
    // A partial application's lambda omits the argument in its own call.
    ast_t* arg = passed_on_arg(method, param);
    return check_once(f, opt, in, arg, check_omitted_arg, arg);
  }

  return check_once(f, opt, in, def_arg, check_callee_code, def_arg);
}

// Passed for a parameter's index to check a method's body.
#define METHOD_BODY ((size_t)-1)

// Passed to check the body of an eq that a match runs. Its only argument is the
// value that's matched.
#define PATTERN_EQ_BODY ((size_t)-2)

// The number of arguments in the call whose method reference is `method_ref`,
// or that C passes if this is the method of an `addressof`. SIZE_MAX if it's
// neither.
static size_t argument_count(ast_t* method_ref)
{
  ast_t* call = ast_parent(method_ref);

  if((call != NULL) && (ast_id(call) == TK_ADDRESS))
    return addressof_param_count(call);

  if((call == NULL) || (ast_id(call) != TK_CALL) ||
    (ast_child(call) != method_ref))
    return SIZE_MAX;

  return ast_childcount(ast_childidx(call, 1));
}

// Checks the body of `method` if `param` is METHOD_BODY or PATTERN_EQ_BODY, and
// otherwise its default argument for the parameter at that index. With the
// body, this also checks the default arguments for the parameters after the
// call's arguments. The call has no TK_OMITTEDARG for those. They run before a
// behaviour or an actor's constructor does.
static bool check_method(consumed_field_t* f, pass_opt_t* opt, instance_t* in,
  ast_t* method_ref, ast_t* method, size_t param)
{
  pony_assert((ast_id(method) == TK_FUN) || (ast_id(method) == TK_BE) ||
    (ast_id(method) == TK_NEW));

  ast_t* entity = method_entity(method);
  pony_assert(entity != NULL);

  // The method that runs is a concrete type's, with its own body and default
  // arguments. It can be synchronous even if this one is a behaviour.
  if((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE))
    return found_error(f, method_ref, CONSUMED_FIELD_UNKNOWN_METHOD);

  if((param != METHOD_BODY) && (param != PATTERN_EQ_BODY))
    return check_param_default(f, opt, in, method, param);

  size_t count = ast_childcount(ast_childidx(method, 3));

  size_t given = (param == PATTERN_EQ_BODY) ? 1 : argument_count(method_ref);

  for(size_t i = given; i < count; i++)
  {
    if(!check_param_default(f, opt, in, method, i))
      return false;
  }

  return check_body(f, opt, in, method);
}

// Whether typeparam_can_be_bare is true for a type parameter in `type`. `type`
// can be NULL.
static bool mentions_typeparam_that_can_be_bare(ast_t* type)
{
  if(type == NULL)
    return false;

  if((ast_id(type) == TK_TYPEPARAMREF) && typeparam_can_be_bare(type))
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(mentions_typeparam_that_can_be_bare(child))
      return true;
  }

  return false;
}

// check_method for `method` with the type arguments of the type in `found` and
// the method type arguments `typeargs`. `as_written` is as in instance_t, but
// before the check for a type parameter that typeparam_can_be_bare accepts.
static bool check_method_instance(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method_ref, deferred_reification_t* found, ast_t* method,
  ast_t* typeargs, bool as_written, size_t param)
{
  deferred_reification_t* reify = deferred_reify_dup_for(found,
    ast_childidx(method, 2), typeargs, opt);

  as_written = as_written &&
    (mentions_typeparam_that_can_be_bare(reify->type_typeargs) ||
    mentions_typeparam_that_can_be_bare(reify->method_typeargs));
  instance_t* in = get_instance(f, method, reify, as_written);

  if(in == NULL)
    return unresolved_method(f, method_ref);

  return check_method(f, opt, in, method_ref, method, param);
}

// Checks the methods that a call of `name` on `type` can run, with the method
// type arguments `typeargs` or NULL. `method_ref` is the node for an error that
// isn't in one of those methods. If C makes the call, it's the bare lambda
// expression passed to C. `as_written` is as for check_method_instance. `param`
// is as for check_method.
static bool check_call_on_type(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* method_ref, ast_t* receiver, ast_t* type,
  const char* name, ast_t* typeargs, bool as_written, size_t param)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(!check_call_on_type(f, opt, in, method_ref, receiver, member, name,
          typeargs, as_written, param))
          return false;
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      // Any runtime receiver of an intersection satisfies every member, so one
      // safe member suffices. If none is safe, the error is the first one's.
      consumed_field_error_t first = {NULL, CONSUMED_FIELD_NO_ERROR};
      bool found = false;

      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(!lookup_has_method(member, name))
          continue;

        found = true;

        if(check_call_on_type(f, opt, in, method_ref, receiver, member, name,
          typeargs, as_written, param))
          return true;

        if(first.at == NULL)
          first = f->error;
      }

      if(!found)
        return unresolved_method(f, method_ref);

      f->error = first;
      return false;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return unresolved_method(f, method_ref);

      bool ok = check_call_on_type(f, opt, in, method_ref, receiver, unfolded,
        name, typeargs, as_written, param);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return check_call_on_type(f, opt, in, method_ref, receiver,
        ast_childidx(type, 1), name, typeargs, as_written, param);

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);

      if(constraint == NULL)
        return unresolved_method(f, method_ref);

      return check_call_on_type(f, opt, in, method_ref, receiver, constraint,
        name, typeargs, as_written, param);
    }

    default:
    {
      ast_t* r_type = ast_dup(type);
      ast_t* r_typeargs = (typeargs != NULL) ? ast_dup(typeargs) : NULL;
      bool isolated = guard_this_pool_isolate(&f->this_pool, &r_type,
        &r_typeargs, opt);

      if(!isolated)
        r_type = ast_dup(type);

      // `type` can have a field with this name instead, in an iftype branch
      // that can't run: a type argument that fails the condition replaces the
      // type parameter there too.
      deferred_reification_t* method = lookup_has_method(r_type, name) ?
        lookup_try_default(opt, method_ref, r_type, name, true) : NULL;

      if(method == NULL)
      {
        ast_free_unattached(r_type);
        ast_free_unattached(r_typeargs);
        return unresolved_method(f, method_ref);
      }

      bool indeterminate = false;
      bool ok = true;

      if(!isolated)
      {
        astlist_t* methods = lookup_all_group_methods(method->ast);

        for(astlist_t* p = methods; ok && (p != NULL); p = astlist_next(p))
          ok = check_method(f, opt, NULL, method_ref, astlist_data(p), param);

        astlist_free(methods);
      } else {
        astlist_t* methods = lookup_reachable_methods_ex(opt, method,
          r_typeargs, false, &indeterminate);

        if(in != NULL)
        {
          ast_free_unattached(method->thistype);
          method->thistype = NULL;

          for(astlist_t* p = methods; ok && (p != NULL); p = astlist_next(p))
            ok = check_method_instance(f, opt, method_ref, method,
              astlist_data(p), r_typeargs, as_written || in->as_written, param);
        } else {
          for(astlist_t* p = methods; ok && (p != NULL); p = astlist_next(p))
            ok = check_method(f, opt, NULL, method_ref, astlist_data(p), param);
        }

        astlist_free(methods);
      }

      deferred_reify_free(method);
      ast_free_unattached(r_type);
      ast_free_unattached(r_typeargs);

      if(ok && indeterminate)
        ok = found_error(f, method_ref, CONSUMED_FIELD_UNKNOWN_METHOD);

      return ok;
    }
  }
}

// A call to check with guard_check_possible_types. The fields are as for
// check_call_on_type.
typedef struct possible_call_t
{
  consumed_field_t* f;
  instance_t* in;
  ast_t* method_ref;
  ast_t* receiver;
  const char* name;
  ast_t* typeargs;
  bool as_written;
  size_t param;
} possible_call_t;

static guard_property_t check_possible_type(const guard_possible_type_t* type,
  void* arg, pass_opt_t* opt)
{
  possible_call_t* call = (possible_call_t*)arg;

  if(!lookup_has_method(type->type, call->name))
    return GUARD_PROPERTY_UNKNOWN;

  if(check_call_on_type(call->f, opt, call->in, call->method_ref,
    call->receiver, type->type, call->name, call->typeargs,
    call->as_written, call->param))
    return GUARD_PROPERTY_HOLDS;

  // A concrete type's own method runs, so the error is about that one.
  return is_concrete_nominal(type->type) ? GUARD_PROPERTY_NEVER :
    GUARD_PROPERTY_FAILS;
}

static bool possible_type_relevant(ast_t* type, void* arg)
{
  return lookup_has_method(type, ((possible_call_t*)arg)->name);
}

// Sets the error for a type that the call isn't safe on. This checks the call
// again, because the types that were checked after it can have set another one.
static void possible_type_failed(const guard_possible_type_t* type, void* arg,
  pass_opt_t* opt)
{
  check_possible_type(type, arg, opt);
}

// Checks the methods that a call of `name` on `type` can run, like
// check_call_on_type. But it leaves out each combination of types in an
// intersection that the compiler can tell no type satisfies.
static bool check_possible_types(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* method_ref, ast_t* receiver, ast_t* type,
  const char* name, ast_t* typeargs, bool as_written, size_t param)
{
  possible_call_t call = {f, in, method_ref, receiver, name, typeargs,
    as_written, param};
  guard_possible_check_t check = {check_possible_type, possible_type_failed,
    possible_type_relevant, &call};

  switch(guard_check_possible_types(&check, type, opt))
  {
    case GUARD_PROPERTY_HOLDS: return true;
    case GUARD_PROPERTY_FAILS: return false;
    default: return unresolved_method(f, method_ref);
  }
}

// Checks the methods that a call of `name` on `type` can run, with the method
// type arguments `typeargs` or NULL. The types are as they're written in the
// code that `in` is for. The other parameters are as for check_call_on_type.
static bool check_call_as_written(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* method_ref, ast_t* receiver, ast_t* type,
  const char* name, ast_t* typeargs, size_t param)
{
  // What is true of the types as they're written is true for all type
  // arguments. Those types can also say more than the ones with the type
  // arguments, because an iftype narrows type parameters. This comes first
  // because type arguments can keep growing in a recursive method.
  bool has_typeargs = (in != NULL) && (in->reify != NULL);

  if(check_call_on_type(f, opt, in, method_ref, receiver, type, name, typeargs,
    has_typeargs, param))
    return true;

  ast_t* r_type = NULL;
  ast_t* r_typeargs = NULL;
  bool ok = false;

  if(has_typeargs)
  {
    r_type = deferred_reify_keep_isects(in->reify, type, opt);

    if(typeargs != NULL)
      r_typeargs = deferred_reify_keep_isects(in->reify, typeargs, opt);

    ok = check_call_on_type(f, opt, in, method_ref, receiver, r_type, name,
      r_typeargs, false, param);
  }

  // This comes last because it can check many more methods, and MAX_INSTANCES
  // counts them.
  if(!ok && f->only_possible)
  {
    ok = check_possible_types(f, opt, in, method_ref, receiver, type, name,
      typeargs, has_typeargs, param) ||
      ((r_type != NULL) && check_possible_types(f, opt, in, method_ref,
        receiver, r_type, name, r_typeargs, false, param));
  }

  ast_free_unattached(r_type);
  ast_free_unattached(r_typeargs);
  return ok;
}

// Checks the methods that `method_ref` can refer to. `param` is as for
// check_method.
static bool check_method_ref(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* method_ref, size_t param)
{
  AST_GET_CHILDREN(method_ref_unqualified(method_ref), receiver, method);

  ast_t* type = ast_type(receiver);
  ast_t* effective_type = called_receiver_type(opt, method_ref, type);
  bool ok = check_call_as_written(f, opt, in, method_ref, receiver,
    effective_type, ast_name(method), method_ref_typeargs(method_ref), param);

  if(effective_type != type)
    ast_free_unattached(effective_type);

  return ok;
}

static bool check_method_ref_body(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* method_ref)
{
  return check_method_ref(f, opt, in, method_ref, METHOD_BODY);
}

// Checks the eq method that a match runs on the value of `pattern`.
static bool check_pattern_eq(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* pattern)
{
  return check_call_as_written(f, opt, in, pattern, pattern, ast_type(pattern),
    stringtab(opt->strtab, "eq"), NULL, PATTERN_EQ_BODY);
}

static bool check_callee_pattern(ast_t* pattern, void* arg)
{
  callee_ctx_t* c = (callee_ctx_t*)arg;

  // A match compares each value before it evaluates the next part of the
  // pattern, so a later part that jumps away makes no difference.
  if(!can_complete(pattern, c))
    return true;

  for(ast_t* part = pattern; ast_id(part) != TK_CASE; part = ast_parent(part))
  {
    if(!part_runs(part, c))
      return true;
  }

  return check_pattern_eq(c->f, c->opt, c->in, pattern);
}

static bool check_consumed_ffi_lambda(ast_t* expr, ast_t* type,
  const char* method, bool substituted, void* ctx)
{
  callee_ctx_t* c = (callee_ctx_t*)ctx;

  // The type arguments mustn't be applied to a type that already has them.
  if(substituted)
    return check_call_on_type(c->f, c->opt, c->in, expr, expr, type, method,
      NULL, false, METHOD_BODY);

  return check_call_as_written(c->f, c->opt, c->in, expr, expr, type, method,
    NULL, METHOD_BODY);
}

// C can get a bare lambda from `expr` for some type arguments. If the code is
// read as it's written, this is an error, so that the check with the type
// arguments decides. Otherwise the type parameter belongs to the code that
// consumed the field, either its method or its type. No type argument is known
// for it there, and the value is accepted.
static bool check_consumed_ffi_open_value(ast_t* expr, ast_t* type, void* ctx)
{
  callee_ctx_t* c = (callee_ctx_t*)ctx;

  if((c->in == NULL) || c->in->as_written ||
    (ast_id(type) != TK_TYPEPARAMREF))
    return found_error(c->f, expr, CONSUMED_FIELD_UNKNOWN_BARE_LAMBDA);

  return true;
}

// Checks the body of each bare lambda that `arg`, an argument of an FFI call,
// passes to C, when `arg` or a branch of it has a concrete bare-lambda type, or
// gets one from the type arguments of `in`. An error is at the expression that
// gives C the value, and not in called code, if the code that C can call isn't
// known, or if the second run stops at a limit. At a limit,
// both_runs_have_error returns the first run's error instead.
static bool check_ffi_arg(consumed_field_t* f, pass_opt_t* opt, instance_t* in,
  ast_t* arg)
{
  callee_ctx_t ctx = {f, opt, in, NULL};
  ffi_arg_visitor_t visitor = {(in != NULL) ? in->reify : NULL,
    pick_exits_iftype_branches, check_consumed_ffi_lambda,
    check_consumed_ffi_open_value, part_runs, can_complete, &ctx};

  return control_visit_ffi_arg_bare_lambdas(opt, arg, &visitor);
}

static bool top_level_part_runs(ast_t* part, void* arg)
{
  callee_ctx_t* c = (callee_ctx_t*)arg;
  exits_ctx_t ctx = {c->opt, &c->f->exits, pick_all_iftype_branches, c};
  return exits_part_runs(&ctx, part);
}

static bool top_level_can_complete(ast_t* expr, void* arg)
{
  callee_ctx_t* c = (callee_ctx_t*)arg;
  exits_ctx_t ctx = {c->opt, &c->f->exits, pick_all_iftype_branches, c};
  return (exits_of(&ctx, expr) & EXIT_COMPLETES) != 0;
}

// Checks a top-level FFI call argument in the consuming method, where both
// branches of every iftype expression are checked.
static bool check_top_level_ffi_arg(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* arg)
{
  callee_ctx_t ctx = {f, opt, in, NULL};
  ffi_arg_visitor_t visitor = {(in != NULL) ? in->reify : NULL,
    pick_all_iftype_branches, check_consumed_ffi_lambda,
    check_consumed_ffi_open_value, top_level_part_runs,
    top_level_can_complete, &ctx};

  return control_visit_ffi_arg_bare_lambdas(opt, arg, &visitor);
}

// Checks the default arguments that `arg` stands for. `arg` is an argument that
// a call omits, or that a partial application's lambda passes on. The default
// of the receiver's own method runs, so this checks the default of each method
// that the call can run. In an intersection, one member whose default for this
// parameter is safe suffices. It can be another member for each argument. An
// argument with AST_FLAG_ONLY_DEFAULT is a copy of the only default that can
// run.
static bool check_omitted_arg(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* arg)
{
  // In the first run, check the original uncopied default unsubstituted so
  // copied defaults match method bodies and cannot mix substituted and
  // unsubstituted branches.
  if((in == NULL) && ast_checkflag(arg, AST_FLAG_ONLY_DEFAULT))
  {
    ast_t* method = (ast_t*)ast_data(arg);
    pony_assert(method != NULL);
    return check_param_default(f, opt, NULL, method, ast_index(arg));
  }

  ast_t* positional = ast_parent(arg);
  pony_assert(ast_id(positional) == TK_POSITIONALARGS);
  pony_assert(ast_id(ast_parent(positional)) == TK_CALL);
  return check_method_ref(f, opt, in, ast_child(ast_parent(positional)),
    ast_index(arg));
}

static bool is_omitted_arg(pass_opt_t* opt, ast_t* ast)
{
  return (ast_parent(ast) != NULL) &&
    (ast_id(ast_parent(ast)) == TK_POSITIONALARGS) &&
    arg_is_omitted(ast, opt->strtab);
}

// Checks an iftype in a called method or in a default argument.
static bool check_iftype(consumed_field_t* f, pass_opt_t* opt, instance_t* in,
  ast_t* iftype)
{
  callee_ctx_t ctx = {f, opt, in, NULL};
  ast_t* first;
  ast_t* second;
  pick_iftype_branches(iftype, &first, &second, &ctx);

  if(!check_callee_code(f, opt, in, first))
    return false;

  if((second != NULL) && !check_callee_code(f, opt, in, second))
    return false;

  if(ctx.indeterminate_iftype != NULL)
    return found_error(f, ctx.indeterminate_iftype,
      CONSUMED_FIELD_INDETERMINATE_IFTYPE);

  return true;
}

// Checks the target or the tuple of targets `target`, in a called method. An
// assignment writes each target before it evaluates the next one, see
// assign_tuple in codegen/genoperator.c.
static bool check_callee_targets(callee_ctx_t* ctx, ast_t* target)
{
  if(!part_runs(target, ctx))
    return true;

  target = unwrap_single_seq_expr(target);

  if(ast_id(target) == TK_TUPLE)
  {
    for(ast_t* child = ast_child(target); child != NULL;
      child = ast_sibling(child))
    {
      if(!check_callee_targets(ctx, child))
        return false;
    }

    return true;
  }

  if((ast_id(target) == TK_FVARREF) && is_parent_field(ctx->f, target) &&
    can_complete(target, ctx))
    return found_error(ctx->f, target, CONSUMED_FIELD_PARENT_WRITE);

  return true;
}

// Whether the program gets to use `ref`, a reference to a method or a field: to
// call the method, to read or write the field, or to give C its address. C uses
// the operand of an `addressof` after the other arguments of the FFI call have
// run.
static bool reference_is_used(callee_ctx_t* ctx, ast_t* ref)
{
  ast_t* user = ast_parent(ref);

  if(ast_id(user) == TK_ADDRESS)
  {
    while((user != NULL) && (ast_id(user) != TK_FFICALL))
      user = ast_parent(user);

    pony_assert(user != NULL);
    return can_complete(user, ctx);
  }

  return can_complete((is_method_ref(ref) && (ast_id(user) == TK_CALL)) ?
    user : ref, ctx);
}

// Checks code in a called method or a default argument. The caller has made sure
// that the code can run. The locals and the `this` that it names aren't those of
// the method that consumed the field.
static bool check_callee_code(consumed_field_t* f, pass_opt_t* opt,
  instance_t* in, ast_t* ast)
{
  callee_ctx_t ctx = {f, opt, in, NULL};

  // The rest of a method reference is names and types.
  if(is_method_ref(ast))
  {
    ast_t* receiver = ast_child(method_ref_unqualified(ast));
    return (!reference_is_used(&ctx, ast) ||
      check_method_ref_body(f, opt, in, ast)) &&
      (!part_runs(receiver, &ctx) || check_callee_code(f, opt, in, receiver));
  }

  switch(ast_id(ast))
  {
    case TK_FVARREF:
      if(!reference_is_used(&ctx, ast))
        break;

      if(can_be_consumed(f, ast))
        return found_error(f, ast, CONSUMED_FIELD_USE);

      // C can write the field.
      if((ast_id(ast_parent(ast)) == TK_ADDRESS) && is_parent_field(f, ast))
        return found_error(f, ast, CONSUMED_FIELD_PARENT_WRITE);
      break;

    case TK_IFTYPE_SET:
      return check_iftype(f, opt, in, ast);

    case TK_CONSUME:
    {
      ast_t* term = unwrap_single_seq_expr(ast_childidx(ast, 1));

      if((ast_id(term) == TK_FVARREF) && is_parent_field(f, term))
        return found_error(f, ast, CONSUMED_FIELD_PARENT_CONSUME);
      break;
    }

    case TK_FFICALL:
    {
      consumed_field_error_t indet = {NULL, CONSUMED_FIELD_NO_ERROR};
      ast_t* args = ast_childidx(ast, 2);

      for(ast_t* arg = ast_child(args); arg != NULL; arg = ast_sibling(arg))
      {
        if(!part_runs(arg, &ctx))
          continue;

        if(!check_callee_code(f, opt, in, arg))
        {
          if(f->error.kind != CONSUMED_FIELD_INDETERMINATE_IFTYPE)
            return false;

          if(indet.at == NULL)
            indet = f->error;
        }
      }

      if(can_complete(ast, &ctx))
      {
        for(ast_t* arg = ast_child(args); arg != NULL; arg = ast_sibling(arg))
        {
          if(!check_ffi_arg(f, opt, in, arg))
            return false;
        }
      }

      if(indet.at != NULL)
        return found_error(f, indet.at, indet.kind);

      return true;
    }

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(repeat_in_unreached_cond(ast, child) || !part_runs(child, &ctx))
      continue;

    if(is_omitted_arg(opt, child) ? !check_omitted_arg(f, opt, in, child) :
      !check_callee_code(f, opt, in, child))
      return false;
  }

  if(ast_id(ast) == TK_CASE)
    return visit_value_patterns(ast_child(ast), check_callee_pattern, &ctx);

  // Check assignment targets after children so `parent = consume parent`
  // fails with the parent-consume error instead of the reassignment error.
  if(ast_id(ast) == TK_ASSIGN)
    return check_callee_targets(&ctx, ast_child(ast));

  return true;
}

// Checks `ast` with `check`, once for `in`, and returns whether it's safe. If
// not, f->error is the error.
//
// A pass can end without an error although a method that it assumed safe has
// one, because an intersection type needs only one safe member, or because no
// type satisfies the member with the error together with another member. Then
// the assumption can have hidden an error, so another pass runs, which starts
// with that error known. The number of methods and default arguments, and of
// their instances in the second run, limits the number of passes.
static bool check_run(consumed_field_t* f, pass_opt_t* opt, instance_t* in,
  ast_t* ast, check_fn_t check)
{
  checked_t* c = get_checked(f, in, ast);

  if(c->status == CHECKED_NOT_YET)
  {
    bool ok;

    do
    {
      f->pass++;
      f->assumed = NULL;
      f->wrong_assumption = false;
      ok = check_separately(f, opt, in, check, ast);
    } while(ok && f->wrong_assumption);

    if(ok)
    {
      for(checked_t* p = f->assumed; p != NULL; p = p->next)
      {
        if(p->status == CHECKED_ASSUMED_SAFE)
          p->status = CHECKED_SAFE;
      }

      c->status = CHECKED_SAFE;
    }
    else
    {
      c->status = CHECKED_ERROR;
      c->error = f->error;
    }
  }

  f->error = c->error;
  return c->status == CHECKED_SAFE;
}

// Whether both runs of `check` find an error in `ast`. Sets `error` to the
// second run's, because the first run's can be in code that the type arguments
// exclude. If the second run couldn't read a method, it's the first run's. That
// happens at a limit, or in a dead iftype branch where the substituted receiver
// has no such method.
static bool both_runs_have_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* ast, check_fn_t check, consumed_field_error_t* error)
{
  guard_this_pool_init(&f->this_pool, ast);

  if(check_run(f, opt, NULL, ast, check))
  {
    free_instances(f);
    guard_this_pool_destroy(&f->this_pool);
    return false;
  }

  *error = f->error;

  // Each second run counts its instances from zero, so that the result for a
  // call doesn't depend on the calls before it.
  free_instances(f);

  bool ok = check_run(f, opt, &f->start, ast, check);
  consumed_field_error_t second_error = f->error;
  free_instances(f);
  guard_this_pool_destroy(&f->this_pool);

  if(ok)
    return false;

  if(second_error.kind != CONSUMED_FIELD_UNRESOLVED_METHOD)
    *error = second_error;

  return true;
}

// Whether `check` finds an error in `ast`. Sets `error` to it.
static bool has_error(consumed_field_t* f, pass_opt_t* opt, ast_t* ast,
  check_fn_t check, consumed_field_error_t* error)
{
  // Check without only_possible first. With it, the check reads more code, so
  // it can reach a limit in a call that is safe without it.
  if(!both_runs_have_error(f, opt, ast, check, error))
    return false;

  consumed_field_error_t possible;
  f->only_possible = true;
  bool r = both_runs_have_error(f, opt, ast, check, &possible);
  f->only_possible = false;

  if(r && (possible.kind != CONSUMED_FIELD_UNRESOLVED_METHOD))
    *error = possible;

  return r;
}

bool consumed_field_call_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method_ref, consumed_field_error_t* error)
{
  return has_error(f, opt, method_ref, check_method_ref_body, error);
}

bool consumed_field_pattern_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* pattern, consumed_field_error_t* error)
{
  return has_error(f, opt, pattern, check_pattern_eq, error);
}

bool consumed_field_default_arg_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* arg, consumed_field_error_t* error)
{
  return has_error(f, opt, arg, check_omitted_arg, error);
}

bool consumed_field_ffi_arg_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* arg, consumed_field_error_t* error)
{
  return has_error(f, opt, arg, check_top_level_ffi_arg, error);
}
