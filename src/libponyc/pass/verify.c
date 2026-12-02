#include "verify.h"
#include "traits.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/compattype.h"
#include "../type/lookup.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../verify/call.h"
#include "../verify/control.h"
#include "../expr/control.h"
#include "../verify/fun.h"
#include "../verify/type.h"
#include "expr.h"
#include "../ast/ast.h"
#include "ponyassert.h"
#include "../../libponyrt/mem/pool.h"
#include <string.h>


static bool verify_assign_lvalue(pass_opt_t* opt, ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_FLETREF:
    {
      AST_GET_CHILDREN(ast, left, right);

      if(ast_id(left) != TK_THIS)
      {
        ast_error(opt->check.errors, ast, "can't reassign to a let field");
        return false;
      }

      if(opt->check.frame->loop_body != NULL)
      {
        ast_error(opt->check.errors, ast,
          "can't assign to a let field in a loop");
        return false;
      }

      break;
    }

    case TK_EMBEDREF:
    {
      AST_GET_CHILDREN(ast, left, right);

      if(ast_id(left) != TK_THIS)
      {
        ast_error(opt->check.errors, ast, "can't assign to an embed field");
        return false;
      }

      if(opt->check.frame->loop_body != NULL)
      {
        ast_error(opt->check.errors, ast,
          "can't assign to an embed field in a loop");
        return false;
      }

      break;
    }

    case TK_TUPLEELEMREF:
    {
      ast_error(opt->check.errors, ast,
        "can't assign to an element of a tuple");
      return false;
    }

    case TK_TUPLE:
    {
      // Verify every lvalue in the tuple.
      ast_t* child = ast_child(ast);

      while(child != NULL)
      {
        if(!verify_assign_lvalue(opt, child))
          return false;

        child = ast_sibling(child);
      }

      break;
    }

    case TK_SEQ:
    {
      // This is used because the elements of a tuple are sequences,
      // each sequence containing a single child.
      ast_t* child = ast_child(ast);
      pony_assert(ast_sibling(child) == NULL);

      return verify_assign_lvalue(opt, child);
    }

    default: {}
  }

  return true;
}

static size_t funref_hash(ast_t* key)
{
  return ponyint_hash_ptr(key);
}

static bool funref_cmp(ast_t* a, ast_t* b)
{
  return a == b;
}

DECLARE_HASHMAP(consume_funs, consume_funs_t, ast_t);

DEFINE_HASHMAP(consume_funs, consume_funs_t, ast_t, funref_hash,
  funref_cmp, NULL);

// This function generates the fully qualified string (without the `this`) for a
// reference (i.e. `a.b.c.d.e`) and ensures it is part of the compiler
// `stringtab`. This is basically the same logic as the `generate_multi_dot_name`
// from `refer.c`. It would likely be possible to combine the two into a single
// function. It is used to generate this fully qualified string for the field
// being consumed for tracking its `consume`d status via the ast `symtab`. It is
// used to ensure that no parent (e.g. `a.b.c`) of a consumed field
// (e.g. `a.b.c.d.e`) is consumed.
static const char* get_multi_ref_name(ast_t* ast, pass_opt_t* opt)
{
  ast_t* def = NULL;
  size_t len = 0;
  ast_t* temp_ast = ast;

  def = (ast_t*)ast_data(temp_ast);
  while(def == NULL)
  {
    AST_GET_CHILDREN(temp_ast, left, right);
    def = (ast_t*)ast_data(left);
    temp_ast = left;

    // the `+ 1` is for the '.' needed in the string
    len += strlen(ast_name(right)) + 1;
  }

  switch(ast_id(temp_ast))
  {
    case TK_DOT:
    {
      AST_GET_CHILDREN(temp_ast, left, right);
      if(ast_id(left) == TK_THIS)
      {
        temp_ast = right;
        len += strlen(ast_name(temp_ast));
      }
      else
        pony_assert(0);
      break;
    }

    case TK_FLETREF:
    case TK_FVARREF:
    case TK_EMBEDREF:
    case TK_REFERENCE:
    {
      temp_ast = ast_sibling(ast_child(temp_ast));
      len += strlen(ast_name(temp_ast));
      break;
    }

    case TK_PARAMREF:
    case TK_LETREF:
    case TK_VARREF:
    {
      temp_ast = ast_child(temp_ast);
      len += strlen(ast_name(temp_ast));
      break;
    }

    case TK_THIS:
    {
      temp_ast = ast_sibling(temp_ast);
      // string len already added by loop above
      // subtract 1 because we don't have to add '.'
      // since we're ignoring the `this`
      len -= 1;
      break;
    }

    default:
    {
      pony_assert(0);
    }
  }

  // for the \0 at the end
  len = len + 1;

  char* buf = (char*)ponyint_pool_alloc_size(len);
  size_t offset = 0;
  const char* name = ast_name(temp_ast);
  size_t slen = strlen(name);
  memcpy(buf + offset, name, slen);
  offset += slen;
  temp_ast = ast_parent(temp_ast);

  while(temp_ast != ast)
  {
    buf[offset] = '.';
    offset += 1;
    temp_ast = ast_sibling(temp_ast);
    name = ast_name(temp_ast);
    slen = strlen(name);
    memcpy(buf + offset, name, slen);
    offset += slen;
    temp_ast = ast_parent(temp_ast);
  }

  pony_assert((offset + 1) == len);
  buf[offset] = '\0';

  return stringtab_consume(opt->strtab, buf, len);
}

static const char* nominal_type_name(ast_t* type)
{
  while(type != NULL)
  {
    switch(ast_id(type))
    {
      case TK_NOMINAL:
        return ast_name(ast_sibling(ast_child(type)));

      case TK_ARROW:
        type = ast_childidx(type, 1);
        break;

      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(type);
        if(unfolded == NULL)
          return NULL;

        const char* name = nominal_type_name(unfolded);
        ast_free_unattached(unfolded);
        return name;
      }

      case TK_TYPEPARAMREF:
        type = typeparam_constraint(type);
        break;

      default:
        return NULL;
    }
  }

  return NULL;
}

static bool verify_fun_field_not_referenced(pass_opt_t* opt, ast_t* ast,
  ast_t* consume_ast, const char* origin_type_name, ast_t* consumed_type,
  const char* consumed_field_name, const char* consumed_field_full_name,
  consume_funs_t* consume_funs_map);

static void consume_funs_copy_into(consume_funs_t* dst, consume_funs_t* src)
{
  size_t i = HASHMAP_BEGIN;
  ast_t* fn;

  while((fn = consume_funs_next(src, &i)) != NULL)
    consume_funs_put(dst, fn);
}

static void report_unresolved_method(pass_opt_t* opt, ast_t* call_ast,
  const char* method_name)
{
  ast_error(opt->check.errors, call_ast,
    "internal error: the method '%s' referred to here does not resolve on "
    "its receiver", method_name);
}

static bool is_method_member_in_type(pass_opt_t* opt, ast_t* receiver,
  ast_t* member, const char* method_name)
{
  deferred_reification_t* probe = lookup_try(opt, receiver, member,
    method_name, true);

  if(probe == NULL)
    return false;

  token_id id = ast_id(probe->ast);
  deferred_reify_free(probe);

  return (id != TK_FVAR) && (id != TK_FLET) && (id != TK_EMBED);
}

static bool verify_method_field_not_referenced(pass_opt_t* opt,
  ast_t* call_ast, ast_t* fun_def, ast_t* consume_ast,
  const char* origin_type_name, ast_t* consumed_type,
  const char* consumed_field_name, const char* consumed_field_full_name,
  consume_funs_t* consume_funs_map)
{
  pony_assert(ast_id(fun_def) == TK_FUN || ast_id(fun_def) == TK_BE ||
    ast_id(fun_def) == TK_NEW);

  ast_t* entity = method_entity(fun_def);
  pony_assert(entity != NULL);
  token_id entity_type = ast_id(entity);

  if((entity_type == TK_TRAIT) || (entity_type == TK_INTERFACE))
  {
    ast_error(opt->check.errors, call_ast,
      "Cannot call functions on traits or interfaces after"
      " field consume or in any function called.");
    return false;
  }

  // Behavior and constructor calls on concrete actors run asynchronously and
  // cannot read the consumed field before reassignment. A trait or interface
  // `be` or constructor can be implemented synchronously by a class, so
  // traits/interfaces are rejected above.
  if((ast_id(fun_def) == TK_BE) ||
    ((ast_id(fun_def) == TK_NEW) && (entity_type == TK_ACTOR)))
    return true;

  size_t index = HASHMAP_UNKNOWN;
  ast_t* fref = consume_funs_get(consume_funs_map, fun_def, &index);

  if(fref == NULL)
  {
    consume_funs_putindex(consume_funs_map, fun_def, index);

    // TODO: open question, print full function call tree?
    if(!verify_fun_field_not_referenced(opt, fun_def, consume_ast,
      origin_type_name, consumed_type, consumed_field_name,
      consumed_field_full_name, consume_funs_map))
      return false;
  }

  return true;
}

static bool verify_receiver_type_field_not_referenced(pass_opt_t* opt,
  ast_t* call_ast, ast_t* receiver, ast_t* receiver_type,
  const char* method_name, ast_t* consume_ast, const char* origin_type_name,
  ast_t* consumed_type, const char* consumed_field_name,
  const char* consumed_field_full_name, consume_funs_t* consume_funs_map)
{
  switch(ast_id(receiver_type))
  {
    case TK_UNIONTYPE:
    {
      for(ast_t* member = ast_child(receiver_type); member != NULL;
        member = ast_sibling(member))
      {
        if(!verify_receiver_type_field_not_referenced(opt, call_ast, receiver,
          member, method_name, consume_ast, origin_type_name, consumed_type,
          consumed_field_name, consumed_field_full_name, consume_funs_map))
          return false;
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      ast_t* first_match = NULL;
      size_t match_count = 0;

      for(ast_t* member = ast_child(receiver_type); member != NULL;
        member = ast_sibling(member))
      {
        if(is_method_member_in_type(opt, receiver, member, method_name))
        {
          if(first_match == NULL)
            first_match = member;
          match_count++;
        }
      }

      if(match_count == 0)
      {
        report_unresolved_method(opt, call_ast, method_name);
        return false;
      }

      if(match_count == 1)
      {
        return verify_receiver_type_field_not_referenced(opt, call_ast,
          receiver, first_match, method_name, consume_ast, origin_type_name,
          consumed_type, consumed_field_name, consumed_field_full_name,
          consume_funs_map);
      }

      // Any runtime receiver of an intersection satisfies every member, so one
      // safe member suffices. Isolate errors and visited functions per trial
      // because a failed check leaves functions in the visited set.
      for(ast_t* member = ast_child(receiver_type); member != NULL;
        member = ast_sibling(member))
      {
        if(!is_method_member_in_type(opt, receiver, member, method_name))
          continue;

        consume_funs_t trial_map;
        memset(&trial_map, 0, sizeof(consume_funs_t));
        consume_funs_copy_into(&trial_map, consume_funs_map);

        errors_t* saved_errors = opt->check.errors;
        errors_t* trial_errors = errors_alloc();
        opt->check.errors = trial_errors;

        bool ok = verify_receiver_type_field_not_referenced(opt, call_ast,
          receiver, member, method_name, consume_ast, origin_type_name,
          consumed_type, consumed_field_name, consumed_field_full_name,
          &trial_map);

        opt->check.errors = saved_errors;
        errors_free(trial_errors);

        if(ok)
        {
          consume_funs_copy_into(consume_funs_map, &trial_map);
          consume_funs_destroy(&trial_map);
          return true;
        }

        consume_funs_destroy(&trial_map);
      }

      // Every matching member failed; re-run the first to report its errors.
      return verify_receiver_type_field_not_referenced(opt, call_ast,
        receiver, first_match, method_name, consume_ast, origin_type_name,
        consumed_type, consumed_field_name, consumed_field_full_name,
        consume_funs_map);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(receiver_type);

      if(unfolded == NULL)
      {
        report_unresolved_method(opt, call_ast, method_name);
        return false;
      }

      bool ok = verify_receiver_type_field_not_referenced(opt, call_ast,
        receiver, unfolded, method_name, consume_ast, origin_type_name,
        consumed_type, consumed_field_name, consumed_field_full_name,
        consume_funs_map);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return verify_receiver_type_field_not_referenced(opt, call_ast, receiver,
        ast_childidx(receiver_type, 1), method_name, consume_ast,
        origin_type_name, consumed_type, consumed_field_name,
        consumed_field_full_name, consume_funs_map);

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(receiver_type);

      if(constraint == NULL)
      {
        report_unresolved_method(opt, call_ast, method_name);
        return false;
      }

      return verify_receiver_type_field_not_referenced(opt, call_ast, receiver,
        constraint, method_name, consume_ast, origin_type_name, consumed_type,
        consumed_field_name, consumed_field_full_name, consume_funs_map);
    }

    default:
    {
      deferred_reification_t* method_def = lookup_try(opt, receiver,
        receiver_type, method_name, true);

      if(method_def == NULL)
      {
        report_unresolved_method(opt, call_ast, method_name);
        return false;
      }

      ast_t* fun_def = method_def->ast;
      deferred_reify_free(method_def);

      return verify_method_field_not_referenced(opt, call_ast, fun_def,
        consume_ast, origin_type_name, consumed_type, consumed_field_name,
        consumed_field_full_name, consume_funs_map);
    }
  }
}

static bool verify_fun_field_not_referenced(pass_opt_t* opt, ast_t* ast,
  ast_t* consume_ast, const char* origin_type_name, ast_t* consumed_type,
  const char* consumed_field_name, const char* consumed_field_full_name,
  consume_funs_t* consume_funs_map)
{
  token_id ast_token = ast_id(ast);
  if((ast_token == TK_FUNREF) || (ast_token == TK_NEWREF) ||
    (ast_token == TK_NEWBEREF) || (ast_token == TK_FUNCHAIN) ||
    (ast_token == TK_BEREF) || (ast_token == TK_BECHAIN))
  {
    AST_GET_CHILDREN(ast, receiver, method);

    // Receiver might be wrapped in another reference/chain node
    // if the method had type parameters for qualification.
    if(ast_id(receiver) == ast_token)
      AST_GET_CHILDREN_NO_DECL(receiver, receiver, method);

    if(!verify_receiver_type_field_not_referenced(opt, ast, receiver,
      ast_type(receiver), ast_name(method), consume_ast, origin_type_name,
      consumed_type, consumed_field_name, consumed_field_full_name,
      consume_funs_map))
      return false;
  }
  else if (ast_token == TK_FVARREF)
  {
    // check actual field definition to ensure it's safe
    const char* fname = ast_name(ast_sibling(ast_child(ast)));

    if(fname == consumed_field_name)
    {
      ast_t* child_ref = ast_child(ast);
      ast_t* ref_type = NULL;

      switch(ast_id(child_ref))
      {
        case TK_FVARREF:
        case TK_FLETREF:
        case TK_EMBEDREF:
        {
          ref_type = ast_type(ast_sibling(ast_child(child_ref)));
          break;
        }

        case TK_VARREF:
        case TK_LETREF:
        case TK_THIS:
        {
          ref_type = ast_type(child_ref);
          break;
        }

        default:
        {
          pony_assert(0);
          return false;
        }
      }

      const char* consumed_type_name = nominal_type_name(consumed_type);
      const char* ref_type_name = nominal_type_name(ref_type);

      if((consumed_type_name != NULL) && (consumed_type_name == ref_type_name))
      {
        ast_error(opt->check.errors, ast,
          "Cannot reference consumed field or a field of the same type after"
          " consume or in any function called.");
        return false;
      }
    }
  }
  else if (ast_token == TK_CONSUME)
  {
    if(ast == consume_ast)
      return true;

    ast_t* cfield = ast_sibling(ast_child(ast));

    if((ast_id(cfield) == TK_FVARREF) || (ast_id(cfield) == TK_FLETREF)
      || (ast_id(cfield) == TK_EMBEDREF))
    {
      ast_t* temp_ast = cfield;

      const char* ctype_name = NULL;

      do
      {
        if(ast_id(temp_ast) == TK_THIS)
          ctype_name = nominal_type_name(ast_type(temp_ast));

        temp_ast = ast_child(temp_ast);
      } while(temp_ast != NULL);

      // ensure we're in the same object type as original consume
      if((ctype_name != NULL) && (ctype_name == origin_type_name))
      {
        const char* cname = get_multi_ref_name(cfield, opt);

        if(strncmp(cname, consumed_field_full_name, strlen(cname)) == 0)
        {
          ast_error(opt->check.errors, ast,
            "Cannot consume parent object of a consumed field in function call"
            " tree.");
          return false;
        }
      }
    }
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    // recursive check child
    if(!verify_fun_field_not_referenced(opt, child, consume_ast,
      origin_type_name, consumed_type, consumed_field_name,
      consumed_field_full_name, consume_funs_map))
      return false;

    // next child
    child = ast_sibling(child);
  }

  return true;
}

static bool verify_consume_field_not_referenced(pass_opt_t* opt,
  ast_t* assign_ast, ast_t* ast)
{
  if(!ast_checkflag(ast, AST_FLAG_FCNSM_REASGN))
    return true;

  token_id tk = ast_id(ast);

  // found consume; extract type/field name and check if used anywhere in
  // function calls between here and assignment
  if(tk == TK_CONSUME)
  {
    consume_funs_t* consume_funs_map =
      (consume_funs_t*)POOL_ALLOC(consume_funs_t);
    memset(consume_funs_map, 0, sizeof(consume_funs_t));

    ast_t* cfield = ast_sibling(ast_child(ast));
    ast_t* consumed_type = ast_type(ast_child(cfield));
    const char* consumed_field = ast_name(ast_sibling(ast_child(cfield)));

    const char* cname = get_multi_ref_name(cfield, opt);

    const char* origin_type_name = ast_name(ast_child(opt->check.frame->type));

    ast_t* consume_ast = ast;

    ast_t* parent = ast_parent(ast);

    while(parent != assign_ast)
    {
      ast = parent;
      parent = ast_parent(ast);
    }

    while(ast != NULL)
    {
      if(!verify_fun_field_not_referenced(opt, ast, consume_ast,
        origin_type_name, consumed_type, consumed_field, cname,
        consume_funs_map))
      {
        consume_funs_destroy(consume_funs_map);
        POOL_FREE(consume_funs_t, consume_funs_map);

        ast_error_continue(opt->check.errors, consume_ast,
          "field consumed here");
        return false;
      }

      ast = ast_sibling(ast);
    }

    consume_funs_destroy(consume_funs_map);
    POOL_FREE(consume_funs_t, consume_funs_map);

    return true;
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    // recursive check child
    if(!verify_consume_field_not_referenced(opt, assign_ast, child))
      return false;

    // next child
    child = ast_sibling(child);
  }

  // no errors in any children or this node
  return true;
}

static bool verify_reassign_consumed(pass_opt_t* opt, ast_t* ast)
{
  uint32_t ast_flags = ast_checkflag(ast,
    AST_FLAG_CAN_ERROR | AST_FLAG_CNSM_REASGN | AST_FLAG_FCNSM_REASGN);

  if(!(ast_flags & (AST_FLAG_CNSM_REASGN | AST_FLAG_FCNSM_REASGN)))
    return true;

  // if it's a consume/reassign of a field and an error can be thrown
  if(ast_flags == (AST_FLAG_CAN_ERROR | AST_FLAG_FCNSM_REASGN))
  {
    ast_error(opt->check.errors, ast,
      "can't reassign to a consumed field in an expression if there is a partial"
      " call involved");
    return false;
  }
  // if it's a consume/reassign of a field, check to ensure field is not
  // referenced by a function call
  else if(ast_flags & AST_FLAG_FCNSM_REASGN)
  {
    if(!verify_consume_field_not_referenced(opt, ast, ast))
      return false;
  }
  // if it's a consume/reassign and an error can be thrown
  // and we're in a try
  else if((ast_flags == (AST_FLAG_CAN_ERROR | AST_FLAG_CNSM_REASGN))
    && (opt->check.frame->try_expr != NULL))
  {
    ast_error(opt->check.errors, ast,
      "can't reassign to a consumed identifier in a try expression if there is a"
      " partial call involved");
    return false;
  }

  return true;
}

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
static bool verify_assign(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_ASSIGN);
  AST_GET_CHILDREN(ast, left, right);
  ast_inheritflags(ast);

  if(!verify_assign_lvalue(opt, left))
    return false;

  // Reassign of consumed identifiers only allowed if there are no partial
  // calls involved
  if(!verify_reassign_consumed(opt, ast))
    return false;

  return true;
}

static ast_t* concrete_nominal_def(ast_t* type, ast_t** to_free);

// Whether the call constructs a new object or actor. A primitive's
// constructor returns the one instance, so it is not creating anything.
// The entity comes from the call's type through concrete_nominal_def,
// not from the callee's receiver, which may be a value, a wrapper
// carrying type arguments, or a type reference to an alias or a type
// parameter.
static bool is_creating_object(ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CALL);

  // Only constructor calls are relevant. Any other call's type is the
  // method's return type, which could also be a class.
  ast_t* callee = ast_child(ast);
  if((ast_id(callee) != TK_NEWREF) && (ast_id(callee) != TK_NEWBEREF))
    return false;

  ast_t* to_free;
  ast_t* def = concrete_nominal_def(ast_type(ast), &to_free);

  // When the type does not resolve to a single entity (e.g. a type
  // parameter), treat it as creating an object: the constraint does not
  // determine whether the argument is a primitive.
  bool creating = (def == NULL) || (ast_id(def) != TK_PRIMITIVE);

  if(to_free != NULL)
    ast_free_unattached(to_free);

  return creating;
}

static bool verify_is_comparand(pass_opt_t* opt, ast_t* ast)
{
  ast_t* type;
  switch(ast_id(ast))
  {
    case TK_SEQ:
      type = ast_child(ast);
      while(type != NULL)
      {
        if(ast_sibling(type) == NULL)
          return verify_is_comparand(opt, type);
        type = ast_sibling(type);
      }
      return true;
    case TK_TUPLE:
      type = ast_child(ast);
      while(type != NULL)
      {
        if (!verify_is_comparand(opt, type))
          return false;
        type = ast_sibling(type);
      }
      return true;
    case TK_CALL:
      if(is_creating_object(ast))
      {
        ast_error(opt->check.errors, ast, "identity comparison with a new object"
        " will always be false");
        return false;
      }
      return true;
    default:
      return true;
  }
}

// If `type` resolves to a singular concrete nominal entity (TK_CLASS, TK_ACTOR,
// TK_PRIMITIVE, or TK_STRUCT), returns the entity definition pointer. Returns
// NULL for anything else (unions, intersections, tuples, type parameters,
// this-types, trait/interface nominals, or unresolvable aliases).
//
// Unwraps TK_TYPEALIASREF and TK_ARROW transitively. If an unfolded alias is
// allocated, it is written to *to_free so the caller can release it with
// ast_free_unattached after using the returned pointer.
static ast_t* concrete_nominal_def(ast_t* type, ast_t** to_free)
{
  *to_free = NULL;

  while(type != NULL)
  {
    switch(ast_id(type))
    {
      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(type);
        if(unfolded == NULL)
          return NULL;
        if(*to_free != NULL)
          ast_free_unattached(*to_free);
        *to_free = unfolded;
        type = unfolded;
        continue;
      }

      case TK_ARROW:
        type = ast_childidx(type, 1);
        continue;

      case TK_NOMINAL:
      {
        ast_t* def = (ast_t*)ast_data(type);
        if(def == NULL)
          return NULL;

        switch(ast_id(def))
        {
          case TK_CLASS:
          case TK_ACTOR:
          case TK_PRIMITIVE:
          case TK_STRUCT:
            return def;

          default:
            return NULL;
        }
      }

      default:
        return NULL;
    }
  }

  return NULL;
}

// Identity comparison between two distinct concrete entity types can never be
// true: a value of class C is never the same object as a value of class D, and
// likewise for any pair drawn from {class, actor, primitive, struct}. Reject
// such comparisons at compile time.
//
// Scope is deliberately narrow:
//  - Only fires when both operand types reduce to a single TK_NOMINAL bound
//    to a concrete entity definition.
//  - Distinct reifications of the same generic class (Array[U64] vs
//    Array[U32]) share a root entity definition pointer and are NOT flagged.
//  - Unions, intersections, tuples, type parameters, and trait/interface
//    operands are skipped to avoid "action at a distance" — a future code
//    change to a structural type set could legitimately make today's
//    comparison meaningful.
static bool verify_not_disjoint_concrete(pass_opt_t* opt, ast_t* ast,
  ast_t* left, ast_t* right)
{
  ast_t* l_type = ast_type(left);
  ast_t* r_type = ast_type(right);

  pony_assert(l_type != NULL);
  pony_assert(r_type != NULL);

  // Defensive early-return in release builds where pony_assert elides.
  if((l_type == NULL) || (r_type == NULL))
    return true;

  ast_t* l_free = NULL;
  ast_t* r_free = NULL;
  ast_t* l_def = concrete_nominal_def(l_type, &l_free);
  ast_t* r_def = concrete_nominal_def(r_type, &r_free);

  bool ok = true;

  if((l_def != NULL) && (r_def != NULL) && (l_def != r_def))
  {
    ast_error(opt->check.errors, ast,
      "identity comparison between disjoint concrete types %s and %s will"
      " always be false",
      ast_print_type(l_type, opt->strtab), ast_print_type(r_type, opt->strtab));
    ok = false;
  }

  if(l_free != NULL)
    ast_free_unattached(l_free);
  if(r_free != NULL)
    ast_free_unattached(r_free);

  return ok;
}

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
static bool verify_is(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_IS) || (ast_id(ast) == TK_ISNT));
  AST_GET_CHILDREN(ast, left, right);
  ast_inheritflags(ast);

  // verify_is_comparand uses && short-circuit: if `right` triggers the
  // "identity comparison with a new object" error, `left` is not checked,
  // and verify_not_disjoint_concrete below is not reached. This avoids
  // double-reporting on a single expression. Do not split or reorder these
  // calls without preserving that property.
  if(!(verify_is_comparand(opt, right) && verify_is_comparand(opt, left)))
    return false;

  return verify_not_disjoint_concrete(opt, ast, left, right);
}

// Visit `astp` to record on each expression whether it can raise an error or
// send a message, reporting nothing: its errors belong to the code it was
// checked as, where it is written.
static void verify_recording_flags(ast_t** astp, pass_opt_t* options)
{
  errors_t* errors = options->check.errors;
  bool flags_only = options->verify_flags_only;
  options->check.errors = errors_alloc();
  options->verify_flags_only = true;
  ast_visit(astp, pass_pre_verify, pass_verify, options, PASS_VERIFY);
  options->verify_flags_only = flags_only;
  errors_free(options->check.errors);
  options->check.errors = errors;
}

ast_result_t pass_pre_verify(ast_t** astp, pass_opt_t* options)
{
  // A provided method's body was checked in the trait it is written in. Only
  // the checks that depend on the type providing it report here, and their
  // errors note the method's provider. They don't fail this visit: ast_passes
  // stops after verify when the error count has grown.
  if(is_provided_method(*astp, options))
  {
    size_t before = errors_get_count(options->check.errors);
    verify_special_methods(options, *astp);
    note_provided_errors(options->check.frame->type, *astp, before, options);

    // Verify also records on each expression of the body whether it can
    // raise an error or send a message, which the finaliser pass and code
    // generation read. Record that for this copy, and report nothing: its
    // errors are the trait's, reported where the body is written.
    ast_t* body = ast_childidx(*astp, 7);
    verify_recording_flags(&body, options);
    return AST_IGNORE;
  }

  // A default argument copied into a call was verified where it is written.
  // Errors found with the call's types are not errors of the default.
  if(!options->verify_flags_only && (ast_id(*astp) == TK_SEQ) &&
    ast_has_annotation(*astp, COPIED_DEFAULT_ANNOTATION, options->strtab))
  {
    verify_recording_flags(astp, options);
    return AST_IGNORE;
  }

  // In a provided body or a copied default, an iftype whose condition names
  // no type parameter runs one branch for these types; the flags record only
  // what that branch can do.
  if(options->verify_flags_only && (ast_id(*astp) == TK_IFTYPE_SET))
  {
    ast_t* taken = iftype_decided_branch(options, *astp);

    if(taken != NULL)
    {
      ast_t* left_control = ast_child(*astp);
      ast_t* visited = (taken == ast_childidx(left_control, 2)) ?
        left_control : taken;
      ast_visit(&visited, pass_pre_verify, pass_verify, options, PASS_VERIFY);
      ast_inheritflags(*astp);
      return AST_IGNORE;
    }
  }

  return AST_OK;
}

ast_result_t pass_verify(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;
  bool r = true;

  // Each case records whether the node can raise an error or send a message
  // before any check that can fail: verify_assign, verify_is, verify_try and
  // the verify_*_call functions say so where they set the flags. When verify
  // only records flags (verify_flags_only), a failed check's error is
  // discarded and the walk goes on, and the flags must still be there.

  switch(ast_id(ast))
  {
    case TK_STRUCT:       r = verify_struct(options, ast); break;
    case TK_ASSIGN:       r = verify_assign(options, ast); break;
    case TK_INTERFACE:    r = verify_interface(options, ast); break;
    case TK_FUN:
    case TK_NEW:
    case TK_BE:           r = verify_fun(options, ast); break;
    case TK_METHODGROUP:  r = verify_methodgroup(options, ast); break;
    case TK_FUNREF:
    case TK_FUNCHAIN:
    case TK_NEWREF:       r = verify_function_call(options, ast); break;
    case TK_BEREF:
    case TK_BECHAIN:
    case TK_NEWBEREF:     r = verify_behaviour_call(options, ast); break;
    case TK_FFICALL:      r = verify_ffi_call(options, ast); break;
    case TK_TRY:
    case TK_TRY_NO_CHECK: r = verify_try(options, ast); break;
    case TK_DISPOSING_BLOCK:
                          r = verify_disposing_block(ast); break;
    case TK_ERROR:        ast_seterror(ast); break;
    case TK_IS:
    case TK_ISNT:         r = verify_is(options, ast); break;

    default:              ast_inheritflags(ast); break;
  }

  if(!r)
  {
    pony_assert(errors_get_count(options->check.errors) > 0);
    return AST_ERROR;
  }

  return AST_OK;
}
