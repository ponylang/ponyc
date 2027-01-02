#include "call.h"
#include "control.h"
#include "ffi.h"
#include "infer.h"
#include "lambda.h"
#include "literal.h"
#include "operator.h"
#include "reference.h"
#include "../ast/astbuild.h"
#include "../ast/frame.h"
#include "../ast/id.h"
#include "../ast/token.h"
#include "../pass/pass.h"
#include "../pass/expr.h"
#include "../pass/refer.h"
#include "../pass/sugar.h"
#include "../pkg/ifdef.h"
#include "../pkg/package.h"
#include "../type/assemble.h"
#include "../type/intersect.h"
#include "../type/isect.h"
#include "../type/lookup.h"
#include "../type/reify.h"
#include "../type/sanitise.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/alias.h"
#include "../type/cap.h"
#include "../type/type_assume.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// True if `ast` is the None that sugar_fun_body appends to the body of a
// function that returns None. The refer pass turns it from a TK_REFERENCE into
// a TK_TYPEREF.
static bool is_appended_none(ast_t* ast)
{
  return (ast_id(ast) == TK_TYPEREF) &&
    ast_checkflag(ast, AST_FLAG_APPENDED_NONE);
}

bool check_code_after_jump(pass_opt_t* opt, ast_t* ast)
{
  ast_t* next = ast_sibling(ast);

  // gen_seq stops emitting code after a GEN_NOVALUE child, so the None that
  // sugar_fun_body appends does no harm.
  if((ast_id(ast_parent(ast)) != TK_SEQ) || (next == NULL) ||
    is_appended_none(next))
    return true;

  ast_error(opt->check.errors, next, "unreachable code");
  return false;
}

static bool jumps(ast_t* ast)
{
  return ast_checkflag(ast, AST_FLAG_JUMPS_AWAY);
}

static bool may_break(ast_t* loop_part)
{
  return ast_checkflag(loop_part, AST_FLAG_MAY_BREAK);
}

static bool may_break_value(ast_t* loop_part)
{
  return ast_checkflag(loop_part, AST_FLAG_MAY_BREAK_VALUE);
}

static bool may_continue(ast_t* loop_part)
{
  return ast_checkflag(loop_part, AST_FLAG_MAY_CONTINUE);
}

bool repeat_has_else(ast_t* ast)
{
  // The refer pass set the condition's flags as if the condition runs, so read
  // them only when it does.
  AST_GET_CHILDREN(ast, body, cond);
  return may_continue(body) || may_break(body) ||
    (repeat_cond_reached(ast) && (may_continue(cond) || may_break(cond)));
}

bool is_error_point(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_ERROR:
    case TK_AS:
      return true;

    case TK_CALL:
      return ast_id(ast_childidx(ast, 3)) == TK_QUESTION;

    default: {}
  }

  return false;
}

// Whether a statically reachable expression in `ast` raises an error that
// leaves `ast`. The verify pass records that in AST_FLAG_CAN_ERROR, but this is
// needed before it runs.
static bool raises_error(ast_t* ast)
{
  if(is_error_point(ast))
    return true;

  switch(ast_id(ast))
  {
    case TK_TRY:
    case TK_TRY_NO_CHECK:
    {
      AST_GET_CHILDREN(ast, body, else_clause, then_clause);
      return raises_error(then_clause) ||
        (raises_error(else_clause) && raises_error(body));
    }

    case TK_REPEAT:
    {
      AST_GET_CHILDREN(ast, body, cond, else_clause);
      return raises_error(body) ||
        (repeat_cond_reached(ast) && raises_error(cond)) ||
        (repeat_has_else(ast) && raises_error(else_clause));
    }

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(raises_error(child))
      return true;
  }

  return false;
}

size_t control_enclosing_iftypes(ast_t* ast, ast_t* method_body,
  ast_t*** nodes)
{
  size_t count = 0;

  for(ast_t* p = typeparam_then_iftype(ast, method_body); p != NULL;
    p = typeparam_then_iftype(p, method_body))
    count++;

  *nodes = NULL;

  if(count == 0)
    return 0;

  *nodes = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
  size_t i = 0;

  for(ast_t* p = typeparam_then_iftype(ast, method_body); p != NULL;
    p = typeparam_then_iftype(p, method_body))
    (*nodes)[i++] = p;

  return count;
}

void control_free_iftypes(ast_t** nodes, size_t count)
{
  if(nodes != NULL)
    ponyint_pool_free_size(count * sizeof(ast_t*), nodes);
}

void control_flag_jumps_away(ast_t* ast)
{
  bool all_jump = false;

  switch(ast_id(ast))
  {
    case TK_SEQ:
      all_jump = jumps(ast_childlast(ast));
      break;

    case TK_IF:
    case TK_IFDEF:
    {
      AST_GET_CHILDREN(ast, cond, left, right);
      all_jump = jumps(left) && jumps(right);
      break;
    }

    case TK_IFTYPE_SET:
    {
      AST_GET_CHILDREN(ast, left_clause, right);
      all_jump = jumps(ast_childidx(left_clause, 2)) && jumps(right);
      break;
    }

    case TK_CASES:
    {
      all_jump = true;

      for(ast_t* c = ast_child(ast); all_jump && (c != NULL);
        c = ast_sibling(c))
        all_jump = jumps(ast_childidx(c, 2));

      break;
    }

    case TK_TRY:
    case TK_TRY_NO_CHECK:
    {
      AST_GET_CHILDREN(ast, body, else_clause);
      all_jump = jumps(body) && (jumps(else_clause) || !try_has_else(ast));
      break;
    }

    case TK_DISPOSING_BLOCK:
      all_jump = jumps(ast_child(ast));
      break;

    case TK_WHILE:
    {
      AST_GET_CHILDREN(ast, cond, body, else_clause);
      all_jump = jumps(body) && jumps(else_clause) &&
        !may_break_value(body) && !may_break_value(cond);
      break;
    }

    case TK_REPEAT:
    {
      // A break with a value in a condition that runs keeps the loop from
      // jumping away.
      AST_GET_CHILDREN(ast, body, cond, else_clause);
      all_jump = jumps(body) &&
        (!repeat_has_else(ast) || jumps(else_clause)) &&
        !may_break_value(body) &&
        !(repeat_cond_reached(ast) && may_break_value(cond));
      break;
    }

    default: {}
  }

  if(all_jump)
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);
}

bool may_have_no_value(ast_t* type)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_DONTCARETYPE)
    return true;

  if(ast_id(type) != TK_UNIONTYPE)
    return false;

  for(ast_t* member = ast_child(type); member != NULL;
    member = ast_sibling(member))
  {
    if(ast_id(member) == TK_DONTCARETYPE)
      return true;
  }

  return false;
}

static bool has_then_clause(pass_opt_t* opt, ast_t* try_expr)
{
  return !ast_has_annotation(ast_childidx(try_expr, 2), ADDED_NONE_ANNOTATION,
    opt->strtab);
}

bool code_runs_after(pass_opt_t* opt, ast_t* value)
{
  ast_t* parent = ast_parent(value);

  switch(ast_id(parent))
  {
    case TK_TRY:
    case TK_TRY_NO_CHECK:
      return (ast_index(value) != 2) && has_then_clause(opt, parent);

    case TK_DISPOSING_BLOCK:
    case TK_REPEAT:
      return ast_index(value) == 0;

    case TK_WHILE:
      return ast_index(value) == 1;

    case TK_BREAK:
    case TK_RETURN:
      for(ast_t* block = ast_jump_next_cleanup(parent, parent); block != NULL;
        block = ast_jump_next_cleanup(parent, block))
      {
        if((ast_id(block) == TK_DISPOSING_BLOCK) ||
          has_then_clause(opt, block))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static ast_t* branch_value(ast_t* branch)
{
  while((branch != NULL) && (ast_id(branch) == TK_SEQ))
    branch = ast_childlast(branch);

  return branch;
}

ast_t* control_of_value(ast_t* value, pass_opt_t* opt)
{
  value = branch_value(value);

  if(value == NULL)
    return NULL;

  switch(ast_id(value))
  {
    case TK_IFTYPE_SET:
    case TK_IF:
    case TK_IFDEF:
    case TK_TRY:
    case TK_TRY_NO_CHECK:
    case TK_DISPOSING_BLOCK:
    case TK_WHILE:
    case TK_REPEAT:
      return value;

    case TK_MATCH:
      return ast_has_annotation(value, SYNTHETIC_AS_MATCH_ANNOTATION,
        opt->strtab) ? NULL : value;

    default:
      return NULL;
  }
}

static bool for_each_loop_break(pass_opt_t* opt, ast_t* loop, ast_t* node,
  control_branch_fn_t on_branch, void* ctx)
{
  if((node == NULL) || (ast_id(node) == TK_NONE))
    return true;

  switch(ast_id(node))
  {
    case TK_BREAK:
    {
      ast_t* brk_val = ast_child(node);

      if((ast_id(brk_val) != TK_NONE) && (break_value_loop(node) == loop))
        return for_each_loop_break(opt, loop, brk_val, on_branch, ctx) &&
          on_branch(opt, brk_val, NULL, ctx);

      return true;
    }

    case TK_WHILE:
      // Breaks inside an inner loop's cond or body target the inner loop;
      // only its else clause can break out of `loop`.
      return for_each_loop_break(opt, loop, ast_childidx(node, 2), on_branch,
        ctx);

    case TK_REPEAT:
      return !repeat_has_else(node) ||
        for_each_loop_break(opt, loop, ast_childidx(node, 2), on_branch, ctx);

    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      return true;

    default:
      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
      {
        if(!for_each_loop_break(opt, loop, child, on_branch, ctx))
          return false;
      }

      return true;
  }
}

bool for_each_control_branch(pass_opt_t* opt, ast_t* control,
  control_branch_fn_t on_branch, void* ctx)
{
  switch(ast_id(control))
  {
    case TK_IFTYPE_SET:
    {
      AST_GET_CHILDREN(control, left_control, right);
      ast_t* left = ast_childidx(left_control, 2);
      ast_t* store = typeparam_narrowing_store(left_control);

      if((store != NULL) && (ast_id(store) == TK_NONE))
        store = NULL;

      return on_branch(opt, left, store, ctx) &&
        on_branch(opt, right, NULL, ctx);
    }

    case TK_IF:
    case TK_IFDEF:
      return on_branch(opt, ast_childidx(control, 1), NULL, ctx) &&
        on_branch(opt, ast_childidx(control, 2), NULL, ctx);

    case TK_TRY:
    case TK_TRY_NO_CHECK:
    {
      AST_GET_CHILDREN(control, body, else_clause);

      if(!on_branch(opt, body, NULL, ctx))
        return false;

      if(try_has_else(control) &&
        !on_branch(opt, else_clause, NULL, ctx))
        return false;

      return true;
    }

    case TK_DISPOSING_BLOCK:
      return on_branch(opt, ast_child(control), NULL, ctx);

    case TK_MATCH:
    {
      AST_GET_CHILDREN(control, expr, cases, else_clause);
      (void)expr;

      if(ast_id(cases) == TK_CASES)
      {
        for(ast_t* c = ast_child(cases); c != NULL; c = ast_sibling(c))
        {
          if(!on_branch(opt, ast_childidx(c, 2), NULL, ctx))
            return false;
        }
      }

      // Check TK_NONE directly instead of match_has_else_path: expr_match
      // finalizes else_clause before control_value_type_ok runs, while
      // PASS_EXPR is not yet recorded on `control`.
      if((ast_id(else_clause) != TK_NONE) &&
        !on_branch(opt, else_clause, NULL, ctx))
        return false;

      return true;
    }

    case TK_WHILE:
    {
      AST_GET_CHILDREN(control, cond, body, else_clause);

      if(!for_each_loop_break(opt, control, cond, on_branch, ctx) ||
        !for_each_loop_break(opt, control, body, on_branch, ctx))
        return false;

      return on_branch(opt, body, NULL, ctx) &&
        on_branch(opt, else_clause, NULL, ctx);
    }

    case TK_REPEAT:
    {
      AST_GET_CHILDREN(control, body, cond, else_clause);

      if(!for_each_loop_break(opt, control, body, on_branch, ctx))
        return false;

      if(repeat_cond_reached(control) &&
        !for_each_loop_break(opt, control, cond, on_branch, ctx))
        return false;

      if(!on_branch(opt, body, NULL, ctx))
        return false;

      if(repeat_has_else(control) &&
        !on_branch(opt, else_clause, NULL, ctx))
        return false;

      return true;
    }

    default:
      return true;
  }
}

static bool alias_value(pass_opt_t* opt, ast_t* value);

static bool alias_branch_cb(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* ctx)
{
  (void)narrowing_store;
  (void)ctx;

  if(ast_checkflag(branch, AST_FLAG_JUMPS_AWAY))
    return true;

  return alias_value(opt, branch);
}

// Aliases the type of `value` with alias_keep_ephemeral. False if that fails.
// A control-flow expression whose own type doesn't fit is accepted if each of
// its branches does (control_retype_to_fit), so the types of its branches and
// loop break values are aliased too.
static bool alias_value(pass_opt_t* opt, ast_t* value)
{
  if((value == NULL) || (ast_id(value) == TK_NONE))
    return true;

  ast_t* type = ast_type(value);

  // A value with a literal in it gets its type when the literal does, and
  // coerce_control_block aliases that type.
  if((type != NULL) && !is_typecheck_error(type) && !is_type_literal(type))
  {
    ast_t* aliased = alias_keep_ephemeral(type, opt);

    if(aliased == NULL)
      return false;

    if(aliased != type)
      ast_settype(value, aliased);
  }

  if(ast_id(value) == TK_SEQ)
    return alias_value(opt, ast_childlast(value));

  if(control_of_value(value, opt) == value)
    return for_each_control_branch(opt, value, alias_branch_cb, NULL);

  return true;
}

bool alias_if_code_follows(pass_opt_t* opt, ast_t* value)
{
  return !code_runs_after(opt, value) || alias_value(opt, value);
}

bool expr_seq(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_SEQ);
  ast_t* parent = ast_parent(ast);

  // This sequence will be handled when the array literal is handled.
  if(ast_id(parent) == TK_ARRAY)
    return true;

  bool ok = true;

  // Any expression other than the last that is still literal is an error
  for(ast_t* p = ast_child(ast); ast_sibling(p) != NULL; p = ast_sibling(p))
  {
    ast_t* p_type = ast_type(p);

    if(is_typecheck_error(p_type))
    {
      // An expression that jumps away with no value legitimately has a NULL
      // type — that's not a typecheck error. Skip it without flagging,
      // otherwise we set ok=false and return false without registering an
      // error, tripping the "errors must be > 0" assertion in expr_node.
      if(ast_checkflag(p, AST_FLAG_JUMPS_AWAY))
        continue;
      ok = false;
    } else if(!coerce_literals_no_target(&p, opt)) {
      ok = false;
    } else if(is_type_literal(ast_type(p))) {
      literal_report_no_type(p, "Cannot infer type of unused literal", opt);
      ok = false;
    }
  }

  if(!ok)
    return false;

  // The sugar pass puts each with block and each for loop in a sequence of
  // its own, so the code after one is the next sibling of that sequence.
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY) &&
    !check_code_after_jump(opt, ast))
    return false;

  // We might already have a type due to a return expression.
  ast_t* type = ast_type(ast);
  ast_t* last = ast_childlast(ast);

  if((type != NULL) && !coerce_literals(&last, type, opt))
    return false;

  // A control expression has no value if one of its branches has none. It can't
  // supply a type to a literal in a branch of an outer one then, but its own
  // literals can use the types of its other branches. An elseif isn't in a
  // sequence, so it's a branch of the whole `if` here.
  if(is_type_literal(ast_type(last)) &&
    may_have_no_value(ast_type(ast_type(last))) &&
    !coerce_literals_no_target(&last, opt))
    return false;

  if((type == NULL) && may_have_no_value(ast_type(last)))
  {
    ast_settype(ast, ast_from(ast, TK_DONTCARETYPE));
    return true;
  }

  // Type is unioned with the type of the last child.
  type = control_type_add_branch(opt, type, last);
  ast_settype(ast, type);

  // The cases are checked against the type of the operand before expr_match
  // runs, so its literals need their types here.
  if((ast_id(parent) == TK_MATCH) && (ast == ast_child(parent)) &&
    !coerce_literals_no_target(&ast, opt))
  {
    // So expr_match reports no second error for them.
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return false;
  }

  return true;
}

// Determine which branch of the given ifdef to use and convert the ifdef into
// an if.
static bool resolve_ifdef(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast != NULL);

  // We turn the ifdef node into an if so that codegen doesn't need to know
  // about ifdefs at all.
  // We need to determine which branch to take. Note that since normalisation
  // adds the conditions of outer ifdefs (if any) it may be that BOTH our then
  // and else conditions fail. In this case we can pick either one, since an
  // outer ifdef will throw away the whole branch this ifdef is in anyway.
  AST_GET_CHILDREN(ast, cond, then_clause, else_clause, else_cond);
  bool then_value = ifdef_cond_eval(cond, opt);

  // A later check of the branches can depend on the data models that reach
  // them.
  data_models_mark(then_clause, ifdef_data_models(cond), opt);
  data_models_mark(else_clause, ifdef_data_models(else_cond), opt);

  ast_setid(ast, TK_IF);
  REPLACE(&cond, NODE(TK_SEQ, NODE(then_value ? TK_TRUE : TK_FALSE)));
  // Don't need to set condition type since we've finished type checking it.

  // Don't need else condition any more.
  ast_remove(else_cond);
  return true;
}

// The bare method of the bare type `type`, with the type arguments of `type`
// applied. NULL if `type` isn't a nominal type or an alias of one. The caller
// frees the result with ast_free_unattached.
static ast_t* bare_method(pass_opt_t* opt, ast_t* from, ast_t* type)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return NULL;

    ast_t* method = bare_method(opt, from, unfolded);
    ast_free_unattached(unfolded);
    return method;
  }

  if(ast_id(type) != TK_NOMINAL)
    return NULL;

  ast_t* def = (ast_t*)ast_data(type);
  pony_assert(def != NULL);

  for(ast_t* m = ast_child(ast_childidx(def, 4)); m != NULL;
    m = ast_sibling(m))
  {
    if((ast_id(m) == TK_FUN) && (ast_id(ast_child(m)) == TK_AT))
    {
      deferred_reification_t* found = lookup(opt, from, type,
        ast_name(ast_childidx(m, 1)));
      pony_assert(found != NULL);
      ast_t* method = deferred_reify_method_def(found, found->ast, opt);
      deferred_reify_free(found);
      return method;
    }
  }

  return NULL;
}

// Whether two types in the signatures of bare methods are statically
// equivalent.
static guard_rel_t same_bare_part(pass_opt_t* opt, ast_t* a, ast_t* b)
{
  bool stopped = false;

  if(is_eqtype_exact_noting_guard(a, b, &stopped, opt))
    return GUARD_REL_YES;

  return stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

// Whether two bare methods have the same signature: the same name, and
// statically equivalent parameter types and result types. A bare lambda is
// called through a C function pointer, so its type stands for exactly one
// signature. Statically equivalent types have one representation. That isn't
// guaranteed for two types that only fit each other, such as `C box` and
// `(C val | C box)`.
static guard_rel_t same_bare_signature(pass_opt_t* opt, ast_t* a, ast_t* b)
{
  AST_GET_CHILDREN(a, a_cap, a_id, a_typeparams, a_params, a_result);
  AST_GET_CHILDREN(b, b_cap, b_id, b_typeparams, b_params, b_result);

  if((ast_name(a_id) != ast_name(b_id)) ||
    (ast_childcount(a_params) != ast_childcount(b_params)))
    return GUARD_REL_NO;

  guard_rel_t same = same_bare_part(opt, a_result, b_result);

  for(ast_t* ap = ast_child(a_params), *bp = ast_child(b_params);
    (same != GUARD_REL_NO) && (ap != NULL);
    ap = ast_sibling(ap), bp = ast_sibling(bp))
  {
    same = guard_rel_and(same,
      same_bare_part(opt, ast_childidx(ap, 1), ast_childidx(bp, 1)));
  }

  return same;
}

// Whether two bare methods with the same signature (see same_bare_signature)
// have the same types in it, and not only equivalent ones.
static bool same_signature_types(pass_opt_t* opt, ast_t* a, ast_t* b)
{
  AST_GET_CHILDREN(a, a_cap, a_id, a_typeparams, a_params, a_result);
  AST_GET_CHILDREN(b, b_cap, b_id, b_typeparams, b_params, b_result);

  if(!guard_types_merge(a_result, b_result, opt))
    return false;

  for(ast_t* ap = ast_child(a_params), *bp = ast_child(b_params);
    ap != NULL; ap = ast_sibling(ap), bp = ast_sibling(bp))
  {
    if(!guard_types_merge(ast_childidx(ap, 1), ast_childidx(bp, 1), opt))
      return false;
  }

  return true;
}

// Whether `type` is a union in which each member is a bare type.
static bool is_bare_union(pass_opt_t* opt, ast_t* type)
{
  union_member_t kind;
  bool other;

  return (ast_id(type) == TK_UNIONTYPE) &&
    (typeexpr_forbidden_member(type, opt, &kind, &other) != NULL) &&
    (kind == UNION_MEMBER_BARE) && !other;
}

// Whether the members of `branches`, the types of the branches of `control`,
// are bare types with one signature. Sets `*methods` to a node that has the
// bare method of each member. The caller frees it. It's NULL if the answer is
// no.
static guard_rel_t have_same_signature(pass_opt_t* opt, ast_t* control,
  ast_t* branches, ast_t** methods)
{
  ast_t* found = ast_from(control, TK_MEMBERS);
  guard_rel_t same = GUARD_REL_YES;

  for(ast_t* m = ast_child(branches); (same != GUARD_REL_NO) && (m != NULL);
    m = ast_sibling(m))
  {
    ast_t* method = bare_method(opt, control, m);

    if(method == NULL)
    {
      same = GUARD_REL_NO;
      break;
    }

    // A definite no for any two of them is a no, in every order.
    for(ast_t* f = ast_child(found); (same != GUARD_REL_NO) && (f != NULL);
      f = ast_sibling(f))
      same = guard_rel_and(same, same_bare_signature(opt, f, method));

    ast_append(found, method);
  }

  if(same == GUARD_REL_NO)
  {
    ast_free(found);
    found = NULL;
  }

  *methods = found;
  return same;
}

// Replaces the type of `control` with the bare lambda type that has the
// signature of `method`, the bare method of a branch's type. The signature can
// name type parameters of the type and the method that enclose `control`. The
// passes resolve those names from the new type's place in the tree, so it is
// set as the type of `control` before the passes run on it. Returns false,
// with an error reported, if the new type fails a pass.
static bool set_bare_lambda_type(pass_opt_t* opt, ast_t* control,
  ast_t* method)
{
  AST_GET_CHILDREN(method, m_cap, m_id, m_typeparams, m_params, m_result);

  ast_t* params = ast_from(control, TK_NONE);

  for(ast_t* p = ast_child(m_params); p != NULL; p = ast_sibling(p))
  {
    ast_setid(params, TK_PARAMS);
    ast_append(params, sanitise_type(ast_childidx(p, 1), opt));
  }

  BUILD(lambda_type, control,
    NODE(TK_BARELAMBDATYPE,
      NONE // receiver cap
      ID(ast_name(m_id))
      NONE // type parameters
      TREE(params)
      TREE(sanitise_type(m_result, opt))
      NONE // partial
      NODE(TK_VAL) // object cap
      NONE)); // object cap mod

  ast_settype(control, lambda_type);
  return ast_passes_subtree(&lambda_type, opt, PASS_EXPR);
}

// Whether `type` is a bare lambda type, and not the type of one bare lambda.
static bool is_bare_lambda_type(pass_opt_t* opt, ast_t* type)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);
    bool result = (unfolded != NULL) && is_bare_lambda_type(opt, unfolded);
    ast_free_unattached(unfolded);
    return result;
  }

  return (ast_id(type) == TK_NOMINAL) &&
    (ast_id((ast_t*)ast_data(type)) == TK_INTERFACE) && is_bare(type, opt);
}

// Finds the bare lambda type with the signature of `method` in the type that
// the context of `control` expects. Sets `*type` to a copy of it, which the
// caller frees. `*type` is NULL if there is none, if there are several that
// aren't the same type, or if the value is an argument of a call. Returns false
// if ponyc can't decide which of these it is. That's only for an element of a
// tuple with several types to choose from. A single type is compared with the
// value anyway.
static bool expected_bare_type(pass_opt_t* opt, ast_t* control, ast_t* method,
  ast_t** type)
{
  *type = NULL;

  ast_t* owner = NULL;
  antecedent_call_target_t call_target = ANTECEDENT_TARGET_NONE;
  ast_t* expected = find_antecedent_type_with_ffi(opt, control, &owner,
    &call_target);

  if((expected == NULL) || is_typecheck_error(expected) ||
    (call_target != ANTECEDENT_TARGET_NONE))
  {
    ast_free_unattached(owner);
    return true;
  }

  bool one_of = is_one_of_types(expected);
  ast_t* types = ast_dup(expected);
  control_narrow_by_enclosing_iftypes(types, control, NULL);
  ast_t* found = NULL;
  bool several = false;
  bool undecided = false;

  for(ast_t* t = one_of ? ast_child(types) : types; t != NULL;
    t = one_of ? ast_sibling(t) : NULL)
  {
    if(!is_bare_lambda_type(opt, t))
      continue;

    ast_t* t_method = bare_method(opt, control, t);

    switch(same_bare_signature(opt, method, t_method))
    {
      case GUARD_REL_NO:
        break;

      case GUARD_REL_INDETERMINATE:
        undecided = true;
        break;

      case GUARD_REL_YES:
        if(found == NULL)
        {
          found = t;
          break;
        }

        switch(guard_equivalent_types_agree_3val(found, t, opt))
        {
          case GUARD_REL_YES:
            break;

          case GUARD_REL_NO:
            several = true;
            break;

          case GUARD_REL_INDETERMINATE:
            undecided = true;
            break;
        }
        break;
    }

    ast_free_unattached(t_method);
  }

  if((found != NULL) && !several && !undecided)
  {
    *type = ast_dup(found);
    ast_set_scope(*type, NULL);
  }

  ast_free(types);
  ast_free_unattached(owner);
  return several || !undecided || !one_of;
}

bool control_combine_bare_branches(pass_opt_t* opt, ast_t* control)
{
  ast_t* type = ast_type(control);

  if((type == NULL) || !is_bare_union(opt, type) ||
    !is_result_needed(control, opt))
    return true;

  ast_t* methods;
  guard_rel_t same = have_same_signature(opt, control, type, &methods);

  if(same == GUARD_REL_NO)
    return true;

  ast_t* first = ast_child(methods);
  bool ok = true;

  if(is_name_private(ast_name(ast_childidx(first, 1))))
  {
    ast_error(opt->check.errors, control,
      "the branches of this expression are bare lambdas with a private "
      "method, and no bare lambda type has a private method, so the branches "
      "can't combine into one type");
    ok = false;
  } else if(same == GUARD_REL_YES) {
    bool same_types = true;

    for(ast_t* m = ast_sibling(first); same_types && (m != NULL);
      m = ast_sibling(m))
      same_types = same_signature_types(opt, first, m);

    ast_t* expected = NULL;

    // If ponyc can't decide which type the context expects,
    // control_value_type_ok reports that.
    if(same_types || expected_bare_type(opt, control, first, &expected))
    {
      if(expected != NULL)
        ast_settype(control, expected);
      else
        ok = set_bare_lambda_type(opt, control, first);
    }
  }

  ast_free(methods);
  return ok;
}

static ast_t* control_declared_target(pass_opt_t* opt, ast_t* control,
  bool partial, bool through_control, ast_t** call,
  antecedent_call_target_t* call_target, ast_t** members,
  ast_t** out_narrow_from);

// Whether the value of `control` goes directly to a declared type, so that each
// branch of an iftype can fit that type (see control_declared_target).
static bool goes_to_declared_type(pass_opt_t* opt, ast_t* control)
{
  ast_t* members;
  ast_t* target = control_declared_target(opt, control, false, false, NULL,
    NULL, &members, NULL);
  bool found = (target != NULL) || (members != NULL);
  ast_free_unattached(target);
  ast_free_unattached(members);
  return found;
}

// Reports that the branches of `control` don't combine. `type` is the union of
// their types, and each is a bare type.
static void report_bare_branches(pass_opt_t* opt, ast_t* control, ast_t* type)
{
  ast_t* methods;
  guard_rel_t same = have_same_signature(opt, control, type, &methods);
  ast_free_unattached(methods);

  if(same == GUARD_REL_INDETERMINATE)
  {
    ast_error(opt->check.errors, control,
      "can't determine whether the branches of this expression have the same "
      "bare lambda type: a check of the types %s stopped before it decided",
      ast_print_type(type, opt->strtab));
  } else if(same == GUARD_REL_YES) {
    ast_error(opt->check.errors, control,
      "can't determine which bare lambda type this expression has: a check of "
      "the types that its value can go to stopped before it decided");
    ast_error_continue(opt->check.errors, control,
      "write the same types in the bare lambdas of its branches");
    return;
  } else {
    ast_error(opt->check.errors, control,
      "the branches of this expression have different bare lambda types, %s, "
      "so they can't combine into one type", ast_print_type(type, opt->strtab));
  }

  bool is_iftype = (ast_id(control) == TK_IFTYPE_SET);

  if(is_iftype && (same == GUARD_REL_NO))
  {
    ast_error_continue(opt->check.errors, control,
      "a signature that names the type parameter of the iftype's condition "
      "is a different signature in the then branch, where the parameter has "
      "the condition's constraint");
  }

  ast_t* owner = NULL;
  ast_t* expected = find_antecedent_type_with_ffi(opt, control, &owner, NULL);

  // `_` takes any value, so it expects no type.
  if((expected != NULL) && !is_typecheck_error(expected) &&
    (ast_id(expected) != TK_DONTCARETYPE))
  {
    const char* name = ast_print_type(expected, opt->strtab);

    if(is_iftype && !goes_to_declared_type(opt, control))
    {
      ast_error_continue(opt->check.errors, control,
        "the branches of an iftype only get the expected type %s if the value "
        "of the iftype goes directly to it, and not through a tuple, a recover "
        "or another kind of control expression. If each branch fits the type "
        "that you want, assign the iftype to a let with that type, and use "
        "that", name);
    } else if(is_one_of_types(expected)) {
      ast_error_continue(opt->check.errors, control,
        "the branches don't all fit the same type in %s, the types that the "
        "expression's value can go to", name);
    } else {
      ast_error_continue(opt->check.errors, control,
        "the branches don't all fit %s, the type that the expression's value "
        "goes to", name);
    }
  }

  ast_free_unattached(owner);
}

// Reports that `type`, the type that `control` forms from its branches, has a
// member of the kind `kind`, which isn't allowed. Adds `why` to the error
// unless it is NULL. If there's no `why`, a union of a bare type and a Pointer
// gets POINTER_NOT_BARE_NOTE. A union of only bare types has its own error,
// without `why`.
static void report_forbidden_member(pass_opt_t* opt, ast_t* control,
  ast_t* type, union_member_t kind, errorframe_t* why)
{
  // With a literal branch, `type` leaves out a part of the type of `control`.
  if(is_bare_union(opt, ast_type(control)))
  {
    report_bare_branches(opt, control, type);

    if(why != NULL)
      errorframe_discard(why);

    return;
  }

  errorframe_t frame = NULL;
  ast_error_frame(&frame, control,
    "this expression's value would have the type %s, and %s can't be a "
    "member of %s", ast_print_type(type, opt->strtab),
    union_member_desc(kind), typeexpr_desc(type));

  bool bare = false;
  bool pointer = false;

  for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
  {
    ast_t* seen = m;

    while(ast_id(seen) == TK_ARROW)
      seen = ast_childidx(seen, 1);

    bare = bare || is_bare(m, opt);
    pointer = pointer || is_pointer(seen);
  }

  // A `why` already says why a bare lambda and a Pointer don't fit each other.
  if((why != NULL) && (*why != NULL))
    errorframe_append(&frame, why);
  else if(bare && pointer)
    ast_error_frame(&frame, control, POINTER_NOT_BARE_NOTE);

  errorframe_report(&frame, opt->check.errors);
}

bool control_type_members_ok(pass_opt_t* opt, ast_t* control, ast_t* type,
  bool report_errors)
{
  if(((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE)) ||
    !is_result_needed(control, opt))
    return true;

  union_member_t kind;

  if(typeexpr_forbidden_member(type, opt, &kind, NULL) == NULL)
    return true;

  if(report_errors)
    report_forbidden_member(opt, control, type, kind, NULL);

  return false;
}

// Whether `cond` can be the condition of an if, a while or a repeat. Reports an
// error if not.
static bool check_condition(pass_opt_t* opt, ast_t* cond)
{
  if(jumps_away_no_value(opt, cond, "a condition"))
    return false;

  ast_t* type = ast_type(cond);

  if(is_typecheck_error(type))
    return false;

  if(!ast_has_annotation(cond, HAS_NEXT_ANNOTATION, opt->strtab))
    return check_bool_value(opt, cond, type, "condition must be a Bool");

  if(check_bool_value(opt, cond, type,
    "a for loop needs an iterator whose has_next returns a Bool"))
    return true;

  ast_error_continue(opt->check.errors, cond, "has_next returns %s",
    ast_print_type(type, opt->strtab));
  return false;
}

bool expr_if(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_IF) || (ast_id(ast) == TK_IFDEF));
  AST_GET_CHILDREN(ast, cond, left, right);

  if(ast_id(ast) == TK_IF)
  {
    if(!check_condition(opt, cond))
      return false;
  }

  ast_t* type = NULL;

  if(!ast_checkflag(left, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(left)))
      return false;

    type = control_type_add_branch(opt, type, left);
  }

  if(!ast_checkflag(right, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(right)))
    {
      ast_free_unattached(type);
      return false;
    }

    type = control_type_add_branch(opt, type, right);
  }

  if((type == NULL) && !check_code_after_jump(opt, ast))
    return false;

  ast_settype(ast, type);

  // The literals in an elseif can take a type from every branch of the chain.
  // So only the `if` or the `ifdef` at its start does this.
  if(!control_is_elseif(ast) && !literal_unify_control(ast, NULL, opt))
    return false;

  if(ast_id(ast) == TK_IFDEF)
    return resolve_ifdef(opt, ast);

  return true;
}

static bool control_branches_check_fit_cached(pass_opt_t* opt, ast_t* control,
  ast_t* target, control_fit_t fit, bool retype, bool try_only,
  bool* had_error, ast_t* outer, newref_target_cache_t* shared_cache,
  errorframe_t* errorf);

ast_t* iftype_of_value(ast_t* value)
{
  value = branch_value(value);
  return ((value != NULL) && (ast_id(value) == TK_IFTYPE_SET)) ? value : NULL;
}

// A copy of `target` in which each `_` element of a tuple is the type that the
// element has in `type`. The caller frees it.
static ast_t* fill_dontcare(pass_opt_t* opt, ast_t* target, ast_t* type)
{
  if(ast_id(target) == TK_DONTCARETYPE)
    return ast_dup(type);

  if((ast_id(target) != TK_TUPLETYPE) ||
    (type_destructure_check(opt, type, ast_childcount(target)) !=
      TK_TUPLETYPE))
    return ast_dup(target);

  ast_t* filled = ast_from(target, TK_TUPLETYPE);
  size_t i = 0;

  for(ast_t* elem = ast_child(target); elem != NULL; elem = ast_sibling(elem))
  {
    ast_t* elem_type = type_destructure_elem(opt, type, i);
    ast_append(filled, fill_dontcare(opt, elem, elem_type));
    ast_free_unattached(elem_type);
    i++;
  }

  return filled;
}

// Sets the type of `value`, the control node `control` in it, and each
// sequence between them to `target`, so the branch values are converted to it.
// An element that `target` has a `_` for keeps its type. For CONTROL_FIT_FFI,
// also sets AST_FLAG_FFI_BRANCHES on `control` when it is a TK_IFTYPE_SET.
static void retype_path(pass_opt_t* opt, ast_t* value, ast_t* control,
  ast_t* target, control_fit_t fit)
{
  ast_t* type = fill_dontcare(opt, target, ast_type(control));

  for(ast_t* v = value; v != control; v = ast_childlast(v))
    ast_settype(v, ast_dup(type));

  ast_settype(control, type);

  if((fit == CONTROL_FIT_FFI) && (ast_id(control) == TK_IFTYPE_SET))
    ast_setflag(control, AST_FLAG_FFI_BRANCHES);
}

ast_t* type_at_outer(pass_opt_t* opt, ast_t* type, ast_t* from,
  ast_t* outer)
{
  if((outer == NULL) || is_type_literal(type) ||
    (typeparam_then_iftype(from, outer) == NULL))
    return type;

  return iftype_write_leaving(opt, type, from, outer, from, outer, false, false,
    NULL);
}

// `control` is a control-flow expression in a value that goes to a declared
// type. The result is the outermost control-flow expression in that value that
// is around the branches of `control` and isn't an iftype, or NULL if there is
// none. It can be `control` itself, but not an expression around the whole
// value, such as an `if` around a `let`. The type of a branch's value or a
// `break` value counts as it is at the result, outside of each iftype in
// between, and the condition of such an iftype doesn't narrow the type that the
// value must fit. `outer` is the result for the control-flow expression that
// has `control` as the value of a branch or a `break`. It is NULL if `control`
// is the whole value.
static ast_t* value_outer(ast_t* control, ast_t* outer)
{
  return ((outer != NULL) || (ast_id(control) == TK_IFTYPE_SET)) ?
    outer : control;
}

// Whether `value`, a branch's value of type `type`, fits `target`. `value` is
// NULL for a part of a branch's value. `outer` is from value_outer.
static bool branch_value_fits(pass_opt_t* opt, ast_t* value, ast_t* type,
  ast_t* target, control_fit_t fit, ast_t* outer, bool try_only,
  bool* had_error, newref_target_cache_t* target_cache, errorframe_t* errorf)
{
  if(fit == CONTROL_FIT_FFI)
  {
    guard_rel_t address = ffi_void_star_param(target, type, value, opt);

    if((address == GUARD_REL_YES) ||
      value_type_fits(type, target, false, errorf, opt) ||
      ((value != NULL) &&
      value_fits_by_constraints(opt, value, type, target, errorf)))
      return true;

    if((address == GUARD_REL_INDETERMINATE) && (errorf != NULL))
      add_undecided_value_note(opt, errorf, value, type, "USize");

    return false;
  }

  bool recover = (fit == CONTROL_FIT_NORMAL) || (fit == CONTROL_FIT_BARE);
  bool bare = (fit == CONTROL_FIT_BARE) || (fit == CONTROL_FIT_BARE_MEMBER);
  ast_t* recovered = NULL;
  ast_t* resolved = NULL;

  if(recover && (value != NULL))
  {
    ast_t* target_pos = (outer != NULL) ? outer : value;
    bool indet_err = false;
    recovered = recovered_newref_type_cached(target, target_pos, value,
      !try_only, &indet_err, NULL, target_cache, &resolved, opt);

    if(!try_only && indet_err)
    {
      if(had_error != NULL)
        *had_error = true;

      ast_free_unattached(resolved);
      return false;
    }
  }

  bool fits = false;

  if(recovered != NULL)
  {
    ast_t* rec_outside = type_at_outer(opt, recovered, value, outer);
    fits = (rec_outside != NULL) &&
      newref_recovered_fits(rec_outside, target, resolved, bare, NULL, opt);

    if(rec_outside != recovered)
      ast_free_unattached(rec_outside);
  }

  ast_free_unattached(resolved);

  if(!fits)
  {
    ast_t* outside = type_at_outer(opt, type, value, outer);
    fits = (outside != NULL) &&
      value_type_fits(outside, target, bare, errorf, opt);

    // The branch only runs if the conditions around it hold, so this checks the
    // constraints at `value`, even if the value leaves an iftype.
    if(!fits && (outside != NULL) && (value != NULL))
      fits = value_fits_by_constraints(opt, value, outside, target, errorf);

    if(outside != type)
      ast_free_unattached(outside);
  }

  ast_free_unattached(recovered);
  return fits;
}

// Whether `branch` or its value has no type and an error is already reported.
// If a statement before the value has the error, the value still has a type,
// but `branch` doesn't. The value can also be a literal: an error in the
// control-flow expression around `branch` leaves its literals without a type.
static bool branch_has_error(pass_opt_t* opt, ast_t* branch)
{
  ast_t* value = branch_value(branch);

  if((value == NULL) || (errors_get_count(opt->check.errors) == 0))
    return false;

  ast_t* type = ast_type(value);
  return is_typecheck_error(ast_type(branch)) || is_typecheck_error(type) ||
    is_type_literal(type);
}

// Whether a branch (or loop break value) doesn't count in a check of a control
// structure's branches, because it has no value or an error that is already
// reported.
static bool branch_is_ignored(pass_opt_t* opt, ast_t* branch)
{
  return ast_checkflag(branch, AST_FLAG_JUMPS_AWAY) ||
    branch_has_error(opt, branch);
}

// Whether a branch (or loop break value) fits `target`, or has an error that is
// already reported. If not, adds to `errorf` why, at the value that doesn't
// fit. When `retype` is true, a nested control expression at the end of the
// branch that fits is given `target` as its type. `outer` is from value_outer.
static bool control_check_newref_indeterminate_cached(pass_opt_t* opt,
  ast_t* control, ast_t* target, ast_t* outer,
  newref_target_cache_t* shared_cache);

static bool branch_check_fit(pass_opt_t* opt, ast_t* branch, ast_t* target,
  control_fit_t fit, bool retype, bool try_only, bool* had_error, ast_t* outer,
  newref_target_cache_t* target_cache, errorframe_t* errorf)
{
  if(branch_is_ignored(opt, branch))
    return true;

  ast_t* branch_type = ast_type(branch);

  if(is_typecheck_error(branch_type))
    return false;

  ast_t* value = branch_value(branch);

  if((fit == CONTROL_FIT_FFI) && !ffi_type_ok(errorf, value, branch_type,
    "cannot pass tuples as FFI arguments", opt))
  {
    // A union can be a tuple too, so the source doesn't always show one.
    if(errorf != NULL)
      ast_error_frame(errorf, value, "this branch's value has type %s",
        ast_print_type(branch_type, opt->strtab));

    return false;
  }

  errorframe_t info = NULL;

  ast_t* inner = (fit == CONTROL_FIT_FFI) ?
    iftype_of_value(branch) : control_of_value(branch, opt);

  // The type of an iftype that has no valid type of its own doesn't count.
  // Check its branches, which also gives it a type if `retype` is true. For an
  // FFI argument, always check them: a tuple in one of them is an error, also
  // if the type of the iftype isn't a tuple.
  bool check_branches = (fit == CONTROL_FIT_FFI) ? (inner != NULL) :
    ((outer == NULL) && iftype_used_declared_target(branch));
  bool local_err = false;

  if(!check_branches && branch_value_fits(opt, value, branch_type, target, fit,
    outer, try_only, &local_err, target_cache,
    (errorf != NULL) ? &info : NULL))
  {
    if(!try_only && (inner != NULL) &&
      ((fit == CONTROL_FIT_NORMAL) || (fit == CONTROL_FIT_BARE)) &&
      !control_check_newref_indeterminate_cached(opt, inner, target, outer,
        (outer != NULL) ? target_cache : NULL))
    {
      errorframe_discard(&info);

      if(had_error != NULL)
        *had_error = true;

      return false;
    }

    return true;
  }

  if(local_err)
  {
    errorframe_discard(&info);

    if(had_error != NULL)
      *had_error = true;

    return false;
  }

  if(inner == NULL)
  {
    if(errorf != NULL)
    {
      ast_t* outside = type_at_outer(opt, branch_type, value, outer);
      ast_error_frame(errorf, value,
        "this branch's value has type %s, which isn't a subtype of %s",
        ast_print_type((outside != NULL) ? outside : branch_type,
          opt->strtab),
        ast_print_type(target, opt->strtab));
      ast_t* consumed = consumed_value_type(opt, value, NULL);

      if((consumed != NULL) &&
        branch_value_fits(opt, value, consumed, target, fit, outer, true, NULL,
          target_cache, NULL))
        ast_error_frame(&info, value, EPHEMERAL_CAP_HINT);

      ast_free_unattached(consumed);
      errorframe_append(errorf, &info);

      if(outside != branch_type)
        ast_free_unattached(outside);
    }

    return false;
  }

  errorframe_discard(&info);

  if(!control_branches_check_fit_cached(opt, inner, target, fit, retype,
    try_only, had_error, outer, (outer != NULL) ? target_cache : NULL, errorf))
    return false;

  if(retype)
    retype_path(opt, branch, inner, target, fit);

  return true;
}

typedef struct branch_fit_ctx_t
{
  ast_t* target;
  control_fit_t fit;
  bool retype;
  bool try_only;
  bool had_error;
  ast_t* outer;
  newref_target_cache_t* target_cache;
  errorframe_t* errorf;
} branch_fit_ctx_t;

// The type that a branch must fit, when the control-flow expression that it's a
// branch of must fit `target`. `store` has the narrowings of the branch, or is
// NULL or a TK_NONE if it has none. `outer` is from value_outer. Returns NULL
// if `target` is NULL. The caller frees the result if it isn't `target`.
static ast_t* branch_target(ast_t* target, ast_t* store, ast_t* outer)
{
  if((target == NULL) || (store == NULL) || (ast_id(store) == TK_NONE) ||
    (outer != NULL))
    return target;

  ast_t* narrowed = ast_dup(target);
  typeparam_narrow(narrowed, store);
  return narrowed;
}

static bool fit_branch_cb(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* raw_ctx)
{
  branch_fit_ctx_t* ctx = (branch_fit_ctx_t*)raw_ctx;

  ast_t* target = branch_target(ctx->target, narrowing_store, ctx->outer);
  newref_target_cache_t* cache =
    ((target == ctx->target) && (ctx->outer != NULL)) ?
      ctx->target_cache : NULL;
  bool ok = branch_check_fit(opt, branch, target, ctx->fit, ctx->retype,
    ctx->try_only, &ctx->had_error, ctx->outer, cache, ctx->errorf);

  if(target != ctx->target)
    ast_free_unattached(target);

  return ok;
}

// Whether each non-jumping value-producing branch (and loop break value) of
// `control` fits `target`, a declared type. If value_outer gives NULL for an
// iftype, its then branch is checked against `target` with the condition's
// narrowings. `outer` is the parameter of value_outer for `control`.
static bool control_branches_check_fit_cached(pass_opt_t* opt, ast_t* control,
  ast_t* target, control_fit_t fit, bool retype, bool try_only,
  bool* had_error, ast_t* outer, newref_target_cache_t* shared_cache,
  errorframe_t* errorf)
{
  ast_t* eff_outer = value_outer(control, outer);
  newref_target_cache_t local_cache = { NEWREF_TARGET_UNCHECKED, NULL };
  newref_target_cache_t* cache = (shared_cache != NULL) ? shared_cache :
    ((eff_outer != NULL) ? &local_cache : NULL);
  branch_fit_ctx_t ctx = { target, fit, retype, try_only, false, eff_outer,
    cache, errorf };
  bool ok = for_each_control_branch(opt, control, fit_branch_cb, &ctx);
  newref_target_cache_free(&local_cache);

  if(ctx.had_error && (had_error != NULL))
    *had_error = true;

  return ok;
}

typedef struct newref_indet_ctx_t
{
  ast_t* target;
  ast_t* outer;
  newref_target_cache_t* target_cache;
} newref_indet_ctx_t;

static bool newref_indet_branch_cb(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* raw_ctx)
{
  if(branch_is_ignored(opt, branch))
    return true;

  newref_indet_ctx_t* ctx = (newref_indet_ctx_t*)raw_ctx;
  ast_t* target = branch_target(ctx->target, narrowing_store, ctx->outer);
  bool shared_scope = (target == ctx->target) && (ctx->outer != NULL);
  newref_target_cache_t* cache = shared_scope ? ctx->target_cache : NULL;
  ast_t* inner = control_of_value(branch, opt);
  bool ok = true;

  if(inner != NULL)
  {
    ok = control_check_newref_indeterminate_cached(opt, inner, target,
      ctx->outer, cache);
  } else {
    ast_t* value = branch_value(branch);

    if(value != NULL)
    {
      ast_t* target_pos = (ctx->outer != NULL) ? ctx->outer : value;

      if(newref_value_is_indeterminate(target, target_pos, value, cache, opt))
        ok = false;
    }
  }

  if(target != ctx->target)
    ast_free_unattached(target);

  return ok;
}

static bool control_check_newref_indeterminate_cached(pass_opt_t* opt,
  ast_t* control, ast_t* target, ast_t* outer,
  newref_target_cache_t* shared_cache)
{
  if((control == NULL) || (target == NULL) ||
    !newref_target_may_be_indeterminate(target))
    return true;

  ast_t* eff_outer = value_outer(control, outer);
  newref_target_cache_t local_cache = { NEWREF_TARGET_UNCHECKED, NULL };
  newref_target_cache_t* cache = (shared_cache != NULL) ? shared_cache :
    ((eff_outer != NULL) ? &local_cache : NULL);
  newref_indet_ctx_t ctx = { target, eff_outer, cache };
  bool ok = for_each_control_branch(opt, control, newref_indet_branch_cb,
    &ctx);
  newref_target_cache_free(&local_cache);
  return ok;
}

bool control_check_newref_indeterminate_in(pass_opt_t* opt, ast_t* control,
  ast_t* target, ast_t* outer)
{
  return control_check_newref_indeterminate_cached(opt, control, target, outer,
    NULL);
}

bool control_check_newref_indeterminate(pass_opt_t* opt, ast_t* value,
  ast_t* target)
{
  if((value == NULL) || (target == NULL) ||
    !newref_target_may_be_indeterminate(target))
    return true;

  ast_t* control = control_of_value(value, opt);
  return control_check_newref_indeterminate_in(opt, control, target, NULL);
}

static control_value_fit_t control_check_fit(pass_opt_t* opt, ast_t* value,
  ast_t* control, ast_t* target, control_fit_t fit, bool retype,
  bool try_only, errorframe_t* errorf)
{
  if(control == NULL)
    return CONTROL_VALUE_FIT_NO;

  errorframe_t branches = NULL;
  bool is_iftype = (ast_id(control) == TK_IFTYPE_SET);
  bool local_err = false;
  newref_target_cache_t cache = { NEWREF_TARGET_UNCHECKED, NULL };
  newref_target_cache_t* shared_cache = is_iftype ? NULL : &cache;

  // Validate all branches before mutating any nested control node's type.
  if(!control_branches_check_fit_cached(opt, control, target, fit, false,
    try_only, &local_err, NULL, shared_cache, &branches))
  {
    newref_target_cache_free(&cache);

    if(local_err)
    {
      errorframe_discard(&branches);
      return CONTROL_VALUE_FIT_ERROR;
    }

    if((errorf != NULL) && (is_iftype || (*errorf == NULL)))
    {
      errorframe_discard(errorf);
      *errorf = branches;
    } else {
      errorframe_discard(&branches);
    }

    return CONTROL_VALUE_FIT_NO;
  }

  if(errorf != NULL)
    errorframe_discard(errorf);

  if(retype)
  {
    bool retyped = control_branches_check_fit_cached(opt, control, target, fit,
      true, true, NULL, NULL, shared_cache, NULL);
    pony_assert(retyped);
    (void)retyped;
    retype_path(opt, value, control, target, fit);
  }

  newref_target_cache_free(&cache);
  return CONTROL_VALUE_FIT_OK;
}

control_value_fit_t control_retype_to_fit_ex(pass_opt_t* opt, ast_t* value,
  ast_t* target, control_fit_t fit, bool try_only, errorframe_t* errorf)
{
  ast_t* control = (fit == CONTROL_FIT_FFI) ?
    iftype_of_value(value) : control_of_value(value, opt);
  return control_check_fit(opt, value, control, target, fit, true, try_only,
    errorf);
}

bool control_retype_to_fit(pass_opt_t* opt, ast_t* value, ast_t* target,
  control_fit_t fit, errorframe_t* errorf)
{
  return control_retype_to_fit_ex(opt, value, target, fit, false, errorf) ==
    CONTROL_VALUE_FIT_OK;
}

control_value_fit_t iftype_fits_ex(pass_opt_t* opt, ast_t* value,
  ast_t* target, control_fit_t fit, bool try_only, errorframe_t* errorf)
{
  return control_check_fit(opt, value, iftype_of_value(value), target, fit,
    false, try_only, errorf);
}

static bool iftype_fits(pass_opt_t* opt, ast_t* value, ast_t* target,
  control_fit_t fit, errorframe_t* errorf)
{
  return iftype_fits_ex(opt, value, target, fit, false, errorf) ==
    CONTROL_VALUE_FIT_OK;
}

typedef struct check_branches_ctx_t
{
  branch_check_t check;
  ast_t* outer;
  ast_t* then_branch;
  void* ctx;
} check_branches_ctx_t;

static bool check_branches_cb(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* raw_ctx)
{
  check_branches_ctx_t inner = *(check_branches_ctx_t*)raw_ctx;

  if((narrowing_store != NULL) && (inner.outer == NULL))
    inner.then_branch = branch;

  if(branch_is_ignored(opt, branch) ||
    inner.check(opt, branch, inner.then_branch, inner.outer, inner.ctx))
    return true;

  ast_t* control = control_of_value(branch, opt);

  if(control == NULL)
    return false;

  inner.outer = value_outer(control, inner.outer);
  return for_each_control_branch(opt, control, check_branches_cb, &inner);
}

bool control_check_branches(pass_opt_t* opt, ast_t* value, branch_check_t check,
  void* ctx)
{
  ast_t* control = control_of_value(value, opt);

  if(control == NULL)
    return false;

  check_branches_ctx_t check_ctx = {check, value_outer(control, NULL), NULL,
    ctx};
  return for_each_control_branch(opt, control, check_branches_cb, &check_ctx);
}

static ast_t* consumed_control_type(pass_opt_t* opt, ast_t* control,
  ast_t* target);

// Whether `a` and `b` are the same variable or field.
static bool same_variable(ast_t* a, ast_t* b)
{
  if(ast_id(a) != ast_id(b))
    return false;

  switch(ast_id(a))
  {
    case TK_THIS:
      return true;

    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      return ast_data(a) == ast_data(b);

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
      return (ast_name(ast_childidx(a, 1)) == ast_name(ast_childidx(b, 1))) &&
        same_variable(ast_child(a), ast_child(b));

    default:
      return false;
  }
}

// Whether an assignment to `left` gives `field` a new value.
static bool assigns_field(ast_t* left, ast_t* field)
{
  if(ast_id(left) == TK_SEQ)
    return (ast_childcount(left) == 1) && assigns_field(ast_child(left), field);

  if(ast_id(left) != TK_TUPLE)
    return same_variable(left, field);

  for(ast_t* elem = ast_child(left); elem != NULL; elem = ast_sibling(elem))
  {
    if(assigns_field(elem, field))
      return true;
  }

  return false;
}

// Whether a consume of `field`, a reference to a field, would pair with an
// assignment. This leaves out a consume on the left side of the assignment.
static bool can_consume_field(pass_opt_t* opt, ast_t* field)
{
  ast_t* assign = ast_parent(field);

  while((assign != NULL) && !refer_can_pair_field_consume(opt, assign))
    assign = ast_parent(assign);

  if(assign == NULL)
    return false;

  ast_t* left = ast_child(assign);
  return !ast_is_within(field, left) && assigns_field(left, field);
}

// The type of `var`, a reference to a local or a parameter, if it's consumed.
static ast_t* consumed_variable_type(pass_opt_t* opt, ast_t* var)
{
  ast_t* type = ast_type(var);
  ast_t* declared = ast_type((ast_t*)ast_data(var));
  ast_t* unaliased = NULL;

  // alias_if_code_follows can already have aliased the type of `var`. A consume
  // wouldn't leave an alias. This doesn't use `declared` itself, because an
  // iftype can narrow the type of `var`.
  if((declared != NULL) && !is_typecheck_error(declared) &&
    !is_eqtype(type, declared, NULL, opt))
  {
    ast_t* aliased = alias_keep_ephemeral(declared, opt);

    if((aliased != NULL) && is_eqtype(type, aliased, NULL, opt))
    {
      unaliased = consume_type(type, TK_ALIASED, false, NULL, opt);

      // This also changes a member that is declared with a !, such as the iso!
      // in (C iso | D iso!), which a consume doesn't change.
      if((unaliased != NULL) && !is_eqtype(unaliased, declared, NULL, opt))
      {
        if(unaliased != type)
          ast_free_unattached(unaliased);

        unaliased = NULL;
      }
    }

    if(aliased != declared)
      ast_free_unattached(aliased);
  }

  ast_t* consumed = consume_type((unaliased != NULL) ? unaliased : type,
    TK_NONE, false, NULL, opt);

  if((unaliased != consumed) && (unaliased != type))
    ast_free_unattached(unaliased);

  return consumed;
}

ast_t* consumed_value_type(pass_opt_t* opt, ast_t* value, ast_t* target)
{
  value = branch_value(value);

  if(value == NULL)
    return NULL;

  ast_t* type = ast_type(value);

  if((type == NULL) || is_typecheck_error(type) || is_type_literal(type))
    return NULL;

  switch(ast_id(value))
  {
    case TK_THIS:
    {
      // `this` only has the type of an alias if alias_if_code_follows gave it
      // one, and a consume wouldn't leave an alias. This makes an iso! an iso,
      // and an iso an iso^, which consume_type rejects.
      ast_t* unaliased = consume_type(type, TK_ALIASED, false, NULL, opt);
      ast_t* consumed = (unaliased != NULL) ?
        consume_type(unaliased, TK_NONE, false, NULL, opt) : NULL;

      if(consumed == NULL)
        return unaliased;

      if((unaliased != consumed) && (unaliased != type))
        ast_free_unattached(unaliased);

      return consumed;
    }

    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      if((literal_field_for_decl(opt, (ast_t*)ast_data(value)) != NULL) &&
        ((ast_id(value) != TK_VARREF) || !can_consume_field(opt, value)))
        return NULL;

      return consumed_variable_type(opt, value);

    case TK_FVARREF:
    {
      if(!can_consume_field(opt, value))
        return NULL;

      AST_GET_CHILDREN(value, origin, field);
      return viewpoint_extract(ast_type(origin), ast_type(field), opt);
    }

    case TK_TUPLE:
    {
      if(ast_id(type) != TK_TUPLETYPE)
        return NULL;

      ast_t* tuple = ast_from(type, TK_TUPLETYPE);
      ast_t* elem_type = ast_child(type);
      bool changed = false;

      for(ast_t* elem = ast_child(value); elem != NULL;
        elem = ast_sibling(elem))
      {
        ast_t* consumed = consumed_value_type(opt, elem, NULL);

        if(consumed != NULL)
        {
          // As in expr_tuple, only the last element isn't aliased.
          ast_t* aliased = (ast_sibling(elem) != NULL) ?
            alias_keep_ephemeral(consumed, opt) : consumed;

          if(aliased != consumed)
            ast_free_unattached(consumed);

          consumed = aliased;
          changed = true;
        }

        ast_append(tuple, (consumed != NULL) ? consumed : elem_type);
        elem_type = ast_sibling(elem_type);
      }

      if(changed)
        return tuple;

      ast_free_unattached(tuple);
      return NULL;
    }

    case TK_RECOVER:
    {
      AST_GET_CHILDREN(value, cap, body);
      ast_t* consumed = consumed_value_type(opt, body, NULL);

      if(consumed == NULL)
        return NULL;

      ast_t* recovered = recover_type(consumed, ast_id(cap), value, opt);

      if(recovered != consumed)
        ast_free_unattached(consumed);

      return recovered;
    }

    case TK_CALL:
      return consumed_chain_type(opt, value);

    default:
    {
      ast_t* control = control_of_value(value, opt);
      return (control != NULL) ? consumed_control_type(opt, control, target) :
        NULL;
    }
  }
}

bool value_fits_by_constraints(pass_opt_t* opt, ast_t* value, ast_t* type,
  ast_t* target, errorframe_t* errorf)
{
  // The notes for an iftype already name the branches that don't fit.
  errorframe_t* notes = (iftype_of_value(value) != NULL) ? NULL : errorf;

  switch(fits_by_constraints(type, target, value, notes, opt))
  {
    case GUARD_REL_YES:
      if(errorf != NULL)
        errorframe_discard(errorf);

      return true;

    case GUARD_REL_NO:
      return false;

    default:
      if(errorf != NULL)
        ast_error_frame(errorf, value, "ponyc can't tell whether the "
          "constraints of the type parameters make %s a subtype of %s",
          ast_print_type(type, opt->strtab),
          ast_print_type(target, opt->strtab));

      return false;
  }
}

bool value_fits_type(pass_opt_t* opt, ast_t* value, ast_t* type,
  ast_t* target, errorframe_t* errorf)
{
  return is_subtype(type, target, NULL, opt) ||
    value_fits_by_constraints(opt, value, type, target, errorf);
}

void suggest_consume(pass_opt_t* opt, ast_t* value, ast_t* target,
  errorframe_t* errorf)
{
  // branch_check_fit adds the note to the branches of an iftype.
  if(iftype_of_value(value) != NULL)
    return;

  ast_t* consumed = consumed_value_type(opt, value, target);

  if((consumed != NULL) && value_fits_type(opt, value, consumed, target, NULL))
    ast_error_frame(errorf, value, EPHEMERAL_CAP_HINT);

  ast_free_unattached(consumed);
}

control_value_fit_t control_or_newref_fits_cached(pass_opt_t* opt,
  ast_t* value, ast_t** value_type, ast_t* target, ast_t* unnarrowed_target,
  ast_t* target_pos, bool check_complete_this,
  newref_target_cache_t* target_cache, errorframe_t* errorf)
{
  ast_t* direct_target = (unnarrowed_target != NULL) ?
    unnarrowed_target : target;
  ast_t* pos = (target_pos != NULL) ? target_pos : value;
  bool fits = is_subtype(*value_type, direct_target, errorf, opt);

  if(!fits && (unnarrowed_target != NULL) &&
    is_subtype(*value_type, target, NULL, opt))
  {
    if(errorf != NULL)
      errorframe_discard(errorf);

    fits = true;
  }

  if(fits)
  {
    if(newref_value_is_indeterminate(target, pos, value, target_cache, opt) ||
      !control_check_newref_indeterminate(opt, value, target))
    {
      if(errorf != NULL)
        errorframe_discard(errorf);

      return CONTROL_VALUE_FIT_ERROR;
    }

    if(errorf != NULL)
      errorframe_discard(errorf);

    return CONTROL_VALUE_FIT_OK;
  }

  bool indet_err = false;
  ast_t* resolved = NULL;
  ast_t* recovered = recovered_newref_type_cached(target, pos, value, true,
    &indet_err, NULL, target_cache, &resolved, opt);

  if(indet_err)
  {
    ast_free_unattached(resolved);

    if(errorf != NULL)
      errorframe_discard(errorf);

    return CONTROL_VALUE_FIT_ERROR;
  }

  if((recovered != NULL) &&
    newref_recovered_fits(recovered, target, resolved, false, NULL, opt))
  {
    ast_free_unattached(recovered);
    ast_free_unattached(resolved);

    if(errorf != NULL)
      errorframe_discard(errorf);

    return CONTROL_VALUE_FIT_OK;
  }

  ast_free_unattached(recovered);
  ast_free_unattached(resolved);

  if(check_complete_this && assume_complete_this(opt, value))
  {
    if(errorf != NULL)
      errorframe_discard(errorf);

    *value_type = ast_type(value);
    fits = is_subtype(*value_type, direct_target, errorf, opt);

    if(!fits && (unnarrowed_target != NULL) &&
      is_subtype(*value_type, target, NULL, opt))
    {
      if(errorf != NULL)
        errorframe_discard(errorf);

      fits = true;
    }

    if(fits)
    {
      if(!control_check_newref_indeterminate(opt, value, target))
      {
        if(errorf != NULL)
          errorframe_discard(errorf);

        return CONTROL_VALUE_FIT_ERROR;
      }

      if(errorf != NULL)
        errorframe_discard(errorf);

      return CONTROL_VALUE_FIT_OK;
    }
  }

  control_value_fit_t retype_res = control_retype_to_fit_ex(opt, value, target,
    CONTROL_FIT_NORMAL, false, errorf);

  if(retype_res == CONTROL_VALUE_FIT_OK)
  {
    if(errorf != NULL)
      errorframe_discard(errorf);

    return CONTROL_VALUE_FIT_OK;
  }

  if(retype_res == CONTROL_VALUE_FIT_ERROR)
  {
    if(errorf != NULL)
      errorframe_discard(errorf);

    return CONTROL_VALUE_FIT_ERROR;
  }

  return value_fits_by_constraints(opt, value, *value_type, target, errorf) ?
    CONTROL_VALUE_FIT_OK : CONTROL_VALUE_FIT_NO;
}

control_value_fit_t control_or_newref_fits(pass_opt_t* opt, ast_t* value,
  ast_t** value_type, ast_t* target, ast_t* unnarrowed_target,
  bool check_complete_this, errorframe_t* errorf)
{
  return control_or_newref_fits_cached(opt, value, value_type, target,
    unnarrowed_target, NULL, check_complete_this, NULL, errorf);
}

// Whether `value`, an iftype (possibly in sequences), or an iftype in any
// nested non-jumping branch of it, has `flag`.
static bool iftype_has_flag(ast_t* value, uint32_t flag)
{
  ast_t* iftype_set = iftype_of_value(value);

  if(iftype_set == NULL)
    return false;

  if(ast_checkflag(iftype_set, flag))
    return true;

  AST_GET_CHILDREN(iftype_set, left_control, right);
  ast_t* left = ast_childidx(left_control, 2);

  return (!ast_checkflag(left, AST_FLAG_JUMPS_AWAY) &&
      iftype_has_flag(left, flag)) ||
    (!ast_checkflag(right, AST_FLAG_JUMPS_AWAY) &&
      iftype_has_flag(right, flag));
}

bool iftype_used_declared_target(ast_t* value)
{
  return iftype_has_flag(value, AST_FLAG_IFTYPE_DECLARED_TARGET);
}

bool iftype_waits_for_typearg(ast_t* value)
{
  return iftype_has_flag(value, AST_FLAG_IFTYPE_WAITS);
}

void iftype_mark_declared_target(ast_t* ast)
{
  if((ast != NULL) && (ast_id(ast) == TK_IFTYPE_SET))
    ast_setflag(ast, AST_FLAG_IFTYPE_DECLARED_TARGET);
}

void iftype_mark_taken_branch(ast_t* value)
{
  ast_t* iftype_set = iftype_of_value(value);

  if(iftype_set == NULL)
    return;

  ast_setflag(iftype_set, AST_FLAG_IFTYPE_TAKEN_BRANCH);
  AST_GET_CHILDREN(iftype_set, left_control, right);
  ast_t* left = ast_childidx(left_control, 2);

  if(!ast_checkflag(left, AST_FLAG_JUMPS_AWAY))
    iftype_mark_taken_branch(left);

  if(!ast_checkflag(right, AST_FLAG_JUMPS_AWAY))
    iftype_mark_taken_branch(right);
}

ast_t* iftype_taken_branch_value(deferred_reification_t* reify, ast_t* value,
  ast_t** undecided, pass_opt_t* opt)
{
  while(value != NULL)
  {
    ast_t* iftype_set = iftype_of_value(value);

    if((iftype_set == NULL) ||
      !ast_checkflag(iftype_set, AST_FLAG_IFTYPE_TAKEN_BRANCH))
      return value;

    AST_GET_CHILDREN(iftype_set, left_control, right);
    AST_GET_CHILDREN(left_control, sub, super, left);

    ast_t* r_sub = deferred_reify_keep_isects(reify, sub, opt);
    ast_t* r_super = deferred_reify_keep_isects(reify, super, opt);
    bool stopped = false;
    bool holds = iftype_condition_holds(opt, r_sub, r_super, &stopped);

    ast_free_unattached(r_sub);
    ast_free_unattached(r_super);

    if(stopped && !holds)
    {
      if(undecided != NULL)
      {
        if(*undecided == NULL)
          *undecided = sub;

        return NULL;
      }

      pony_assert(holds || !stopped);
    }

    value = holds ? left : right;
  }

  return value;
}

typedef struct branch_pass_ctx_t
{
  ast_t* target;
  ast_t* outer;
  value_type_check_t check;
  ast_t* context;
  // The result for the branches so far.
  guard_rel_t result;
} branch_pass_ctx_t;

// Adds the result for one more branch. Returns false if the other branches
// can't change the result.
static bool add_branch_result(branch_pass_ctx_t* ctx, guard_rel_t result)
{
  ctx->result = guard_rel_and(ctx->result, result);
  return ctx->result != GUARD_REL_NO;
}

static guard_rel_t branch_types_pass(pass_opt_t* opt, ast_t* control,
  ast_t* target, ast_t* outer, value_type_check_t check, ast_t* context);

// The type that a constructor call in a value for `target` can recover to.
// Returns NULL if `target` is NULL. The caller frees the result if it isn't
// `target`.
static ast_t* recovery_target(ast_t* target, pass_opt_t* opt)
{
  return (target != NULL) ? consume_binding_type(target, opt) : NULL;
}

// Whether `value`, which isn't a control-flow expression, passes `check`. Its
// type is `type`, unless it's a constructor call that recovers for `target`.
// In that case, only the recovered type counts.
static guard_rel_t plain_value_passes(pass_opt_t* opt, ast_t* value,
  ast_t* type, ast_t* target, ast_t* outer, value_type_check_t check,
  ast_t* context)
{
  ast_t* consumed = recovery_target(target, opt);
  ast_t* target_pos = (outer != NULL) ? outer : value;
  ast_t* recovered = (consumed != NULL) ?
    recovered_newref_type_try_at(consumed, target_pos, value, opt) : NULL;
  guard_rel_t result = check(context, target,
    (recovered != NULL) ? recovered : type, opt);
  ast_free_unattached(recovered);

  if(consumed != target)
    ast_free_unattached(consumed);

  return result;
}

static bool pass_branch_cb(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* raw_ctx)
{
  (void)narrowing_store;
  branch_pass_ctx_t* ctx = (branch_pass_ctx_t*)raw_ctx;

  if(branch_is_ignored(opt, branch))
    return true;

  ast_t* inner = control_of_value(branch, opt);

  if(inner != NULL)
    return add_branch_result(ctx, branch_types_pass(opt, inner, ctx->target,
      ctx->outer, ctx->check, ctx->context));

  ast_t* value = branch_value(branch);
  ast_t* type = (value != NULL) ? ast_type(value) : NULL;

  if(is_typecheck_error(type))
    return add_branch_result(ctx, GUARD_REL_NO);

  return add_branch_result(ctx, plain_value_passes(opt, value, type,
    ctx->target, ctx->outer, ctx->check, ctx->context));
}

// Whether the type of each non-jumping value-producing branch (and loop break
// value) of `control` passes `check`. Ignores a branch with an error. `target`
// is as for value_type_safe. The narrowings of an iftype in `control` don't
// count for it: the value of `control` fits it without them.
static guard_rel_t branch_types_pass(pass_opt_t* opt, ast_t* control,
  ast_t* target, ast_t* outer, value_type_check_t check, ast_t* context)
{
  branch_pass_ctx_t ctx = { target, value_outer(control, outer), check,
    context, GUARD_REL_YES };
  for_each_control_branch(opt, control, pass_branch_cb, &ctx);
  return ctx.result;
}

static ast_t* post_recovery_type(pass_opt_t* opt, ast_t* control,
  ast_t* outer, ast_t* target, bool bare_arg, bool try_only,
  bool* recovered_any, bool* had_error, ast_t** out_resolved);

// Whether the branches of `control` form a valid type, and it passes `check`.
// The type that `control` has can be the declared type instead, if only the
// separate branches fit it.
static guard_rel_t own_type_passes(pass_opt_t* opt, ast_t* control,
  ast_t* target, value_type_check_t check, ast_t* context)
{
  ast_t* consumed = recovery_target(target, opt);
  bool recovered_any;
  ast_t* own = post_recovery_type(opt, control, control, consumed, false, true,
    &recovered_any, NULL, NULL);
  guard_rel_t result = ((own != NULL) && control_type_members_ok(opt, control,
    own, false)) ? check(context, target, own, opt) : GUARD_REL_NO;
  ast_free_unattached(own);

  if(consumed != target)
    ast_free_unattached(consumed);

  return result;
}

static bool iftype_branch_safe_cb(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* raw_ctx)
{
  if(branch_is_ignored(opt, branch))
    return true;

  // An elseif. Its branches belong to the same iftype, and together they might
  // not have a type.
  if(ast_id(branch) == TK_IFTYPE_SET)
    return for_each_control_branch(opt, branch, iftype_branch_safe_cb,
      raw_ctx);

  branch_pass_ctx_t* ctx = (branch_pass_ctx_t*)raw_ctx;
  ast_t* value = branch_value(branch);
  ast_t* type = (value != NULL) ? ast_type(value) : NULL;

  if(is_typecheck_error(type))
    return add_branch_result(ctx, GUARD_REL_NO);

  ast_t* target = branch_target(ctx->target, narrowing_store, NULL);
  guard_rel_t result = value_type_safe(opt, branch, type, target, ctx->check,
    ctx->context);

  if(target != ctx->target)
    ast_free_unattached(target);

  return add_branch_result(ctx, result);
}

guard_rel_t value_type_safe(pass_opt_t* opt, ast_t* value, ast_t* type,
  ast_t* target, value_type_check_t check, ast_t* context)
{
  ast_t* control = control_of_value(value, opt);

  if(control == NULL)
    return plain_value_passes(opt, value, type, target, NULL, check, context);

  // Every value that fits `target` is safe, such as for a local, a field of a
  // ref, or a field with a sendable type. Checking the branches would reject a
  // branch that never runs because its condition contradicts the constraint of
  // the type parameter.
  guard_rel_t all_safe = (target != NULL) ? check(context, target, NULL, opt) :
    GUARD_REL_NO;

  if(all_safe == GUARD_REL_YES)
    return all_safe;

  // The union of the branches can pass when a branch doesn't, because a B ref
  // and a B tag make a B tag. That's fine for an if, but an iftype can fit with
  // another target for each branch (branch_target). Then the parameter or the
  // field can get the B ref as one.
  if(ast_id(control) == TK_IFTYPE_SET)
  {
    branch_pass_ctx_t ctx = { target, NULL, check, context, GUARD_REL_YES };
    for_each_control_branch(opt, control, iftype_branch_safe_cb, &ctx);
    return guard_rel_or(all_safe, ctx.result);
  }

  guard_rel_t result = guard_rel_or(all_safe,
    own_type_passes(opt, control, target, check, context));

  if(result == GUARD_REL_YES)
    return result;

  return guard_rel_or(result,
    branch_types_pass(opt, control, target, NULL, check, context));
}

guard_rel_t tuple_elem_type_safe(pass_opt_t* opt, ast_t* value, ast_t* type,
  value_type_check_t check, ast_t* context)
{
  ast_t* control = control_of_value(value, opt);

  guard_rel_t result = (control != NULL) ?
    own_type_passes(opt, control, NULL, check, context) : GUARD_REL_NO;

  if(result == GUARD_REL_YES)
    return result;

  return guard_rel_or(result,
    value_type_safe(opt, value, type, NULL, check, context));
}

void control_narrow_by_enclosing_iftypes(ast_t* type, ast_t* from, ast_t* stop)
{
  if(from == stop)
    return;

  ast_t** iftypes = NULL;
  size_t count = control_enclosing_iftypes(from, stop, &iftypes);

  for(size_t i = count; i > 0; i--)
  {
    ast_t* store = typeparam_narrowing_store(iftypes[i - 1]);

    if(ast_id(store) != TK_NONE)
      typeparam_narrow(type, store);
  }

  control_free_iftypes(iftypes, count);
}

// Whether `type`, the type of an assignment's target, is still to be inferred
// from the value, is a `_`, or is a tuple with an element that is.
static bool has_undeclared_part(ast_t* type)
{
  if((ast_id(type) == TK_INFERTYPE) || (ast_id(type) == TK_DONTCARETYPE))
    return true;

  if(ast_id(type) != TK_TUPLETYPE)
    return false;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(has_undeclared_part(child))
      return true;
  }

  return false;
}

bool has_undeclared_element(ast_t* type)
{
  return (ast_id(type) == TK_TUPLETYPE) && has_undeclared_part(type);
}

bool has_declared_part(ast_t* type)
{
  if((ast_id(type) == TK_INFERTYPE) || (ast_id(type) == TK_DONTCARETYPE))
    return false;

  if(ast_id(type) != TK_TUPLETYPE)
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(has_declared_part(child))
      return true;
  }

  return false;
}

// `declared`, the type of an assignment's target, as a value for it must have
// it. Each part without a declared type becomes a `_`. The caller frees it.
// NULL if a part can't be consumed.
static ast_t* consume_assign_target(pass_opt_t* opt, ast_t* declared)
{
  if((ast_id(declared) == TK_INFERTYPE) ||
    (ast_id(declared) == TK_DONTCARETYPE))
    return ast_from(declared, TK_DONTCARETYPE);

  if((ast_id(declared) != TK_TUPLETYPE) || !has_undeclared_part(declared))
  {
    ast_t* consumed = consume_binding_type(declared, opt);
    return (consumed == declared) ? ast_dup(declared) : consumed;
  }

  ast_t* target = ast_from(declared, TK_TUPLETYPE);

  for(ast_t* elem = ast_child(declared); elem != NULL; elem = ast_sibling(elem))
  {
    ast_t* consumed = consume_assign_target(opt, elem);

    if(consumed == NULL)
    {
      ast_free_unattached(target);
      return NULL;
    }

    ast_append(target, consumed);
  }

  return target;
}

bool param_types_dont_combine(pass_opt_t* opt, ast_t* type, ast_t* consumed)
{
  return (ast_id(type) == TK_ISECTTYPE) &&
    ((consumed == NULL) || !isect_types_valid(consumed, opt));
}

// A TK_ISECTTYPE of the members of the intersection `type`, each consumed. NULL
// if one of them can't be.
static ast_t* consume_members(ast_t* type, pass_opt_t* opt)
{
  ast_t* members = ast_from(type, TK_ISECTTYPE);

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    ast_t* member = consume_type(c, TK_NONE, false, NULL, opt);

    if(member == NULL)
    {
      ast_free_unattached(members);
      return NULL;
    }

    ast_append(members, (member == c) ? ast_dup(c) : member);
  }

  return members;
}

// The one type that takes what each member of `type` takes, the type of a
// parameter. NULL if `type` isn't an intersection, or if there is no such type.
// The methods of a union can take types that only become the same type, or a
// `val` and a `box` of one, with the type arguments of the call. Nothing has
// combined those when the arguments are checked, and a struct doesn't fit an
// intersection. The caller frees the result.
static ast_t* combine_param_type(pass_opt_t* opt, ast_t* type)
{
  if(ast_id(type) != TK_ISECTTYPE)
    return NULL;

  size_t count = ast_childcount(type);
  size_t size = count * sizeof(ast_t*);
  ast_t** members = (ast_t**)ponyint_pool_alloc_size(size);
  size_t i = 0;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    members[i++] = c;

  ast_t* combined;
  type_intersect_all(opt, ISECT_OF_PARAMS, members, count, &combined);
  ponyint_pool_free_size(size, members);

  if((combined != NULL) && (ast_id(combined) != TK_NOMINAL) &&
    (ast_id(combined) != TK_TYPEALIASREF) && (ast_id(combined) != TK_ARROW))
  {
    ast_free_unattached(combined);
    return NULL;
  }

  // The scope of the result can be `type`.
  if(combined != NULL)
    ast_set_scope(combined, NULL);

  return combined;
}

// The type that the taker of the value of `control` checks it against, when the
// value goes to a declared type. Without `through_control`, only sequences that
// end in `control` and branches of other iftypes can be between `control` and
// the taker. With `through_control`, the value can also go through other
// control-flow expressions, and through a `break` to its loop. If it does, the
// type has only the narrowings of the iftypes around the outermost of those
// expressions. Otherwise it has the narrowings of all the iftypes around
// `control`. When `call` is non-NULL, sets `*call` to the call (TK_CALL or
// TK_FFICALL) that the value is an argument of, or to NULL if it isn't an
// argument. When `call_target` is non-NULL, sets `*call_target` from
// find_antecedent_type_with_ffi. When `out_narrow_from` is non-NULL, sets
// `*out_narrow_from` to the node whose enclosing iftype narrowings apply to
// the returned target, or to NULL when returning NULL. Returns NULL if the
// value doesn't go to a declared type, if it is an FFI argument without a
// declared fixed positional parameter, or if the taker consumes the declared
// type and the declared type can't be consumed. The caller frees the result.
//
// With `members`, the result is also NULL if the value is an argument of a
// TK_CALL and param_types_dont_combine holds for the declared type. Then
// `*members` is a TK_ISECTTYPE of the members of the declared type, each
// consumed, or NULL if one of them can't be. The value has to fit each of them.
// `*members` is NULL in every other case. The caller frees it.
static ast_t* control_declared_target(pass_opt_t* opt, ast_t* control,
  bool partial, bool through_control, ast_t** call,
  antecedent_call_target_t* call_target, ast_t** members,
  ast_t** out_narrow_from)
{
  if(members != NULL)
    *members = NULL;

  if(call != NULL)
    *call = NULL;

  if(call_target != NULL)
    *call_target = ANTECEDENT_TARGET_NONE;

  if(out_narrow_from != NULL)
    *out_narrow_from = NULL;

  ast_t* value = control;
  ast_t* taker = ast_parent(value);
  ast_t* narrow_from = control;

  while(taker != NULL)
  {
    token_id id = ast_id(taker);

    if((id == TK_SEQ) && (ast_childlast(taker) == value))
    {
      value = taker;
      taker = ast_parent(value);
      continue;
    }

    if(((id == TK_IFTYPE) && (ast_childidx(taker, 2) == value)) ||
      (id == TK_IFTYPE_SET))
    {
      value = taker;
      taker = ast_parent(value);
      continue;
    }

    if(!through_control)
      break;

    if(id == TK_BREAK)
    {
      ast_t* loop = break_value_loop(taker);

      if(loop == NULL)
        return NULL;

      narrow_from = loop;
      value = loop;
      taker = ast_parent(value);
      continue;
    }

    bool step = false;

    switch(id)
    {
      case TK_CASES:
        step = true;
        break;

      case TK_IFDEF:
        step = (value == ast_childidx(taker, 1)) ||
          (value == ast_childidx(taker, 2));
        break;

      case TK_IF:
      case TK_WHILE:
      case TK_REPEAT:
      case TK_MATCH:
      case TK_CASE:
      case TK_TRY:
      case TK_TRY_NO_CHECK:
      case TK_DISPOSING_BLOCK:
        step = gets_expected_type(taker, value);
        break;

      default:
        break;
    }

    if(!step)
      break;

    narrow_from = taker;
    value = taker;
    taker = ast_parent(value);
  }

  if(taker == NULL)
    return NULL;

  // An element of an array literal is in a TK_SEQ with the other elements. In
  // any other TK_SEQ, the value isn't the last, and the program discards it.
  if((ast_id(taker) == TK_SEQ) && (ast_id(ast_parent(taker)) == TK_ARRAY))
    taker = ast_parent(taker);

  // The iftypes between `narrow_from` and `stop` narrow the type. A `return`
  // is checked against the result type as each iftype around it narrows it.
  ast_t* stop = taker;
  bool consumed = true;
  ast_t* taker_call = NULL;

  switch(ast_id(taker))
  {
    case TK_ASSIGN:
      if(ast_childidx(taker, 1) != value)
        return NULL;
      break;

    case TK_PARAM:
    case TK_LAMBDACAPTURE:
    case TK_ARRAY:
      break;

    case TK_POSITIONALARGS:
    case TK_NAMEDARG:
    case TK_UPDATEARG:
    {
      taker_call = ast_parent(taker);

      if(ast_id(taker) != TK_POSITIONALARGS)
        taker_call = ast_parent(taker_call);

      if((ast_id(taker_call) != TK_CALL) &&
        ((ast_id(taker) != TK_POSITIONALARGS) ||
          (ast_id(taker_call) != TK_FFICALL)))
        return NULL;

      if(call != NULL)
        *call = taker_call;

      break;
    }

    case TK_RETURN:
      stop = opt->check.frame->method_body;
      consumed = false;
      break;

    case TK_FUN:
      consumed = false;
      break;

    default:
      return NULL;
  }

  // The value of a field assignment must fit the field's declared type.
  ast_t* owner = NULL;
  ast_t* declared = (ast_id(taker) == TK_ASSIGN) ?
    (owner = assign_target_type(ast_child(taker))) :
    find_antecedent_type_with_ffi(opt, control, &owner, call_target);

  if((declared == NULL) || is_typecheck_error(declared) ||
    (partial ? !has_declared_part(declared) : has_undeclared_part(declared)))
  {
    ast_free_unattached(owner);
    return NULL;
  }

  if((taker_call != NULL) && (ast_id(taker_call) == TK_CALL))
  {
    ast_t* combined = combine_param_type(opt, declared);

    if(combined != NULL)
    {
      ast_free_unattached(owner);
      owner = combined;
      declared = combined;
    }
  }

  ast_t* target;

  if(!consumed)
    target = ast_dup(declared);
  else if(ast_id(taker) == TK_ASSIGN)
    target = consume_assign_target(opt, declared);
  else
    target = consume_type(declared, TK_NONE, false, NULL, opt);

  if(target == declared)
    target = ast_dup(declared);

  if((members != NULL) && (taker_call != NULL) &&
    (ast_id(taker_call) == TK_CALL) &&
    param_types_dont_combine(opt, declared, target))
  {
    ast_free_unattached(target);
    target = NULL;
    *members = consume_members(declared, opt);
  }

  // The copy's scope can point into `owner`.
  if(target != NULL)
    ast_set_scope(target, NULL);

  ast_free_unattached(owner);

  if(target != NULL)
    control_narrow_by_enclosing_iftypes(target, narrow_from, stop);

  if((members != NULL) && (*members != NULL))
    control_narrow_by_enclosing_iftypes(*members, narrow_from, stop);

  if((out_narrow_from != NULL) && (target != NULL))
    *out_narrow_from = narrow_from;

  return target;
}

// How a value must fit the declared type of its taker. `call` is as
// control_declared_target sets it.
static control_fit_t fit_for_taker(pass_opt_t* opt, ast_t* call)
{
  if(call == NULL)
    return CONTROL_FIT_NORMAL;

  if(ast_id(call) == TK_FFICALL)
    return CONTROL_FIT_FFI;

  return is_bare_call(opt, call) ? CONTROL_FIT_BARE : CONTROL_FIT_NORMAL;
}

// As fit_for_taker, for the types in `members` from control_declared_target.
static control_fit_t fit_for_member(pass_opt_t* opt, ast_t* call)
{
  return is_bare_call(opt, call) ? CONTROL_FIT_BARE_MEMBER :
    CONTROL_FIT_MEMBER;
}

typedef enum members_fit_t
{
  // `control` isn't an argument of a call on a union whose members take types
  // that can't be combined, or one of those types can't be consumed.
  MEMBERS_NONE,
  MEMBERS_FIT,
  MEMBERS_DONT_FIT
} members_fit_t;

// Whether each branch of `control`, an iftype, fits each of the types that the
// members of a union take (`members` from control_declared_target). If not,
// adds to `errorf` why.
static members_fit_t iftype_fits_members(pass_opt_t* opt, ast_t* control,
  errorframe_t* errorf)
{
  pony_assert(ast_id(control) == TK_IFTYPE_SET);

  ast_t* call;
  ast_t* members;
  ast_t* target = control_declared_target(opt, control, false, false, &call,
    NULL, &members, NULL);
  ast_free_unattached(target);

  if(members == NULL)
    return MEMBERS_NONE;

  bool ok = true;

  for(ast_t* m = ast_child(members); ok && (m != NULL); m = ast_sibling(m))
    ok = iftype_fits(opt, control, m, fit_for_member(opt, call), errorf);

  ast_free_unattached(members);
  return ok ? MEMBERS_FIT : MEMBERS_DONT_FIT;
}

typedef struct post_recovery_ctx_t
{
  ast_t* control;
  ast_t* cache_pos;
  ast_t* outer;
  ast_t* target;
  bool bare_arg;
  bool consume;
  bool try_only;
  ast_t* result;
  ast_t* resolved;
  bool want_resolved;
  bool unrecovered_mismatch;
  bool recovered_any;
  bool consumed_any;
  bool had_error;
  newref_target_cache_t target_cache;
} post_recovery_ctx_t;

static bool collect_post_recovery_branch(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* raw_ctx)
{
  (void)narrowing_store;
  post_recovery_ctx_t* ctx = (post_recovery_ctx_t*)raw_ctx;

  if(branch_is_ignored(opt, branch))
    return true;

  ast_t* inner = control_of_value(branch, opt);

  if(inner != NULL)
  {
    ast_t* saved_outer = ctx->outer;
    ctx->outer = value_outer(inner, saved_outer);
    bool ok = for_each_control_branch(opt, inner, collect_post_recovery_branch,
      ctx);
    ctx->outer = saved_outer;
    return ok;
  }

  ast_t* branch_type = ast_type(branch);

  if(is_typecheck_error(branch_type))
    return false;

  ast_t* value = branch_value(branch);
  ast_t* recovered = NULL;

  if(ctx->target != NULL)
  {
    ast_t* target_pos = (ctx->outer != NULL) ? ctx->outer : value;
    newref_target_cache_t* cache =
      ((ctx->cache_pos != NULL) && (ctx->outer == ctx->cache_pos)) ?
        &ctx->target_cache : NULL;
    bool indet_err = false;
    ast_t* branch_resolved = NULL;
    recovered = recovered_newref_type_cached(ctx->target, target_pos, value,
      !ctx->try_only, &indet_err, NULL, cache,
      (ctx->want_resolved && !ctx->unrecovered_mismatch &&
        (ctx->resolved == NULL)) ? &branch_resolved : NULL,
      opt);

    if(branch_resolved != NULL)
      ctx->resolved = branch_resolved;

    if(!ctx->try_only && indet_err)
    {
      ctx->had_error = true;
      return false;
    }
  }

  ast_t* consumed = ctx->consume ?
    consumed_value_type(opt, value, NULL) : NULL;
  pony_assert((recovered == NULL) || (consumed == NULL));
  ast_t* changed = (recovered != NULL) ? recovered : consumed;
  ast_t* inside = (changed != NULL) ? changed : branch_type;
  ast_t* outside = type_at_outer(opt, inside, value, ctx->control);

  if(outside != changed)
    ast_free_unattached(changed);

  if(outside == NULL)
    return false;

  if(recovered != NULL)
  {
    ctx->recovered_any = true;
  } else if(ctx->want_resolved && !ctx->unrecovered_mismatch &&
    (ctx->target != NULL) &&
    !value_type_fits(outside, ctx->target, ctx->bare_arg, NULL, opt)) {
    ctx->unrecovered_mismatch = true;
  }

  if(consumed != NULL)
    ctx->consumed_any = true;

  ctx->result = type_union_owned(opt, ctx->result, outside);
  return true;
}

// Computes the type that `control` has after replacing recoverable
// constructor-call leaves with their recovered types under `target` evaluated
// at `outer` (or `control` if `outer` is NULL): the union of the types that
// its values have outside of `control` and the iftypes in it. If `target` is
// NULL, no leaf recovers. Sets `*recovered_any` when at least one leaf
// recovered. Ignores a branch that has no type because an error is already
// reported. When `try_only` is false and a constructor-call leaf has an
// indeterminate target, reports a compile error, sets `*had_error` (when
// non-NULL) to true, and returns NULL. When `out_resolved` is non-NULL,
// initializes `*out_resolved` to NULL and, if returning non-NULL after
// recovering at least one leaf for a resolved target and every non-recovered
// value-producing branch already fits `target` (under `bare_arg`), stores that
// resolved target in `*out_resolved`. Returns NULL if no branch produces a
// value or if any other branch has no such type. The caller frees the result
// and `*out_resolved` with ast_free_unattached.
static ast_t* post_recovery_type(pass_opt_t* opt, ast_t* control,
  ast_t* outer, ast_t* target, bool bare_arg, bool try_only,
  bool* recovered_any, bool* had_error, ast_t** out_resolved)
{
  if(out_resolved != NULL)
    *out_resolved = NULL;

  ast_t* target_outer = (outer != NULL) ? outer : control;
  post_recovery_ctx_t ctx = {
    .control = control,
    .cache_pos = target_outer,
    .outer = target_outer,
    .target = target,
    .bare_arg = bare_arg,
    .try_only = try_only,
    .want_resolved = out_resolved != NULL,
    .target_cache = { NEWREF_TARGET_UNCHECKED, NULL }
  };

  bool ok = for_each_control_branch(opt, control, collect_post_recovery_branch,
    &ctx);
  newref_target_cache_free(&ctx.target_cache);

  if(!ok)
  {
    if(ctx.had_error && (had_error != NULL))
      *had_error = true;

    ast_free_unattached(ctx.resolved);
    ast_free_unattached(ctx.result);
    return NULL;
  }

  if((out_resolved != NULL) && !ctx.unrecovered_mismatch)
    *out_resolved = ctx.resolved;
  else
    ast_free_unattached(ctx.resolved);

  *recovered_any = ctx.recovered_any;
  return ctx.result;
}

// consumed_value_type for the control-flow expression `control`.
static ast_t* consumed_control_type(pass_opt_t* opt, ast_t* control,
  ast_t* target)
{
  ast_t* outer = value_outer(control, NULL);
  post_recovery_ctx_t ctx = {
    .control = control,
    .cache_pos = outer,
    .outer = outer,
    .target = target,
    .consume = true,
    .try_only = true,
    .target_cache = { NEWREF_TARGET_UNCHECKED, NULL }
  };

  bool ok = for_each_control_branch(opt, control, collect_post_recovery_branch,
    &ctx);
  newref_target_cache_free(&ctx.target_cache);

  if(ok && ctx.consumed_any)
    return ctx.result;

  ast_free_unattached(ctx.result);
  return NULL;
}

// The type that `control` has after a `recover` lifts each member of `type`,
// the union that is the type of `control`. The value of `control` has to be the
// result of that `recover`, or an element of a tuple that is. The lift is safe
// here because no code can use the value with the lifted type before the
// `recover` ends. NULL if there is no such `recover`, if it can't lift a
// member, if the lifted type isn't valid for `control`, or if the value is in a
// tuple and the `recover` isn't to val, box or tag. If there is such a
// `recover` and the result is NULL, adds the reason to `why`. The caller owns
// the result.
static ast_t* type_after_recover(pass_opt_t* opt, ast_t* control, ast_t* type,
  errorframe_t* why)
{
  bool in_tuple = false;
  bool aliased = false;
  ast_t* recover = control;

  while(ast_id(recover) != TK_RECOVER)
  {
    if(code_runs_after(opt, recover))
      aliased = true;

    recover = antecedent_parent(recover, false);

    if(recover == NULL)
      return NULL;

    if(ast_id(recover) == TK_TUPLE)
      in_tuple = true;
  }

  token_id cap = ast_id(ast_child(recover));
  ast_t* result = NULL;

  for(ast_t* member = ast_child(type); member != NULL;
    member = ast_sibling(member))
  {
    // Code that runs before the `recover` ends can keep an alias of the value.
    ast_t* from = aliased ? alias_keep_ephemeral(member, opt) : member;
    ast_t* lifted = (from != NULL) ?
      recover_type(from, cap, control, opt) : NULL;

    if(lifted == NULL)
    {
      ast_error_frame(why, recover, "%s can't recover to this capability",
        ast_print_type((from != NULL) ? from : member, opt->strtab));
      ast_free_unattached(from);
      ast_free_unattached(result);
      return NULL;
    }

    if(lifted != from)
      ast_free_unattached(from);

    result = type_union_owned(opt, result, lifted);
  }

  if(!control_type_members_ok(opt, control, result, false))
  {
    ast_error_frame(why, recover, "after this `recover`, the type would be %s",
      ast_print_type(result, opt->strtab));
    ast_free_unattached(result);
    return NULL;
  }

  // If expr_recover lifts one element of a tuple to iso or trn, it can't lift
  // another. Nothing records that an element was lifted here, so expr_recover
  // would also lift an alias of that element. Then two references would have
  // capabilities that can't exist together.
  if(in_tuple && (cap != TK_VAL) && (cap != TK_BOX) && (cap != TK_TAG))
  {
    ast_error_frame(why, recover, "the value is in a tuple, so only "
      "`recover val`, `recover box` or `recover tag` can give its struct "
      "branches the same capability");
    ast_free_unattached(result);
    return NULL;
  }

  return result;
}

bool control_is_elseif(ast_t* control)
{
  if(ast_id(control) == TK_IFTYPE_SET)
    return iftype_is_elseif(control);

  ast_t* outer = ast_parent(control);
  return ((ast_id(control) == TK_IF) || (ast_id(control) == TK_IFDEF)) &&
    (outer != NULL) &&
    ((ast_id(outer) == TK_IF) || (ast_id(outer) == TK_IFDEF)) &&
    (ast_childidx(outer, 2) == control);
}

bool control_union_decided(pass_opt_t* opt, ast_t* control)
{
  ast_t* type = ast_type(control);

  if((type == NULL) || !type_union_is_undecided(type) ||
    !is_result_needed(control, opt))
    return true;

  // The branches of an elseif are branches of the whole control structure, and
  // another one of those can make both types redundant.
  if(control_is_elseif(control))
    return true;

  // An intersection that isn't valid has an error where it's written, and can
  // be what the compiler can't decide on.
  if(!isect_types_valid(type, opt))
    return true;

  report_undecided_union(opt, control, "type of this expression",
    "give the values of its branches the same type first", type);
  return false;
}

bool control_value_type_ok(pass_opt_t* opt, ast_t* control)
{
  ast_t* type = ast_type(control);

  if(type == NULL)
    return true;

  // If ponyc can't decide whether bare lambdas have the same type, each of them
  // can still fit the type that an iftype goes to.
  if(!is_bare_union(opt, type) && !control_union_decided(opt, control))
    return false;

  if(ast_id(type) == TK_LITERAL)
  {
    type = ast_type(type);

    if((type == NULL) || control_type_members_ok(opt, control, type, false))
      return true;

    if(ast_id(control) == TK_IFTYPE_SET)
    {
      antecedent_call_target_t call_target = ANTECEDENT_TARGET_NONE;
      ast_t* target = control_declared_target(opt, control, false, false, NULL,
        &call_target, NULL, NULL);

      if((target != NULL) || (call_target != ANTECEDENT_TARGET_NONE))
      {
        ast_free_unattached(target);
        return true;
      }
    }

    return control_type_members_ok(opt, control, type, true);
  }

  if(control_type_members_ok(opt, control, type, false))
    return true;

  union_member_t kind;
  bool other;
  errorframe_t why = NULL;
  typeexpr_forbidden_member(type, opt, &kind, &other);

  if((ast_id(type) == TK_UNIONTYPE) && (kind == UNION_MEMBER_STRUCT))
  {
    ast_t* recovered = type_after_recover(opt, control, type, &why);

    if(recovered != NULL)
    {
      ast_settype(control, recovered);
      return true;
    }
  }

  if(ast_id(control) == TK_IFTYPE_SET)
  {
    switch(iftype_fits_members(opt, control, &why))
    {
      case MEMBERS_NONE:
        break;

      case MEMBERS_FIT:
        iftype_mark_declared_target(control);
        return true;

      case MEMBERS_DONT_FIT:
        report_forbidden_member(opt, control, type, kind, &why);
        return false;
    }
  }

  ast_t* call = NULL;
  ast_t* target_outer = NULL;
  antecedent_call_target_t call_target = ANTECEDENT_TARGET_NONE;
  ast_t* target = (ast_id(control) == TK_IFTYPE_SET) ?
    control_declared_target(opt, control, false, false, &call, &call_target,
      NULL, NULL) :
    NULL;

  // Whether `control` is an iftype with only sequences and other iftypes
  // between it and a declared type.
  bool by_branch = (target != NULL);

  if(!by_branch && (control_of_value(control, opt) == control) &&
    (kind == UNION_MEMBER_STRUCT) && !other)
  {
    target = control_declared_target(opt, control, false, true, &call,
      &call_target, NULL, &target_outer);

    if((target != NULL) && (call != NULL) &&
      ((ast_id(call) == TK_FFICALL) || call_is_partial_app(opt, call)))
    {
      ast_free_unattached(target);
      target = NULL;
    }
  }

  if(target == NULL)
  {
    // Once the call has its type arguments, control_finish_arg checks this
    // again.
    if(call_target >= ANTECEDENT_TARGET_UNINFERRED)
      return true;

    report_forbidden_member(opt, control, type, kind, &why);
    return false;
  }

  control_fit_t fit = fit_for_taker(opt, call);
  ast_t* post = NULL;
  bool ok = false;
  bool try_only = (call_target >= ANTECEDENT_TARGET_UNINFERRED);
  bool had_error = false;

  if(by_branch)
  {
    control_value_fit_t fit_res = control_retype_to_fit_ex(opt, control,
      target, fit, try_only, &why);

    if(fit_res == CONTROL_VALUE_FIT_OK)
    {
      ok = true;
      iftype_mark_declared_target(control);
    } else if(fit_res == CONTROL_VALUE_FIT_ERROR) {
      had_error = true;
    }
  } else {
    // A declared type doesn't let this expression form a struct union, but the
    // union can go away when the constructor calls in its branches are
    // recovered for that type.
    bool recovered_any = false;
    ast_t* resolved = NULL;
    post = post_recovery_type(opt, control, target_outer, target,
      fit == CONTROL_FIT_BARE, try_only, &recovered_any, &had_error,
      &resolved);

    if(recovered_any && (post != NULL))
    {
      if(!control_type_members_ok(opt, control, post, false))
      {
        // Report the union that recovery leaves. The type of `control` can be
        // from before a control expression in it was recovered.
        type = post;
      }
      else if(newref_recovered_fits(post, target, resolved,
        fit == CONTROL_FIT_BARE, &why, opt))
      {
        ast_settype(control, post);
        ok = true;
      }
    }

    ast_free_unattached(resolved);
  }

  ast_free_unattached(target);

  if(ok)
    return true;

  if(had_error)
  {
    errorframe_discard(&why);
    ast_free_unattached(post);
    return false;
  }

  // Until the call has its type arguments, `target` leaves out the methods that
  // name a type parameter in this parameter. The constructor calls can still be
  // recovered for the types that those take. control_finish_arg checks this
  // again.
  if(call_target >= ANTECEDENT_TARGET_UNINFERRED)
  {
    errorframe_discard(&why);
    ast_free_unattached(post);
    return true;
  }

  report_forbidden_member(opt, control, type, kind, &why);
  ast_free_unattached(post);
  return false;
}

static bool finish_arg_branch_cb(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* ctx)
{
  (void)narrowing_store;
  (void)ctx;

  return control_finish_arg(opt, branch);
}

bool control_finish_arg(pass_opt_t* opt, ast_t* arg)
{
  ast_t* control = control_of_value(arg, opt);

  if(control == NULL)
    return true;

  if(!for_each_control_branch(opt, control, finish_arg_branch_cb, NULL))
    return false;

  ast_t* type = ast_type(control);

  if((type == NULL) || control_type_members_ok(opt, control, type, false))
    return true;

  if(!control_value_type_ok(opt, control))
  {
    ast_settype(control, ast_from(control, TK_ERRORTYPE));
    return false;
  }

  pony_assert(control_type_members_ok(opt, control, ast_type(control), false) ||
    iftype_used_declared_target(control));

  // The sequences around `control` still have the type it had before.
  retype_path(opt, arg, control, ast_type(control), CONTROL_FIT_NORMAL);
  return true;
}

// `type`, the type of `value` in the then branch of the iftype `owner`, written
// for use outside the branch. A part that has no type outside becomes the
// matching part of `target`, if it fits that in the branch. `value` is NULL for
// a part of the branch's value. The caller frees the result. NULL if a part has
// no type and doesn't fit. If `errorf` isn't NULL, it says why then, unless the
// matching part of `target` has no declared type. `*fault` is then as for
// typeparam_write_outside of the part of `type` that has no type.
static ast_t* write_as_declared(pass_opt_t* opt, ast_t* type, ast_t* owner,
  ast_t* value, ast_t* target, control_fit_t fit, bool try_only,
  bool* had_error, errorframe_t* errorf, leaving_fault_t* fault)
{
  ast_t* written = typeparam_write_outside(type, owner, fault, opt);

  if((written != NULL) || (ast_id(target) == TK_DONTCARETYPE))
    return written;

  if(ast_id(target) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(target);

    if(unfolded == NULL)
      return NULL;

    written = write_as_declared(opt, type, owner, value, unfolded, fit,
      try_only, had_error, errorf, fault);
    ast_free_unattached(unfolded);
    return written;
  }

  // Only for a tuple, so that two recursive aliases aren't unfolded forever.
  if((ast_id(type) == TK_TYPEALIASREF) && (ast_id(target) == TK_TUPLETYPE))
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return NULL;

    written = write_as_declared(opt, unfolded, owner, value, target, fit,
      try_only, had_error, errorf, fault);
    ast_free_unattached(unfolded);
    return written;
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      ast_t* part = write_as_declared(opt, child, owner, NULL, target, fit,
        try_only, had_error, errorf, fault);

      if(part == NULL)
      {
        ast_free_unattached(written);
        return NULL;
      }

      written = type_union_owned(opt, written, part);
    }

    return written;
  }

  if((ast_id(type) == TK_TUPLETYPE) && (ast_id(target) == TK_UNIONTYPE))
  {
    // Why the tuple doesn't fit one member isn't why it has no type.
    leaving_fault_t member_fault = LEAVING_FAULT_NONE;

    for(ast_t* child = ast_child(target); child != NULL;
      child = ast_sibling(child))
    {
      written = write_as_declared(opt, type, owner, value, child, fit, true,
        NULL, NULL, &member_fault);

      if(written != NULL)
        return written;
    }
  }

  if((ast_id(type) == TK_TUPLETYPE) && (ast_id(target) == TK_TUPLETYPE) &&
    (ast_childcount(type) == ast_childcount(target)))
  {
    written = ast_from(type, TK_TUPLETYPE);
    ast_t* elem_target = ast_child(target);

    for(ast_t* elem = ast_child(type); elem != NULL; elem = ast_sibling(elem))
    {
      ast_t* part = write_as_declared(opt, elem, owner, NULL, elem_target, fit,
        try_only, had_error, errorf, fault);

      if(part == NULL)
      {
        ast_free_unattached(written);
        return NULL;
      }

      ast_append(written, part);
      elem_target = ast_sibling(elem_target);
    }

    return written;
  }

  if(has_undeclared_part(target))
    return NULL;

  // The condition holds in the branch, so the target has its narrowings there.
  ast_t* narrowed = branch_target(target, typeparam_narrowing_store(owner),
    NULL);

  // A part of the value has no expression of its own, so the branch is where
  // the constraints have to make it fit.
  if(branch_value_fits(opt, value, type, narrowed, fit, NULL, try_only,
    had_error, NULL, errorf) || ((value == NULL) &&
    (fits_by_constraints(type, narrowed, ast_childidx(owner, 2), NULL, opt) ==
      GUARD_REL_YES)))
    written = ast_dup(target);

  if(narrowed != target)
    ast_free_unattached(narrowed);

  return written;
}

#define TOO_LARGE_VALUE \
  "the type of this value outside the iftype is too large to work out: %s"

// Why a value isn't known to fit the declared type.
typedef enum
{
  DECL_FIT_NO,
  DECL_FIT_UNDECIDED,
  DECL_FIT_TOO_LARGE
} decl_fit_t;

static ast_t* iftype_write_branch_type_impl(pass_opt_t* opt, ast_t* type,
  ast_t* owner, ast_t* value, ast_t* result, bool allow_declared, bool report,
  bool* used_declared)
{
  leaving_fault_t fault = LEAVING_FAULT_NONE;
  ast_t* written = typeparam_write_outside(type, owner, &fault, opt);

  // write_as_declared changes `fault` to that of a part.
  bool unknown = leaving_type_unknown(&fault);

  if(written != NULL)
    return written;

  if(!is_result_needed(result, opt))
    return typeparam_write_parents(type, owner);

  // A `break` value goes to a loop, not to where the iftype's value goes.
  errorframe_t why = NULL;
  decl_fit_t fit = DECL_FIT_NO;
  ast_t* call = NULL;
  ast_t* members = NULL;
  antecedent_call_target_t call_target = ANTECEDENT_TARGET_NONE;
  ast_t* target = (allow_declared && (ast_id(result) == TK_IFTYPE_SET)) ?
    control_declared_target(opt, ast_parent(owner), true, false, &call,
      &call_target, &members, NULL) : NULL;

  // Two kinds of parameters don't replace a type that isn't known:
  // - One whose type argument the call still has to infer. In a call of the
  //   current method, that type parameter can even be the one that the iftype
  //   narrows, so that every value fits.
  // - One of a partial application, because the bound value keeps its own type.
  if(unknown && (call != NULL) &&
    ((call_target >= ANTECEDENT_TARGET_UNINFERRED) ||
      call_is_partial_app(opt, call)))
  {
    ast_free_unattached(target);
    ast_free_unattached(members);
    target = NULL;
    members = NULL;
  }

  if(members != NULL)
  {
    ast_t* leaf = branch_value(value);
    control_fit_t fit = fit_for_member(opt, call);
    bool try_only = !report || (call_target >= ANTECEDENT_TARGET_UNINFERRED);
    bool ok = true;

    for(ast_t* m = ast_child(members); ok && (m != NULL); m = ast_sibling(m))
    {
      // The condition holds in the branch, so `m` has its narrowings there.
      ast_t* narrowed = branch_target(m, typeparam_narrowing_store(owner),
        NULL);
      errorframe_t* errorf = report ? &why : NULL;
      ok = branch_value_fits(opt, leaf, type, narrowed, fit, NULL, try_only,
          NULL, NULL, errorf) ||
        (iftype_fits_ex(opt, leaf, narrowed, fit, try_only, errorf) ==
          CONTROL_VALUE_FIT_OK);

      if(narrowed != m)
        ast_free_unattached(narrowed);
    }

    ast_free_unattached(members);

    if(ok)
    {
      if(used_declared != NULL)
        *used_declared = true;

      // The returned type isn't valid outside the branch. No value is converted
      // to it: the call either gives the iftype another type, or uses the type
      // of the branch that is taken (iftype_mark_taken_branch).
      return typeparam_write_parents(type, owner);
    }
  }

  if(target != NULL)
  {
    bool try_only = !report || (call_target >= ANTECEDENT_TARGET_UNINFERRED);
    bool had_error = false;
    written = write_as_declared(opt, type, owner, branch_value(value), target,
      fit_for_taker(opt, call), try_only, &had_error, report ? &why : NULL,
      &fault);

    if(had_error)
    {
      errorframe_discard(&why);
      ast_free_unattached(target);
      return NULL;
    }

    // The constraints can make the value fit, for example if they leave only
    // one type for a type parameter. For a control expression,
    // write_as_declared checks each branch by itself, without that. For another
    // value, this only finds out if ponyc can't tell.
    bool is_control = control_of_value(value, opt) != NULL;

    if((written == NULL) && leaving_type_undecided(&fault) &&
      !has_undeclared_part(target) && (is_control || report))
    {
      ast_t* narrowed = branch_target(target, typeparam_narrowing_store(owner),
        NULL);

      errorframe_t by_constraints = NULL;

      if(value_fits_by_constraints(opt, branch_value(value), type, narrowed,
        report ? &by_constraints : NULL))
      {
        written = ast_dup(target);
        errorframe_discard(&why);
      }
      else if(by_constraints != NULL)
      {
        // For a control expression, `why` only has the result for each branch.
        if(is_control || (why == NULL))
        {
          errorframe_discard(&why);
          why = by_constraints;
        } else {
          errorframe_discard(&by_constraints);
        }

        fit = DECL_FIT_UNDECIDED;
      }

      if(narrowed != target)
        ast_free_unattached(narrowed);
    }

    if((written == NULL) && leaving_type_unknown(&fault) && (why != NULL) &&
      (fit == DECL_FIT_NO))
    {
      // The condition holds in the branch, so the target has its narrowings
      // there.
      ast_t* narrowed = branch_target(target, typeparam_narrowing_store(owner),
        NULL);
      bool expansive = false;
      bool other = false;

      if(!is_subtype_noting_stops(type, narrowed, &expansive, &other, opt))
        fit = expansive ? DECL_FIT_UNDECIDED :
          other ? DECL_FIT_TOO_LARGE : DECL_FIT_NO;

      if(narrowed != target)
        ast_free_unattached(narrowed);
    }

    ast_free_unattached(target);

    if(written != NULL)
    {
      if(used_declared != NULL)
        *used_declared = true;

      return written;
    }
  }

  // The call has no type argument for the parameter yet. Once it has one, the
  // value can still fit the parameter's type.
  if(!unknown && (used_declared != NULL) &&
    (call_target >= ANTECEDENT_TARGET_UNINFERRED))
  {
    errorframe_discard(&why);
    ast_setflag(result, AST_FLAG_IFTYPE_WAITS);
    iftype_mark_declared_target(result);
    *used_declared = true;
    return typeparam_write_parents(type, owner);
  }

  if(!report)
    return NULL;

  if(leaving_type_unknown(&fault))
  {
    errorframe_t frame = NULL;

    // The value was compared with the declared type, so report that, and not
    // why the type outside isn't known. The comparison has a limit too.
    if(why != NULL)
    {
      ast_error_frame(&frame, value, (fit == DECL_FIT_UNDECIDED) ?
        "ponyc can't tell if this value fits the declared type" :
        (fit == DECL_FIT_TOO_LARGE) ? "the type of this value is too large to "
        "compare with the declared type" :
        "this value doesn't fit the declared type");
      errorframe_append(&frame, &why);
      errorframe_report(&frame, opt->check.errors);
      return NULL;
    }

    if(leaving_type_undecided(&fault))
    {
      leaving_error_undecided(opt, &frame, value, &fault);
      ast_error_frame(&frame, owner,
        "so ponyc can't tell which type the value has outside this iftype");
    } else {
      ast_error_frame(&frame, value, TOO_LARGE_VALUE, fault.limit);
      ast_error_frame(&frame, owner, "the type comes from this condition");
    }

    if(ast_id(result) == TK_IFTYPE_SET)
    {
      ast_error_frame(&frame, value,
        "give the iftype itself a declared type, as in `let x: T = "
        "iftype ...`. The type of an expression around the iftype, such as an "
        "`if` or a tuple, doesn't count");
    } else {
      ast_error_frame(&frame, value, UNKNOWN_TYPE_HELP);
    }

    errorframe_report(&frame, opt->check.errors);
    return NULL;
  }

  if(fault.reason == LEAVING_CAP)
  {
    typeparam_error_refused_cap(opt, NULL, value, value, "apply capability",
      "to", &fault.refused, NULL);
    errorframe_discard(&why);
    return NULL;
  }

  written = typeparam_write_parents(type, owner);
  errorframe_t frame = NULL;
  ast_error_frame(&frame, value,
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
  ast_error_frame(&frame, value,
    "outside the branch, its type is %s, which has a type argument outside "
    "its constraint", ast_print_type(written, opt->strtab));
  ast_error_frame(&frame, owner, "the type is valid in the branch because "
    "of this condition");
  errorframe_append(&frame, &why);
  errorframe_report(&frame, opt->check.errors);
  ast_free_unattached(written);
  return NULL;
}

ast_t* iftype_write_branch_type(pass_opt_t* opt, ast_t* type,
  ast_t* owner, ast_t* value, ast_t* result, bool report)
{
  bool used_declared = false;
  ast_t* written = iftype_write_branch_type_impl(opt, type, owner, value,
    result, true, report, &used_declared);

  if((written != NULL) && used_declared)
    iftype_mark_declared_target(result);

  return written;
}

ast_t* iftype_write_leaving(pass_opt_t* opt, ast_t* type, ast_t* from,
  ast_t* stop, ast_t* value, ast_t* result, bool allow_declared, bool report,
  bool* used_declared)
{
  ast_t* written = ast_dup(type);

  for(ast_t* p = typeparam_then_iftype(from, stop); p != NULL;
    p = typeparam_then_iftype(p, stop))
  {
    ast_t* outer = iftype_write_branch_type_impl(opt, written, p, value,
      result, allow_declared, report, used_declared);
    ast_free_unattached(written);

    if(outer == NULL)
      return NULL;

    written = outer;
  }

  return written;
}

typedef struct too_large_ctx_t
{
  ast_t* control;
  bool report;
} too_large_ctx_t;

// Returns false for a branch that has a value as in control_value_too_large.
static bool branch_not_too_large_cb(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* ctx)
{
  (void)narrowing_store;
  too_large_ctx_t* c = (too_large_ctx_t*)ctx;
  ast_t* type = ast_type(branch);

  if(ast_checkflag(branch, AST_FLAG_JUMPS_AWAY) || is_typecheck_error(type))
    return true;

  // The other part of a literal's type is the type of its other values.
  if(is_type_literal(type))
    type = ast_type(type);

  leaving_fault_t fault = LEAVING_FAULT_NONE;
  ast_t* written = (type != NULL) ? ast_dup(type) : NULL;

  for(ast_t* p = typeparam_then_iftype(branch, c->control);
    (written != NULL) && (p != NULL);
    p = typeparam_then_iftype(p, c->control))
  {
    ast_t* outer = typeparam_write_outside(written, p, &fault, opt);
    ast_free_unattached(written);
    written = outer;

    if(fault.reason != LEAVING_TOO_LARGE)
      continue;

    if(c->report)
    {
      ast_t* value = branch_value(branch);
      errorframe_t frame = NULL;
      ast_error_frame(&frame, value, TOO_LARGE_VALUE, fault.limit);
      ast_error_frame(&frame, p, "the type comes from this condition");
      ast_error_frame(&frame, c->control, "a number literal in this expression "
        "gets its type from the other values. You can give the literal a type, "
        "as in `U8(1)`");
      errorframe_report(&frame, opt->check.errors);
    }

    return false;
  }

  ast_free_unattached(written);
  return !control_value_too_large(opt, branch, c->report);
}

bool control_value_too_large(pass_opt_t* opt, ast_t* value, bool report)
{
  ast_t* control = control_of_value(value, opt);

  if(control == NULL)
    return false;

  too_large_ctx_t ctx = {control, report};
  return !for_each_control_branch(opt, control, branch_not_too_large_cb, &ctx);
}

// Whether `ast` is the value of a branch of another iftype, through any
// sequences that end in it.
static bool is_iftype_branch_value(ast_t* ast)
{
  ast_t* parent = ast_parent(ast);

  while((parent != NULL) && (ast_id(parent) == TK_SEQ) &&
    (ast_childlast(parent) == ast))
  {
    ast = parent;
    parent = ast_parent(ast);
  }

  return (parent != NULL) && ((ast_id(parent) == TK_IFTYPE_SET) ||
    ((ast_id(parent) == TK_IFTYPE) && (ast_childidx(parent, 2) == ast)));
}

bool iftype_is_elseif(ast_t* ast)
{
  ast_t* parent = ast_parent(ast);
  return (ast_id(ast) == TK_IFTYPE_SET) && (parent != NULL) &&
    (ast_id(parent) == TK_IFTYPE_SET);
}

// Why ponyc can't decide a part of the type of a value that leaves the iftype
// `owner`.
typedef struct part_fault_t
{
  ast_t* owner;
  leaving_fault_t fault;
  struct part_fault_t* next;
} part_fault_t;

static ast_t* write_parts_outside(pass_opt_t* opt, ast_t* type, ast_t* owner,
  ast_t* pattern, part_fault_t** undecided);

// As write_parts_outside with a `pattern`, for a `type` that isn't a tuple
// type, but can only stand for tuples in the branch, such as an `A` with the
// condition `A <: (U8, #read)`. This returns those tuples, each written for use
// outside, because an `A` says less about its elements there. NULL if `type`
// can be something else.
static ast_t* write_tuples_outside(pass_opt_t* opt, ast_t* type, ast_t* owner,
  ast_t* pattern, part_fault_t** undecided)
{
  ast_t* tuples = type_tuple_bound(opt, type);

  if(tuples == NULL)
    return NULL;

  ast_t* parts = NULL;

  if(ast_id(tuples) == TK_TUPLETYPE)
  {
    parts = write_parts_outside(opt, tuples, owner, pattern, undecided);
  } else {
    parts = ast_from(type, TK_UNIONTYPE);

    for(ast_t* t = ast_child(tuples); t != NULL; t = ast_sibling(t))
      ast_append(parts, write_parts_outside(opt, t, owner, pattern, undecided));
  }

  ast_free_unattached(tuples);
  return parts;
}

// `type`, the type of a value in the then branch of the iftype `owner`, written
// for use outside the branch as far as possible. A tuple element that has no
// type outside becomes a `_`. A type or an element that ponyc can't decide
// about becomes a TK_NONE. If `undecided` isn't NULL, this adds why to it, and
// the data of the TK_NONE is that entry. `pattern` is as for
// control_sibling_types. NULL if nothing of the type is left. The caller frees
// the result.
static ast_t* write_parts_outside(pass_opt_t* opt, ast_t* type, ast_t* owner,
  ast_t* pattern, part_fault_t** undecided)
{
  // An outer iftype can't change that.
  if(ast_id(type) == TK_NONE)
    return ast_dup(type);

  // Written as a whole, an element that is a type parameter would stay one,
  // also if the pattern takes it apart.
  bool apart = (pattern != NULL) && (ast_id(type) == TK_TUPLETYPE);

  if((pattern != NULL) && !apart)
  {
    ast_t* parts = write_tuples_outside(opt, type, owner, pattern, undecided);

    if(parts != NULL)
      return parts;
  }

  leaving_fault_t fault = LEAVING_FAULT_NONE;
  ast_t* written = apart ? NULL :
    typeparam_write_outside(type, owner, &fault, opt);

  if(written != NULL)
    return written;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if((unfolded != NULL) && (ast_id(unfolded) == TK_TUPLETYPE))
    {
      written = write_parts_outside(opt, unfolded, owner, pattern, undecided);
      ast_free_unattached(unfolded);
      return written;
    }

    ast_free_unattached(unfolded);
  }

  if(ast_id(type) != TK_TUPLETYPE)
  {
    if(!leaving_type_undecided(&fault))
      return NULL;

    ast_t* mark = ast_from(type, TK_NONE);

    if(undecided != NULL)
    {
      part_fault_t* part = POOL_ALLOC(part_fault_t);
      part->owner = owner;
      part->fault = fault;
      part->next = NULL;
      ast_setdata(mark, part);

      while(*undecided != NULL)
        undecided = &(*undecided)->next;

      *undecided = part;
    }

    return mark;
  }

  written = ast_from(type, TK_TUPLETYPE);

  ast_t* target = apart ? ast_child(pattern) : NULL;

  for(ast_t* elem = ast_child(type); elem != NULL; elem = ast_sibling(elem))
  {
    ast_t* inner = ((target != NULL) && has_undeclared_element(target)) ?
      target : NULL;
    ast_t* part = (ast_id(elem) == TK_DONTCARETYPE) ? NULL :
      write_parts_outside(opt, elem, owner, inner, undecided);
    target = (target != NULL) ? ast_sibling(target) : NULL;
    ast_append(written,
      (part != NULL) ? part : ast_from(elem, TK_DONTCARETYPE));
  }

  return written;
}

// Appends `type` to the union `types`, or frees it if the union has the same
// type already. Each literal is checked against each member, so duplicates cost
// time in an iftype with many branches.
static void add_type_once(ast_t* types, ast_t* type)
{
  for(ast_t* p = ast_child(types); p != NULL; p = ast_sibling(p))
  {
    if(type_assume_same(type, p, true))
    {
      ast_free(type);
      return;
    }
  }

  ast_append(types, type);
}

// How many array literals in `ast` are inside each other.
static size_t array_literal_depth(ast_t* ast)
{
  size_t depth = 0;

  for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
  {
    size_t child_depth = array_literal_depth(p);

    if(child_depth > depth)
      depth = child_depth;
  }

  return (ast_id(ast) == TK_ARRAY) ? depth + 1 : depth;
}

typedef struct sibling_types_t
{
  ast_t* control;

  // As for literal_drop_number_supertypes.
  size_t depth;

  // As for control_sibling_types.
  ast_t* pattern;

  // A union of the types so far.
  ast_t* types;
} sibling_types_t;

// Adds the type that `branch` has outside the control expression to the types
// in `ctx`. If the value of `branch` is a control expression, this adds the
// type of each of its branches. Leaves out a value with a literal that has no
// type yet, also when another part of the value has a type.
static bool add_branch_types(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* ctx)
{
  (void)narrowing_store;
  sibling_types_t* siblings = (sibling_types_t*)ctx;
  ast_t* type = ast_type(branch);

  if(ast_checkflag(branch, AST_FLAG_JUMPS_AWAY) || is_typecheck_error(type))
    return true;

  // The type of a control expression can have the declared type of what takes
  // its value in place of a branch's own type, and it joins the types of the
  // branches. A `recover` around it has that type too, and the capability of
  // the `recover` makes no difference for a number.
  ast_t* value = branch_value(branch);

  while(ast_id(value) == TK_RECOVER)
    value = branch_value(ast_childidx(value, 1));

  ast_t* inner = control_of_value(value, opt);

  if(inner != NULL)
  {
    // A nested control expression that may have no value gives no type to the
    // literals in the other branches. An elseif is part of this expression.
    ast_t* inner_type = ast_type(inner);

    if(is_type_literal(inner_type))
      inner_type = ast_type(inner_type);

    if((inner == branch) || !may_have_no_value(inner_type))
      for_each_control_branch(opt, inner, add_branch_types, siblings);

    return true;
  }

  if((type == NULL) || is_type_literal(type))
    return true;

  ast_t* written = ast_dup(type);

  for(ast_t* p = typeparam_then_iftype(branch, siblings->control);
    (p != NULL) && (written != NULL);
    p = typeparam_then_iftype(p, siblings->control))
  {
    ast_t* outer = write_parts_outside(opt, written, p, siblings->pattern,
      NULL);
    ast_free_unattached(written);
    written = outer;
  }

  if(written != NULL)
    written = literal_drop_number_supertypes(opt, written, siblings->depth);

  if(written != NULL)
    add_type_once(siblings->types, written);

  return true;
}

ast_t* control_sibling_types(pass_opt_t* opt, ast_t* control, ast_t* pattern)
{
  // Only a literal in an array literal looks at the element type of an Array.
  sibling_types_t siblings = {control, array_literal_depth(control), pattern,
    ast_from(control, TK_UNIONTYPE)};
  for_each_control_branch(opt, control, add_branch_types, &siblings);

  if(ast_child(siblings.types) != NULL)
    return siblings.types;

  ast_free_unattached(siblings.types);
  return NULL;
}

typedef struct undecided_parts_t
{
  ast_t* control;

  // The first value with such a part, the iftype that it leaves, and why ponyc
  // can't decide it. `value` is NULL if there is none.
  ast_t* value;
  ast_t* owner;
  leaving_fault_t fault;

  // As for control_sibling_types.
  ast_t* pattern;

  // Only a value for whose type this returns true counts.
  undecided_part_fn needs;
  void* env;
} undecided_parts_t;

// Replaces each undecided part of `*type`, from write_parts_outside, by a `_`,
// except the one for `keep`.
static void keep_undecided_part(ast_t** type, const part_fault_t* keep)
{
  if((ast_id(*type) == TK_NONE) && (ast_data(*type) != keep))
  {
    ast_replace(type, ast_from(*type, TK_DONTCARETYPE));
    return;
  }

  if((ast_id(*type) != TK_TUPLETYPE) && (ast_id(*type) != TK_UNIONTYPE))
    return;

  for(ast_t* part = ast_child(*type); part != NULL; part = ast_sibling(part))
    keep_undecided_part(&part, keep);
}

static bool add_undecided_parts(pass_opt_t* opt, ast_t* branch,
  ast_t* narrowing_store, void* ctx)
{
  (void)narrowing_store;
  undecided_parts_t* parts = (undecided_parts_t*)ctx;
  ast_t* type = ast_type(branch);

  if(ast_checkflag(branch, AST_FLAG_JUMPS_AWAY) || is_typecheck_error(type))
    return true;

  ast_t* inner = control_of_value(branch, opt);

  if(inner != NULL)
  {
    for_each_control_branch(opt, inner, add_undecided_parts, parts);
    return true;
  }

  if(is_type_literal(type))
    return true;

  ast_t* written = ast_dup(type);
  part_fault_t* faults = NULL;

  for(ast_t* p = typeparam_then_iftype(branch, parts->control);
    (written != NULL) && (p != NULL);
    p = typeparam_then_iftype(p, parts->control))
  {
    ast_t* outer = write_parts_outside(opt, written, p, parts->pattern,
      &faults);
    ast_free_unattached(written);
    written = outer;
  }

  part_fault_t* found = (written != NULL) ? faults : NULL;

  while(found != NULL)
  {
    ast_t* alone = ast_dup(written);
    keep_undecided_part(&alone, found);
    bool needed = parts->needs(opt, alone, parts->env);
    ast_free_unattached(alone);

    if(needed)
      break;

    found = found->next;
  }

  if((found != NULL) && (parts->value == NULL))
  {
    parts->value = branch_value(branch);
    parts->owner = found->owner;
    parts->fault = found->fault;
  }

  ast_free_unattached(written);

  while(faults != NULL)
  {
    part_fault_t* next = faults->next;
    POOL_FREE(part_fault_t, faults);
    faults = next;
  }

  return true;
}

bool control_report_undecided(pass_opt_t* opt, ast_t* control, ast_t* pattern,
  ast_t* literal, undecided_part_fn needs, void* env)
{
  undecided_parts_t parts;
  memset(&parts, 0, sizeof(undecided_parts_t));
  parts.control = control;
  parts.pattern = pattern;
  parts.needs = needs;
  parts.env = env;
  for_each_control_branch(opt, control, add_undecided_parts, &parts);

  if(parts.value == NULL)
    return false;

  // The value of a `break` has that error already, unless nothing uses it.
  for(ast_t* p = ast_parent(parts.value); (p != NULL) && (p != control);
    p = ast_parent(p))
  {
    if((ast_id(p) == TK_BREAK) && is_result_needed(ast_child(p), opt))
      return true;
  }

  errorframe_t frame = NULL;
  leaving_error_undecided(opt, &frame, parts.value, &parts.fault);
  ast_error_frame(&frame, parts.owner,
    "so ponyc can't tell which type the value has outside this iftype");
  ast_error_frame(&frame, literal, "the type of this number literal depends on "
    "that, because it comes from the other values. You can give the literal a "
    "type, as in `U8(1)`");
  errorframe_report(&frame, opt->check.errors);
  return true;
}

bool iftype_has_peer(ast_t* ast)
{
  while(true)
  {
    ast_t* parent = ast_parent(ast);

    switch(ast_id(parent))
    {
      case TK_IS:
      case TK_ISNT:
        return true;

      case TK_CASE:
        if(ast_child(parent) == ast)
          return true;

        if(!gets_expected_type(parent, ast))
          return false;
        break;

      case TK_SEQ:
        if(ast_childlast(parent) != ast)
          return false;
        break;

      case TK_BREAK:
        parent = break_value_loop(parent);

        if(parent == NULL)
          return false;
        break;

      case TK_IF:
      case TK_IFDEF:
      case TK_WHILE:
      case TK_REPEAT:
      case TK_MATCH:
      case TK_TRY:
      case TK_TRY_NO_CHECK:
      case TK_DISPOSING_BLOCK:
        if(!gets_expected_type(parent, ast))
          return false;
        break;

      case TK_IFTYPE:
      case TK_IFTYPE_SET:
      case TK_CASES:
      case TK_TUPLE:
      case TK_RECOVER:
        break;

      default:
        return false;
    }

    ast = parent;
  }
}

// The `pattern` of control_sibling_types for the iftype `ast`, which can be the
// value of a branch of another iftype.
static ast_t* pattern_for_iftype(ast_t* ast)
{
  ast_t* parent = ast_parent(ast);

  while((ast_id(parent) == TK_IFTYPE) || (ast_id(parent) == TK_IFTYPE_SET) ||
    ((ast_id(parent) == TK_SEQ) && (ast_childlast(parent) == ast)))
  {
    ast = parent;
    parent = ast_parent(ast);
  }

  if((ast_id(parent) != TK_ASSIGN) || (ast_childidx(parent, 1) != ast))
    return NULL;

  ast_t* type = ast_type(ast_child(parent));
  return ((type != NULL) && has_undeclared_element(type)) ? type : NULL;
}

bool expr_iftype(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_IFTYPE_SET);
  AST_GET_CHILDREN(ast, left_control, right);
  AST_GET_CHILDREN(left_control, sub, super, left);

  ast_t* type = NULL;

  if(!ast_checkflag(left, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(left)))
      return false;

    // The then branch's type can name the condition's narrowings, which hold
    // only inside the branch. The iftype's own type is written without them.
    // The then branch is the first branch added, so when its type isn't a
    // literal, the written type is the whole type so far.
    if(is_type_literal(ast_type(left)))
    {
      type = control_type_add_branch(opt, type, left);

      // A literal type's non-literal part is the type of the branch's other
      // values, which can name the narrowings too.
      ast_t* non_literal = ast_type(type);

      if(non_literal != NULL)
      {
        ast_t* written = iftype_write_branch_type(opt, non_literal,
          left_control, ast_childlast(left), ast, true);

        if(written == NULL)
        {
          ast_free_unattached(type);
          return false;
        }

        ast_settype(type, written);
      }
    } else {
      type = iftype_write_branch_type(opt, ast_type(left), left_control,
        ast_childlast(left), ast, true);

      if(type == NULL)
        return false;
    }
  }

  if(!ast_checkflag(right, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(right)))
    {
      ast_free_unattached(type);
      return false;
    }

    type = control_type_add_branch(opt, type, right);
  }

  if((type == NULL) && !check_code_after_jump(opt, ast))
    return false;

  ast_settype(ast, type);

  // All branches of the iftype that an elseif belongs to unify together.
  if(iftype_is_elseif(ast))
    return true;

  // Sibling unification does not apply per-branch iftype narrowings. Defer it
  // so enclosing coercion uses the narrowed target first and falls back to
  // siblings when that target gives no type for a literal.
  if(is_type_literal(type) && (ast_type(type) != NULL))
  {
    antecedent_call_target_t call_target = ANTECEDENT_TARGET_NONE;
    ast_t* target = control_declared_target(opt, ast, true, false, NULL,
      &call_target, NULL, NULL);

    if((target != NULL) || (call_target != ANTECEDENT_TARGET_NONE))
    {
      ast_free_unattached(target);
      // An argument that can give a type for a type parameter gets its own type
      // first, if all of its literals can get one from the other branches.
      return (call_target != ANTECEDENT_TARGET_INFERS) ||
        is_iftype_branch_value(ast) || literal_unify_iftype(ast, opt);
    }
  }

  return literal_unify_control(ast, pattern_for_iftype(ast), opt);
}

// Returns `ok`, the result of the check of `loop`, unless an error leaves a
// literal in the loop's type. After an error in a `break` value, the loop has
// the type of its other values. After any other error, it has the type of its
// `break` values. If that is a literal type, the loop gets the error type, so
// an enclosing expression reports no second error for the literal.
static bool loop_result(ast_t* loop, bool ok)
{
  if((!ok || ast_checkflag(loop, AST_FLAG_BREAK_ERROR)) &&
    is_type_literal(ast_type(loop)))
  {
    ast_settype(loop, ast_from(loop, TK_ERRORTYPE));
    return false;
  }

  return ok;
}

static bool type_while(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_WHILE);
  AST_GET_CHILDREN(ast, cond, body, else_clause);

  if(!check_condition(opt, cond))
    return false;

  // Union with any existing type due to a break expression.
  ast_t* type = ast_type(ast);

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)) ||
      !alias_if_code_follows(opt, body))
      return false;

    type = control_type_add_branch(opt, type, body);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(else_clause)))
    {
      ast_free_unattached(type);
      return false;
    }

    type = control_type_add_branch(opt, type, else_clause);
  }

  // A loop with no value-producing exit yields nothing and control never
  // resumes past it (AST_FLAG_JUMPS_AWAY).
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY) &&
    !check_code_after_jump(opt, ast))
    return false;

  ast_settype(ast, type);
  return literal_unify_control(ast, NULL, opt);
}

bool expr_while(pass_opt_t* opt, ast_t* ast)
{
  return loop_result(ast, type_while(opt, ast));
}

bool repeat_cond_reached(ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_REPEAT);
  ast_t* body = ast_child(ast);
  return !ast_checkflag(body, AST_FLAG_JUMPS_AWAY) ||
    ast_checkflag(body, AST_FLAG_MAY_CONTINUE);
}

bool repeat_in_unreached_cond(ast_t* loop, ast_t* loop_part)
{
  return (ast_id(loop) == TK_REPEAT) &&
    (loop_part == frame_loop_cond(loop)) && !repeat_cond_reached(loop);
}

bool try_has_else(ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_TRY) || (ast_id(ast) == TK_TRY_NO_CHECK));
  AST_GET_CHILDREN(ast, body, else_clause);
  return !ast_checkflag(else_clause, AST_FLAG_IMPLICIT_ELSE) ||
    raises_error(body);
}

static bool type_repeat(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_REPEAT);
  AST_GET_CHILDREN(ast, body, cond, else_clause);

  // Unlike a condition that nothing runs, the program can leave out the else.
  if(!ast_checkflag(else_clause, AST_FLAG_IMPLICIT_ELSE) &&
    !repeat_has_else(ast))
  {
    ast_error(opt->check.errors, else_clause, "unreachable code");
    ast_error_continue(opt->check.errors, ast,
      "the else clause of this loop runs only after a continue, or a break "
      "without a value, in the loop's body or in a condition that can run");
    return false;
  }

  if(!check_condition(opt, cond))
    return false;

  // Union with any existing type due to a break expression.
  ast_t* type = ast_type(ast);

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)) ||
      !alias_if_code_follows(opt, body))
      return false;

    type = control_type_add_branch(opt, type, body);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY) && repeat_has_else(ast))
  {
    if(is_typecheck_error(ast_type(else_clause)))
    {
      ast_free_unattached(type);
      return false;
    }

    type = control_type_add_branch(opt, type, else_clause);
  }

  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY) &&
    !check_code_after_jump(opt, ast))
    return false;

  ast_settype(ast, type);
  return literal_unify_control(ast, NULL, opt);
}

bool expr_repeat(pass_opt_t* opt, ast_t* ast)
{
  return loop_result(ast, type_repeat(opt, ast));
}

bool expr_try(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_TRY) || (ast_id(ast) == TK_TRY_NO_CHECK));
  AST_GET_CHILDREN(ast, body, else_clause, then_clause);

  // The refer pass reports this for a then clause that it finds always jumps
  // away. A then clause that jumps away because of an exhaustive match whose
  // cases all jump away gets this error only here.
  if(ast_checkflag(then_clause, AST_FLAG_JUMPS_AWAY))
  {
    ast_error(opt->check.errors, then_clause,
      "then clause always terminates the function");
    return false;
  }

  ast_t* type = NULL;

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)) ||
      !alias_if_code_follows(opt, body))
      return false;

    type = control_type_add_branch(opt, type, body);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY) && try_has_else(ast))
  {
    if(is_typecheck_error(ast_type(else_clause)) ||
      !alias_if_code_follows(opt, else_clause))
    {
      ast_free_unattached(type);
      return false;
    }

    type = control_type_add_branch(opt, type, else_clause);
  }

  if((type == NULL) && !check_code_after_jump(opt, ast))
    return false;

  if(is_typecheck_error(ast_type(then_clause)) ||
    !coerce_literals_no_target(&then_clause, opt))
  {
    ast_free_unattached(type);
    return false;
  }

  if(is_type_literal(ast_type(then_clause)))
  {
    literal_report_no_type(then_clause,
      "Cannot infer type of unused literal", opt);
    ast_free_unattached(type);
    return false;
  }

  ast_settype(ast, type);

  return literal_unify_control(ast, NULL, opt);
}

bool expr_disposing_block(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_DISPOSING_BLOCK);
  AST_GET_CHILDREN(ast, body, dispose_clause);

  ast_t* type = NULL;

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)) ||
      !alias_if_code_follows(opt, body))
      return false;

    type = control_type_add_branch(opt, type, body);
  }

  if(is_typecheck_error(ast_type(dispose_clause)) ||
    !coerce_literals_no_target(&dispose_clause, opt))
  {
    ast_free_unattached(type);
    return false;
  }

  if(is_type_literal(ast_type(dispose_clause)))
  {
    literal_report_no_type(dispose_clause,
      "Cannot infer type of unused literal", opt);
    ast_free_unattached(type);
    return false;
  }

  ast_settype(ast, type);

  return literal_unify_control(ast, NULL, opt);
}

bool expr_recover(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_RECOVER);
  AST_GET_CHILDREN(ast, cap, expr);

  if(jumps_away_no_value(opt, expr, "a recover operand"))
    return false;

  ast_t* type = ast_type(expr);

  if(is_typecheck_error(type))
    return false;

  if(is_type_literal(type))
  {
    make_literal_type(ast);
    return true;
  }

  refused_cap_t refused = REFUSED_CAP_NONE;
  ast_t* r_type = recover_type_checked(type, ast_id(cap), ast, opt, &refused);

  if(r_type == NULL)
  {
    if(refused.name != NULL)
    {
      typeparam_error_refused_cap(opt, NULL, ast, expr,
        "recover to capability", "on", &refused, type);
    } else if(refused.undecided_union) {
      ast_error(opt->check.errors, ast, "can't recover this: ponyc can't tell "
        "whether a union in %s has a member that is a subtype of another one",
        ast_print_type(type, opt->strtab));
      ast_error_continue(opt->check.errors, expr,
        "write the capability to recover to");
    } else {
      ast_error(opt->check.errors, ast, "can't recover to this capability");
      ast_error_continue(opt->check.errors, expr, "expression type is %s",
        ast_print_type(type, opt->strtab));
    }

    return false;
  }

  ast_settype(ast, r_type);

  return true;
}

static bool type_break(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_BREAK);

  // Add type to loop.
  ast_t* body = ast_child(ast);

  if(ast_id(body) != TK_NONE)
  {
    if(ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
    {
      ast_error(opt->check.errors, body,
        "break value cannot be an expression that jumps away with no value");
      return false;
    }

    // An error is already reported for the value. Its type isn't one the
    // loop's value can have.
    if(is_typecheck_error(ast_type(body)))
      return false;

    ast_t* loop = opt->check.frame->loop;

    if(repeat_in_unreached_cond(loop, frame_loop_part(&opt->check)))
    {
      if(!coerce_literals_no_target(&body, opt))
        return false;

      if(is_type_literal(ast_type(body)))
      {
        if(!control_value_too_large(opt, body, true))
          ast_error(opt->check.errors, body,
            "could not infer literal type, no valid types found");

        return false;
      }

      return true;
    }

    if(!alias_if_code_follows(opt, body))
      return false;

    ast_t* loop_type = ast_type(loop);

    // If there is no body the break will jump to the else branch, whose type
    // has already been added to the loop type.
    if(is_type_literal(ast_type(body)))
    {
      loop_type = control_type_add_branch(opt, loop_type, body);

      // The loop's type now has the non-literal part of the body's type,
      // which can name the narrowings of the iftypes the value leaves. The
      // literal part is written when the literal is coerced.
      ast_t* non_literal = ast_type(loop_type);

      if(non_literal != NULL)
      {
        ast_t* written = iftype_write_leaving(opt, non_literal, ast, loop,
          body, loop, true, true, NULL);

        if(written == NULL)
        {
          ast_free_unattached(loop_type);
          return false;
        }

        ast_settype(loop_type, written);
      }
    } else {
      // The value leaves every iftype branch between the break and the loop,
      // so its type is written without their narrowings, innermost first.
      ast_t* written = iftype_write_leaving(opt, ast_type(body), ast, loop,
        body, loop, true, true, NULL);

      if(written == NULL)
        return false;

      loop_type = control_type_add_type(opt, loop_type, written);
    }

    ast_settype(loop, loop_type);
  }

  return true;
}

bool expr_break(pass_opt_t* opt, ast_t* ast)
{
  if(type_break(opt, ast))
    return true;

  ast_setflag(opt->check.frame->loop, AST_FLAG_BREAK_ERROR);
  return false;
}

bool expr_return(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_RETURN);

  ast_t* parent = ast_parent(ast);
  ast_t* current = ast;
  bool ends_with_block = false;

  // Find what the return ends. A return that ends a with block's body ends
  // what the with block ends, because the with block does nothing after its
  // body but dispose.
  while(true)
  {
    if(ast_id(parent) == TK_SEQ)
    {
      // Only a with block can have code after it here, because the syntax
      // pass rejects code after a return. The None that sugar_fun_body
      // appends is not code that follows.
      if((ast_childlast(parent) != current) &&
        !is_appended_none(ast_sibling(current)))
      {
        pony_assert(ends_with_block);
        break;
      }
    } else if(ast_id(parent) == TK_DISPOSING_BLOCK) {
      pony_assert(ast_child(parent) == current);
      ends_with_block = true;
    } else {
      break;
    }

    current = parent;
    parent = ast_parent(parent);
  }

  if(current == opt->check.frame->method_body)
  {
    if(ends_with_block)
    {
      ast_error(opt->check.errors, ast,
        "use return only to exit early from a with block, not at the end");
    } else {
      ast_error(opt->check.errors, ast,
        "use return only to exit early from a method, not at the end");
    }

    return false;
  }

  ast_t* type = ast_childidx(opt->check.frame->method, 4);
  ast_t* body = ast_child(ast);

  if(ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    ast_error(opt->check.errors, body,
      "return value cannot be a control statement");
    return false;
  }

  ast_t* coerce_target = type;
  bool narrowed_coerce = false;
  ast_t* pre_coerce_type = ast_type(body);

  if((ast_id(type) != TK_NONE) && (ast_id(body) != TK_NONE) &&
    is_type_literal(pre_coerce_type) &&
    (typeparam_then_iftype(ast, opt->check.frame->method_body) != NULL))
  {
    coerce_target = ast_dup(type);
    control_narrow_by_enclosing_iftypes(coerce_target, ast,
      opt->check.frame->method_body);
    narrowed_coerce = true;
  }

  bool coerced = coerce_literals(&body, coerce_target, opt);

  if(narrowed_coerce)
    ast_free_unattached(coerce_target);

  if(!coerced)
    return false;

  if(is_typecheck_error(ast_type(body)) || !alias_if_code_follows(opt, body))
    return false;

  ast_t* body_type = ast_type(body);
  bool ok = true;

  switch(ast_id(opt->check.frame->method))
  {
    case TK_NEW:
      pony_assert(ast_id(ast_child(ast)) == TK_THIS);
      break;

    case TK_BE:
      pony_assert(is_none(body_type));
      break;

    default:
    {
      errorframe_t info = NULL;

      if(!newref_target_may_be_indeterminate(type) &&
        is_subtype(body_type, type, NULL, opt))
        break;

      bool needs_narrow = is_newref_call_value(body) ||
        (control_of_value(body, opt) != NULL);

      if(!needs_narrow && is_subtype(body_type, type, &info, opt))
        break;

      ast_t* narrowed = ast_dup(type);
      control_narrow_by_enclosing_iftypes(narrowed, ast,
        opt->check.frame->method_body);

      control_value_fit_t fit_res = needs_narrow ?
        control_or_newref_fits(opt, body, &body_type, narrowed, type, false,
          &info) :
        (value_fits_type(opt, body, body_type, narrowed, &info) ?
          CONTROL_VALUE_FIT_OK : CONTROL_VALUE_FIT_NO);

      if((fit_res == CONTROL_VALUE_FIT_OK) && !needs_narrow)
        errorframe_discard(&info);

      if(fit_res == CONTROL_VALUE_FIT_ERROR)
      {
        ok = false;
      } else if(fit_res == CONTROL_VALUE_FIT_NO) {
        errorframe_t frame = NULL;
        ast_t* last = ast_childlast(body);
        ast_error_frame(&frame, last, "returned value isn't the return type");
        ast_error_frame(&frame, type, "function return type: %s",
          ast_print_type(type, opt->strtab));
        ast_error_frame(&frame, body_type, "returned value type: %s",
          ast_print_type(body_type, opt->strtab));
        suggest_consume(opt, body, narrowed, &info);
        errorframe_append(&frame, &info);
        value_ref_change_note(opt, &frame, last, body_type, narrowed);
        errorframe_report(&frame, opt->check.errors);
        ok = false;
      }

      ast_free_unattached(narrowed);
      break;
    }
  }

  return ok;
}

bool expr_location(pass_opt_t* opt, ast_t* ast)
{
  ast_settype(ast, type_builtin(opt, ast, "SourceLoc"));
  return true;
}

bool iftype_condition_holds(pass_opt_t* opt, ast_t* sub, ast_t* super,
  bool* stopped)
{
  return is_subtype_constraint_noting_guard(sub, super, stopped, opt);
}

ast_t* iftype_decided_branch(pass_opt_t* opt, ast_t* iftype_set)
{
  pony_assert(ast_id(iftype_set) == TK_IFTYPE_SET);
  AST_GET_CHILDREN(iftype_set, left_control, right);
  AST_GET_CHILDREN(left_control, sub, super, left);

  if(type_mentions_typeparam(sub) || type_mentions_typeparam(super) ||
    type_contains_thistype(sub) || type_contains_thistype(super))
    return NULL;

  bool stopped = false;
  bool holds = iftype_condition_holds(opt, sub, super, &stopped);

  if(!holds && stopped)
    return NULL;

  return holds ? left : right;
}

bool typeparam_can_be_bare(ast_t* type)
{
  pony_assert(ast_id(type) == TK_TYPEPARAMREF);
  ast_t* source = typeparam_source((ast_t*)ast_data(type));

  // A type that takes a method from a trait has its own copy of the method's
  // type parameters. The method's data is the type that its body is written in.
  ast_t* method = typeparam_method(source);
  ast_t* written_in = (method != NULL) ? (ast_t*)ast_data(method) : NULL;
  return ast_in_builtin((written_in != NULL) ? written_in : source);
}

typedef bool (*bare_type_fn_t)(ast_t* type, bool substituted, void* arg);

// Calls `fn` for each part of `type` that is a bare type, or that can be one
// for some type arguments: a type parameter that typeparam_can_be_bare accepts,
// or an alias that can't be unfolded. `reify` has the type arguments for the
// type parameters, or is NULL. `substituted` is whether `type` comes from a
// type argument in `reify`. Returns false if `fn` returns false.
static bool visit_bare_types(pass_opt_t* opt, ast_t* type, bool substituted,
  deferred_reification_t* reify, bare_type_fn_t fn, void* arg)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(!visit_bare_types(opt, member, substituted, reify, fn, arg))
          return false;
      }
      return true;

    case TK_ARROW:
      return visit_bare_types(opt, ast_childidx(type, 1), substituted, reify,
        fn, arg);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return fn(type, substituted, arg);

      bool ok = visit_bare_types(opt, unfolded, substituted, reify, fn, arg);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TYPEPARAMREF:
    {
      if(reify == NULL)
        return !typeparam_can_be_bare(type) || fn(type, substituted, arg);

      // A type argument can mention the same type parameter, for example when a
      // method calls another method on `this`. `reify` isn't for that one.
      ast_t* r_type = deferred_reify_for_check(reify, type, opt);
      bool ok = visit_bare_types(opt, r_type, true, NULL, fn, arg);
      ast_free_unattached(r_type);
      return ok;
    }

    default:
      return !is_bare(type, opt) || fn(type, substituted, arg);
  }
}

static bool stop_at_bare_type(ast_t* type, bool substituted, void* arg)
{
  (void)type;
  (void)substituted;
  (void)arg;
  return false;
}

typedef struct ffi_value_ctx_t
{
  pass_opt_t* opt;
  ast_t* expr;
  const ffi_arg_visitor_t* visitor;
} ffi_value_ctx_t;

static bool visit_ffi_value_type(ast_t* type, bool substituted, void* arg)
{
  ffi_value_ctx_t* value = (ffi_value_ctx_t*)arg;
  const ffi_arg_visitor_t* visitor = value->visitor;

  if((ast_id(type) == TK_TYPEPARAMREF) || (ast_id(type) == TK_TYPEALIASREF))
    return visitor->on_open(value->expr, type, visitor->ctx);

  const char* method = bare_lambda_method(type, value->opt);
  return (method == NULL) ||
    visitor->on_lambda(value->expr, type, method, substituted, visitor->ctx);
}

static bool ffi_part_runs(const ffi_arg_visitor_t* visitor, ast_t* part)
{
  return (visitor->runs == NULL) || visitor->runs(part, visitor->ctx);
}

static bool ffi_part_completes(const ffi_arg_visitor_t* visitor, ast_t* expr)
{
  return (visitor->completes == NULL) || visitor->completes(expr, visitor->ctx);
}

static bool visit_loop_breaks(pass_opt_t* opt, ast_t* loop, ast_t* ast,
  const ffi_arg_visitor_t* visitor)
{
  if((ast == NULL) || !ffi_part_runs(visitor, ast))
    return true;

  switch(ast_id(ast))
  {
    case TK_BREAK:
      if(break_value_loop(ast) == loop)
        return visit_loop_breaks(opt, loop, ast_child(ast), visitor) &&
          control_visit_ffi_arg_bare_lambdas(opt, ast_child(ast),
            visitor);
      return true;

    case TK_IFTYPE_SET:
    {
      ast_t* first = NULL;
      ast_t* second = NULL;
      visitor->pick_branches(ast, &first, &second, visitor->ctx);
      return visit_loop_breaks(opt, loop, first, visitor) &&
        visit_loop_breaks(opt, loop, second, visitor);
    }

    case TK_WHILE:
    case TK_REPEAT:
      // Breaks inside an inner loop's cond or body target the inner loop;
      // only its else clause can break out of `loop`.
      return visit_loop_breaks(opt, loop, ast_childidx(ast, 2), visitor);

    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      return true;

    case TK_TRY:
    case TK_TRY_NO_CHECK:
    {
      // A then clause that doesn't complete replaces a break out of the rest.
      AST_GET_CHILDREN(ast, body, else_clause, then_clause);

      if(!ffi_part_completes(visitor, then_clause))
        return visit_loop_breaks(opt, loop, then_clause, visitor);

      return visit_loop_breaks(opt, loop, body, visitor) &&
        visit_loop_breaks(opt, loop, else_clause, visitor) &&
        visit_loop_breaks(opt, loop, then_clause, visitor);
    }

    default:
      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(!visit_loop_breaks(opt, loop, child, visitor))
          return false;
      }
      return true;
  }
}

bool control_visit_ffi_arg_bare_lambdas(pass_opt_t* opt, ast_t* arg,
  const ffi_arg_visitor_t* visitor)
{
  if((arg == NULL) || (ast_id(arg) == TK_NONE) ||
    ast_checkflag(arg, AST_FLAG_JUMPS_AWAY) ||
    !ffi_part_runs(visitor, arg) || !ffi_part_completes(visitor, arg))
    return true;

  ast_t* type = ast_type(arg);

  if(type == NULL)
    return true;

  ast_t* inner = branch_value(arg);

  if((inner == NULL) || (ast_id(inner) == TK_NONE) ||
    ast_checkflag(inner, AST_FLAG_JUMPS_AWAY))
    return true;

  // True if the visit found no part that is bare or can be.
  if(visit_bare_types(opt, type, false, visitor->reify, stop_at_bare_type,
    NULL))
    return true;

  switch(ast_id(inner))
  {
    case TK_IFTYPE_SET:
    {
      ast_t* first = NULL;
      ast_t* second = NULL;
      visitor->pick_branches(inner, &first, &second, visitor->ctx);
      return control_visit_ffi_arg_bare_lambdas(opt, first, visitor) &&
        control_visit_ffi_arg_bare_lambdas(opt, second, visitor);
    }

    case TK_RECOVER:
      return control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 1),
        visitor);

    case TK_DISPOSING_BLOCK:
      return control_visit_ffi_arg_bare_lambdas(opt, ast_child(inner),
        visitor);

    case TK_IF:
    case TK_IFDEF:
      return control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 1),
        visitor) &&
        control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 2),
          visitor);

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      return control_visit_ffi_arg_bare_lambdas(opt, ast_child(inner),
        visitor) &&
        control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 1),
          visitor);

    case TK_MATCH:
    {
      ast_t* cases = ast_childidx(inner, 1);

      if(ast_id(cases) == TK_CASES)
      {
        for(ast_t* c = ast_child(cases); c != NULL; c = ast_sibling(c))
        {
          if(ffi_part_runs(visitor, c) &&
            !control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(c, 2),
              visitor))
            return false;
        }
      }

      return control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 2),
        visitor);
    }

    case TK_WHILE:
    {
      AST_GET_CHILDREN(inner, cond, body, else_clause);
      return visit_loop_breaks(opt, inner, cond, visitor) &&
        visit_loop_breaks(opt, inner, body, visitor) &&
        control_visit_ffi_arg_bare_lambdas(opt, body, visitor) &&
        control_visit_ffi_arg_bare_lambdas(opt, else_clause, visitor);
    }

    case TK_REPEAT:
    {
      AST_GET_CHILDREN(inner, body, cond, else_clause);
      return visit_loop_breaks(opt, inner, body, visitor) &&
        visit_loop_breaks(opt, inner, cond, visitor) &&
        (!ffi_part_completes(visitor, cond) ||
          control_visit_ffi_arg_bare_lambdas(opt, body, visitor)) &&
        control_visit_ffi_arg_bare_lambdas(opt, else_clause, visitor);
    }

    default:
    {
      ffi_value_ctx_t value = {opt, arg, visitor};
      return visit_bare_types(opt, type, false, visitor->reify,
        visit_ffi_value_type, &value);
    }
  }
}
