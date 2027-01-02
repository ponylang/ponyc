#include "operator.h"
#include "array.h"
#include "literal.h"
#include "postfix.h"
#include "control.h"
#include "infer.h"
#include "reference.h"
#include "call.h"
#include "lambda.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/lexer.h"
#include "../pass/expr.h"
#include "../pass/sugar.h"
#include "../pass/scope.h"
#include "../pass/syntax.h"
#include "../pkg/package.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/safeto.h"
#include "../type/subtype.h"
#include "../type/cap.h"
#include "../type/lookup.h"
#include "../type/viewpoint.h"
#include "../verify/shortcircuit.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

bool expr_identity(pass_opt_t* opt, ast_t* ast)
{
  ast_settype(ast, type_builtin(opt, ast, "Bool"));
  return literal_is(ast, opt);
}

typedef struct infer_path_t
{
  size_t index;
  struct infer_path_t* next; // Next node
  struct infer_path_t* root; // Root node in list
} infer_path_t;

typedef enum infer_ret_t
{
  INFER_OK,
  INFER_NOP,
  INFER_ERROR
} infer_ret_t;

// `memos` has a memo for each node of `path` and one for the end of the path,
// because the result for an alias depends on the rest of the path. `types` owns
// the results in the memos. The caller frees a result that has no parent,
// unless it is `type` itself.
static ast_t* find_infer_type_rec(pass_opt_t* opt, ast_t* type,
  infer_path_t* path, alias_memo_t** memos, ast_t* types)
{
  pony_assert(type != NULL);

  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      if(path == NULL)  // End of path, infer the whole tuple
        return type;

      if(path->index >= ast_childcount(type)) // Cardinality mismatch
        return NULL;

      return find_infer_type_rec(opt, ast_childidx(type, path->index),
        path->next, memos + 1, types);

    case TK_UNIONTYPE:
    {
      // The local gets every member that the source states.
      if(path == NULL)
        return type;

      // Infer all children
      ast_t* u_type = NULL;

      for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
      {
        ast_t* t = find_infer_type_rec(opt, p, path, memos, types);

        if(t == NULL)
        {
          // Propagate error
          ast_free_unattached(u_type);
          return NULL;
        }

        ast_t* prev_u = u_type;
        u_type = type_union_gather(opt, prev_u, t);

        // type_union_gather may return prev_u, t, or a freshly-built tree.
        // Free any input it did not return as-is: ast_free_unattached is a
        // no-op on aliases (still parented) and on NULL, so no ownership
        // tracking is needed. This is safe because type_typeexpr is
        // non-mutating — inputs are neither reparented nor freed by the
        // call (see assemble.c's input-preservation invariant).
        if(u_type != prev_u)
          ast_free_unattached(prev_u);
        if(u_type != t)
          ast_free_unattached(t);
      }

      return u_type;
    }

    case TK_ISECTTYPE:
    {
      // Infer all children
      ast_t* i_type = NULL;

      for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
      {
        ast_t* t = find_infer_type_rec(opt, p, path, memos, types);

        if(t == NULL)
        {
          // Propagate error
          ast_free_unattached(i_type);
          return NULL;
        }

        ast_t* prev_i = i_type;
        i_type = type_isect(opt, prev_i, t);

        // See the TK_UNIONTYPE comment above: free any input that
        // type_isect did not return as-is.
        if(i_type != prev_i)
          ast_free_unattached(prev_i);
        if(i_type != t)
          ast_free_unattached(t);
      }

      return i_type;
    }

    case TK_TYPEALIASREF:
    {
      // A recursive alias isn't the same type as what it names when types merge
      // (see guard_types_merge), so the local gets the alias.
      bool whole = path == NULL;

      if(whole && typealias_is_recursive((ast_t*)ast_data(type)))
        return type;

      const void* found;

      if(alias_memo_get(*memos, type, &found))
        return (ast_t*)found;

      ast_t* unfolded = whole ?
        typealias_unfold_nested_keep_recursive(type) :
        typealias_unfold_nested(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = find_infer_type_rec(opt, unfolded, path, memos, types);

      // `result` can be `unfolded` or a part of it, so `types` takes it, or a
      // copy, before `unfolded` is freed. A result that `types` already owns
      // must not be added again.
      if((result != NULL) && (ast_parent(result) != types))
        result = ast_add(types, result);

      ast_free_unattached(unfolded);

      if(result != NULL)
        alias_memo_put(*memos, type, result);

      return result;
    }

    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      // Without a path, the local gets the type as it is.
      if(path == NULL)
        return type;

      ast_t* tuple = type_tuple_bound(opt, type);

      if(tuple == NULL)
        return NULL;

      ast_t* result = find_infer_type_rec(opt, tuple, path, memos, types);

      // `result` can be a part of `tuple`, as for an alias.
      if((result != NULL) && (ast_parent(result) != types))
        result = ast_add(types, result);

      ast_free_unattached(tuple);
      return result;
    }

    default:
      if(path != NULL)  // Type doesn't match path
        return NULL;

      // Just return whatever this type is
      return type;
  }
}

// Returns the type of the element that `path` leads to in `type`, or the whole
// type without a path. Without a path, a union keeps the members and the
// aliases that the source states. With one, the types that the members of a
// union have for the element are combined with type_union_gather.
static ast_t* find_infer_type(pass_opt_t* opt, ast_t* type, infer_path_t* path)
{
  size_t count = 1;

  for(infer_path_t* p = path; p != NULL; p = p->next)
    count++;

  size_t size = count * sizeof(alias_memo_t*);
  alias_memo_t** memos = (alias_memo_t**)ponyint_pool_alloc_size(size);

  for(size_t i = 0; i < count; i++)
    memos[i] = alias_memo_create();

  ast_t* types = ast_blank(TK_NONE);
  ast_t* result = find_infer_type_rec(opt, type, path, memos, types);

  if((result != NULL) && (ast_parent(result) == types))
    result = ast_dup(result);

  if((result != NULL) && (result != type))
    result = type_union_complete(opt, result);

  // The scope of a type that find_infer_type_rec built, or of a copy, can be
  // `types`. Clear it, because `types` is freed here.
  if((result != NULL) && (result != type) && (ast_parent(result) == NULL))
    ast_set_scope(result, NULL);

  ast_free(types);

  for(size_t i = 0; i < count; i++)
    alias_memo_free(memos[i]);

  ponyint_pool_free_size(size, memos);
  return result;
}

// The type of the element that `path` leads to in `value`. For an iftype, each
// branch gives its own element, so another element can be without a type
// outside of the iftype. NULL if a branch has no such element, or if this one
// has no type outside. If a branch has only a capability set for it, or for a
// part of it, that's the result. The caller frees the result.
static ast_t* find_branches_elem(pass_opt_t* opt, ast_t* value,
  infer_path_t* path)
{
  ast_t* iftype = iftype_of_value(value);

  if(iftype == NULL)
  {
    ast_t* type = ast_type(value);

    if(is_typecheck_error(type) || is_type_literal(type))
      return NULL;

    ast_t* elem = find_infer_type(opt, type, path);
    return ((elem != NULL) && (ast_parent(elem) != NULL)) ?
      ast_dup(elem) : elem;
  }

  AST_GET_CHILDREN(iftype, control, right);
  ast_t* branches[] = {ast_childidx(control, 2), right};
  ast_t* result = NULL;

  for(size_t i = 0; i < 2; i++)
  {
    ast_t* branch = branches[i];

    if(ast_checkflag(branch, AST_FLAG_JUMPS_AWAY))
      continue;

    ast_t* elem = find_branches_elem(opt, branch, path);

    // The caller reports an element without a type.
    if((elem == NULL) || has_bare_cap_set(elem))
    {
      ast_free_unattached(result);
      return elem;
    }

    ast_t* outside = type_at_outer(opt, elem, ast_childlast(branch), iftype);

    if(outside != elem)
      ast_free_unattached(elem);

    if(outside == NULL)
    {
      ast_free_unattached(result);
      return NULL;
    }

    ast_t* prev = result;
    result = type_union_gather(opt, prev, outside);

    if(result != prev)
      ast_free_unattached(prev);

    if(result != outside)
      ast_free_unattached(outside);
  }

  return type_union_complete(opt, result);
}

static infer_ret_t infer_local_inner(pass_opt_t* opt, ast_t* left,
  ast_t* r_type, ast_t* value, infer_path_t* path)
{
  pony_assert(left != NULL);
  pony_assert(r_type != NULL);
  pony_assert(path != NULL);
  pony_assert(path->root != NULL);

  infer_ret_t ret_val = INFER_NOP;

  switch(ast_id(left))
  {
    case TK_SEQ:
    {
      pony_assert(ast_childcount(left) == 1);
      infer_ret_t r = infer_local_inner(opt, ast_child(left), r_type, value,
        path);

      if(r == INFER_OK) // Update seq type
        ast_settype(left, ast_type(ast_child(left)));

      return r;
    }

    case TK_TUPLE:
    {
      // Add a new node to the end of the path
      infer_path_t path_node = { 0, NULL, path->root };
      path->next = &path_node;

      for(ast_t* p = ast_child(left); p != NULL; p = ast_sibling(p))
      {
        infer_ret_t r = infer_local_inner(opt, p, r_type, value, &path_node);

        if(r == INFER_ERROR)
          return INFER_ERROR;

        if(r == INFER_OK)
        {
          // Update tuple type element to remove infer type
          ast_t* old_ele = ast_childidx(ast_type(left), path_node.index);
          ast_replace(&old_ele, ast_type(p));
          ret_val = INFER_OK;
        }

        path_node.index++;
      }

      // Pop our node off the path
      path->next = NULL;
      return ret_val;
    }

    case TK_VAR:
    case TK_LET:
    {
      ast_t* var_type = ast_type(left);
      pony_assert(var_type != NULL);

      if(ast_id(var_type) != TK_INFERTYPE)  // No inferring needed
        return INFER_NOP;

      ast_t* infer_type = find_infer_type(opt, r_type, path->root->next);

      if((infer_type == NULL) && (path->root->next != NULL) &&
        (iftype_of_value(value) != NULL))
        infer_type = find_branches_elem(opt, value, path->root->next);

      if(infer_type == NULL)
      {
        ast_error(opt->check.errors, left, "could not infer type of local");

        if(path->root->next != NULL)
          explain_no_tuple(opt, left, r_type);

        ast_settype(left, ast_from(left, TK_ERRORTYPE));
        return INFER_ERROR;
      }

      if(!has_element_type(opt, left, infer_type))
      {
        ast_free_unattached(infer_type);
        ast_settype(left, ast_from(left, TK_ERRORTYPE));
        return INFER_ERROR;
      }

      // Destructuring a union or intersection of tuples forms one from the
      // elements at this local's position. A local that isn't destructured
      // gets the right side's type, which is checked where it is formed.
      if((path->root->next != NULL) &&
        ((ast_id(infer_type) == TK_UNIONTYPE) ||
        (ast_id(infer_type) == TK_ISECTTYPE)))
      {
        union_member_t kind;

        if(typeexpr_forbidden_member(infer_type, opt, &kind, NULL) != NULL)
        {
          ast_error(opt->check.errors, left,
            "this local's type would be %s, and %s can't be a member of %s",
            ast_print_type(infer_type, opt->strtab), union_member_desc(kind),
            typeexpr_desc(infer_type));
          ast_free_unattached(infer_type);
          ast_settype(left, ast_from(left, TK_ERRORTYPE));
          return INFER_ERROR;
        }
      }

      if((path->root->next != NULL) && type_union_is_undecided(infer_type))
      {
        report_undecided_union(opt, left, "type of this local",
          "write the type of the local", infer_type);
        ast_free_unattached(infer_type);
        ast_settype(left, ast_from(left, TK_ERRORTYPE));
        return INFER_ERROR;
      }

      // Variable type is the alias of the inferred type
      ast_t* a_type = alias_held(infer_type, opt);
      set_local_type(left, a_type);

      // Store the inferred type in the type child, and flag the local so that
      // later checks can tell that the source gives no type for it.
      ast_t* speced_type = ast_childidx(left, 1);
      pony_assert(ast_id(speced_type) == TK_NONE);
      ast_replace(&speced_type, a_type);
      ast_setflag(left, AST_FLAG_INFERRED_TYPE);

      ast_free_unattached(infer_type);
      return INFER_OK;
    }

    default:
      // No locals to infer here
      return INFER_NOP;
  }
}

static bool infer_locals(pass_opt_t* opt, ast_t* left, ast_t* r_type,
  ast_t* value)
{
  infer_path_t path_root = { 0, NULL, NULL };
  path_root.root = &path_root;

  if(infer_local_inner(opt, left, r_type, value, &path_root) == INFER_ERROR)
    return false;

  pony_assert(path_root.next == NULL);
  pony_assert(path_root.root == &path_root);
  return true;
}

// Gives the locals in `left` whose types can't be inferred an error type, so
// that using them isn't another error.
static void set_uninferred_locals_error(ast_t* left)
{
  switch(ast_id(left))
  {
    case TK_SEQ:
    case TK_TUPLE:
      for(ast_t* p = ast_child(left); p != NULL; p = ast_sibling(p))
        set_uninferred_locals_error(p);
      break;

    case TK_VAR:
    case TK_LET:
    {
      ast_t* type = ast_type(left);

      if((type != NULL) && (ast_id(type) == TK_INFERTYPE))
        ast_settype(left, ast_from(left, TK_ERRORTYPE));
      break;
    }

    default: {}
  }
}

static ast_t* unwrap_sequence_result(ast_t* ast)
{
  while(ast_id(ast) == TK_SEQ)
    ast = ast_childlast(ast);

  return ast;
}

static bool lvalue_contains_embed(ast_t* ast)
{
  ast = unwrap_sequence_result(ast);
  if(ast_id(ast) == TK_EMBEDREF)
    return true;

  if(ast_id(ast) != TK_TUPLE)
    return false;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(lvalue_contains_embed(child))
      return true;
  }

  return false;
}

static bool mark_embed_constructor_results(pass_opt_t* opt, ast_t* target,
  ast_t* ast);

static bool embed_result_error(pass_opt_t* opt, ast_t* target, ast_t* ast,
  const char* why);

static bool mark_embed_break_results(pass_opt_t* opt, ast_t* target, ast_t* ast,
  bool in_try)
{
  switch(ast_id(ast))
  {
    case TK_BREAK:
    {
      ast_t* value = ast_child(ast);

      if(ast_id(value) == TK_NONE)
        break;

      // The break value's constructor can raise an error inside the try, and
      // the loop would then construct the field again.
      if(in_try && lvalue_contains_embed(target))
        return embed_result_error(opt, target, ast,
          "a break value inside a try can't construct an embedded field");

      if(!mark_embed_constructor_results(opt, target, value))
        return false;
      break;
    }
    case TK_WHILE:
    case TK_REPEAT:
      // The nested loop handles breaks in its body and condition. Its else
      // clause runs outside that loop.
      return mark_embed_break_results(opt, target, ast_childidx(ast, 2),
        in_try);
    case TK_TRY:
    case TK_TRY_NO_CHECK:
      in_try = true;
      break;
    default:
      break;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!mark_embed_break_results(opt, target, child, in_try))
      return false;
  }

  return true;
}

static bool embed_result_error(pass_opt_t* opt, ast_t* target, ast_t* ast,
  const char* why)
{
  ast_error(opt->check.errors, target,
    "an embedded field must be assigned using a constructor");
  ast_error_continue(opt->check.errors, ast, "%s", why);
  return false;
}

static bool mark_embed_constructor_results(pass_opt_t* opt, ast_t* target,
  ast_t* ast)
{
  target = unwrap_sequence_result(target);
  bool tuple_target = ast_id(target) == TK_TUPLE;
  if(!tuple_target && ast_id(target) != TK_EMBEDREF)
    return true;

  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    return true;

  switch(ast_id(ast))
  {
    case TK_CALL:
      if(!tuple_target && ast_id(ast_child(ast)) == TK_NEWREF)
      {
        const char* field = ast_name(ast_childidx(target, 1));
        ast_setdata(ast, (void*)field);
        return true;
      }
      break;

    case TK_SEQ:
    {
      ast_t* constructor = array_literal_constructor(ast);
      if(constructor == NULL)
        return mark_embed_constructor_results(opt, target, ast_childlast(ast));

      // Only inline storage can serve as the receiver of an embedded
      // field's constructor.
      ast_clearflag(ast, AST_FLAG_CONST_ARRAY);
      return mark_embed_constructor_results(opt, target, constructor);
    }
    case TK_TUPLE:
    {
      if(!tuple_target)
        break;

      bool result = true;
      ast_t* item = ast_child(ast);
      for(ast_t* field = ast_child(target); field != NULL;
        field = ast_sibling(field))
      {
        pony_assert(item != NULL);
        if(!mark_embed_constructor_results(opt, field, item))
          result = false;
        item = ast_sibling(item);
      }
      pony_assert(item == NULL);
      return result;
    }
    case TK_IF:
      return mark_embed_constructor_results(opt, target, ast_childidx(ast, 1))
        && mark_embed_constructor_results(opt, target, ast_childidx(ast, 2));

    case TK_IFTYPE_SET:
    {
      ast_t* body = ast_childidx(ast_child(ast), 2);
      ast_t* else_expr = ast_childidx(ast, 1);
      return mark_embed_constructor_results(opt, target, body) &&
        mark_embed_constructor_results(opt, target, else_expr);
    }
    case TK_WHILE:
    case TK_REPEAT:
    {
      bool is_while = ast_id(ast) == TK_WHILE;
      ast_t* body = ast_childidx(ast, is_while ? 1 : 0);
      ast_t* cond = ast_childidx(ast, is_while ? 0 : 1);
      ast_t* else_expr = ast_childidx(ast, 2);

      // A body that ends with a value can run more than once, and each run
      // would construct the field in place again. Only break values and the
      // else clause can construct it.
      if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY) &&
        lvalue_contains_embed(target))
        return embed_result_error(opt, target, unwrap_sequence_result(body),
          "a loop body can run more than once, so it can't construct an "
          "embedded field");

      return ((!is_while && !repeat_has_else(ast)) ||
          mark_embed_constructor_results(opt, target, else_expr)) &&
        mark_embed_break_results(opt, target, body, false) &&
        ((!is_while && !repeat_cond_reached(ast)) ||
          mark_embed_break_results(opt, target, cond, false));
    }
    case TK_TRY:
    case TK_TRY_NO_CHECK:
      // A try body can construct the field in place and then raise an error,
      // and the else clause would construct it again. Pony rejects every try
      // form here, including one whose body can't raise.
      if(lvalue_contains_embed(target))
        return embed_result_error(opt, target, ast,
          "a try expression can't construct an embedded field");
      return true;

    case TK_DISPOSING_BLOCK:
      return mark_embed_constructor_results(opt, target, ast_child(ast));

    case TK_MATCH:
    {
      ast_t* cases = ast_childidx(ast, 1);
      ast_t* else_expr = ast_childidx(ast, 2);

      for(ast_t* the_case = ast_child(cases); the_case != NULL;
        the_case = ast_sibling(the_case))
      {
        ast_t* body = ast_childidx(the_case, 2);
        if(!mark_embed_constructor_results(opt, target, body))
          return false;
      }
      return ast_id(else_expr) == TK_NONE ||
        mark_embed_constructor_results(opt, target, else_expr);
    }
    case TK_RECOVER:
      return mark_embed_constructor_results(opt, target, ast_childidx(ast, 1));

    default:
      break;
  }

  if(!lvalue_contains_embed(target))
    return true;

  return embed_result_error(opt, target, ast, tuple_target ?
    "the assigned expression isn't a tuple literal" :
    "the assigned expression is here");
}

static ast_t* unfold_typealias_if_needed(ast_t* type, ast_t** unfolded_out)
{
  *unfolded_out = NULL;

  if((type != NULL) && (ast_id(type) == TK_TYPEALIASREF))
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded != NULL)
    {
      *unfolded_out = unfolded;
      return unfolded;
    }
  }

  return type;
}

// Return a fresh unattached TK_TUPLETYPE matching `expr_type` inside
// `target_type`, or NULL. Set `*widen_unions` to true if resolution passes
// through a union; leave it unchanged otherwise.
static ast_t* find_tuple_target(pass_opt_t* opt, ast_t* expr_type,
  ast_t* target_type, bool* widen_unions)
{
  if(target_type == NULL)
    return NULL;

  switch(ast_id(target_type))
  {
    case TK_ARROW:
      return find_tuple_target(opt, expr_type, ast_childidx(target_type, 1),
        widen_unions);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(target_type);

      if(unfolded == NULL)
        return NULL;

      ast_t* found = find_tuple_target(opt, expr_type, unfolded, widen_unions);

      if(found != NULL)
        ast_set_scope(found, NULL);

      ast_free_unattached(unfolded);
      return found;
    }

    case TK_UNIONTYPE:
    {
      for(ast_t* member = ast_child(target_type); member != NULL;
        member = ast_sibling(member))
      {
        if(!is_subtype(expr_type, member, NULL, opt))
          continue;

        bool sub_widen = true;
        ast_t* found = find_tuple_target(opt, expr_type, member, &sub_widen);

        if(found != NULL)
        {
          *widen_unions = true;
          return found;
        }
      }

      return NULL;
    }

    case TK_TUPLETYPE:
      return ast_dup(target_type);

    default:
      return NULL;
  }
}

typedef struct partial_widen_ctx_t
{
  bool preserve_sendable;
  bool preserve_box;
} partial_widen_ctx_t;

// True if widening a bound partial-application element to union `vc_resolved`
// preserves capture aliasing and the whole-argument sendability and box apply
// invariants recorded in `partial`.
static bool can_widen_partial_capture(pass_opt_t* opt, ast_t* vc_resolved,
  const partial_widen_ctx_t* partial)
{
  ast_t* aliased = alias(vc_resolved, opt);

  if(aliased == NULL)
    return false;

  bool ok = is_subtype(aliased, vc_resolved, NULL, opt);

  if(ok && partial->preserve_sendable && !sendable(aliased, opt))
    ok = false;

  if(ok && partial->preserve_box)
  {
    ast_t* box_cap = ast_from(vc_resolved, TK_BOX);
    ast_t* box_aliased = viewpoint_type(box_cap, aliased, opt);
    ast_free_unattached(box_cap);

    if((box_aliased == NULL) ||
      !is_subtype(box_aliased, vc_resolved, NULL, opt))
      ok = false;

    if(box_aliased != aliased)
      ast_free_unattached(box_aliased);
  }

  if(aliased != vc_resolved)
    ast_free_unattached(aliased);

  return ok;
}

// Return a fresh unattached widened element type when `elem_type` has a
// concrete type (or nested tuple containing one) at a position where
// `target_elem` is a union, or NULL when no widening applies. Codegen handles
// capability and ephemeral differences.
static ast_t* widen_tuple_element_type(pass_opt_t* opt, ast_t* elem_type,
  ast_t* target_elem, const partial_widen_ctx_t* partial)
{
  ast_t* elem_unfolded = NULL;
  ast_t* vc_unfolded = NULL;
  ast_t* elem_resolved = unfold_typealias_if_needed(elem_type, &elem_unfolded);
  ast_t* vc_resolved = unfold_typealias_if_needed(target_elem, &vc_unfolded);
  ast_t* result = NULL;

  if((ast_id(vc_resolved) == TK_UNIONTYPE) &&
    (ast_id(elem_resolved) != TK_UNIONTYPE))
  {
    if((partial == NULL) ||
      can_widen_partial_capture(opt, vc_resolved, partial))
      result = ast_dup(vc_resolved);
  }
  else if((ast_id(elem_resolved) == TK_TUPLETYPE) &&
    (ast_id(vc_resolved) == TK_TUPLETYPE) &&
    (ast_childcount(elem_resolved) == ast_childcount(vc_resolved)))
  {
    ast_t* rebuilt = ast_from(elem_resolved, TK_TUPLETYPE);
    bool changed = false;
    ast_t* ec = ast_child(elem_resolved);
    ast_t* vc = ast_child(vc_resolved);

    while((ec != NULL) && (vc != NULL))
    {
      ast_t* widened = widen_tuple_element_type(opt, ec, vc, partial);

      if(widened != NULL)
      {
        ast_append(rebuilt, widened);
        changed = true;
      }
      else
      {
        ast_append(rebuilt, ast_dup(ec));
      }

      ec = ast_sibling(ec);
      vc = ast_sibling(vc);
    }

    if(changed)
      result = rebuilt;
    else
      ast_free_unattached(rebuilt);
  }

  if(result != NULL)
    ast_set_scope(result, NULL);

  ast_free_unattached(elem_unfolded);
  ast_free_unattached(vc_unfolded);
  return result;
}

ast_t* unwrap_tuple_seq(ast_t* expr)
{
  while((expr != NULL) && (ast_id(expr) == TK_SEQ))
  {
    ast_t* seq_type = ast_type(expr);

    if((seq_type == NULL) || (ast_id(seq_type) != TK_TUPLETYPE))
      break;

    ast_t* last = ast_childlast(expr);

    if(last == NULL)
      break;

    expr = last;
  }

  return expr;
}

static bool coerce_tuple_to_target_impl(pass_opt_t* opt, ast_t* expr,
  ast_t* elem_type_override, ast_t* target_type, bool widen_unions,
  const partial_widen_ctx_t* partial)
{
  // When a tuple literal is used where a union-of-tuples type is expected,
  // the literal's bottom-up type may be narrower than the target variant.
  // For example, ((0,0), "bob", Dep, (Link, "123")) gets type
  // ((I64,I64), String, Dep, (Link, String)) but the target variant is
  // ((I64,I64), String, Dep, DependencyOp) where DependencyOp is a union.
  // The narrow type stores inner tuples inline, but the match code expects
  // boxed union pointers. Fix by widening the tuple's type to the variant.
  if((expr == NULL) || (target_type == NULL))
    return false;

  // Codegen reads types from enclosing TK_SEQ wrappers, so every unwrapped
  // wrapper must stay in sync with the inner tuple's type.
  ast_t* original_expr = expr;
  expr = unwrap_tuple_seq(expr);

  if((expr == NULL) || (ast_id(expr) != TK_TUPLE))
    return false;

  ast_t* expr_type = (elem_type_override != NULL) ?
    elem_type_override : ast_type(expr);

  if((expr_type == NULL) || (ast_id(expr_type) != TK_TUPLETYPE))
    return false;

  // Widen concrete elements to union elements only when this target or an
  // enclosing target resolves through a union; otherwise (such as plain
  // tuple destructuring) only propagate widened child types upward.
  ast_t* target = find_tuple_target(opt, expr_type, target_type, &widen_unions);

  if((target == NULL) ||
    (ast_childcount(expr_type) != ast_childcount(target)) ||
    (ast_childcount(expr) != ast_childcount(expr_type)))
  {
    ast_free_unattached(target);
    return false;
  }

  // Recurse into inner tuple elements passing `tc` as the starting type so
  // nested tuple widening preserves non-last element aliasing from enclosing
  // `expr_tuple` calls without re-aliasing newly widened union types.
  ast_t* new_type = NULL;
  ast_t* ce = ast_child(expr);
  ast_t* tc = ast_child(expr_type);
  ast_t* vc = ast_child(target);

  while((ce != NULL) && (tc != NULL) && (vc != NULL))
  {
    bool elem_changed = coerce_tuple_to_target_impl(opt, ce, tc, vc,
      widen_unions, partial);
    ast_t* elem_type = elem_changed ? ast_type(ce) : tc;

    if(elem_type == NULL)
      elem_type = tc;

    ast_t* widened = widen_unions ?
      widen_tuple_element_type(opt, elem_type, vc, partial) : NULL;

    if((new_type == NULL) && (elem_changed || (widened != NULL)))
    {
      new_type = ast_from(expr, TK_TUPLETYPE);

      for(ast_t* prev = ast_child(expr_type); prev != tc;
        prev = ast_sibling(prev))
        ast_append(new_type, ast_dup(prev));
    }

    if(new_type != NULL)
    {
      if(widened != NULL)
        ast_append(new_type, widened);
      else
        ast_append(new_type, ast_dup(elem_type));
    }

    ce = ast_sibling(ce);
    tc = ast_sibling(tc);
    vc = ast_sibling(vc);
  }

  bool changed = (new_type != NULL);

  if(changed)
  {
    ast_settype(expr, new_type);

    ast_t* seq = original_expr;

    while(seq != expr)
    {
      pony_assert(ast_id(seq) == TK_SEQ);
      ast_settype(seq, new_type);
      seq = ast_childlast(seq);
    }
  }

  ast_free_unattached(target);
  return changed;
}

void coerce_tuple_to_target(pass_opt_t* opt, ast_t* expr,
  ast_t* target_type)
{
  coerce_tuple_to_target_impl(opt, expr, NULL, target_type, false, NULL);
}

void coerce_tuple_to_target_for_partial(pass_opt_t* opt, ast_t* expr,
  ast_t* target_type, bool fits_box)
{
  if((expr == NULL) || (target_type == NULL))
    return;

  ast_t* orig_type = ast_type(expr);

  if((orig_type == NULL) || (ast_id(orig_type) != TK_TUPLETYPE))
    return;

  partial_widen_ctx_t partial;
  partial.preserve_sendable = sendable_3val(orig_type, opt) != GUARD_REL_NO;
  partial.preserve_box = fits_box;

  if(!partial.preserve_sendable)
  {
    ast_t* val_type = type_builtin(opt, expr, "None");
    partial.preserve_sendable =
      safe_to_autorecover(val_type, orig_type, WRITE, true, opt);
    ast_free_unattached(val_type);
  }

  coerce_tuple_to_target_impl(opt, expr, NULL, target_type, false, &partial);
}

// Check whether viewpoint adaptation actually changed the type. For fields,
// compare the declared type with the adapted type. For method calls, check
// whether the return type depends on this->.
static bool viewpoint_changed_type(pass_opt_t* opt, ast_t* expr,
  ast_t* r_type, ast_t* receiver_type)
{
  switch(ast_id(expr))
  {
    case TK_FLETREF:
    case TK_FVARREF:
    case TK_EMBEDREF:
    {
      const char* field_name = ast_name(ast_childidx(expr, 1));
      deferred_reification_t* find = lookup_try(opt, expr, receiver_type,
        field_name, true);

      if(find == NULL)
        return true;

      ast_t* field_def = find->ast;
      token_id def_id = ast_id(field_def);

      if((def_id != TK_FLET) && (def_id != TK_FVAR) &&
        (def_id != TK_EMBED))
      {
        deferred_reify_free(find);
        return true;
      }

      ast_t* reified = deferred_reify_for_check(find, field_def, opt);
      ast_t* f_type = ast_childidx(reified, 1);

      bool changed = !is_eqtype(f_type, r_type, NULL, opt);

      ast_free_unattached(reified);
      deferred_reify_free(find);
      return changed;
    }

    case TK_CALL:
    {
      ast_t* lhs = ast_child(expr);
      token_id lhs_id = ast_id(lhs);

      if((lhs_id != TK_FUNREF) && (lhs_id != TK_BEREF) &&
        (lhs_id != TK_NEWREF) && (lhs_id != TK_NEWBEREF))
        return true;

      ast_t* method_name_node = ast_childidx(method_ref_unqualified(lhs), 1);

      if(method_name_node == NULL)
        return true;

      const char* method_name = ast_name(method_name_node);
      ast_t* effective_recv = called_receiver_type(opt, lhs, receiver_type);
      deferred_reification_t* find = lookup_call(opt, expr, effective_recv,
        method_name, method_ref_typeargs(lhs), false, true);

      if(effective_recv != receiver_type)
        ast_free_unattached(effective_recv);

      if(find == NULL)
        return true;

      ast_t* method_def = find->ast;
      token_id def_id = ast_id(method_def);

      if((def_id != TK_FUN) && (def_id != TK_BE) && (def_id != TK_NEW))
      {
        deferred_reify_free(find);
        return true;
      }

      // Method def children: [cap, id, typeparams, params, result, ...]
      ast_t* result_type = ast_childidx(method_def, 4);
      bool changed = type_contains_thistype(result_type);

      deferred_reify_free(find);
      return changed;
    }

    default:
      return true;
  }
}

static void viewpoint_adaptation_info(errorframe_t* frame, ast_t* expr,
  ast_t* r_type, ast_t* wl_type, pass_opt_t* opt)
{
  // Skip when the types differ structurally, not just in capability.
  if(!is_subtype_ignore_cap(r_type, wl_type, NULL, opt))
    return;

  expr = unwrap_sequence_result(expr);

  // The value of a method chain is its receiver.
  while((ast_id(expr) == TK_CALL) && (chain_receiver(expr) != NULL))
  {
    ast_t* chained = unwrap_sequence_result(chain_receiver(expr));

    // The method can weaken an iso^ or trn^ receiver, which isn't viewpoint
    // adaptation.
    if(!is_eqtype(ast_type(chained), ast_type(expr), NULL, opt))
      return;

    expr = chained;
  }

  ast_t* receiver = NULL;

  switch(ast_id(expr))
  {
    case TK_CALL:
    {
      ast_t* lhs = ast_child(expr);

      switch(ast_id(lhs))
      {
        case TK_FUNREF:
        case TK_BEREF:
        case TK_NEWREF:
        case TK_NEWBEREF:
          receiver = ast_child(lhs);

          while((receiver != NULL) &&
            ((ast_id(receiver) == TK_FUNREF) ||
             (ast_id(receiver) == TK_FUNAPP) ||
             (ast_id(receiver) == TK_BEREF) ||
             (ast_id(receiver) == TK_BEAPP) ||
             (ast_id(receiver) == TK_NEWREF) ||
             (ast_id(receiver) == TK_NEWAPP) ||
             (ast_id(receiver) == TK_NEWBEREF)))
          {
            receiver = ast_child(receiver);
          }
          break;

        default:
          break;
      }
      break;
    }

    case TK_FLETREF:
    case TK_FVARREF:
    case TK_EMBEDREF:
      receiver = ast_child(expr);
      break;

    default:
      break;
  }

  if(receiver == NULL)
    return;

  ast_t* receiver_type = ast_type(receiver);

  if((receiver_type == NULL) || is_typecheck_error(receiver_type))
    return;

  token_id receiver_id = ast_id(receiver_type);
  if((receiver_id != TK_NOMINAL) && (receiver_id != TK_TYPEPARAMREF))
    return;

  token_id rcap = type_cap(receiver_type);

  // ref->T = T, so ref doesn't cause a confusing adaptation.
  if(rcap == TK_REF)
    return;

  switch(rcap)
  {
    case TK_ISO:
    case TK_TRN:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      break;

    default:
      return;
  }

  if(!viewpoint_changed_type(opt, expr, r_type, receiver_type))
    return;

  ast_error_frame(frame, receiver,
    "a %s reference to this %s viewpoint-adapts field and method types",
    lexer_print(rcap),
    ast_print_type_no_cap(receiver_type, opt->strtab));
}

// A tuple pattern, or an element of one, can be wrapped in sequences, one for
// each pair of parentheses.
static ast_t* unwrap_pattern(ast_t* pattern)
{
  while((ast_id(pattern) == TK_SEQ) && (ast_childcount(pattern) == 1))
    pattern = ast_child(pattern);

  return pattern;
}

// Whether `target`, which isn't a tuple, is a `_` without a type. Nothing reads
// the element that goes to it.
static bool is_discard(ast_t* target)
{
  // A `let _` or `var _` is a TK_DONTCARE, which keeps a type that is written.
  return (ast_id(target) == TK_DONTCAREREF) ||
    ((ast_id(target) == TK_DONTCARE) &&
      (ast_id(ast_childidx(target, 1)) == TK_NONE));
}

// Whether a tuple pattern in `left` has a target that is_discard is true for.
static bool has_discard(ast_t* left)
{
  left = unwrap_pattern(left);

  if(ast_id(left) != TK_TUPLE)
    return is_discard(left);

  for(ast_t* child = ast_child(left); child != NULL;
    child = ast_sibling(child))
  {
    if(has_discard(child))
      return true;
  }

  return false;
}

// How many tuple patterns are inside each other in `left`.
static size_t pattern_depth(ast_t* left)
{
  left = unwrap_pattern(left);

  if(ast_id(left) != TK_TUPLE)
    return 0;

  size_t deepest = 0;

  for(ast_t* child = ast_child(left); child != NULL;
    child = ast_sibling(child))
  {
    size_t depth = pattern_depth(child);

    if(depth > deepest)
      deepest = depth;
  }

  return deepest + 1;
}

// Reports an error for each target in `left`, a tuple pattern, that reads an
// element for which type_elem_needs_match is true. `path` has the `depth`
// indexes that lead to `left` in `type`.
static bool check_elements_known_at(pass_opt_t* opt, ast_t* left,
  ast_t* type, size_t* path, size_t depth)
{
  bool ok = true;
  size_t i = 0;

  for(ast_t* child = ast_child(left); child != NULL;
    child = ast_sibling(child), i++)
  {
    ast_t* target = unwrap_pattern(child);
    path[depth] = i;

    if(ast_id(target) == TK_TUPLE)
    {
      ok = check_elements_known_at(opt, target, type, path, depth + 1) && ok;
      continue;
    }

    if(is_discard(target) ||
      !type_elem_needs_match(opt, type, path, depth + 1))
      continue;

    ast_error(opt->check.errors, target,
      "can't read this element, because the value comes from an iso^ or a trn^ "
      "viewpoint and can be one of several tuples");
    explain_elem_needs_match(opt, target, type);
    ok = false;
  }

  return ok;
}

// check_elements_known_at for each value that `value` can be: the one in each
// branch if it's an iftype. Outside of the iftype, a branch's value can have a
// type that doesn't show its viewpoint.
static bool check_elements_known(pass_opt_t* opt, ast_t* left, ast_t* value)
{
  size_t depth = pattern_depth(left);

  if(depth == 0)
    return true;

  ast_t* iftype = iftype_of_value(value);

  if(iftype != NULL)
  {
    AST_GET_CHILDREN(iftype, control, right);
    ast_t* branches[] = {ast_childidx(control, 2), right};

    for(size_t i = 0; i < 2; i++)
    {
      if(!ast_checkflag(branches[i], AST_FLAG_JUMPS_AWAY) &&
        !check_elements_known(opt, left, branches[i]))
        return false;
    }

    return true;
  }

  ast_t* type = ast_type(value);
  size_t size = depth * sizeof(size_t);
  size_t* path = (size_t*)ponyint_pool_alloc_size(size);
  bool ok = check_elements_known_at(opt, unwrap_pattern(left), type, path, 0);
  ponyint_pool_free_size(size, path);
  return ok;
}

// Check every tuple pattern in `left`, at any depth, with
// type_destructure_check.
static bool check_destructure(pass_opt_t* opt, ast_t* ast, ast_t* left,
  ast_t* type)
{
  left = unwrap_pattern(left);

  if(ast_id(left) != TK_TUPLE)
    return true;

  size_t arity = ast_childcount(left);
  const char* what;

  switch(type_destructure_check(opt, type, arity))
  {
    case TK_TUPLETYPE:
      what = NULL;
      break;

    case TK_ISECTTYPE:
      what = "an intersection";
      break;

    case TK_UNIONTYPE:
      what = "a union";
      break;

    default:
      what = "this type";
      break;
  }

  if(what != NULL)
  {
    ast_error(opt->check.errors, ast,
      "can't destructure %s using assignment, use pattern matching instead",
      what);
    ast_error_continue(opt->check.errors, left,
      "type destructured by this pattern: %s",
      ast_print_type(type, opt->strtab));
    explain_no_tuple(opt, left, type);
    return false;
  }

  size_t i = 0;

  for(ast_t* child = ast_child(left); child != NULL;
    child = ast_sibling(child), i++)
  {
    ast_t* target = unwrap_pattern(child);

    if(ast_id(target) != TK_TUPLE)
      continue;

    ast_t* elem_type = type_destructure_elem(opt, type, i);
    bool ok = check_destructure(opt, ast, target, elem_type);
    ast_free_unattached(elem_type);

    if(!ok)
      return false;
  }

  return true;
}

ast_t* assign_target_type(ast_t* left)
{
  left = unwrap_pattern(left);

  switch(ast_id(left))
  {
    case TK_TUPLE:
    {
      ast_t* t_type = ast_from(left, TK_TUPLETYPE);

      for(ast_t* child = ast_child(left); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* elem = assign_target_type(child);

        if(elem == NULL)
        {
          ast_free_unattached(t_type);
          return NULL;
        }

        ast_append(t_type, elem);
      }

      return t_type;
    }

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      AST_GET_CHILDREN(left, origin, field);
      ast_t* f_type = ast_type(field);
      return (f_type != NULL) ? ast_dup(f_type) : NULL;
    }

    default: {}
  }

  ast_t* t = ast_type(left);
  return (t != NULL) ? ast_dup(t) : NULL;
}

static ast_t* assign_result_type(ast_t* left, pass_opt_t* opt)
{
  left = unwrap_pattern(left);

  switch(ast_id(left))
  {
    case TK_TUPLE:
    {
      ast_t* r_type = ast_from(left, TK_TUPLETYPE);

      for(ast_t* child = ast_child(left); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* elem = assign_result_type(child, opt);

        if(elem == NULL)
        {
          ast_free_unattached(r_type);
          return NULL;
        }

        ast_append(r_type, elem);
      }

      return r_type;
    }

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      AST_GET_CHILDREN(left, origin, field);
      return viewpoint_extract(ast_type(origin), ast_type(field), opt);
    }

    default: {}
  }

  ast_t* l_type = ast_type(left);
  ast_t* r_type = consume_type(l_type, TK_NONE, true, NULL, opt);
  return (r_type == l_type) ? ast_dup(r_type) : r_type;
}

static void free_assign_types(ast_t* fl_type, ast_t* wl_type,
  ast_t* recovered_left_type)
{
  if(fl_type != wl_type)
    ast_free_unattached(fl_type);

  ast_free_unattached(wl_type);
  ast_free_unattached(recovered_left_type);
}

static guard_rel_t safe_to_write_target(ast_t* left, ast_t* target,
  ast_t* type, pass_opt_t* opt)
{
  return safe_to_move(left, target, type, WRITE, opt) ? GUARD_REL_YES :
    GUARD_REL_NO;
}

// The type that `ast` would have if `this` was ref, when `ast` is `this` or a
// chain of fields that starts at `this`. NULL for anything else, or if a field
// in the chain has no valid type. The caller frees the type.
static ast_t* type_through_ref_this(pass_opt_t* opt, ast_t* ast)
{
  ast = unwrap_pattern(ast);

  switch(ast_id(ast))
  {
    case TK_THIS:
      return type_for_this(opt, ast, TK_REF, TK_NONE);

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      AST_GET_CHILDREN(ast, origin, field);
      ast_t* f_type = ast_type(field);
      ast_t* o_type = type_through_ref_this(opt, origin);

      if((o_type == NULL) || is_typecheck_error(f_type))
      {
        ast_free_unattached(o_type);
        return NULL;
      }

      ast_t* type = viewpoint_type(o_type, f_type, opt);

      if(type != o_type)
        ast_free_unattached(o_type);

      return type;
    }

    default:
      return NULL;
  }
}

// Whether the field that the TK_FVARREF `ast` names could be written if `this`
// was ref.
static bool writable_through_ref_this(pass_opt_t* opt, ast_t* ast)
{
  ast_t* type = type_through_ref_this(opt, ast_child(ast));

  if(type == NULL)
    return false;

  bool ok = receiver_type_mutable(type);
  ast_free_unattached(type);
  return ok;
}

// Whether a value of type `type` would be safe to write to the field that the
// TK_FVARREF `ast` names, which has type `target`, if `this` was ref.
static guard_rel_t safe_to_write_through_ref_this(ast_t* ast, ast_t* target,
  ast_t* type, pass_opt_t* opt)
{
  ast_t* o_type = type_through_ref_this(opt, ast_child(ast));

  if(o_type == NULL)
    return GUARD_REL_NO;

  bool ok = safe_to_move_field(o_type, target, type, WRITE, opt);
  ast_free_unattached(o_type);
  return ok ? GUARD_REL_YES : GUARD_REL_NO;
}

typedef struct captured_write_t
{
  ast_t* field_type;
  ast_t* value_type;
} captured_write_t;

static bool captured_write_works(pass_opt_t* opt, ast_t* type, void* data)
{
  captured_write_t* write = (captured_write_t*)data;
  return receiver_type_mutable(type) && safe_to_move_field(type,
    write->field_type, write->value_type, WRITE, opt);
}

// Adds notes if a value of type `value_type` could be written to the field that
// the TK_FVARREF `ast` names, which has type `field_type`, if a literal had
// captured the field's object in a ref function.
static void captured_write_note(pass_opt_t* opt, errorframe_t* frame,
  ast_t* ast, ast_t* field_type, ast_t* value_type)
{
  ast_t* object = ast_child(ast);
  captured_write_t write = {field_type, value_type};
  ref_change_t change;

  if(!find_ref_change(opt, object, ast_type(object), captured_write_works,
    &write, &change) || (change.captured == NULL))
    return;

  ast_error_frame(frame, change.captured,
    (change.own == NULL) ?
      "the object was captured in a box function; this would be possible if "
      "that function were ref" :
      "the object was captured in a box function; this would be possible if "
      "that function and the one that writes the field were both ref");

  if(change.own != NULL)
    ast_error_frame(frame, change.own,
      "this receiver capability would also have to be ref");
}

ast_result_t expr_pre_assign(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, left, right);
  bool stopped = false;

  if(this_may_become_complete(opt, left, right) &&
    !infer_visit_before_type(opt, &right, &stopped))
    return AST_FATAL;

  return AST_OK;
}

static bool with_initialiser_loses_cap(pass_opt_t* opt, ast_t* expr,
  bool check_self, ast_t** offending);

static bool with_branch_cb(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* ctx)
{
  (void)narrowing_store;

  if(code_runs_after(opt, branch))
    return true;

  return !with_initialiser_loses_cap(opt, branch, false, (ast_t**)ctx);
}

// `expr_tuple` aliases non-last elements of a tuple literal, so descend through
// value-producing branches to check each `TK_TUPLE` element's own type.
// `check_self` is false on branches so a non-tuple-literal branch widened by
// an enclosing control expression is not rejected on its pre-widening type,
// while `TK_TUPLE` elements are still checked before aliasing. Stop at
// `TK_RECOVER` (recovery replaces the body's capabilities), synthetic `as`
// matches (`expr_tuple` does not alias their result tuple), and branches where
// `code_runs_after` holds (`alias_if_code_follows` already aliased them).
static bool with_initialiser_loses_cap(pass_opt_t* opt, ast_t* expr,
  bool check_self, ast_t** offending)
{
  if((expr == NULL) || (ast_id(expr) == TK_NONE) ||
    ast_checkflag(expr, AST_FLAG_JUMPS_AWAY) ||
    in_unsatisfiable_specialization(opt, expr))
    return false;

  if(check_self)
  {
    ast_t* expr_type = ast_type(expr);

    if((expr_type != NULL) && !is_typecheck_error(expr_type) &&
      (loses_cap_when_aliased(opt, expr_type) != GUARD_REL_NO))
    {
      *offending = expr;
      return true;
    }
  }

  if(ast_id(expr) == TK_SEQ)
    return with_initialiser_loses_cap(opt, ast_childlast(expr), false,
      offending);

  if(ast_id(expr) == TK_TUPLE)
  {
    for(ast_t* c = ast_child(expr); c != NULL; c = ast_sibling(c))
    {
      if(with_initialiser_loses_cap(opt, c, true, offending))
        return true;
    }

    return false;
  }

  if(control_of_value(expr, opt) == expr)
    return !for_each_control_branch(opt, expr, with_branch_cb, offending);

  return false;
}

// What to call `right`, the value that goes to `left`, in an error. A for loop
// and a with block have an assignment that isn't in the source.
static const char* assigned_value_name(ast_t* left, ast_t* right,
  pass_opt_t* opt)
{
  if(ast_has_annotation(left, FOR_ITERATOR_ANNOTATION, opt->strtab))
    return "an iterator of a for loop";

  if(ast_has_annotation(right, WITH_INITIALISER_ANNOTATION, opt->strtab))
    return "the initialiser of a with block";

  return "the right side of an assignment";
}

bool expr_assign(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_ASSIGN);
  AST_GET_CHILDREN(ast, left, right);
  ast_t* l_type = ast_type(left);

  if(l_type == NULL)
  {
    ast_error(opt->check.errors, ast,
      "left side must be something that can be assigned to");
    return false;
  }

  // The left side already has an error.
  if(ast_id(l_type) == TK_ERRORTYPE)
    return false;

  // This comes before the inference of a literal's type, which reports no error
  // for an expression without a type.
  if(jumps_away_no_value(opt, right, assigned_value_name(left, right, opt)))
  {
    set_uninferred_locals_error(left);
    return false;
  }

  if(!coerce_literals(&right, l_type, opt))
  {
    set_uninferred_locals_error(left);
    return false;
  }

  ast_t* r_type = ast_type(right);

  if(is_typecheck_error(r_type))
  {
    set_uninferred_locals_error(left);
    return false;
  }

  // The with block calls dispose() on an alias of this value.
  ast_t* with_bad = NULL;

  if(ast_has_annotation(right, WITH_INITIALISER_ANNOTATION, opt->strtab) &&
    with_initialiser_loses_cap(opt, right, true, &with_bad))
  {
    errorframe_t frame = NULL;
    ast_error_frame(&frame, right,
      "the initialiser of a with block can't be iso or trn");
    ast_error_frame(&frame, with_bad,
      (with_bad == right) ? "initialiser type: %s" :
        "initialiser element type: %s",
      ast_print_type(ast_type(with_bad), opt->strtab));
    viewpoint_binding_note(&frame, with_bad, ast_type(with_bad), opt);

    if(loses_cap_when_aliased(opt, ast_type(with_bad)) ==
      GUARD_REL_INDETERMINATE)
      ast_error_frame(&frame, with_bad,
        "ponyc can't tell whether an alias of a value of this type has the "
        "same capability");

    errorframe_report(&frame, opt->check.errors);
    set_uninferred_locals_error(left);
    return false;
  }

  expr_assign_literal_field_type(opt, ast);

  if(!infer_locals(opt, left, r_type, right))
  {
    set_uninferred_locals_error(left);
    return false;
  }

  // Inferring locals may have changed the left type.
  l_type = ast_type(left);
  ast_t* fl_type = assign_target_type(left);

  if(fl_type == NULL)
  {
    ast_error(opt->check.errors, ast,
      "left side must be something that can be assigned to");
    return false;
  }

  ast_t* wl_type = consume_binding_type(fl_type, opt);
  ast_t* unwrapped_left = unwrap_pattern(left);
  bool is_inferred_local = ((ast_id(unwrapped_left) == TK_VAR) ||
    (ast_id(unwrapped_left) == TK_LET)) &&
    ast_checkflag(unwrapped_left, AST_FLAG_INFERRED_TYPE);
  bool indet_err = false;
  ast_t* resolved_left_type = NULL;
  ast_t* recovered_left_type = (!is_inferred_local && (wl_type != NULL)) ?
    recovered_newref_type_resolved(wl_type, right, &indet_err,
      &resolved_left_type, opt) : NULL;

  if(indet_err)
  {
    ast_free_unattached(resolved_left_type);
    free_assign_types(fl_type, wl_type, recovered_left_type);
    return false;
  }

  bool retyped = false;
  errorframe_t info = NULL;
  errorframe_t frame = NULL;
  if(wl_type == NULL)
  {
    ast_error_frame(&frame, ast, "Invalid type for field of assignment: %s",
        ast_print_type(fl_type, opt->strtab));

    if(is_binding_type_maybe_unique_only(fl_type, opt))
      ast_error_frame(&frame, left,
        "the type, or an element of it, is iso^ or trn^ for some type "
        "arguments or receiver, and a local or field can't have such a type");

    note_star_typeparam(&frame, left, fl_type);
    viewpoint_binding_note(&frame, left, fl_type, opt);

    if(ast_checkflag(ast_type(right), AST_FLAG_INCOMPLETE))
      ast_error_frame(&frame, right,
        "this might be possible if all fields were already defined");

    final_tag_note(opt, &frame, right);

    errorframe_append(&frame, &info);
    errorframe_report(&frame, opt->check.errors);
    ast_free_unattached(resolved_left_type);
    free_assign_types(fl_type, wl_type, recovered_left_type);
    return false;
  }

  bool fits = false;

  if((recovered_left_type != NULL) &&
    newref_recovered_fits(right, recovered_left_type, wl_type,
      resolved_left_type, false, NULL, opt))
  {
    r_type = recovered_left_type;
    fits = true;
  } else {
    fits = is_subtype(r_type, wl_type, &info, opt);
  }

  ast_free_unattached(resolved_left_type);

  if(!fits && assume_complete_this(opt, right))
  {
    errorframe_discard(&info);
    r_type = ast_type(right);
    fits = is_subtype(r_type, wl_type, &info, opt);
  }

  if(fits && !is_inferred_local &&
    !control_check_newref_indeterminate(opt, right, wl_type))
  {
    errorframe_discard(&info);
    free_assign_types(fl_type, wl_type, recovered_left_type);
    return false;
  }

  if(!fits)
  {
    control_value_fit_t retype_res = control_retype_to_fit_ex(opt, right,
      wl_type, CONTROL_FIT_NORMAL, false, &info);

    if(retype_res == CONTROL_VALUE_FIT_OK)
    {
      retyped = true;
    } else if(retype_res == CONTROL_VALUE_FIT_ERROR) {
      errorframe_discard(&info);
      free_assign_types(fl_type, wl_type, recovered_left_type);
      return false;
    } else if(!value_fits_by_constraints(opt, right, r_type, wl_type, &info)) {
      ast_error_frame(&frame, ast, "right side must be a subtype of left side");

      if(ast_checkflag(ast_type(right), AST_FLAG_INCOMPLETE))
        ast_error_frame(&frame, right,
          "this might be possible if all fields were already defined");

      final_tag_note(opt, &frame, right);
      suggest_consume(opt, right, wl_type, &info);
      add_maybe_consumed_notes(opt, &frame, &info, right);

      viewpoint_adaptation_info(&frame, right, r_type, wl_type, opt);
      errorframe_append(&frame, &info);
      value_ref_change_note(opt, &frame, right, r_type, wl_type);
      errorframe_report(&frame, opt->check.errors);
      free_assign_types(fl_type, wl_type, recovered_left_type);
      return false;
    }
  }

  if(retyped)
    r_type = ast_type(right);

  if(!check_destructure(opt, ast, left, r_type) ||
    !check_elements_known(opt, left, right))
  {
    free_assign_types(fl_type, wl_type, recovered_left_type);
    return false;
  }

  bool ok_mutable = safe_to_mutate(left);
  if(!ok_mutable)
  {
    if(ast_id(unwrapped_left) == TK_FVARREF)
    {
      ast_t* fn = ast_nearest(unwrapped_left, TK_FUN);
      token_id cap_id = (fn != NULL) ? ast_id(ast_child(fn)) : TK_NONE;

      if(((cap_id == TK_BOX) || (cap_id == TK_VAL) || (cap_id == TK_TAG)) &&
        writable_through_ref_this(opt, unwrapped_left))
      {
        // Only suggest a ref function if this value could be written in one.
        // The value keeps the type it has here, so the advice can be wrong when
        // the right side reads through `this`.
        const char* advice = "";

        if(strcmp(ast_name(ast_childidx(fn, 1)), "_final") == 0)
          advice = ", and a _final method must be box";
        else if(value_type_safe(opt, right, r_type, fl_type,
          safe_to_write_through_ref_this, unwrapped_left) == GUARD_REL_YES)
          advice = ". If you are trying to change state in a function use fun "
            "ref";

        ast_error(opt->check.errors, ast,
          "cannot write to a field in a %s function%s", lexer_print(cap_id),
          advice);
        free_assign_types(fl_type, wl_type, recovered_left_type);
        return false;
      }
    }

    errorframe_t frame = NULL;
    ast_error_frame(&frame, ast, "left side is immutable");

    if(ast_id(unwrapped_left) == TK_FVARREF)
      captured_write_note(opt, &frame, unwrapped_left, fl_type, r_type);

    errorframe_report(&frame, opt->check.errors);
    free_assign_types(fl_type, wl_type, recovered_left_type);
    return false;
  }

  if(value_type_safe(opt, right, r_type, fl_type, safe_to_write_target,
    left) != GUARD_REL_YES)
  {
    ast_error(opt->check.errors, ast,
      "not safe to write right side to left side");
    ast_error_continue(opt->check.errors, right, "right side type: %s",
      ast_print_type(r_type, opt->strtab));
    token_id left_id = ast_id(unwrapped_left);
    if(((left_id == TK_FVARREF) || (left_id == TK_FLETREF) ||
        (left_id == TK_EMBEDREF)) &&
      (ast_child(unwrapped_left) != NULL) &&
      (ast_type(ast_child(unwrapped_left)) != NULL))
    {
      ast_error_continue(opt->check.errors, ast_child(unwrapped_left),
        "left side type: %s",
        ast_print_type(ast_type(ast_child(unwrapped_left)), opt->strtab));
    }

    if(!retyped && (iftype_of_value(right) != NULL) &&
      (safe_to_write_target(left, fl_type, r_type, opt) == GUARD_REL_YES))
      ast_error_continue(opt->check.errors, right,
        "every branch of an iftype must be safe to write. To write this value "
        "with the right side type, assign it to a local first");

    free_assign_types(fl_type, wl_type, recovered_left_type);
    return false;
  }

  // Widen tuple literals against declared target types after subtype and
  // write-safety checks pass, so union widening does not replace element
  // capabilities before safe_to_move runs.
  coerce_tuple_to_target(opt, right, fl_type);

  // An element that goes to a `_` can be without a type outside of an iftype.
  // Then no type describes the whole value, so the targets get the value of the
  // branch that is taken.
  if(has_discard(left))
    iftype_mark_taken_branch(right);

  free_assign_types(fl_type, wl_type, recovered_left_type);

  if(lvalue_contains_embed(left) &&
    !mark_embed_constructor_results(opt, left, right))
    return false;

  // With no old value, an assignment whose result isn't needed is all right,
  // but it has no type to give to another branch of a control expression.
  if(!is_result_needed(ast, opt) && !flow_has_previous_value(opt, ast))
  {
    ast_settype(ast, ast_from(ast, TK_DONTCARETYPE));
    return true;
  }

  ast_t* r_l_type = assign_result_type(left, opt);

  if(r_l_type == NULL)
  {
    ast_error(opt->check.errors, ast,
      "Invalid result type for assignment: %s",
      ast_print_type(l_type, opt->strtab));
    return false;
  }

  ast_settype(ast, r_l_type);
  return true;
}

static void add_as_type(pass_opt_t* opt, ast_t* type, ast_t* pattern,
  ast_t* body)
{
  pony_assert(type != NULL);

  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    {
      BUILD(tuple_pattern, pattern, NODE(TK_SEQ, NODE(TK_TUPLE)));
      ast_append(pattern, tuple_pattern);
      ast_t* pattern_child = ast_child(tuple_pattern);

      BUILD(tuple_body, body, NODE(TK_SEQ, NODE(TK_TUPLE)));
      ast_t* body_child = ast_child(tuple_body);

      for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
        add_as_type(opt, p, pattern_child, body_child);

      switch(ast_childcount(body_child))
      {
        case 0:
          // Every element is "don't care": omit this tuple from the body.
          // If no element remains at the top level, expr_as rejects the cast.
          ast_free(tuple_body);
          return;

        case 1:
        {
          // Only one child, not actually a tuple
          ast_t* t = ast_pop(body_child);
          ast_free(tuple_body);
          tuple_body = t;
          break;
        }

        default: {}
      }

      ast_append(body, tuple_body);
      break;
    }

    case TK_DONTCARETYPE:
    {
      BUILD(dontcare, pattern,
        NODE(TK_SEQ,
          NODE(TK_REFERENCE, ID("_"))));
      ast_append(pattern, dontcare);
      break;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if((unfolded != NULL) && ((ast_id(unfolded) == TK_TUPLETYPE) ||
        (ast_id(unfolded) == TK_TYPEALIASREF)))
      {
        add_as_type(opt, unfolded, pattern, body);
        ast_free_unattached(unfolded);
        break;
      }

      if(unfolded != NULL)
        ast_free_unattached(unfolded);
    }
    /* fall through */

    default:
    {
      const char* name = module_hygienic_id(&opt->check, opt);

      BUILD(pattern_elem, pattern,
        NODE(TK_SEQ,
          NODE(TK_LET, ID(name) TREE(ast_dup(type)))));

      BUILD(consume_node, body,
        NODE(TK_CONSUME, NONE NODE(TK_REFERENCE, ID(name))));
      ast_add_internal_annotation(consume_node, SYNTHETIC_AS_MOVE_ANNOTATION,
        opt->strtab);

      BUILD(body_elem, body,
        NODE(TK_SEQ, TREE(consume_node)));

      ast_append(pattern, pattern_elem);
      ast_append(body, body_elem);
      break;
    }
  }
}

bool expr_as(pass_opt_t* opt, ast_t** astp)
{
  pony_assert(astp != NULL);
  ast_t* ast = *astp;
  pony_assert(ast != NULL);

  pony_assert(ast_id(ast) == TK_AS);
  AST_GET_CHILDREN(ast, expr, type);

  if(jumps_away_no_value(opt, expr, "a cast operand"))
    return false;

  if(is_typecheck_error(ast_type(expr)) ||
    !coerce_literals_no_target(&expr, opt))
    return false;

  ast_t* expr_type = ast_type(expr);

  if(ast_id(expr_type) == TK_LITERAL || ast_id(expr_type) == TK_OPERATORLITERAL)
  {
    literal_report_no_type(expr, "Cannot cast uninferred literal", opt);
    return false;
  }

  if(is_subtype(expr_type, type, NULL, opt))
  {
    if(is_subtype(type, expr_type, NULL, opt))
    {
      ast_error(opt->check.errors, ast, "Cannot cast to same type");
      ast_error_continue(opt->check.errors, expr,
        "Expression is already of type %s", ast_print_type(type, opt->strtab));
    }
    else
    {
      ast_error(opt->check.errors, ast, "Cannot cast to subtype");
      ast_error_continue(opt->check.errors, expr,
        "%s is a subtype of this Expression. 'as' is not needed here.", ast_print_type(type, opt->strtab));
    }
    return false;
  }

  ast_t* pattern_root = ast_from(type, TK_LEX_ERROR);
  ast_t* body_root = ast_from(type, TK_LEX_ERROR);
  add_as_type(opt, type, pattern_root, body_root);

  ast_t* body = ast_pop(body_root);
  ast_free(body_root);

  if(body == NULL)
  {
    // No body implies all types are "don't care"
    ast_error(opt->check.errors, ast, "Cannot treat value as \"don't care\"");
    ast_free(pattern_root);
    return false;
  }

  // Don't need top sequence in pattern
  pony_assert(ast_id(ast_child(pattern_root)) == TK_SEQ);
  ast_t* pattern = ast_pop(ast_child(pattern_root));
  ast_free(pattern_root);

  // Detach expr from ast so REPLACE reuses it directly rather than
  // duplicating it. Duplicating would leave AST data pointers in expr
  // (e.g. typeparamref data pointing into an iftype's typeparam_store)
  // pointing at the original subtree, which ast_replace then frees.
  ast_pop(ast);

  BUILD(as_err, ast, NODE(TK_ERROR, NONE));
  ast_add_internal_annotation(as_err, SYNTHETIC_AS_ERROR_ANNOTATION,
    opt->strtab);

  REPLACE(astp,
    NODE(TK_MATCH, AST_SCOPE
      NODE(TK_SEQ, TREE(expr))
      NODE(TK_CASES, AST_SCOPE
        NODE(TK_CASE, AST_SCOPE
          TREE(pattern)
          NONE
          TREE(body)))
      NODE(TK_SEQ, AST_SCOPE TREE(as_err))));
  ast_add_internal_annotation(*astp, SYNTHETIC_AS_MATCH_ANNOTATION,
    opt->strtab);

  if(!ast_passes_subtree(astp, opt, PASS_EXPR))
    return false;

  return true;
}

bool expr_consume(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CONSUME);
  AST_GET_CHILDREN(ast, cap, term);

  if( (ast_id(term) != TK_NONE)
    && (ast_id(term) != TK_FVARREF)
    && (ast_id(term) != TK_LETREF)
    && (ast_id(term) != TK_VARREF)
    && (ast_id(term) != TK_THIS)
    && (ast_id(term) != TK_DOT)
    && (ast_id(term) != TK_PARAMREF))
  {
    ast_error(opt->check.errors, ast, "can't consume let or embed fields");
    return false;
  }

  ast_t* type = ast_type(term);

  if(is_typecheck_error(type))
    return false;

  if(ast_has_annotation(ast, SYNTHETIC_AS_MOVE_ANNOTATION, opt->strtab))
  {
    pony_assert((ast_id(cap) == TK_NONE) && (ast_id(term) == TK_LETREF));
    ast_settype(ast, ast_dup(type));
    return true;
  }

  token_id tcap = ast_id(cap);
  ast_t* extracted = NULL;
  ast_t* c_type = NULL;

  refused_cap_t refused = REFUSED_CAP_NONE;

  if(ast_id(term) == TK_FVARREF)
  {
    AST_GET_CHILDREN(term, origin, field);
    extracted = viewpoint_extract(ast_type(origin), ast_type(field), opt);

    if(extracted != NULL)
    {
      if(tcap == TK_NONE)
        c_type = extracted;
      else
        c_type = consume_type_checked(extracted, tcap, true, ast, opt,
          &refused);
    }
  }
  else
  {
    c_type = consume_type_checked(type, tcap, false, ast, opt, &refused);
  }

  if(c_type == NULL)
  {
    ast_t* err_type = (extracted != NULL) ? extracted : type;
    errorframe_t frame = NULL;
    if(refused.name != NULL)
    {
      typeparam_error_refused_cap(opt, &frame, ast, term,
        "consume to capability", "on", &refused, err_type);
    } else {
      ast_error_frame(&frame, ast, "can't consume to this capability");
      ast_error_frame(&frame, term, "expression type is %s",
        ast_print_type(err_type, opt->strtab));
      note_star_typeparam(&frame, term, err_type);

      // Without a capability, the consume fails only for a type that can be
      // iso^ or trn^, which no binding can have.
      if(tcap == TK_NONE)
        viewpoint_binding_note(&frame, term, err_type, opt);
    }

    errorframe_report(&frame, opt->check.errors);

    if(extracted != NULL)
      ast_free_unattached(extracted);

    return false;
  }

  if((extracted != NULL) && (c_type != extracted))
    ast_free_unattached(extracted);

  ast_settype(ast, c_type);
  return true;
}
