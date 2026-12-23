#include "consumed_field.h"
#include "../ast/stringtab.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "../pass/traits.h"
#include "../type/lookup.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdio.h>
#include <string.h>

#define CONSUMED_FIELD_USE_ERROR \
  "Cannot reference consumed field or a field of the same type after consume " \
  "or in any function called."
#define CONSUMED_FIELD_PARENT_WRITE_ERROR \
  "Cannot reassign parent object of a consumed field before the field is " \
  "reassigned."
#define CONSUMED_FIELD_PARENT_CONSUME_ERROR \
  "Cannot consume parent object of a consumed field before the field is " \
  "reassigned."
#define CONSUMED_FIELD_PARENT_CONSUME_IN_CALL_ERROR \
  "Cannot consume parent object of a consumed field in function call tree."
#define CONSUMED_FIELD_TRAIT_CALL_ERROR \
  "Cannot call functions on traits or interfaces after field consume or in " \
  "any function called."
#define CONSUMED_FIELD_UNRESOLVED_ERROR \
  "internal error: the method '%s' referred to here does not resolve on its " \
  "receiver"
#define CONSUMED_FIELD_IFTYPE_SOURCE_ERROR \
  "internal error: this iftype isn't in the default argument it is a copy of"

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
// that a call omits or that a partial application's lambda passes on, or an
// iftype.
typedef struct checked_t
{
  ast_t* ast;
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
  return ponyint_hash_ptr(c->ast);
}

static bool checked_cmp(checked_t* a, checked_t* b)
{
  return a->ast == b->ast;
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

  checked_map_t checked;
  size_t pass;
  checked_t* assumed;
  // The current pass relied on a method being safe that has an error.
  bool wrong_assumption;
  // The error that the current pass stopped at.
  consumed_field_error_t error;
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

void consumed_field_free(consumed_field_t* f)
{
  checked_map_destroy(&f->checked);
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

const char* consumed_field_use_error(const consumed_field_t* f, ast_t* fvar)
{
  pony_assert(ast_id(fvar) == TK_FVARREF);

  if((field_ref_name(fvar) != f->name) || !can_be_same_type(f->type_def,
    typeparam_nominal_def(ast_type(ast_child(fvar)))))
    return NULL;

  return CONSUMED_FIELD_USE_ERROR;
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

const char* consumed_field_write_error(const consumed_field_t* f,
  ast_t* target)
{
  switch(ast_id(target))
  {
    case TK_FVARREF:
    {
      const char* error = consumed_field_use_error(f, target);

      if((error == NULL) && is_parent_field(f, target))
        error = CONSUMED_FIELD_PARENT_WRITE_ERROR;

      return error;
    }

    case TK_VARREF:
      return is_root(f, target) ? CONSUMED_FIELD_PARENT_WRITE_ERROR : NULL;

    default:
      return NULL;
  }
}

bool consumed_field_consume_error(const consumed_field_t* f, ast_t* consume,
  consumed_field_error_t* error)
{
  pony_assert(ast_id(consume) == TK_CONSUME);
  ast_t* term = unwrap_single_seq_expr(ast_childidx(consume, 1));
  bool is_var_field = ast_id(term) == TK_FVARREF;

  if(is_var_field ? is_parent_field(f, term) : is_root(f, term))
  {
    error->at = consume;
    error->message = CONSUMED_FIELD_PARENT_CONSUME_ERROR;
    return true;
  }

  if(!is_var_field)
    return false;

  error->at = term;
  error->message = consumed_field_use_error(f, term);
  return error->message != NULL;
}

// Records the error that the current pass stops at. Always returns false.
static bool found_error(consumed_field_t* f, ast_t* at, const char* message)
{
  f->error.at = at;
  f->error.message = message;
  return false;
}

static bool unresolved_method(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method_ref, const char* name)
{
  size_t len = strlen(CONSUMED_FIELD_UNRESOLVED_ERROR) + strlen(name) + 1;
  char* buf = (char*)ponyint_pool_alloc_size(len);
  snprintf(buf, len, CONSUMED_FIELD_UNRESOLVED_ERROR, name);
  return found_error(f, method_ref, stringtab_consume(opt->strtab, buf, len));
}

static checked_t* get_checked(consumed_field_t* f, ast_t* ast)
{
  checked_t key;
  key.ast = ast;
  size_t index = HASHMAP_UNKNOWN;
  checked_t* c = checked_map_get(&f->checked, &key, &index);

  if(c == NULL)
  {
    c = POOL_ALLOC(checked_t);
    memset(c, 0, sizeof(checked_t));
    c->ast = ast;
    c->status = CHECKED_NOT_YET;
    checked_map_putindex(&f->checked, c, index);
  }

  return c;
}

// The check_ functions below return false at the first error that they find,
// after found_error records it.

typedef bool (*check_fn_t)(consumed_field_t* f, pass_opt_t* opt, ast_t* ast);

static bool check_callee_code(consumed_field_t* f, pass_opt_t* opt,
  ast_t* ast);

// Runs `check` on `ast` at most once in a pass for each `key`, and returns its
// result.
static bool check_once(consumed_field_t* f, pass_opt_t* opt, ast_t* key,
  check_fn_t check, ast_t* ast)
{
  checked_t* c = get_checked(f, key);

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

  bool ok = check(f, opt, ast);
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
static bool check_body(consumed_field_t* f, pass_opt_t* opt, ast_t* method)
{
  // A behaviour or an actor's constructor runs asynchronously. The current
  // actor runs it after the assignment has written the field. Another actor can
  // run it before that, but it can't reach the field, because the code that
  // consumed the field can write to the field's object.
  if((ast_id(method) == TK_BE) || ((ast_id(method) == TK_NEW) &&
    (ast_id(method_entity(method)) == TK_ACTOR)))
    return true;

  // The caller evaluates the default arguments, so only the body runs here.
  return check_once(f, opt, method, check_callee_code,
    ast_childidx(method, 7));
}

static ast_t* find_param_ref(ast_t* ast, ast_t* param)
{
  if((ast_id(ast) == TK_PARAMREF) && (ast_data(ast) == param))
    return ast;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    ast_t* ref = find_param_ref(child, param);

    if(ref != NULL)
      return ref;
  }

  return NULL;
}

// The argument that the call in `method`, the method of a partial application's
// lambda, gets from the lambda's parameter `param`.
static ast_t* passed_on_arg(ast_t* method, ast_t* param)
{
  ast_t* arg = find_param_ref(ast_childidx(method, 7), param);
  pony_assert(arg != NULL);

  while(ast_id(ast_parent(arg)) != TK_POSITIONALARGS)
    arg = ast_parent(arg);

  return arg;
}

static bool check_omitted_arg(consumed_field_t* f, pass_opt_t* opt,
  ast_t* arg);

// The lambda of a partial application has a copy of the default argument of one
// method, and can call another method with its own default. If `method` is the
// method of such a lambda, checks the default argument that each method it can
// call has for the lambda's parameter `param`.
static bool check_passed_on_default(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method, ast_t* param)
{
  if(!is_partial_application_default(ast_childidx(param, 2)))
    return true;

  ast_t* arg = passed_on_arg(method, param);
  return check_once(f, opt, arg, check_omitted_arg, arg);
}

// Checks the default argument of the parameter at `index` of `method`, a method
// of a concrete type, for a call that has no argument for it.
static bool check_param_default(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method, size_t index)
{
  // Not every method that a call can run has the parameter or gives it a
  // default.
  ast_t* param = ast_childidx(ast_childidx(method, 3), index);
  ast_t* def_arg = (param != NULL) ? ast_childidx(param, 2) : NULL;

  if((def_arg == NULL) || (ast_id(def_arg) == TK_NONE))
    return true;

  return check_once(f, opt, def_arg, check_callee_code, def_arg) &&
    check_passed_on_default(f, opt, method, param);
}

// Passed for a parameter's index to check a method's body.
#define METHOD_BODY ((size_t)-1)

// Checks the body of `method` if `param` is METHOD_BODY, and otherwise its
// default argument for the parameter at that index.
static bool check_method(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method_ref, ast_t* method, size_t param)
{
  pony_assert((ast_id(method) == TK_FUN) || (ast_id(method) == TK_BE) ||
    (ast_id(method) == TK_NEW));

  ast_t* entity = method_entity(method);
  pony_assert(entity != NULL);

  // The method that runs is a concrete type's, with its own body and default
  // arguments. It can be synchronous even if this one is a behaviour.
  if((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE))
    return found_error(f, method_ref, CONSUMED_FIELD_TRAIT_CALL_ERROR);

  return (param == METHOD_BODY) ? check_body(f, opt, method) :
    check_param_default(f, opt, method, param);
}

// Checks the methods that a call of `method_ref` on `type` can run. `param` is
// as for check_method.
static bool check_call_on_type(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method_ref, ast_t* receiver, ast_t* type, const char* name,
  size_t param)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(!check_call_on_type(f, opt, method_ref, receiver, member, name,
          param))
          return false;
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      // Any runtime receiver of an intersection satisfies every member, so one
      // safe member suffices. If none is safe, the error is the first one's.
      // That is enough for the default argument that the language runs, but not
      // for the one that codegen evaluates because of ponylang/ponyc#7243. The
      // callers check that one too (check_omitted_arg).
      consumed_field_error_t first = {NULL, NULL};
      bool found = false;

      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(!lookup_has_method(member, name))
          continue;

        found = true;

        if(check_call_on_type(f, opt, method_ref, receiver, member, name,
          param))
          return true;

        if(first.at == NULL)
          first = f->error;
      }

      if(!found)
        return unresolved_method(f, opt, method_ref, name);

      f->error = first;
      return false;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return unresolved_method(f, opt, method_ref, name);

      bool ok = check_call_on_type(f, opt, method_ref, receiver, unfolded,
        name, param);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return check_call_on_type(f, opt, method_ref, receiver,
        ast_childidx(type, 1), name, param);

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);

      if(constraint == NULL)
        return unresolved_method(f, opt, method_ref, name);

      return check_call_on_type(f, opt, method_ref, receiver, constraint,
        name, param);
    }

    default:
    {
      // `type` can have a field with this name instead, in an iftype branch
      // that can't run: a type argument that fails the condition replaces the
      // type parameter there too.
      deferred_reification_t* method = lookup_has_method(type, name) ?
        lookup_try(opt, receiver, type, name, true) : NULL;

      if(method == NULL)
        return unresolved_method(f, opt, method_ref, name);

      astlist_t* methods = lookup_reachable_methods(opt, method,
        method_ref_typeargs(method_ref));
      deferred_reify_free(method);
      bool ok = true;

      for(astlist_t* p = methods; ok && (p != NULL); p = astlist_next(p))
        ok = check_method(f, opt, method_ref, astlist_data(p), param);

      astlist_free(methods);
      return ok;
    }
  }
}

// Checks the methods that `method_ref` can refer to. `param` is as for
// check_method.
static bool check_method_ref(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method_ref, size_t param)
{
  AST_GET_CHILDREN(method_ref_unqualified(method_ref), receiver, method);

  ast_t* type = ast_type(receiver);
  ast_t* effective_type = method_ref_effective_receiver_type(method_ref, type,
    opt);
  bool ok = check_call_on_type(f, opt, method_ref, receiver, effective_type,
    ast_name(method), param);

  if(effective_type != type)
    ast_free_unattached(effective_type);

  return ok;
}

// Checks the default arguments that `arg` stands for. `arg` is an argument that
// a call omits, or that a partial application's lambda passes on. The language
// runs the default of the receiver's own method, so this checks the default of
// each method that the call can run. In an intersection, one member whose
// default for this parameter is safe suffices. It can be another member for
// each argument. Codegen evaluates the copy in the call, which can be another
// method's default, until ponylang/ponyc#7243 is fixed. So the callers have to
// check the copy as well.
static bool check_omitted_arg(consumed_field_t* f, pass_opt_t* opt, ast_t* arg)
{
  if(ast_checkflag(arg, AST_FLAG_ONLY_DEFAULT))
  {
    // The default that runs is the copy. As it is written, it can have an
    // iftype branch that the type arguments of this call exclude.
    ast_t* method = (ast_t*)ast_data(arg);
    ast_t* param = ast_childidx(ast_childidx(method, 3), ast_index(arg));
    return check_passed_on_default(f, opt, method, param);
  }

  ast_t* positional = ast_parent(arg);
  pony_assert(ast_id(positional) == TK_POSITIONALARGS);
  pony_assert(ast_id(ast_parent(positional)) == TK_CALL);
  return check_method_ref(f, opt, ast_child(ast_parent(positional)),
    ast_index(arg));
}

static bool is_copied_default(pass_opt_t* opt, ast_t* ast)
{
  return (ast_parent(ast) != NULL) &&
    (ast_id(ast_parent(ast)) == TK_POSITIONALARGS) &&
    ast_has_annotation(ast, COPIED_DEFAULT_ANNOTATION, opt->strtab);
}

// The iftype in `ast` that is written at the same place as `iftype`, or NULL.
// Doesn't look in the default arguments copied into the calls in `ast`: an
// iftype there is written in another method's default argument.
static ast_t* find_iftype_at(pass_opt_t* opt, ast_t* ast, ast_t* iftype)
{
  if((ast_id(ast) == TK_IFTYPE_SET) &&
    (ast_source(ast) == ast_source(iftype)) &&
    (ast_line(ast) == ast_line(iftype)) && (ast_pos(ast) == ast_pos(iftype)))
    return ast;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(is_copied_default(opt, child))
      continue;

    ast_t* found = find_iftype_at(opt, child, iftype);

    if(found != NULL)
      return found;
  }

  return NULL;
}

// The iftype that `iftype` is a copy of, or `iftype` itself if it isn't in a
// copied default argument. A default argument is copied into a call that omits
// the argument, and into the lambda of a partial application. The copy has type
// arguments in place of the type parameters, and its expressions no longer have
// the types that an iftype narrows them to. The result can be a copy too.
// Returns NULL if the default argument that was copied has no iftype at that
// place.
static ast_t* written_iftype(pass_opt_t* opt, ast_t* iftype)
{
  ast_t* def_arg = iftype;

  while(!is_copied_default(opt, def_arg) &&
    (ast_id(ast_parent(def_arg)) != TK_PARAM))
  {
    def_arg = ast_parent(def_arg);

    if((ast_id(def_arg) == TK_FUN) || (ast_id(def_arg) == TK_BE) ||
      (ast_id(def_arg) == TK_NEW))
      return iftype;
  }

  ast_t* arg = def_arg;

  if(!is_copied_default(opt, def_arg))
  {
    // A method that a type takes from a trait is a copy too, but there is no
    // link to the trait's method. Where the type arguments don't decide the
    // iftype, the copy keeps the narrowed types (reify_provides_type), but a
    // type parameter behind a viewpoint or an alias can lose its narrowed type.
    // It then has the constraint of its type argument, which
    // typeparam_nominal_def allows for.
    if(!is_partial_application_default(def_arg))
      return iftype;

    ast_t* param = ast_parent(def_arg);
    arg = passed_on_arg(ast_parent(ast_parent(param)), param);
  }

  // The method that the default is from. A lookup here can find another one,
  // because type arguments can have replaced the receiver's type.
  ast_t* method = (ast_t*)ast_data(def_arg);
  pony_assert(method != NULL);
  ast_t* param = ast_childidx(ast_childidx(method, 3), ast_index(arg));
  return find_iftype_at(opt, ast_childidx(param, 2), iftype);
}

// Checks an iftype in a called method or in a default argument.
static bool check_iftype(consumed_field_t* f, pass_opt_t* opt, ast_t* iftype)
{
  // With type arguments in place of the type parameters, only one branch runs.
  // The types in the other one can make no sense.
  ast_t* taken = iftype_decided_branch(opt, iftype);

  if(taken != NULL)
    return check_callee_code(f, opt, taken);

  ast_t* written = written_iftype(opt, iftype);

  if(written == NULL)
    return found_error(f, iftype, CONSUMED_FIELD_IFTYPE_SOURCE_ERROR);

  // Check only the written iftype. The code that runs is that iftype with a
  // type argument for each type parameter. Each argument meets the parameter's
  // constraint, and in the then branch also the condition. The check relies on
  // nothing else, so it holds for the code that runs. The copy can have a more
  // exact type for a type parameter, so some valid programs are an error, as in
  // the body of a method.
  if(written != iftype)
    return check_once(f, opt, written, check_iftype, written);

  AST_GET_CHILDREN(iftype, left_control, right);
  return check_callee_code(f, opt, ast_childidx(left_control, 2)) &&
    check_callee_code(f, opt, right);
}

// Checks the target or the tuple of targets `target`, in a called method.
static bool check_callee_targets(consumed_field_t* f, ast_t* target)
{
  target = unwrap_single_seq_expr(target);

  if(ast_id(target) == TK_TUPLE)
  {
    for(ast_t* child = ast_child(target); child != NULL;
      child = ast_sibling(child))
    {
      if(!check_callee_targets(f, child))
        return false;
    }

    return true;
  }

  if((ast_id(target) == TK_FVARREF) && is_parent_field(f, target))
    return found_error(f, target, CONSUMED_FIELD_PARENT_WRITE_ERROR);

  return true;
}

// Checks code in a called method or a default argument. The locals and the
// `this` that it names aren't those of the method that consumed the field.
static bool check_callee_code(consumed_field_t* f, pass_opt_t* opt, ast_t* ast)
{
  // The rest of a method reference is names and types.
  if(is_method_ref(ast))
    return check_method_ref(f, opt, ast, METHOD_BODY) &&
      check_callee_code(f, opt, ast_child(method_ref_unqualified(ast)));

  switch(ast_id(ast))
  {
    case TK_FVARREF:
    {
      const char* error = consumed_field_use_error(f, ast);

      if(error != NULL)
        return found_error(f, ast, error);
      break;
    }

    case TK_IFTYPE_SET:
      return check_iftype(f, opt, ast);

    case TK_CONSUME:
    {
      ast_t* term = unwrap_single_seq_expr(ast_childidx(ast, 1));

      if((ast_id(term) == TK_FVARREF) && is_parent_field(f, term))
        return found_error(f, ast,
          CONSUMED_FIELD_PARENT_CONSUME_IN_CALL_ERROR);
      break;
    }

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!check_callee_code(f, opt, child))
      return false;

    // The code above checked the copy, but not the defaults that it stands for.
    if(is_copied_default(opt, child) && !check_omitted_arg(f, opt, child))
      return false;
  }

  // Check assignment targets after children so `parent = consume parent`
  // fails with the parent-consume error instead of the reassignment error.
  if(ast_id(ast) == TK_ASSIGN)
    return check_callee_targets(f, ast_child(ast));

  return true;
}

// Checks `ast`, a method reference when `is_call` and otherwise a default
// argument copied into a call, once, and returns whether it has an error.
//
// A pass can end without an error although a method that it assumed safe has
// one, because an intersection type needs only one safe member. Then the
// assumption can have hidden an error, so another pass runs, which starts with
// that error known. The number of methods, default arguments and iftypes limits
// the number of passes.
static bool has_error(consumed_field_t* f, pass_opt_t* opt, ast_t* ast,
  bool is_call, consumed_field_error_t* error)
{
  checked_t* c = get_checked(f, ast);

  if(c->status == CHECKED_NOT_YET)
  {
    bool ok;

    do
    {
      f->pass++;
      f->assumed = NULL;
      f->wrong_assumption = false;
      ok = is_call ? check_method_ref(f, opt, ast, METHOD_BODY) :
        (check_callee_code(f, opt, ast) && check_omitted_arg(f, opt, ast));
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

  if(c->status == CHECKED_SAFE)
    return false;

  *error = c->error;
  return true;
}

bool consumed_field_call_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method_ref, consumed_field_error_t* error)
{
  return has_error(f, opt, method_ref, true, error);
}

bool consumed_field_default_arg_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* arg, consumed_field_error_t* error)
{
  return has_error(f, opt, arg, false, error);
}
