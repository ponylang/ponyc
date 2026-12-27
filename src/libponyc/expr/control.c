#include "call.h"
#include "control.h"
#include "ffi.h"
#include "literal.h"
#include "operator.h"
#include "../ast/astbuild.h"
#include "../ast/frame.h"
#include "../ast/id.h"
#include "../ast/token.h"
#include "../pass/pass.h"
#include "../pass/expr.h"
#include "../pass/sugar.h"
#include "../pkg/ifdef.h"
#include "../type/assemble.h"
#include "../type/lookup.h"
#include "../type/reify.h"
#include "../type/sanitise.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/alias.h"
#include "../type/cap.h"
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

// Whether `type` is the type of a control expression with a branch that has no
// value, or of an assignment that has none.
static bool may_have_no_value(ast_t* type)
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

// Whether other code runs after `value` is evaluated and before it is used: the
// then clause of a try, the dispose calls of a with block, or the condition of
// a loop. `value` is a branch of a control structure, or the value of a break
// or a return.
static bool code_runs_after(pass_opt_t* opt, ast_t* value)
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

// Aliases the type of `value` with alias_keep_ephemeral. False if that fails.
// An iftype whose own type doesn't fit is accepted if each of its branches does
// (iftype_retype_to_fit), so the types of the branches are aliased too.
static bool alias_value(pass_opt_t* opt, ast_t* value)
{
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

  switch(ast_id(value))
  {
    case TK_SEQ:
      return alias_value(opt, ast_childlast(value));

    case TK_IFTYPE_SET:
      return alias_value(opt, ast_childidx(ast_child(value), 2)) &&
        alias_value(opt, ast_childidx(value, 1));

    default:
      return true;
  }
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
    } else if(is_type_literal(p_type)) {
      ast_error(opt->check.errors, p, "Cannot infer type of unused literal");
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
    !coerce_literals_to_siblings(last, opt))
    return false;

  if((type == NULL) && may_have_no_value(ast_type(last)))
  {
    ast_settype(ast, ast_from(ast, TK_DONTCARETYPE));
    return true;
  }

  // Type is unioned with the type of the last child.
  type = control_type_add_branch(opt, type, last);
  ast_settype(ast, type);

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

// Whether `a` and `b`, two types that are subtypes of each other, also have
// one representation in generated code, such as a machine word or a pointer to
// an object. The two types have to be the same kind of type, which also refuses
// some pairs with one representation, such as a type parameter and the one type
// that fits its constraint.
static bool same_representation(ast_t* a, ast_t* b)
{
  ast_t* opened = viewpoint_or_alias_open(a, NULL);
  ast_t* other = b;

  if(opened == NULL)
  {
    opened = viewpoint_or_alias_open(b, NULL);
    other = a;
  }

  if(opened != NULL)
  {
    bool same = same_representation(opened, other);
    ast_free_unattached(opened);
    return same;
  }

  switch(ast_id(a))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return (ast_id(b) == TK_UNIONTYPE) || (ast_id(b) == TK_ISECTTYPE);

    case TK_TUPLETYPE:
    {
      if((ast_id(b) != TK_TUPLETYPE) ||
        (ast_childcount(a) != ast_childcount(b)))
        return false;

      for(ast_t* ac = ast_child(a), *bc = ast_child(b); ac != NULL;
        ac = ast_sibling(ac), bc = ast_sibling(bc))
      {
        if(!same_representation(ac, bc))
          return false;
      }

      return true;
    }

    case TK_ARROW:
      return (ast_id(b) == TK_ARROW) &&
        same_representation(ast_childidx(a, 1), ast_childidx(b, 1));

    case TK_NOMINAL:
    {
      if(ast_id(b) != TK_NOMINAL)
        return false;

      // Two interfaces with the same methods are subtypes of each other, and
      // each is a pointer to an object.
      if(ast_data(a) != ast_data(b))
        return true;

      // The type arguments decide what the object holds: an `Array[U32]` holds
      // machine words.
      for(ast_t* ac = ast_child(ast_childidx(a, 2)),
        *bc = ast_child(ast_childidx(b, 2)); (ac != NULL) && (bc != NULL);
        ac = ast_sibling(ac), bc = ast_sibling(bc))
      {
        if(!same_representation(ac, bc))
          return false;
      }

      return true;
    }

    default:
      return ast_id(a) == ast_id(b);
  }
}

// Whether a bare function with a parameter or result of type `a` has the same
// C signature as one with type `b` in that place.
static bool same_signature_type(pass_opt_t* opt, ast_t* a, ast_t* b)
{
  return is_eqtype(a, b, NULL, opt) && same_representation(a, b);
}

// Whether two bare methods have the same signature: the same name, the same
// parameter types and result type. A bare lambda is called through a C
// function pointer, so a bare lambda type stands for exactly one signature.
static bool same_bare_signature(pass_opt_t* opt, ast_t* a, ast_t* b)
{
  AST_GET_CHILDREN(a, a_cap, a_id, a_typeparams, a_params, a_result);
  AST_GET_CHILDREN(b, b_cap, b_id, b_typeparams, b_params, b_result);

  if((ast_name(a_id) != ast_name(b_id)) ||
    (ast_childcount(a_params) != ast_childcount(b_params)) ||
    !same_signature_type(opt, a_result, b_result))
    return false;

  for(ast_t* ap = ast_child(a_params), *bp = ast_child(b_params);
    ap != NULL; ap = ast_sibling(ap), bp = ast_sibling(bp))
  {
    if(!same_signature_type(opt, ast_childidx(ap, 1), ast_childidx(bp, 1)))
      return false;
  }

  return true;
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

// What the branches of a control-flow expression have in common.
typedef enum bare_branches_t
{
  // The branches don't have one signature.
  BARE_BRANCHES_DIFFER,
  // The branches have one signature, and the expression now has the bare
  // lambda type of that signature.
  BARE_BRANCHES_COMBINED,
  // The branches have one signature, and its method is private. An interface
  // can't have a private method, so no bare lambda type has that signature.
  BARE_BRANCHES_PRIVATE,
  // The branches have one signature, and its bare lambda type failed a pass.
  // An error is reported.
  BARE_BRANCHES_ERROR
} bare_branches_t;

// Compares the signatures of the branches of `control`, whose types are the
// members of `branches`. If the branches have one signature, sets the type of
// `control` to the bare lambda type of that signature.
static bare_branches_t combine_same_signature(pass_opt_t* opt, ast_t* control,
  ast_t* branches)
{
  ast_t* first = NULL;
  bool same = true;

  for(ast_t* m = ast_child(branches); same && (m != NULL);
    m = ast_sibling(m))
  {
    ast_t* method = bare_method(opt, control, m);

    if(method == NULL)
    {
      same = false;
      break;
    }

    if(first == NULL)
    {
      first = method;
      continue;
    }

    same = same_bare_signature(opt, first, method);
    ast_free_unattached(method);
  }

  bare_branches_t result = BARE_BRANCHES_DIFFER;

  if(same && is_name_private(ast_name(ast_childidx(first, 1))))
  {
    result = BARE_BRANCHES_PRIVATE;
  } else if(same) {
    result = set_bare_lambda_type(opt, control, first) ?
      BARE_BRANCHES_COMBINED : BARE_BRANCHES_ERROR;

    // Every branch has the signature that the new type was built from.
    pony_assert((result != BARE_BRANCHES_COMBINED) ||
      is_subtype(branches, ast_type(control), NULL, opt));
  }

  ast_free_unattached(first);
  return result;
}

// Whether the branches of `control`, whose types are the members of
// `branches`, all fit the type that the context of `control` expects. If they
// do, sets the type of `control` to that type. If the context expects a type
// and a branch doesn't fit it, `expected_name` is that type's printed form.
static bool combine_as_expected_type(pass_opt_t* opt, ast_t* control,
  ast_t* branches, const char** expected_name)
{
  *expected_name = NULL;

  ast_t* owner = NULL;
  ast_t* expected = find_antecedent_type_with_ffi(opt, control, &owner, NULL);
  bool ok = false;

  // `_` takes any value, so it expects no type.
  if((expected != NULL) && !is_typecheck_error(expected) &&
    (ast_id(expected) != TK_DONTCARETYPE))
  {
    if(is_subtype(branches, expected, NULL, opt))
    {
      // A bare value fits each capability of the expected type, so the value
      // takes the ephemeral form, as the value of one bare lambda does.
      ast_t* type = consume_type(expected, TK_NONE, true, NULL, opt);

      if((type == NULL) || (type == expected))
        type = ast_dup(expected);

      ast_settype(control, type);
      ok = true;
    } else {
      // The then branch of an iftype can fit only with the narrowings of the
      // iftype's condition.
      ok = iftype_retype_to_fit(opt, control, expected, IFTYPE_FIT_NORMAL,
        NULL);
    }

    if(ok)
      iftype_mark_declared_target(control);

    if(!ok)
      *expected_name = ast_print_type(expected, opt->strtab);
  }

  ast_free_unattached(owner);
  return ok;
}

bool control_combine_bare_branches(pass_opt_t* opt, ast_t* control)
{
  ast_t* type = ast_type(control);

  if((type == NULL) || (ast_id(type) != TK_UNIONTYPE) ||
    !is_result_needed(control, opt))
    return true;

  union_member_t kind;
  bool other;

  if((typeexpr_forbidden_member(type, opt, &kind, &other) == NULL) ||
    (kind != UNION_MEMBER_BARE) || other)
    return true;

  // Setting the combined type frees the union.
  ast_t* branches = ast_dup(type);
  bare_branches_t result = combine_same_signature(opt, control, branches);
  bool ok = (result == BARE_BRANCHES_COMBINED);

  const char* expected = NULL;

  if((result == BARE_BRANCHES_DIFFER) || (result == BARE_BRANCHES_PRIVATE))
    ok = combine_as_expected_type(opt, control, branches, &expected);

  if(!ok && (result == BARE_BRANCHES_PRIVATE))
  {
    ast_error(opt->check.errors, control,
      "the branches of this expression are bare lambdas with a private "
      "method, and no bare lambda type has a private method, so the branches "
      "can't combine into one type");
  } else if(!ok && (result == BARE_BRANCHES_DIFFER)) {
    ast_error(opt->check.errors, control,
      "the branches of this expression have different bare lambda types, %s, "
      "so they can't combine into one type",
      ast_print_type(branches, opt->strtab));

    if(ast_id(control) == TK_IFTYPE_SET)
    {
      ast_error_continue(opt->check.errors, control,
        "a signature that names the type parameter of the iftype's condition "
        "is a different signature in the then branch, where the parameter has "
        "the condition's constraint");
    }
  }

  if(!ok && (expected != NULL))
  {
    ast_error_continue(opt->check.errors, control,
      "the branches don't all fit %s, the type that the expression's value "
      "goes to", expected);
  }

  ast_free_unattached(branches);
  return ok;
}

// Reports that `type`, the type that `control` forms from its branches, has a
// member of the kind `kind`, which isn't allowed. Adds `why` to the error
// unless it is NULL.
static void report_forbidden_member(pass_opt_t* opt, ast_t* control,
  ast_t* type, union_member_t kind, errorframe_t* why)
{
  errorframe_t frame = NULL;
  ast_error_frame(&frame, control,
    "this expression's value would have the type %s, and %s can't be a "
    "member of %s", ast_print_type(type, opt->strtab),
    union_member_desc(kind), typeexpr_desc(type));

  if(why != NULL)
    errorframe_append(&frame, why);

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

bool expr_if(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_IF) || (ast_id(ast) == TK_IFDEF));
  AST_GET_CHILDREN(ast, cond, left, right);

  if(ast_id(ast) == TK_IF)
  {
    if(jumps_away_no_value(opt, cond, "a condition"))
      return false;

    ast_t* cond_type = ast_type(cond);

    if(is_typecheck_error(cond_type))
      return false;

    if(!is_bool(cond_type))
    {
      ast_error(opt->check.errors, cond, "condition must be a Bool");
      return false;
    }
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
  literal_unify_control(ast, opt);

  if(ast_id(ast) == TK_IFDEF)
    return resolve_ifdef(opt, ast);

  return true;
}

static bool branches_check_fit(pass_opt_t* opt, ast_t* iftype_set,
  ast_t* target, iftype_fit_t fit, bool retype, errorframe_t* errorf);

// The value of `branch`, the last expression through any sequences.
static ast_t* branch_value(ast_t* branch)
{
  while((branch != NULL) && (ast_id(branch) == TK_SEQ))
    branch = ast_childlast(branch);

  return branch;
}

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
    (type_destructure_check(type, ast_childcount(target)) != TK_TUPLETYPE))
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

// Sets the type of `value`, the iftype `iftype_set` in it, and each sequence
// between them to `target`, so the taken branch's value is converted to it. An
// element that `target` has a `_` for keeps its type. For IFTYPE_FIT_FFI, also
// sets AST_FLAG_FFI_BRANCHES on `iftype_set`.
static void retype_path(pass_opt_t* opt, ast_t* value, ast_t* iftype_set,
  ast_t* target, iftype_fit_t fit)
{
  ast_t* type = fill_dontcare(opt, target, ast_type(iftype_set));

  for(ast_t* v = value; v != iftype_set; v = ast_childlast(v))
    ast_settype(v, ast_dup(type));

  ast_settype(iftype_set, type);

  if(fit == IFTYPE_FIT_FFI)
    ast_setflag(iftype_set, AST_FLAG_FFI_BRANCHES);
}

// Whether `value`, a branch's value of type `type`, fits `target`. `value` is
// NULL for a part of a branch's value.
static bool branch_value_fits(pass_opt_t* opt, ast_t* value, ast_t* type,
  ast_t* target, iftype_fit_t fit, errorframe_t* errorf)
{
  if(fit == IFTYPE_FIT_FFI)
    return ffi_void_star_param(target, type, opt) ||
      value_type_fits(type, target, false, errorf, opt);

  ast_t* recovered = (value != NULL) ?
    recovered_newref_type(target, value, opt) : NULL;
  bool fits = value_type_fits((recovered != NULL) ? recovered : type, target,
    fit == IFTYPE_FIT_BARE, errorf, opt);
  ast_free_unattached(recovered);
  return fits;
}

// Whether a branch, the then or else body of an iftype, fits `target`. If
// not, adds to `errorf` why, at the value that doesn't fit. When `retype` is
// true, a nested iftype at the end of the branch that fits is given `target`
// as its type.
static bool branch_check_fit(pass_opt_t* opt, ast_t* branch, ast_t* target,
  iftype_fit_t fit, bool retype, errorframe_t* errorf)
{
  if(ast_checkflag(branch, AST_FLAG_JUMPS_AWAY))
    return true;

  ast_t* branch_type = ast_type(branch);

  if(is_typecheck_error(branch_type))
    return false;

  ast_t* value = branch_value(branch);

  if((fit == IFTYPE_FIT_FFI) && !ffi_type_ok(errorf, value, branch_type,
    "cannot pass tuples as FFI arguments", opt))
    return false;

  errorframe_t info = NULL;

  if(branch_value_fits(opt, value, branch_type, target, fit, &info))
    return true;

  ast_t* inner = iftype_of_value(branch);

  if(inner == NULL)
  {
    ast_error_frame(errorf, value,
      "this branch's value has type %s, which isn't a subtype of %s",
      ast_print_type(branch_type, opt->strtab),
      ast_print_type(target, opt->strtab));
    errorframe_append(errorf, &info);
    return false;
  }

  errorframe_discard(&info);

  if(!branches_check_fit(opt, inner, target, fit, retype, errorf))
    return false;

  if(retype)
    retype_path(opt, branch, inner, target, fit);

  return true;
}

// Whether each branch of `iftype_set` that doesn't jump away fits `target`,
// a declared type. Inside the then branch, the condition holds, so the
// branch is checked against `target` with the condition's narrowings in it.
static bool branches_check_fit(pass_opt_t* opt, ast_t* iftype_set,
  ast_t* target, iftype_fit_t fit, bool retype, errorframe_t* errorf)
{
  pony_assert(ast_id(iftype_set) == TK_IFTYPE_SET);
  AST_GET_CHILDREN(iftype_set, left_control, right);
  AST_GET_CHILDREN(left_control, sub, super, left);

  ast_t* store = typeparam_narrowing_store(left_control);
  ast_t* narrowed = ast_dup(target);

  if(ast_id(store) != TK_NONE)
    typeparam_narrow(narrowed, store);

  bool ok = branch_check_fit(opt, left, narrowed, fit, retype, errorf);
  ast_free_unattached(narrowed);

  return ok && branch_check_fit(opt, right, target, fit, retype, errorf);
}

static bool iftype_check_fit(pass_opt_t* opt, ast_t* value, ast_t* target,
  iftype_fit_t fit, bool retype, errorframe_t* errorf)
{
  ast_t* iftype_set = iftype_of_value(value);

  if(iftype_set == NULL)
    return false;

  errorframe_t branches = NULL;

  if(!branches_check_fit(opt, iftype_set, target, fit, retype, &branches))
  {
    if(errorf != NULL)
    {
      errorframe_discard(errorf);
      *errorf = branches;
    } else {
      errorframe_discard(&branches);
    }

    return false;
  }

  if(errorf != NULL)
    errorframe_discard(errorf);

  if(retype)
    retype_path(opt, value, iftype_set, target, fit);

  return true;
}

bool iftype_retype_to_fit(pass_opt_t* opt, ast_t* value, ast_t* target,
  iftype_fit_t fit, errorframe_t* errorf)
{
  return iftype_check_fit(opt, value, target, fit, true, errorf);
}

bool iftype_fits(pass_opt_t* opt, ast_t* value, ast_t* target,
  iftype_fit_t fit, errorframe_t* errorf)
{
  return iftype_check_fit(opt, value, target, fit, false, errorf);
}

bool iftype_used_declared_target(ast_t* value)
{
  ast_t* iftype_set = iftype_of_value(value);

  if(iftype_set == NULL)
    return false;

  if(ast_checkflag(iftype_set, AST_FLAG_IFTYPE_DECLARED_TARGET))
    return true;

  AST_GET_CHILDREN(iftype_set, left_control, right);
  ast_t* left = ast_childidx(left_control, 2);

  return (!ast_checkflag(left, AST_FLAG_JUMPS_AWAY) &&
      iftype_used_declared_target(left)) ||
    (!ast_checkflag(right, AST_FLAG_JUMPS_AWAY) &&
      iftype_used_declared_target(right));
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

// Whether the type of each branch of `iftype_set` passes `check`.
static bool branch_types_pass(pass_opt_t* opt, ast_t* iftype_set,
  value_type_check_t check, ast_t* context)
{
  AST_GET_CHILDREN(iftype_set, left_control, right);
  ast_t* branches[] = {ast_childidx(left_control, 2), right};

  for(size_t i = 0; i < 2; i++)
  {
    if(ast_checkflag(branches[i], AST_FLAG_JUMPS_AWAY))
      continue;

    ast_t* value = branch_value(branches[i]);
    bool ok = (ast_id(value) == TK_IFTYPE_SET) ?
      branch_types_pass(opt, value, check, context) :
      check(context, ast_type(value), opt);

    if(!ok)
      return false;
  }

  return true;
}

// `type` is the type of a branch's value, and `target` is the type of the
// iftype, which the value fits. Whether it fits without constructor recovery.
// Recovery changes only the capability and whether the type is ephemeral, and
// only for a single named type. The iftype is an argument written in a call,
// so `target` isn't an alias when a branch was recovered: the parameter's type
// is consumed before the branches are checked against it, which unfolds it.
static bool fits_unrecovered(ast_t* target, ast_t* type, pass_opt_t* opt)
{
  (void)opt;
  return (ast_id(target) != TK_NOMINAL) || (ast_id(type) != TK_NOMINAL) ||
    is_cap_sub_cap(type_cap(type), type_eph(type), type_cap(target),
      type_eph(target));
}

bool value_type_safe(pass_opt_t* opt, ast_t* value, ast_t* type,
  bool newref_recovered, value_type_check_t check, ast_t* context)
{
  ast_t* iftype_set = iftype_of_value(value);

  if(iftype_set == NULL)
    return check(context, type, opt);

  if(check(context, type, opt) && (newref_recovered ||
    branch_types_pass(opt, iftype_set, fits_unrecovered, type)))
    return true;

  return branch_types_pass(opt, iftype_set, check, context);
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

// The type that the taker of the value of `iftype_set` checks it against, when
// the value goes directly to a declared type: only sequences that end in it
// and branches of other iftypes can be between the iftype and the taker.
// When `call` is non-NULL, sets `*call` to the call (TK_CALL or TK_FFICALL)
// that the value is an argument of, or to NULL if it isn't an argument. When
// `call_target` is non-NULL, sets `*call_target` from
// find_antecedent_type_with_ffi (`*call_target` can be
// ANTECEDENT_TARGET_DECLARED or ANTECEDENT_TARGET_UNINFERRED even when this
// function returns NULL, for example when the parameter type was pruned or
// cannot be consumed). Returns NULL if the value doesn't go directly to a
// declared type, if it is an FFI argument without a declared fixed positional
// parameter, or if the taker (an assignment, parameter default, lambda
// capture, array literal, or call argument) consumes the declared type and
// the declared type can't be consumed. For an array literal, the declared type
// is its element type, written or inferred. When the taker is a tuple pattern
// with an element that has no declared type, that element of the result is a
// `_` with `partial`, and the result is NULL without it. The caller frees the
// result.
static ast_t* iftype_declared_target(pass_opt_t* opt, ast_t* iftype_set,
  bool partial, ast_t** call, antecedent_call_target_t* call_target)
{
  if(call != NULL)
    *call = NULL;

  if(call_target != NULL)
    *call_target = ANTECEDENT_TARGET_NONE;

  ast_t* value = iftype_set;
  ast_t* taker = ast_parent(value);

  while((ast_id(taker) == TK_IFTYPE) || (ast_id(taker) == TK_IFTYPE_SET) ||
    ((ast_id(taker) == TK_SEQ) && (ast_childlast(taker) == value)))
  {
    value = taker;
    taker = ast_parent(value);
  }

  // An element of an array literal is in a TK_SEQ with the other elements. In
  // any other TK_SEQ, the value isn't the last, and the program discards it.
  if((ast_id(taker) == TK_SEQ) && (ast_id(ast_parent(taker)) == TK_ARRAY))
    taker = ast_parent(taker);

  // The iftypes between the value and `stop` narrow the type. A `return` is
  // checked against the result type as each iftype around it narrows it.
  ast_t* stop = taker;
  bool consumed = true;

  switch(ast_id(taker))
  {
    case TK_ASSIGN:
    case TK_PARAM:
    case TK_LAMBDACAPTURE:
    case TK_ARRAY:
      break;

    case TK_POSITIONALARGS:
    case TK_NAMEDARG:
    case TK_UPDATEARG:
    {
      ast_t* taker_call = ast_parent(taker);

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
    find_antecedent_type_with_ffi(opt, iftype_set, &owner, call_target);

  if((declared == NULL) || is_typecheck_error(declared) ||
    ((ast_id(declared) != TK_TUPLETYPE || !partial) &&
      has_undeclared_part(declared)))
  {
    ast_free_unattached(owner);
    return NULL;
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

  // The copy's scope can point into `owner`.
  if(target != NULL)
    ast_set_scope(target, NULL);

  ast_free_unattached(owner);

  if(target != NULL)
    control_narrow_by_enclosing_iftypes(target, iftype_set, stop);

  return target;
}

// How a value must fit the declared type of its taker. `call` is as
// iftype_declared_target sets it.
static iftype_fit_t fit_for_taker(pass_opt_t* opt, ast_t* call)
{
  if(call == NULL)
    return IFTYPE_FIT_NORMAL;

  if(ast_id(call) == TK_FFICALL)
    return IFTYPE_FIT_FFI;

  return is_bare_call(opt, call) ? IFTYPE_FIT_BARE : IFTYPE_FIT_NORMAL;
}

bool control_value_type_ok(pass_opt_t* opt, ast_t* control)
{
  ast_t* type = ast_type(control);

  if(type == NULL)
    return true;

  if(ast_id(type) == TK_LITERAL)
  {
    type = ast_type(type);

    if((type == NULL) || control_type_members_ok(opt, control, type, false))
      return true;

    if(ast_id(control) == TK_IFTYPE_SET)
    {
      antecedent_call_target_t call_target = ANTECEDENT_TARGET_NONE;
      ast_t* target = iftype_declared_target(opt, control, false, NULL,
        &call_target);

      if((target != NULL) || (call_target != ANTECEDENT_TARGET_NONE))
      {
        ast_free_unattached(target);
        return true;
      }
    }

    return control_type_members_ok(opt, control, type, true);
  }

  if((ast_id(control) != TK_IFTYPE_SET) ||
    control_type_members_ok(opt, control, type, false))
    return control_type_members_ok(opt, control, type, true);

  ast_t* call;
  ast_t* target = iftype_declared_target(opt, control, false, &call, NULL);

  if(target == NULL)
    return control_type_members_ok(opt, control, type, true);

  errorframe_t why = NULL;
  bool ok = iftype_retype_to_fit(opt, control, target, fit_for_taker(opt, call),
    &why);
  ast_free_unattached(target);

  if(ok)
  {
    iftype_mark_declared_target(control);
  } else {
    union_member_t kind;
    typeexpr_forbidden_member(type, opt, &kind, NULL);
    report_forbidden_member(opt, control, type, kind, &why);
  }

  return ok;
}

// `type`, the type of `value` in the then branch of the iftype `owner`, written
// for use outside the branch. A part that has no type outside becomes the
// matching part of `target`, if it fits that in the branch. `value` is NULL for
// a part of the branch's value. The caller frees the result. NULL if a part has
// no type and doesn't fit, and then `errorf` says why.
static ast_t* write_as_declared(pass_opt_t* opt, ast_t* type, ast_t* owner,
  ast_t* value, ast_t* target, iftype_fit_t fit, errorframe_t* errorf)
{
  ast_t* written = typeparam_write_outside(type, owner, opt);

  if((written != NULL) || (ast_id(target) == TK_DONTCARETYPE))
    return written;

  if(ast_id(target) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(target);

    if(unfolded == NULL)
      return NULL;

    written = write_as_declared(opt, type, owner, value, unfolded, fit, errorf);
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
      errorf);
    ast_free_unattached(unfolded);
    return written;
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      ast_t* part = write_as_declared(opt, child, owner, NULL, target, fit,
        errorf);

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
    for(ast_t* child = ast_child(target); child != NULL;
      child = ast_sibling(child))
    {
      written = write_as_declared(opt, type, owner, value, child, fit, NULL);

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
        errorf);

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
  ast_t* store = typeparam_narrowing_store(owner);
  ast_t* narrowed = ast_dup(target);

  if(ast_id(store) != TK_NONE)
    typeparam_narrow(narrowed, store);

  if(branch_value_fits(opt, value, type, narrowed, fit, errorf))
    written = ast_dup(target);

  ast_free_unattached(narrowed);
  return written;
}

static ast_t* iftype_write_branch_type_impl(pass_opt_t* opt, ast_t* type,
  ast_t* owner, ast_t* value, ast_t* result, bool allow_declared, bool report,
  bool* used_declared)
{
  ast_t* written = typeparam_write_outside(type, owner, opt);

  if(written != NULL)
    return written;

  if(!is_result_needed(result, opt))
    return typeparam_write_parents(type, owner);

  // A `break` value goes to a loop, not to where the iftype's value goes.
  errorframe_t why = NULL;
  ast_t* call = NULL;
  ast_t* target = (allow_declared && (ast_id(result) == TK_IFTYPE_SET)) ?
    iftype_declared_target(opt, ast_parent(owner), true, &call, NULL) : NULL;

  if(target != NULL)
  {
    written = write_as_declared(opt, type, owner, branch_value(value), target,
      fit_for_taker(opt, call), report ? &why : NULL);
    ast_free_unattached(target);

    if(written != NULL)
    {
      if(used_declared != NULL)
        *used_declared = true;

      return written;
    }
  }

  if(!report)
    return NULL;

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

// Whether `ast` is the value of an enclosing `iftype`'s `elseif` or `else`
// branch (possibly wrapped in sequences). Excludes `then` branches, where a
// nested `iftype` is an independent expression that can unify with its own
// siblings before the outer `iftype` is checked.
static bool is_else_of_iftype(ast_t* ast)
{
  ast_t* cur = ast;
  ast_t* parent = ast_parent(cur);

  while((parent != NULL) && (ast_id(parent) == TK_SEQ) &&
    (ast_childlast(parent) == cur))
  {
    cur = parent;
    parent = ast_parent(cur);
  }

  return (parent != NULL) && (ast_id(parent) == TK_IFTYPE_SET) &&
    (ast_childidx(parent, 1) == cur);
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

    ast_t* left_type = type;
    type = control_type_add_branch(opt, type, right);

    // The then branch's written type is a new tree. Free it unless the
    // result is that tree or holds it.
    if(left_type != type)
      ast_free_unattached(left_type);
  }

  if((type == NULL) && !check_code_after_jump(opt, ast))
    return false;

  ast_settype(ast, type);

  // Sibling unification does not apply per-branch iftype narrowings. Defer it
  // so enclosing coercion uses the narrowed target first and falls back to
  // siblings when that target gives no type for a literal.
  bool unify_now = true;

  if(is_type_literal(type) && (ast_type(type) != NULL))
  {
    antecedent_call_target_t call_target = ANTECEDENT_TARGET_NONE;
    ast_t* target = iftype_declared_target(opt, ast, true, NULL, &call_target);

    if((target != NULL) || (call_target != ANTECEDENT_TARGET_NONE))
    {
      ast_free_unattached(target);
      // Unify eagerly only at the outermost iftype of a chain feeding an
      // uninferred call parameter, and only when every branch can unify
      // cleanly without partial mutation.
      unify_now = (call_target == ANTECEDENT_TARGET_UNINFERRED) &&
        !is_else_of_iftype(ast) &&
        literal_can_unify_siblings(ast, opt);
    }
  }

  if(unify_now)
    literal_unify_control(ast, opt);

  return true;
}

bool expr_while(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_WHILE);
  AST_GET_CHILDREN(ast, cond, body, else_clause);

  if(jumps_away_no_value(opt, cond, "a condition"))
    return false;

  ast_t* cond_type = ast_type(cond);

  if(is_typecheck_error(cond_type))
    return false;

  if(!is_bool(cond_type))
  {
    ast_error(opt->check.errors, cond, "condition must be a Bool");
    return false;
  }

  // Union with any existing type due to a break expression.
  ast_t* type = ast_type(ast);

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)) ||
      !alias_if_code_follows(opt, body))
      return false;

    ast_t* prev_type = type;
    type = control_type_add_branch(opt, type, body);

    // type may have been a freshly-built tree from a prior break
    // expression's accumulation. Free it if control_type_add_branch
    // did not return it as-is.
    if(type != prev_type)
      ast_free_unattached(prev_type);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(else_clause)))
    {
      ast_free_unattached(type);
      return false;
    }

    ast_t* prev_type = type;
    type = control_type_add_branch(opt, type, else_clause);

    if(type != prev_type)
      ast_free_unattached(prev_type);
  }

  // A loop with no value-producing exit yields nothing and control never
  // resumes past it (AST_FLAG_JUMPS_AWAY).
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY) &&
    !check_code_after_jump(opt, ast))
    return false;

  ast_settype(ast, type);
  literal_unify_control(ast, opt);

  return true;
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

bool expr_repeat(pass_opt_t* opt, ast_t* ast)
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

  if(jumps_away_no_value(opt, cond, "a condition"))
    return false;

  ast_t* cond_type = ast_type(cond);

  if(is_typecheck_error(cond_type))
    return false;

  if(!is_bool(cond_type))
  {
    ast_error(opt->check.errors, cond, "condition must be a Bool");
    return false;
  }

  // Union with any existing type due to a break expression.
  ast_t* type = ast_type(ast);

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    if(is_typecheck_error(ast_type(body)) ||
      !alias_if_code_follows(opt, body))
      return false;

    ast_t* prev_type = type;
    type = control_type_add_branch(opt, type, body);

    if(type != prev_type)
      ast_free_unattached(prev_type);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY) && repeat_has_else(ast))
  {
    if(is_typecheck_error(ast_type(else_clause)))
    {
      ast_free_unattached(type);
      return false;
    }

    ast_t* prev_type = type;
    type = control_type_add_branch(opt, type, else_clause);

    if(type != prev_type)
      ast_free_unattached(prev_type);
  }

  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY) &&
    !check_code_after_jump(opt, ast))
    return false;

  ast_settype(ast, type);
  literal_unify_control(ast, opt);

  return true;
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

  ast_t* then_type = ast_type(then_clause);

  if(is_typecheck_error(then_type))
  {
    ast_free_unattached(type);
    return false;
  }

  if(is_type_literal(then_type))
  {
    ast_error(opt->check.errors, then_clause,
      "Cannot infer type of unused literal");
    ast_free_unattached(type);
    return false;
  }

  ast_settype(ast, type);

  literal_unify_control(ast, opt);

  return true;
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

  ast_t* dispose_type = ast_type(dispose_clause);

  if(is_typecheck_error(dispose_type))
  {
    ast_free_unattached(type);
    return false;
  }

  if(is_type_literal(dispose_type))
  {
    ast_error(opt->check.errors, dispose_clause,
      "Cannot infer type of unused literal");
    ast_free_unattached(type);
    return false;
  }

  ast_settype(ast, type);

  literal_unify_control(ast, opt);

  return true;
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

  ast_t* r_type = recover_type(type, ast_id(cap), ast, opt);

  if(r_type == NULL)
  {
    ast_error(opt->check.errors, ast, "can't recover to this capability");
    ast_error_continue(opt->check.errors, expr, "expression type is %s",
      ast_print_type(type, opt->strtab));
    return false;
  }

  ast_settype(ast, r_type);

  return true;
}

bool expr_break(pass_opt_t* opt, ast_t* ast)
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
      if(is_type_literal(ast_type(body)))
      {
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
          return false;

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

      if(written != loop_type)
        ast_free_unattached(written);
    }

    ast_settype(loop, loop_type);
  }

  return true;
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

      if(!is_subtype(body_type, type, &info, opt))
      {
        ast_t* narrowed = ast_dup(type);
        control_narrow_by_enclosing_iftypes(narrowed, ast,
          opt->check.frame->method_body);

        bool narrowed_ok = is_subtype(body_type, narrowed, NULL, opt);

        if(narrowed_ok)
          errorframe_discard(&info);

        // An iftype that is the returned value can fit where its own type
        // doesn't, when each branch fits.
        if(!narrowed_ok)
          narrowed_ok = iftype_retype_to_fit(opt, body, narrowed,
            IFTYPE_FIT_NORMAL, &info);

        ast_free_unattached(narrowed);

        if(!narrowed_ok)
        {
          errorframe_t frame = NULL;
          ast_t* last = ast_childlast(body);
          ast_error_frame(&frame, last,
            "returned value isn't the return type");
          ast_error_frame(&frame, type, "function return type: %s",
            ast_print_type(type, opt->strtab));
          ast_error_frame(&frame, body_type, "returned value type: %s",
            ast_print_type(body_type, opt->strtab));
          errorframe_append(&frame, &info);
          errorframe_report(&frame, opt->check.errors);
          ok = false;
        }
      }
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

static bool visit_loop_breaks(pass_opt_t* opt, ast_t* loop, ast_t* ast,
  iftype_branches_fn_t pick_branches, ffi_bare_lambda_fn_t on_lambda,
  void* ctx)
{
  if(ast == NULL)
    return true;

  switch(ast_id(ast))
  {
    case TK_BREAK:
      if(break_value_loop(ast) == loop)
        return visit_loop_breaks(opt, loop, ast_child(ast), pick_branches,
          on_lambda, ctx) &&
          control_visit_ffi_arg_bare_lambdas(opt, ast_child(ast),
            pick_branches, on_lambda, ctx);
      return true;

    case TK_IFTYPE_SET:
    {
      ast_t* first = NULL;
      ast_t* second = NULL;
      pick_branches(ast, &first, &second, ctx);
      return visit_loop_breaks(opt, loop, first, pick_branches, on_lambda,
        ctx) &&
        visit_loop_breaks(opt, loop, second, pick_branches, on_lambda, ctx);
    }

    case TK_WHILE:
    case TK_REPEAT:
      // Breaks inside an inner loop's cond or body target the inner loop;
      // only its else clause can break out of `loop`.
      return visit_loop_breaks(opt, loop, ast_childidx(ast, 2), pick_branches,
        on_lambda, ctx);

    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      return true;

    default:
      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(!visit_loop_breaks(opt, loop, child, pick_branches, on_lambda, ctx))
          return false;
      }
      return true;
  }
}

static bool is_pointer_type(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return is_pointer_type(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool r = is_pointer_type(unfolded);
      ast_free_unattached(unfolded);
      return r;
    }

    default:
      return is_pointer(type);
  }
}

bool control_visit_ffi_arg_bare_lambdas(pass_opt_t* opt, ast_t* arg,
  iftype_branches_fn_t pick_branches, ffi_bare_lambda_fn_t on_lambda,
  void* ctx)
{
  if((arg == NULL) || (ast_id(arg) == TK_NONE) ||
    ast_checkflag(arg, AST_FLAG_JUMPS_AWAY))
    return true;

  ast_t* type = ast_type(arg);

  if(type == NULL)
    return true;

  ast_t* inner = branch_value(arg);

  if((inner == NULL) || (ast_id(inner) == TK_NONE) ||
    ast_checkflag(inner, AST_FLAG_JUMPS_AWAY))
    return true;

  const char* name = bare_lambda_method(type, opt);

  if((name == NULL) && !is_pointer_type(type))
    return true;

  switch(ast_id(inner))
  {
    case TK_IFTYPE_SET:
    {
      ast_t* first = NULL;
      ast_t* second = NULL;
      pick_branches(inner, &first, &second, ctx);
      return control_visit_ffi_arg_bare_lambdas(opt, first, pick_branches,
        on_lambda, ctx) &&
        control_visit_ffi_arg_bare_lambdas(opt, second, pick_branches,
          on_lambda, ctx);
    }

    case TK_RECOVER:
      return control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 1),
        pick_branches, on_lambda, ctx);

    case TK_DISPOSING_BLOCK:
      return control_visit_ffi_arg_bare_lambdas(opt, ast_child(inner),
        pick_branches, on_lambda, ctx);

    case TK_IF:
    case TK_IFDEF:
      return control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 1),
        pick_branches, on_lambda, ctx) &&
        control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 2),
          pick_branches, on_lambda, ctx);

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      return control_visit_ffi_arg_bare_lambdas(opt, ast_child(inner),
        pick_branches, on_lambda, ctx) &&
        control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 1),
          pick_branches, on_lambda, ctx);

    case TK_MATCH:
    {
      ast_t* cases = ast_childidx(inner, 1);

      if(ast_id(cases) == TK_CASES)
      {
        for(ast_t* c = ast_child(cases); c != NULL; c = ast_sibling(c))
        {
          if(!control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(c, 2),
            pick_branches, on_lambda, ctx))
            return false;
        }
      }

      return control_visit_ffi_arg_bare_lambdas(opt, ast_childidx(inner, 2),
        pick_branches, on_lambda, ctx);
    }

    case TK_WHILE:
    {
      AST_GET_CHILDREN(inner, cond, body, else_clause);
      return visit_loop_breaks(opt, inner, cond, pick_branches, on_lambda,
        ctx) &&
        visit_loop_breaks(opt, inner, body, pick_branches, on_lambda, ctx) &&
        control_visit_ffi_arg_bare_lambdas(opt, body, pick_branches, on_lambda,
          ctx) &&
        control_visit_ffi_arg_bare_lambdas(opt, else_clause, pick_branches,
          on_lambda, ctx);
    }

    case TK_REPEAT:
    {
      AST_GET_CHILDREN(inner, body, cond, else_clause);
      return visit_loop_breaks(opt, inner, body, pick_branches, on_lambda,
        ctx) &&
        visit_loop_breaks(opt, inner, cond, pick_branches, on_lambda, ctx) &&
        control_visit_ffi_arg_bare_lambdas(opt, body, pick_branches, on_lambda,
          ctx) &&
        control_visit_ffi_arg_bare_lambdas(opt, else_clause, pick_branches,
          on_lambda, ctx);
    }

    default:
      return (name != NULL) ? on_lambda(arg, type, name, ctx) : true;
  }
}
