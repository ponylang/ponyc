#include "infer.h"
#include "array.h"
#include "call.h"
#include "control.h"
#include "literal.h"
#include "reference.h"
#include "../ast/astbuild.h"
#include "../pass/expr.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/guard.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../type/type_assume.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/union_fold.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

typedef enum
{
  REASON_NO_POSITION,
  REASON_NOT_BINDABLE,
  REASON_NO_ARGUMENT,
  REASON_NO_EVIDENCE,
  REASON_LITERAL_ONLY,
  REASON_UNTYPED_ARG,
  REASON_DEPENDENT,
  REASON_DEFAULT_UNDECIDED
} unbound_reason_t;

typedef enum
{
  REC_UNBOUND,
  REC_BOUND,
  REC_PINNED,
  REC_CONFLICT
} record_state_t;

#define NOT_INFERRED_ERROR \
  "could not infer the type arguments of '%s%s%s' from this call's arguments"

// A type that an argument gives for a type parameter.
typedef struct evidence_t
{
  ast_t* type;
  ast_t* arg;

  // Only for direct positions: every argument in a direct position fits `type`.
  bool accepts_all;

  struct evidence_t* next;
} evidence_t;

typedef struct
{
  record_state_t state;
  ast_t* typeparam;

  // `direct` has the types from parameters whose type is the type parameter
  // itself. `nested` has those from parameters whose type only contains it. The
  // state is set once both lists are complete, so it doesn't depend on the
  // order of the arguments.
  evidence_t* direct;
  evidence_t* nested;

  // The type argument is the default, although the arguments give a type.
  bool default_kept;

  // The kept default violates the constraint with the resolved type arguments.
  bool default_violates;

  // The default violated the constraint, or an argument with a literal type
  // didn't fit it or a default that depends on it, so the type that the
  // arguments give is used.
  bool default_rejected;

  union
  {
    struct
    {
      unbound_reason_t reason;
      ast_t* anchor;
      const char* detail;
    } unbound;

    struct
    {
      ast_t* type;
      ast_t* arg;
    } bound;

    struct
    {
      ast_t* type;
      ast_t* arg;
    } pinned;

    struct
    {
      evidence_t* a;
      evidence_t* b;

      // The types aren't the same, but either could be used: every argument
      // fits both, or, for nested types, each is a subtype of the other.
      bool equivalent;
    } conflict;
  };
} infer_record_t;

// True when def is one of the type parameters in the given list, by root
// pointer (scope resolution stores the original definition in ast_data).
static bool is_typeparam_of(ast_t* def, ast_t* typeparams)
{
  ast_t* root = typeparam_root(def);

  ast_t* tp = ast_child(typeparams);
  while(tp != NULL)
  {
    if(typeparam_root(tp) == root)
      return true;
    tp = ast_sibling(tp);
  }

  return false;
}

bool type_mentions_typeparams(ast_t* type, ast_t* typeparams)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    return is_typeparam_of(def, typeparams);
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(type_mentions_typeparams(child, typeparams))
      return true;
  }

  return false;
}

// type_mentions_typeparams, or type_mentions_one_typeparam for one of them.
typedef bool (*mentions_fn)(ast_t* type, ast_t* typeparams);

// As `mentions`, but not if the type parameters are only in type arguments that
// an alias drops: with `type Drop[X] is U8`, `Drop[A]` is a U8.
static bool depends_on(ast_t* type, ast_t* typeparams, mentions_fn mentions)
{
  if(!mentions(type, typeparams))
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
    return true;

  bool alias = ast_id(type) == TK_TYPEALIASREF;
  ast_t* parts = alias ? ast_childidx(type, 1) : type;
  size_t i = 0;

  for(ast_t* c = ast_child(parts); c != NULL; c = ast_sibling(c), i++)
  {
    if((!alias || (typealias_param_paths((ast_t*)ast_data(type), i) != 0)) &&
      depends_on(c, typeparams, mentions))
      return true;
  }

  return false;
}

// The tuple that `type`, a written union, is if all its members are equivalent
// tuples, or NULL. The expr pass joins those, but not in the traits pass, or in
// a type that comes from an alias or from type arguments. If ponyc can't tell
// whether they are equivalent, the union itself is an error. The caller frees
// the result.
static ast_t* tuple_of_union(ast_t* type, pass_opt_t* opt)
{
  bool undecided = false;
  ast_t* joined = type_join_own_tuples(opt, JOIN_EXACT, type, &undecided);

  if((joined == NULL) || (ast_id(joined) == TK_TUPLETYPE))
    return joined;

  ast_free_unattached(joined);
  return NULL;
}

// infer_bindable_position for the type parameters that `mentions` takes. With
// `in_union`, `type` is in a union of equivalent tuples. An alias there is only
// a part of how the one tuple is written, so it doesn't keep a call from
// inferring. `opened` has the aliases that were opened and gave nothing.
// Aliases can name the same one in a number of ways that doubles at each level.
static bool is_bindable(ast_t* type, ast_t* typeparams, mentions_fn mentions,
  bool in_union, alias_memo_t** opened)
{
  if((type == NULL) || !depends_on(type, typeparams, mentions))
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    case TK_NOMINAL:
      return true;

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(!in_union || typealias_is_recursive((ast_t*)ast_data(type)) ||
        alias_memo_get(*opened, type, &ignored))
        return false;

      alias_memo_add(opened, type, NULL);
      ast_t* body = typealias_unfold_nested_keep_recursive(type);
      bool bindable = is_bindable(body, typeparams, mentions, true, opened);
      ast_free_unattached(body);
      return bindable;
    }

    case TK_TUPLETYPE:
      in_union = in_union || ast_checkflag(type, AST_FLAG_WRITTEN_AS_UNION);

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(is_bindable(c, typeparams, mentions, in_union, opened))
          return true;
      }

      return false;

    case TK_UNIONTYPE:
    {
      ast_t* tuple = tuple_of_union(type, pass_active_opt());
      bool bindable = is_bindable(tuple, typeparams, mentions, true, opened);
      ast_free_unattached(tuple);
      return bindable;
    }

    default:
      return false;
  }
}

static bool is_bindable_for(ast_t* type, ast_t* typeparams,
  mentions_fn mentions)
{
  alias_memo_t* opened = NULL;
  bool bindable = is_bindable(type, typeparams, mentions, false, &opened);
  alias_memo_free(opened);
  return bindable;
}

static bool bindable_position_one(ast_t* type, ast_t* tp_node)
{
  return is_bindable_for(type, tp_node, type_mentions_one_typeparam);
}

bool infer_bindable_position(ast_t* type, ast_t* typeparams)
{
  return is_bindable_for(type, typeparams, type_mentions_typeparams);
}

static bool has_default_typearg(ast_t* typeparams)
{
  for(ast_t* typeparam = ast_child(typeparams); typeparam != NULL;
    typeparam = ast_sibling(typeparam))
  {
    if(ast_id(ast_childidx(typeparam, 2)) != TK_NONE)
      return true;
  }

  return false;
}

bool infer_uses_arg(ast_t* type, ast_t* typeparams)
{
  // At a position that isn't bindable, an argument can only reject a default.
  return infer_bindable_position(type, typeparams) ||
    (has_default_typearg(typeparams) &&
    type_mentions_typeparams(type, typeparams));
}

static bool antecedent_typeparam_safe(ast_t* type, ast_t* typeparams)
{
  ast_t* constraint = typeparam_constraint(type);

  if(constraint == NULL)
    return false;

  return !type_mentions_typeparams(constraint, typeparams);
}

ast_t* antecedent_prune(ast_t* type, ast_t* typeparams)
{
  if(type == NULL || typeparams == NULL || ast_id(typeparams) == TK_NONE)
    return type;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return antecedent_typeparam_safe(type, typeparams) ? type : NULL;

    case TK_NOMINAL:
    {
      if(type_mentions_typeparams(type, typeparams))
        return NULL;
      return type;
    }

    case TK_TUPLETYPE:
    case TK_ARROW:
    case TK_FUNTYPE:
    {
      if(type_mentions_typeparams(type, typeparams))
        return NULL;
      return type;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* survivor = NULL;
      size_t survivors = 0;
      bool any_dropped = false;

      ast_t* member = ast_child(type);
      while(member != NULL)
      {
        if(ast_id(member) == TK_TYPEPARAMREF)
        {
          if(antecedent_typeparam_safe(member, typeparams))
          {
            survivor = member;
            survivors++;
          }
          else
          {
            any_dropped = true;
          }
        }
        else if(!type_mentions_typeparams(member, typeparams))
        {
          survivor = member;
          survivors++;
        }
        else
        {
          any_dropped = true;
        }
        member = ast_sibling(member);
      }

      if(!any_dropped)
        return type;

      if(survivors == 1)
        return survivor;

      return NULL;
    }

    case TK_TYPEALIASREF:
    {
      if(type_mentions_typeparams(type, typeparams))
        return NULL;
      return type;
    }

    default:
      return type;
  }
}

ast_t* antecedent_parent(ast_t* ast, bool through_array)
{
  ast_t* parent = ast_parent(ast);

  if(!gets_expected_type(parent, ast))
    return NULL;

  switch(ast_id(parent))
  {
    case TK_SEQ:
    {
      if(ast_childlast(parent) == ast)
        return parent;

      if(ast_id(ast_parent(parent)) == TK_ARRAY)
        return parent;

      return NULL;
    }

    case TK_ARRAY:
      return through_array ? parent : NULL;

    case TK_DOT:
      return (through_array && (ast_id(ast) == TK_ARRAY) &&
        is_receiver_of_values(ast)) ? parent : NULL;

    case TK_BREAK:
      return break_value_loop(parent);

    case TK_TUPLE:
    case TK_RECOVER:
    case TK_IF:
    case TK_IFDEF:
    case TK_IFTYPE:
    case TK_IFTYPE_SET:
    case TK_THEN:
    case TK_ELSE:
    case TK_WHILE:
    case TK_REPEAT:
    case TK_MATCH:
    case TK_CASES:
    case TK_CASE:
    case TK_TRY:
    case TK_TRY_NO_CHECK:
    case TK_DISPOSING_BLOCK:
      return parent;

    case TK_CALL:
      return (ast_id(ast) == TK_DOT) ? parent : NULL;

    default:
      return NULL;
  }
}

// Whether `node`, a part of `argument`, gets its expected type from the
// expected type of `argument`. When `through_array` is true, also walks
// through `TK_ARRAY` and `.values()`.
static bool antecedent_is_argument(ast_t* node, ast_t* argument,
  bool through_array)
{
  if((ast_id(node) == TK_ARRAY) && (node != argument))
  {
    ast_t* parent = ast_parent(node);

    if((ast_id(parent) == TK_DOT) && (ast_child(parent) == node))
    {
      if(!is_receiver_of_values(node))
        return false;

      node = parent;
    }
  }

  while((node != NULL) && (node != argument))
    node = antecedent_parent(node, through_array);

  return node != NULL;
}

// Whether `node` was visited and has no type, because of an error or because it
// jumps away. False for a TK_NONE, which stands for a missing argument.
static bool visited_without_type(ast_t* node)
{
  return (ast_id(node) != TK_NONE) && expr_visit_done(node) &&
    is_typecheck_error(ast_type(node));
}

// True when a node in the argument's subtree is antecedent-dependent:
// an array literal, lambda, object literal, or `as` cast reachable through
// propagation contexts from the argument root. One with an error isn't,
// because it never gets a type.
static bool subtree_has_dependent(ast_t* node, ast_t* argument)
{
  switch(ast_id(node))
  {
    case TK_ARRAY:
    case TK_LAMBDA:
    case TK_BARELAMBDA:
    case TK_OBJECT:
    case TK_AS:
      return !visited_without_type(node) &&
        antecedent_is_argument(node, argument, false);

    default:
      break;
  }

  // Don't enter lambda/object bodies.
  if(ast_id(node) == TK_FUN || ast_id(node) == TK_BE ||
    ast_id(node) == TK_NEW)
    return false;

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    if(subtree_has_dependent(child, argument))
      return true;
  }

  return false;
}

static bool is_antecedent_dependent(ast_t* arg)
{
  // subtree_has_dependent doesn't look inside an array literal that isn't in
  // the value. A `break [3]` in it can still be the value of a loop around it.
  return subtree_has_dependent(arg, arg) || infer_needs_antecedent_type(arg) ||
    iftype_waits_for_typearg(arg);
}

// True when a lambda or bare lambda has any parameter without an explicit
// type annotation.
static bool lambda_has_untyped_params(ast_t* node)
{
  ast_t* params = ast_childidx(node, 3);

  if(ast_id(params) == TK_NONE)
    return false;

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(ast_childidx(p, 1)) == TK_NONE)
      return true;
  }

  return false;
}

// True when an array literal has no explicit `as` type annotation.
static bool array_has_no_explicit_type(ast_t* node)
{
  return ast_id(ast_child(node)) == TK_NONE;
}

static bool is_until_cond(ast_t* node)
{
  ast_t* parent = ast_parent(node);
  return (ast_id(parent) == TK_REPEAT) && (frame_loop_cond(parent) == node);
}

// Whether `node` has an expression that only the expr pass can find to always
// jump away. That takes a match without an else (expr_match), in it or as it.
// If this misses one, valid calls can fail type argument inference.
static bool may_jump_away_in_expr_pass(ast_t* node)
{
  if((ast_id(node) == TK_MATCH) &&
    (ast_id(ast_childidx(node, 2)) == TK_NONE))
    return true;

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    if(may_jump_away_in_expr_pass(child))
      return true;
  }

  return false;
}

// Like subtree_has_dependent, but only matches dependent expressions that lack
// explicit types: ones that can fail if visited before the parameter type is
// reified. An array with `as String val` or a lambda with all typed parameters
// can be visited early and provide evidence for inference.
//
// If `certain` is true, only matches expressions that need the type whatever
// the expr pass finds in the bodies of repeat loops. A break in an `until`
// condition gives its value to nothing if the loop's body always leaves the
// loop, so an expression in that value isn't certain to need the type. It still
// counts if the loop is below a node that visit_to_needed can't enter
// (visits_children_first).
static bool subtree_needs_antecedent(ast_t* node, ast_t* argument, bool certain)
{
  switch(ast_id(node))
  {
    case TK_ARRAY:
    case TK_LAMBDA:
    case TK_BARELAMBDA:
    {
      bool needs_type = false;

      if(ast_id(node) == TK_ARRAY)
        needs_type = array_has_no_explicit_type(node);
      else
        needs_type = lambda_has_untyped_params(node);

      if(needs_type && antecedent_is_argument(node, argument, false))
        return true;

      // A break in an element can still give a loop around it its value.
      break;
    }

    // Object literals and `as` casts always have explicit types.
    case TK_OBJECT:
    case TK_AS:
      break;

    default:
      break;
  }

  if(ast_id(node) == TK_FUN || ast_id(node) == TK_BE ||
    ast_id(node) == TK_NEW)
    return false;

  certain = certain && visits_children_first(node);

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    // The visit of the body can find that it always leaves the loop. Then a
    // break in the `until` condition gives its value to nothing.
    if(certain && is_until_cond(child) &&
      may_jump_away_in_expr_pass(ast_child(node)))
      continue;

    if(subtree_needs_antecedent(child, argument, certain))
      return true;
  }

  return false;
}

bool infer_needs_antecedent_type(ast_t* arg)
{
  return subtree_needs_antecedent(arg, arg, false);
}

// Visits `*node`, a part of `argument`, in the expr pass, up to the first part
// that needs an antecedent type. Sets `stopped` if there is one; a later visit
// of `argument` does the rest. If `argument` needs a type whatever the visit
// finds in loop bodies, nothing is visited. Returns false if the expr pass must
// stop.
static bool visit_to_needed(pass_opt_t* opt, ast_t** node, ast_t* argument,
  bool* stopped)
{
  if(subtree_needs_antecedent(*node, argument, false))
  {
    if(((*node == argument) || is_until_cond(*node)) &&
      subtree_needs_antecedent(*node, argument, true))
    {
      *stopped = true;
      return true;
    }

    pony_assert(visits_children_first(*node));
    bool pop = frame_push(&opt->check, *node);
    bool ok = true;

    for(ast_t* child = ast_child(*node); ok && !*stopped && (child != NULL);
      child = ast_sibling(child))
      ok = visit_to_needed(opt, &child, argument, stopped);

    if(pop)
      frame_pop(&opt->check);

    if(!ok || *stopped)
      return ok;
  }

  // Finish this node before its next sibling: whether an `until` condition
  // needs a type depends on what the loop's body does.
  return ast_visit(node, pass_pre_expr, pass_expr, opt, PASS_EXPR) !=
    AST_FATAL;
}

// Whether `node` is a control-flow expression that can take the expected type
// from its context when it combines struct branches, or the branches of an
// iftype (check_control_value).
static bool combines_branches(ast_t* node)
{
  switch(ast_id(node))
  {
    case TK_IF:
    case TK_IFDEF:
    case TK_IFTYPE_SET:
    case TK_WHILE:
    case TK_REPEAT:
    case TK_TRY:
    case TK_TRY_NO_CHECK:
    case TK_MATCH:
      return true;

    default:
      return false;
  }
}

// Whether combines_branches is true for `node` or a part of it.
static bool subtree_combines_branches(ast_t* node)
{
  if(combines_branches(node))
    return true;

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    if(subtree_combines_branches(child))
      return true;
  }

  return false;
}

// Whether `node`, a part of `argument`, is or has an expression that may take a
// type from the parameter or the left side that `argument` is for. It isn't
// true for a control expression that gives `argument` its value, except
// `iftype` and `break`; visit_before_type checks other control branches.
static bool subtree_may_take_type(pass_opt_t* opt, ast_t* node, ast_t* argument)
{
  switch(ast_id(node))
  {
    case TK_ARRAY:
    case TK_LAMBDA:
    case TK_BARELAMBDA:
    case TK_IFTYPE_SET:
      if(antecedent_is_argument(node, argument, true))
        return true;
      break;

    // A partial application becomes a lambda, which takes its capability.
    case TK_CALL:
      if(call_is_partial_app(opt, node) &&
        antecedent_is_argument(node, argument, true))
        return true;
      break;

    // The value goes to the loop, from any place in its body.
    case TK_BREAK:
      if(subtree_combines_branches(node) &&
        antecedent_is_argument(ast_child(node), argument, true))
        return true;
      break;

    // Don't enter lambda/object bodies.
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      return false;

    default: {}
  }

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    if(subtree_may_take_type(opt, child, argument))
      return true;
  }

  return false;
}

bool infer_has_scope_decl(ast_t* node)
{
  if((node == NULL) || ast_has_scope(node))
    return false;

  switch(ast_id(node))
  {
    case TK_LET:
    case TK_VAR:
      return true;

    case TK_LAMBDA:
    case TK_BARELAMBDA:
    case TK_OBJECT:
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      return false;

    default: {}
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
  {
    if(infer_has_scope_decl(child))
      return true;
  }

  return false;
}

static bool case_pattern_or_guard_stopped(ast_t* c)
{
  AST_GET_CHILDREN(c, pattern, guard);

  return ((ast_id(pattern) != TK_NONE) && !expr_visit_done(pattern)) ||
    ((ast_id(guard) != TK_NONE) && !expr_visit_done(guard));
}

static bool any_case_pattern_or_guard_stopped(ast_t* cases)
{
  for(ast_t* c = ast_child(cases); c != NULL; c = ast_sibling(c))
  {
    if(case_pattern_or_guard_stopped(c))
      return true;
  }

  return false;
}

static bool any_child_may_take_type(pass_opt_t* opt, ast_t* node,
  ast_t* argument)
{
  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
  {
    if(subtree_may_take_type(opt, child, argument))
      return true;
  }

  return false;
}

// Whether a part of `node` that may give `argument` its value has a struct
// type. The children of `node` have types.
static bool has_struct_branch(ast_t* node, ast_t* argument, pass_opt_t* opt)
{
  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* type = ((ast_id(child) == TK_SEQ) &&
      antecedent_is_argument(child, argument, true)) ? ast_type(child) : NULL;

    if(type != NULL)
    {
      switch(ast_id(type))
      {
        case TK_NOMINAL:
        case TK_UNIONTYPE:
        case TK_ISECTTYPE:
        case TK_TUPLETYPE:
        case TK_ARROW:
        case TK_TYPEPARAMREF:
        case TK_TYPEALIASREF:
          if(type_union_member(type, opt) == UNION_MEMBER_STRUCT)
            return true;
          break;

        // A literal, an error, or no value.
        default: {}
      }
    }

    if(has_struct_branch(child, argument, opt))
      return true;
  }

  return false;
}

bool infer_should_visit_after_stop(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((opt->check.frame->method != NULL) &&
    (ast_id(opt->check.frame->method) == TK_NEW));
  return (find_this_field_assignment(ast) != NULL) &&
    !has_this_completeness_may_change(opt, ast) &&
    !has_assign_previous_value_may_change(opt, ast);
}

static bool visit_before_type(pass_opt_t* opt, ast_t** node, ast_t* argument,
  bool* stopped);

static bool visit_siblings_before_type(pass_opt_t* opt, ast_t* first,
  ast_t* argument, bool check_scope_decl, bool* stopped)
{
  bool prev_stopped = false;
  bool ok = true;

  for(ast_t* child = first; ok && (child != NULL); child = ast_sibling(child))
  {
    if(ast_id(child) == TK_NONE)
      continue;

    if(prev_stopped && !infer_should_visit_after_stop(opt, child))
    {
      if(check_scope_decl && infer_has_scope_decl(child))
        break;

      continue;
    }

    bool child_stopped = false;
    ok = visit_before_type(opt, &child, argument, &child_stopped);

    if(child_stopped)
    {
      *stopped = true;
      prev_stopped = true;

      if(check_scope_decl && infer_has_scope_decl(child))
        break;
    }
  }

  return ok;
}

// Visits `*node`, a part of `argument`, in the expr pass, leaving parts that
// may take a type from the parameter or the left side unvisited while still
// visiting sibling control branches and later parts that satisfy
// infer_should_visit_after_stop. This leaves more unvisited than
// visit_to_needed does: a lambda with typed parameters needs no type, but it
// can take its result type, and an array literal with an element type can take
// its capability.
static bool visit_before_type(pass_opt_t* opt, ast_t** node, ast_t* argument,
  bool* stopped)
{
  if(expr_visit_done(*node))
    return true;

  if(antecedent_is_argument(*node, argument, true))
  {
    switch(ast_id(*node))
    {
      case TK_ARRAY:
      {
        bool ok = true;

        if(find_this_field_assignment(*node) != NULL)
        {
          if(!ast_has_annotation(*node, EARLY_VISITED_ARRAY_ANNOTATION,
            opt->strtab))
            ast_add_internal_annotation(*node, EARLY_VISITED_ARRAY_ANNOTATION,
              opt->strtab);

          // Array literal elements share one scope, so a stopped or skipped
          // declaration prevents typing later elements that may use it.
          ast_t* elements = ast_childidx(*node, 1);
          bool elem_stopped = false;
          ok = visit_siblings_before_type(opt, ast_child(elements), argument,
            true, &elem_stopped);
        }

        *stopped = true;
        return ok;
      }

      case TK_LAMBDA:
      case TK_BARELAMBDA:
      {
        ast_t* captures = ast_childidx(*node, 4);

        if((ast_id(captures) == TK_LAMBDACAPTURES) &&
          (find_this_field_assignment(captures) != NULL) &&
          !subtree_may_take_type(opt, captures, argument))
        {
          if(ast_visit(&captures, pass_pre_expr, pass_expr, opt, PASS_EXPR) ==
            AST_FATAL)
            return false;
        }

        *stopped = true;
        return true;
      }

      case TK_CALL:
      {
        if(call_is_partial_app(opt, *node))
        {
          if((find_this_field_assignment(*node) != NULL) &&
            !any_child_may_take_type(opt, *node, argument) &&
            !call_pre_visit_partial_app(opt, node))
            return false;

          *stopped = true;
          return true;
        }

        ast_t* lhs = ast_child(*node);

        if((ast_id(lhs) == TK_DOT) && (ast_id(ast_child(lhs)) == TK_ARRAY) &&
          is_receiver_of_values(ast_child(lhs)))
        {
          ast_t* array = ast_child(lhs);
          bool ok = true;

          if(find_this_field_assignment(array) != NULL)
          {
            bool arr_stopped = false;
            ok = visit_before_type(opt, &array, argument, &arr_stopped);
          }

          *stopped = true;
          return ok;
        }

        break;
      }

      default: {}
    }
  }

  bool may_give_value = visits_children_first(*node) &&
    antecedent_is_argument(*node, argument, true);

  if(may_give_value || subtree_may_take_type(opt, *node, argument))
  {
    if(!visits_children_first(*node))
    {
      *stopped = true;
      return true;
    }

    bool pop = frame_push(&opt->check, *node);
    bool ok = true;

    switch(ast_id(*node))
    {
      case TK_IF:
      case TK_IFDEF:
      {
        ast_t* cond = ast_child(*node);
        ast_t* body = ast_sibling(cond);
        ast_t* else_clause = ast_sibling(body);
        ast_t* else_cond = ast_sibling(else_clause);
        bool cond_stopped = false;

        ok = visit_before_type(opt, &cond, argument, &cond_stopped);

        if(ok && cond_stopped)
        {
          *stopped = true;
        }
        else if(ok)
        {
          bool body_stopped = false;
          bool else_stopped = false;
          ok = visit_before_type(opt, &body, argument, &body_stopped);

          if(ok && (else_clause != NULL) && (ast_id(else_clause) != TK_NONE))
            ok = visit_before_type(opt, &else_clause, argument, &else_stopped);

          if(body_stopped || else_stopped)
            *stopped = true;
          else if(ok && (else_cond != NULL))
            ok = visit_before_type(opt, &else_cond, argument, stopped);
        }
        break;
      }

      case TK_IFTYPE_SET:
      {
        ast_t* left = ast_child(*node);
        ast_t* right = ast_sibling(left);
        bool left_stopped = false;
        bool right_stopped = false;

        ok = visit_before_type(opt, &left, argument, &left_stopped);

        if(ok && (right != NULL))
          ok = visit_before_type(opt, &right, argument, &right_stopped);

        if(left_stopped || right_stopped)
          *stopped = true;
        break;
      }

      case TK_CASES:
      {
        for(ast_t* c = ast_child(*node); ok && (c != NULL); c = ast_sibling(c))
        {
          bool case_stopped = false;
          ok = visit_before_type(opt, &c, argument, &case_stopped);

          if(case_stopped)
          {
            *stopped = true;

            if(case_pattern_or_guard_stopped(c))
              break;
          }
        }
        break;
      }

      case TK_MATCH:
      {
        AST_GET_CHILDREN(*node, operand, cases, else_clause);
        bool op_stopped = false;
        ok = visit_before_type(opt, &operand, argument, &op_stopped);

        if(ok && op_stopped)
        {
          *stopped = true;
        }
        else if(ok)
        {
          bool cases_stopped = false;
          ok = visit_before_type(opt, &cases, argument, &cases_stopped);

          if(cases_stopped)
            *stopped = true;

          if(ok && (ast_id(else_clause) != TK_NONE) &&
            (!cases_stopped || !any_case_pattern_or_guard_stopped(cases) ||
              infer_should_visit_after_stop(opt, else_clause)))
          {
            bool else_stopped = false;
            ok = visit_before_type(opt, &else_clause, argument, &else_stopped);

            if(else_stopped)
              *stopped = true;
          }
        }
        break;
      }

      case TK_TRY:
      case TK_TRY_NO_CHECK:
        ok = visit_siblings_before_type(opt, ast_child(*node), argument, false,
          stopped);
        break;

      case TK_WHILE:
      {
        AST_GET_CHILDREN(*node, cond, body);
        bool cond_stopped = false;
        ok = visit_before_type(opt, &cond, argument, &cond_stopped);

        if(ok && cond_stopped)
          *stopped = true;
        else if(ok)
          ok = visit_siblings_before_type(opt, body, argument, false, stopped);
        break;
      }

      case TK_REPEAT:
      {
        AST_GET_CHILDREN(*node, body, cond);
        bool body_stopped = false;
        ok = visit_before_type(opt, &body, argument, &body_stopped);

        if(ok && body_stopped)
        {
          // `repeat_in_unreached_cond` requires `body` to finish the expr pass
          // before `cond` is visited.
          *stopped = true;
        }
        else if(ok)
        {
          ok = visit_siblings_before_type(opt, cond, argument, false, stopped);
        }
        break;
      }

      case TK_SEQ:
        ok = visit_siblings_before_type(opt, ast_child(*node), argument, true,
          stopped);
        break;

      case TK_TUPLE:
        ok = visit_siblings_before_type(opt, ast_child(*node), argument, false,
          stopped);
        break;

      default:
      {
        for(ast_t* child = ast_child(*node); ok && !*stopped && (child != NULL);
          child = ast_sibling(child))
          ok = visit_before_type(opt, &child, argument, stopped);
        break;
      }
    }

    if(pop)
      frame_pop(&opt->check);

    // An iftype can retype its branches to fit the expected type
    // (control_value_type_ok). Struct branches with different capabilities can
    // need their constructor calls recovered for the expected type before they
    // combine (control_value_type_ok).
    if(ok && !*stopped && may_give_value &&
      ((ast_id(*node) == TK_IFTYPE_SET) ||
        (combines_branches(*node) &&
          has_struct_branch(*node, argument, opt))))
      *stopped = true;

    if(!ok || *stopped)
      return ok;
  }

  return ast_visit(node, pass_pre_expr, pass_expr, opt, PASS_EXPR) !=
    AST_FATAL;
}

bool infer_visit_before_type(pass_opt_t* opt, ast_t** value, bool* stopped)
{
  pony_assert((opt->check.frame->method != NULL) &&
    (ast_id(opt->check.frame->method) == TK_NEW));
  return visit_before_type(opt, value, *value, stopped);
}

bool infer_visit_earlier_args_before_type(pass_opt_t* opt,
  call_arg_order_t* ao, size_t step)
{
  pony_assert((opt->check.frame->method != NULL) &&
    (ast_id(opt->check.frame->method) == TK_NEW));
  pony_assert(step <= ao->order_count);
  bool stopped = false;

  for(size_t p = 0; p < step; p++)
  {
    size_t pidx = ao->order[p];
    pony_assert(pidx < ao->count);
    ast_t* prev_arg = ao->arg_nodes[pidx];

    if((ast_id(prev_arg) == TK_NONE) || expr_visit_done(prev_arg))
      continue;

    if(stopped && !infer_should_visit_after_stop(opt, prev_arg))
      continue;

    bool p_stopped = false;

    if(!infer_visit_before_type(opt, &ao->arg_nodes[pidx], &p_stopped))
      return false;

    if(p_stopped)
      stopped = true;
  }

  return true;
}

bool infer_flush_deferred_args(pass_opt_t* opt, call_arg_order_t* ao,
  size_t limit, ast_t* target)
{
  pony_assert(limit <= ao->order_count);
  ast_t* method = opt->check.frame->method;

  if((method == NULL) || (ast_id(method) != TK_NEW) || (limit == 0) ||
    (target == NULL) || (ast_id(target) == TK_NONE) || expr_visit_done(target))
    return true;

  bool any_deferred = false;

  for(size_t p = 0; p < limit; p++)
  {
    ast_t* arg = ao->arg_nodes[ao->order[p]];

    if((ast_id(arg) != TK_NONE) && !expr_visit_done(arg) &&
      ast_has_annotation(arg, DEFERRED_INFER_ARG_ANNOTATION, opt->strtab))
    {
      any_deferred = true;
      break;
    }
  }

  if(!any_deferred)
    return true;

  bool* need_flush = (bool*)ponyint_pool_alloc_size(limit * sizeof(bool));
  memset(need_flush, 0, limit * sizeof(bool));
  bool flush_any = false;

  for(size_t p = limit; p-- > 0; )
  {
    ast_t* earlier = ao->arg_nodes[ao->order[p]];

    if((ast_id(earlier) == TK_NONE) || expr_visit_done(earlier) ||
      !ast_has_annotation(earlier, DEFERRED_INFER_ARG_ANNOTATION,
        opt->strtab) ||
      !has_untyped_skippable(opt, earlier))
      continue;

    bool blocks = untyped_skippable_blocks_expr(opt, earlier, target);

    for(size_t q = p + 1; !blocks && (q < limit); q++)
    {
      if(need_flush[q])
        blocks = untyped_skippable_blocks_expr(opt, earlier,
          ao->arg_nodes[ao->order[q]]);
    }

    if(blocks)
    {
      need_flush[p] = true;
      flush_any = true;
    }
  }

  bool ok = true;

  if(flush_any)
  {
    for(size_t p = 0; p < limit; p++)
    {
      if(!need_flush[p])
        continue;

      size_t pidx = ao->order[p];

      if(ast_visit(&ao->arg_nodes[pidx], pass_pre_expr, pass_expr, opt,
        PASS_EXPR) == AST_FATAL)
      {
        ok = false;
        break;
      }
    }
  }

  ponyint_pool_free_size(limit * sizeof(bool), need_flush);
  return ok;
}

// Find the index of a type parameter in the list by root pointer.
static size_t typeparam_index(ast_t* def, ast_t* typeparams)
{
  ast_t* root = typeparam_root(def);
  size_t i = 0;

  ast_t* tp = ast_child(typeparams);
  while(tp != NULL)
  {
    if(typeparam_root(tp) == root)
      return i;
    tp = ast_sibling(tp);
    i++;
  }

  return (size_t)-1;
}

// Takes ownership of `type`.
static evidence_t* create_evidence(ast_t* type, ast_t* arg)
{
  evidence_t* e = POOL_ALLOC(evidence_t);
  e->type = type;
  e->arg = arg;
  e->accepts_all = false;
  e->next = NULL;
  return e;
}

// Adds a copy of `type` to what `arg` gives for the type parameter `def`, once:
// a trait can be reached through many entries of provides lists.
static void add_evidence(infer_record_t* records, ast_t* typeparams,
  ast_t* def, ast_t* type, ast_t* arg, bool nested)
{
  size_t idx = typeparam_index(def, typeparams);

  if(idx == (size_t)-1)
    return;

  evidence_t** end = nested ? &records[idx].nested : &records[idx].direct;

  while(*end != NULL)
  {
    if(((*end)->arg == arg) && type_same_tree((*end)->type, type))
      return;

    end = &(*end)->next;
  }

  *end = create_evidence(ast_dup(type), arg);
}

static void free_evidence(evidence_t* list)
{
  while(list != NULL)
  {
    evidence_t* next = list->next;
    ast_free_unattached(list->type);
    POOL_FREE(evidence_t, list);
    list = next;
  }
}

static void set_conflict(infer_record_t* rec, evidence_t* a, evidence_t* b,
  bool equivalent)
{
  rec->state = REC_CONFLICT;
  rec->conflict.a = a;
  rec->conflict.b = b;
  rec->conflict.equivalent = equivalent;
}

// Types from nested positions are exact, so all of them have to be the same.
static void settle_nested(infer_record_t* rec, pass_opt_t* opt)
{
  evidence_t* first = rec->nested;

  for(evidence_t* e = first->next; e != NULL; e = e->next)
  {
    bool equivalent = is_eqtype_exact(first->type, e->type, NULL, opt);

    if(!equivalent ||
      !guard_equivalent_types_merge_as_written(first->type, e->type, opt))
    {
      set_conflict(rec, first, e, equivalent);
      return;
    }
  }

  rec->state = REC_PINNED;
  rec->pinned.type = first->type;
  rec->pinned.arg = first->arg;
}

typedef enum question_kind_t
{
  // Whether `type` is a subtype of `other`.
  QUESTION_SUBTYPE,

  // Whether `type` meets `other`, the constraint of `typeparam`.
  QUESTION_CONSTRAINT,

  // Whether `type` and `other` agree (see typeargs_agree). The order of the two
  // doesn't matter.
  QUESTION_AGREE,

  // Whether `type`, a union, is one concrete type.
  QUESTION_CONCRETE,

  // Whether a receiver of type `other` can return `type`.
  QUESTION_RESULT,

  // Whether an expression that has a literal type fits `other`.
  QUESTION_LITERAL,

  // Whether the result `type` is sendable. It has to be if the receiver, of
  // type `other`, isn't sendable and is from outside the enclosing recover
  // expression.
  QUESTION_SENDABLE,

  // Whether a constructor call, which is an argument, fits `other` once its
  // new object is recovered.
  QUESTION_RECOVERY,

  // Whether the constraints on `type`, a type parameter with a capability,
  // exclude bare types. If they don't, `val` is the only capability that it can
  // have. So the answer is the same for every other capability, and they share
  // one question.
  QUESTION_NOT_BARE
} question_kind_t;

// How the types of the other branches count in the check of a literal (see
// literal_fits_type_leaving).
typedef enum
{
  SIBLINGS_NONE,
  SIBLINGS_TOO,
  SIBLINGS_ONLY
} siblings_use_t;

// What a check of an expression depends on, other than the type.
typedef struct expr_check_t
{
  ast_t* expr;

  // For a literal, see literal_fits_type_leaving.
  ast_t* outer;
  siblings_use_t siblings;
} expr_check_t;

// A check that has no answer, and the answer that the current resolution uses
// for it.
typedef struct question_t
{
  question_kind_t kind;

  // For QUESTION_CONSTRAINT, the type parameter. NULL for the other kinds.
  ast_t* typeparam;

  // For QUESTION_LITERAL and QUESTION_RECOVERY. All zero for the other kinds.
  expr_check_t check;

  // For QUESTION_NOT_BARE, the type parameter with the first capability that
  // needed the answer. NULL for the kinds that use `check`.
  ast_t* type;

  // NULL for QUESTION_NOT_BARE. For QUESTION_CONCRETE, see
  // one_concrete_members.
  ast_t* other;
  bool answer;

  // The question before this one.
  struct question_t* next;
} question_t;

// Whether a `^` or `!` can have an effect on `type`. This is true for a
// viewpoint, even if it has none.
static bool type_tracks_eph(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(type_tracks_eph(c))
          return true;
      }

      return false;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return cap_tracks_eph(type_cap(type));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool tracks = (unfolded == NULL) || type_tracks_eph(unfolded);
      ast_free_unattached(unfolded);
      return tracks;
    }

    default: {}
  }

  return true;
}

// Removes each `^` and `!` in `type` that has no effect, as in `U8 val^`, but
// not in type arguments or in a viewpoint.
static void remove_idle_eph(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        remove_idle_eph(c);
      break;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      if((type_eph(type) != TK_NONE) && !type_tracks_eph(type))
        ast_setid(ast_sibling(type_cap_pos(type)), TK_NONE);
      break;

    default: {}
  }
}

static bool same_question_type(ast_t* a, ast_t* b)
{
  return ((a == NULL) || (b == NULL)) ? (a == b) :
    type_assume_same(a, b, true);
}

// Whether the types of `q` are `type` and `other`, in that order.
static bool question_names(question_t* q, ast_t* type, ast_t* other)
{
  return same_question_type(q->type, type) &&
    same_question_type(q->other, other);
}

// A copy of `type` for a question, or NULL if it's NULL.
static ast_t* question_type(ast_t* type)
{
  if(type == NULL)
    return NULL;

  type = ast_dup(type);
  remove_idle_eph(type);
  return type;
}

// Whether `expr` is one number, as in `1`.
static bool is_plain_number(ast_t* expr)
{
  return (ast_id(expr) == TK_INT) || (ast_id(expr) == TK_FLOAT);
}

// A type accepts either every integer or none, whatever their values are, and
// the same goes for floats. So two integers, or two floats, are one check,
// except where the position of the number matters (see literal_fits_answered).
static bool same_expr_check(const expr_check_t* a, const expr_check_t* b)
{
  if((a->outer != b->outer) || (a->siblings != b->siblings))
    return false;

  return (a->expr == b->expr) || (is_plain_number(a->expr) &&
    (ast_id(a->expr) == ast_id(b->expr)) && (a->outer == NULL) &&
    (a->siblings == SIBLINGS_NONE));
}

// The question in `questions` for this check, or NULL. `check` is NULL for a
// kind that doesn't use it. The check of a constraint is the same question for
// every type parameter that has that constraint. Whether two types agree is the
// same question in either order. Whether a type is one concrete type only
// depends on `other`. An argument is checked as an ephemeral value and as its
// alias. That's one question if the types only differ in a `^` that has no
// effect. For QUESTION_NOT_BARE, only the type parameter that `type` names
// matters.
static question_t* find_question(question_t* questions, question_kind_t kind,
  const expr_check_t* check, ast_t* type, ast_t* other)
{
  if(questions == NULL)
    return NULL;

  type = question_type(type);
  other = question_type(other);
  question_t* q = questions;

  while((q != NULL) && ((q->kind != kind) ||
    ((check != NULL) && !same_expr_check(&q->check, check)) ||
    !((kind == QUESTION_NOT_BARE) ?
      (ast_data(q->type) == ast_data(type)) :
      (question_names(q, (kind == QUESTION_CONCRETE) ? q->type : type,
        other) ||
      ((kind == QUESTION_AGREE) && question_names(q, other, type))))))
    q = q->next;

  ast_free_unattached(type);
  ast_free_unattached(other);
  return q;
}

// Adds a question to `questions`, with the answer "no". `check` is as for
// find_question.
static question_t* add_question(question_t** questions, question_kind_t kind,
  ast_t* typeparam, const expr_check_t* check, ast_t* type, ast_t* other)
{
  pony_assert((kind == QUESTION_CONSTRAINT) == (typeparam != NULL));
  question_t* q = POOL_ALLOC(question_t);
  q->kind = kind;
  q->typeparam = typeparam;
  memset(&q->check, 0, sizeof(expr_check_t));

  if(check != NULL)
    q->check = *check;

  q->type = question_type(type);
  q->other = question_type(other);
  q->answer = false;
  q->next = *questions;
  *questions = q;
  return q;
}

// The answer for a check that has none, from `questions`. If it isn't there,
// adds it with "no". Without `questions`, the answer is "yes". `check` is as
// for find_question.
static bool ask(question_t** questions, question_kind_t kind,
  const expr_check_t* check, ast_t* type, ast_t* other)
{
  if(questions == NULL)
    return true;

  question_t* q = find_question(*questions, kind, check, type, other);

  if(q == NULL)
    q = add_question(questions, kind, NULL, check, type, other);

  return q->answer;
}

// Whether ponyc can't tell if a type parameter in `type`, outside type
// arguments, can have the capability that it has there, because it can't tell
// if it can be a bare type. With `questions`, asks about each one, and returns
// false if they can all have it.
static bool caps_undecided(ast_t* type, ast_t* pos, question_t** questions,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      refused_cap_t refused;
      return typeparam_cap_refused(type, pos, &refused, opt) &&
        (refused.reason == REFUSED_UNDECIDED_BARE) &&
        ((questions == NULL) ||
        !ask(questions, QUESTION_NOT_BARE, NULL, type, NULL));
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(caps_undecided(c, pos, questions, opt))
          return true;
      }

      return false;

    default: {}
  }

  return false;
}

static void free_newest_question(question_t** questions)
{
  question_t* q = *questions;
  *questions = q->next;
  ast_free_unattached(q->type);
  ast_free_unattached(q->other);
  POOL_FREE(question_t, q);
}

// Removes the questions that are newer than `before`, one of `questions`, or
// all of them if it's NULL.
static void free_questions_after(question_t** questions, question_t* before)
{
  while(*questions != before)
    free_newest_question(questions);
}

// Changes the newest "no" to "yes" and removes the questions after it, because
// they can depend on it. Returns false if there is no "no", and then
// `questions` is empty: the resolutions so far used every combination.
static bool next_answers(question_t** questions)
{
  while((*questions != NULL) && (*questions)->answer)
    free_newest_question(questions);

  if(*questions == NULL)
    return false;

  (*questions)->answer = true;
  return true;
}

// Adds to `frame` which check `question` is. The position is the constraint for
// the check of a constraint, the expression for a question that uses `check`,
// `call` for one about the result of the call, and otherwise `error_at`. For a
// subtype, a constraint or bare types, also adds why it has no answer.
static void explain_question(question_t* question, ast_t* error_at, ast_t* call,
  errorframe_t* frame, pass_opt_t* opt)
{
  const char* type = (question->type != NULL) ?
    ast_print_type(question->type, opt->strtab) : NULL;

  switch(question->kind)
  {
    case QUESTION_SUBTYPE:
      ast_error_frame(frame, error_at,
        "ponyc can't tell whether %s is a subtype of %s", type,
        ast_print_type(question->other, opt->strtab));
      is_subtype(question->type, question->other, frame, opt);
      break;

    case QUESTION_CONSTRAINT:
      ast_error_frame(frame, ast_childidx(question->typeparam, 1),
        "ponyc can't tell whether %s is inside the constraint of '%s'", type,
        ast_name(ast_child(question->typeparam)));
      is_subtype_constraint(question->type, question->other, frame, opt);
      break;

    case QUESTION_AGREE:
      ast_error_frame(frame, error_at,
        "ponyc can't tell whether %s and %s are the same type", type,
        ast_print_type(question->other, opt->strtab));
      break;

    case QUESTION_CONCRETE:
      ast_error_frame(frame, error_at,
        "ponyc can't tell whether all the types in %s are the same type", type);
      break;

    case QUESTION_RESULT:
      undecided_result_frame(frame, call, question->other, question->type, opt);
      break;

    case QUESTION_SENDABLE:
      undecided_sendable_result_frame(frame, call, question->type, opt);
      break;

    case QUESTION_LITERAL:
      ast_error_frame(frame, question->check.expr,
        "ponyc can't tell which number types are subtypes of %s",
        ast_print_type(question->other, opt->strtab));
      break;

    case QUESTION_RECOVERY:
      ast_error_frame(frame, question->check.expr,
        "ponyc can't tell whether this new object can be %s",
        ast_print_type(question->other, opt->strtab));
      break;

    case QUESTION_NOT_BARE:
    {
      refused_cap_t refused;
      const char* name = ast_name(ast_child(question->type));
      ast_error_frame(frame, error_at,
        "ponyc can't tell if the constraints on '%s' allow bare types", name);

      if(typeparam_cap_refused(question->type, error_at, &refused, opt))
        typeparam_explain_refused_bare(frame, error_at, &refused);

      break;
    }
  }
}

// The only member of the union `super` for which ponyc can't tell whether the
// nominal type `sub` is a subtype of it, or NULL if there are several. If ponyc
// can't tell that for `super` either, both checks have the same answer.
static ast_t* undecided_member(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  ast_t* found = NULL;

  for(ast_t* child = ast_child(super); child != NULL;
    child = ast_sibling(child))
  {
    bool stopped;
    is_subtype_noting_guard(sub, child, &stopped, opt);

    if(!stopped)
      continue;

    if(found != NULL)
      return NULL;

    found = child;
  }

  return found;
}

// Whether `sub` is a subtype of `super`. If that has no answer, returns the one
// in `questions`. If it isn't there, adds it with "no" and returns false. A
// question about a union is the one about its undecided_member. Two questions
// could get answers that can't both be right. Without `questions`, the answer
// is "yes".
static bool is_subtype_answered(ast_t* sub, ast_t* super,
  question_t** questions, pass_opt_t* opt)
{
  question_t* question = (questions != NULL) ?
    find_question(*questions, QUESTION_SUBTYPE, NULL, sub, super) : NULL;

  if(question != NULL)
    return question->answer;

  bool stopped;
  bool ok = is_subtype_noting_guard(sub, super, &stopped, opt);

  if(!stopped)
    return ok;

  if(questions == NULL)
    return true;

  if((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_UNIONTYPE))
  {
    ast_t* member = undecided_member(sub, super, opt);

    if(member != NULL)
      return is_subtype_answered(sub, member, questions, opt);
  }

  add_question(questions, QUESTION_SUBTYPE, NULL, NULL, sub, super);
  return ok;
}

// Whether the type of `e`'s argument fits a parameter of type `type`.
static bool accepts_evidence(ast_t* type, evidence_t* e,
  question_t** questions, pass_opt_t* opt)
{
  ast_t* wp = consume_type(type, TK_NONE, false, NULL, opt);
  bool fits = (wp != NULL) &&
    is_subtype_answered(ast_type(e->arg), wp, questions, opt);

  if((wp != NULL) && (wp != type))
    ast_free_unattached(wp);

  return fits;
}

// Two types that each accept every argument are in conflict if neither is
// narrower than the other and they aren't the same type.
static bool evidence_conflicts(evidence_t* a, evidence_t* b,
  question_t** questions, pass_opt_t* opt)
{
  return (is_subtype_answered(a->type, b->type, questions, opt) ==
    is_subtype_answered(b->type, a->type, questions, opt)) &&
    !guard_equivalent_types_merge_as_written(a->type, b->type, opt);
}

// What viewpoints_to_wider replaces a viewpoint with. The bound of a viewpoint
// has a record of how the viewpoint gave its capability, and passes for that
// viewpoint. A type argument has one capability, so it has no record: the `A
// tag` for a `box->A` that can be a box must not pass for a `box->A`. But only
// the record says that a `box->A` is a `C box` or a `D val` if A is a `C ref`
// or a `D val`. So the bound with its record is next, for a constraint like
// `(C box | D val)`.
typedef enum
{
  // For a viewpoint that varies, the consumed viewpoint with `val` where it
  // varies: `val->A` for `iso^->A`. It keeps a type parameter, so it can be a
  // val where the upper bound is a tag. For others, the upper bound of the
  // consumed viewpoint.
  WIDER_SETTLED,
  WIDER_SETTLED_RECORD,
  // The upper bound of the viewpoint.
  WIDER_BOUND,
  WIDER_BOUND_RECORD,
  WIDER_COUNT
} wider_t;

static ast_t* viewpoints_to_wider(ast_t* type, wider_t wider, bool only_varying,
  bool* changed, alias_memo_t** plain, ast_t* pos, pass_opt_t* opt);

// The narrowest type in `list` that every argument fits, or NULL if there is
// none. Sets accepts_all for each type in `list`.
static evidence_t* narrowest_fit(evidence_t* list, question_t** questions,
  pass_opt_t* opt)
{
  evidence_t* best = NULL;

  for(evidence_t* e = list; e != NULL; e = e->next)
  {
    e->accepts_all = true;

    for(evidence_t* o = list; e->accepts_all && (o != NULL); o = o->next)
      e->accepts_all = (o == e) ||
        accepts_evidence(e->type, o, questions, opt);

    if(e->accepts_all && ((best == NULL) ||
      (is_subtype_answered(e->type, best->type, questions, opt) &&
      !is_subtype_answered(best->type, e->type, questions, opt))))
      best = e;
  }

  return best;
}

// As narrowest_fit for the types in rec->direct with each viewpoint that varies
// at a wider type. If one of those fits every argument, they replace the types
// in rec->direct.
static evidence_t* narrowest_wider_fit(infer_record_t* rec, wider_t wider,
  question_t** questions, pass_opt_t* opt)
{
  evidence_t* list = NULL;
  evidence_t** end = &list;
  alias_memo_t* plain = NULL;

  for(evidence_t* e = rec->direct; e != NULL; e = e->next)
  {
    bool changed = false;
    ast_t* type = viewpoints_to_wider(e->type, wider, true, &changed,
      &plain, e->arg, opt);

    *end = create_evidence((type != NULL) ? type : ast_dup(e->type), e->arg);
    end = &(*end)->next;
  }

  alias_memo_free(plain);
  evidence_t* best = narrowest_fit(list, questions, opt);

  if((best != NULL) && caps_undecided(best->type, best->arg, questions, opt))
    best = NULL;

  if(best != NULL)
  {
    free_evidence(rec->direct);
    rec->direct = list;
  } else {
    free_evidence(list);
  }

  return best;
}

// Binds the type parameter to the narrowest of the given types that every
// argument fits. It's a conflict if there is none, or if there are several and
// they aren't the same type.
static void settle_direct(infer_record_t* rec, question_t** questions,
  pass_opt_t* opt)
{
  evidence_t* best = narrowest_fit(rec->direct, questions, opt);

  // Two elements of tuples with different siblings can each be an iso^ for some
  // type arguments and a val for others, but not for the same ones. Neither
  // argument then fits the other's type, but both fit a val.
  for(int i = 0; (i < WIDER_COUNT) && (best == NULL); i++)
    best = narrowest_wider_fit(rec, (wider_t)i, questions, opt);

  if(best == NULL)
  {
    // Report two arguments that don't fit each other's type.
    evidence_t* a = rec->direct;
    evidence_t* b = a->next;

    for(evidence_t* e = a; e != NULL; e = e->next)
    {
      for(evidence_t* o = e->next; o != NULL; o = o->next)
      {
        if(!accepts_evidence(e->type, o, questions, opt) &&
          !accepts_evidence(o->type, e, questions, opt))
        {
          set_conflict(rec, e, o, false);
          return;
        }
      }
    }

    // Of any two arguments, at least one fits the type that the other gives,
    // but no type fits all the arguments.
    set_conflict(rec, a, b, false);
    return;
  }

  for(evidence_t* e = rec->direct; e != NULL; e = e->next)
  {
    if(e->accepts_all && (e != best) &&
      evidence_conflicts(best, e, questions, opt))
    {
      set_conflict(rec, best, e, true);
      return;
    }
  }

  rec->state = REC_BOUND;
  rec->bound.type = best->type;
  rec->bound.arg = best->arg;
}

// Sets the state of each record from its evidence. Types from nested positions
// are exact, so they win over types from direct positions.
static void settle_records(infer_record_t* records, size_t count,
  question_t** questions, pass_opt_t* opt)
{
  for(size_t i = 0; i < count; i++)
  {
    if(records[i].nested != NULL)
      settle_nested(&records[i], opt);
    else if(records[i].direct != NULL)
      settle_direct(&records[i], questions, opt);
  }
}

static void extract_nested(infer_record_t* records, ast_t* typeparams,
  ast_t* other_typeparams, ast_t* param_type, ast_t* arg_type, ast_t* arg,
  bool* undecided, pass_opt_t* opt);

// Adds the evidence from each entry with param_type's def in the provides list
// of arg_type's def, transitively.
static void provides_walk(infer_record_t* records, ast_t* typeparams,
  ast_t* other_typeparams, ast_t* param_type, ast_t* arg_type, ast_t* arg,
  bool* undecided, pass_opt_t* opt)
{
  ast_t* param_def = (ast_t*)ast_data(param_type);
  ast_t* arg_def = (ast_t*)ast_data(arg_type);

  if(param_def == NULL || arg_def == NULL)
    return;

  ast_t* provides = ast_childidx(arg_def, 3);
  if(provides == NULL || ast_id(provides) == TK_NONE)
    return;

  ast_t* arg_tp = ast_childidx(arg_def, 1);
  ast_t* arg_ta = ast_childidx(arg_type, 2);

  bool multi = (ast_id(provides) == TK_PROVIDES ||
    ast_id(provides) == TK_UNIONTYPE ||
    ast_id(provides) == TK_ISECTTYPE);

  ast_t* entry = multi ? ast_child(provides) : provides;

  while(entry != NULL)
  {
    ast_t* reified_entry = reify(entry, arg_tp, arg_ta, opt, true);

    if(ast_id(reified_entry) == TK_NOMINAL)
    {
      extract_nested(records, typeparams, other_typeparams, param_type,
        reified_entry, arg, undecided, opt);
    }

    ast_free_unattached(reified_entry);
    entry = multi ? ast_sibling(entry) : NULL;
  }
}

static void extract_nested(infer_record_t* records, ast_t* typeparams,
  ast_t* other_typeparams, ast_t* param_type, ast_t* arg_type, ast_t* arg,
  bool* undecided, pass_opt_t* opt)
{
  if(param_type == NULL || arg_type == NULL)
    return;

  // If there's nothing to infer here, it doesn't matter what the argument is.
  if(!type_mentions_typeparams(param_type, typeparams))
    return;

  ast_t* p_tuple = NULL;
  ast_t* a_folded = NULL;
  ast_t* a_unfolded = NULL;
  ast_t* p_unfolded = viewpoint_or_alias_open(param_type, opt);

  if(p_unfolded != NULL)
    param_type = p_unfolded;

  // is_bindable takes it as a tuple too.
  if(ast_id(param_type) == TK_UNIONTYPE)
  {
    p_tuple = tuple_of_union(param_type, opt);

    if(p_tuple != NULL)
      param_type = p_tuple;
  }

  // A part of a tuple or a type argument can be a union of aliases for
  // equivalent tuples. In a copy that isn't a part, the fold joins them.
  if((ast_id(arg_type) == TK_UNIONTYPE) && (ast_parent(arg_type) != NULL))
  {
    a_folded = ast_dup(arg_type);
    fold_unions(&a_folded, opt);
    arg_type = a_folded;
  }

  // The part of the parameter's type is a type parameter itself. A viewpoint
  // of one that is still here, such as val->Z, gives no evidence, even if it
  // changes nothing. TODO(#9649): when it does, see the exception in
  // guard_reduce_arrow_for_agree_rec in type/guard.c. It keeps lambda types
  // apart because of this.
  if(ast_id(param_type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(param_type);

    if(is_typeparam_of(def, typeparams))
    {
      // A recursive alias isn't the same type as what it names, so keep the
      // argument's type as written.
      add_evidence(records, typeparams, def, arg_type, arg, true);
      goto cleanup;
    }

    goto cleanup;
  }

  a_unfolded = viewpoint_or_alias_open(arg_type, opt);

  // The type arguments of an alias can make tuples in its body equivalent.
  if((a_unfolded != NULL) && (ast_id(a_unfolded) == TK_UNIONTYPE))
    fold_unions(&a_unfolded, opt);

  if(a_unfolded != NULL)
    arg_type = a_unfolded;

  // collect_evidence has reduced the viewpoints in the argument's type. If one
  // still varies, use the class type at its right end, which has the same type
  // arguments. Any other viewpoint, and one of a type parameter, gives no
  // evidence. check_arg_types checks the capability.
  if((ast_id(param_type) == TK_NOMINAL) && (ast_id(arg_type) == TK_ARROW))
  {
    ast_t* right = viewpoint_right_end(arg_type);

    if((ast_id(right) != TK_TYPEPARAMREF) && viewpoint_varies(arg_type, opt))
    {
      extract_nested(records, typeparams, other_typeparams, param_type, right,
        arg, undecided, opt);
    }

    goto cleanup;
  }

  // Nominal: same def -> pairwise; different def -> provides walk.
  if(ast_id(param_type) == TK_NOMINAL && ast_id(arg_type) == TK_NOMINAL)
  {
    ast_t* param_def = (ast_t*)ast_data(param_type);
    ast_t* arg_def = (ast_t*)ast_data(arg_type);

    if(param_def == arg_def)
    {
      ast_t* p_ta = ast_childidx(param_type, 2);
      ast_t* a_ta = ast_childidx(arg_type, 2);

      ast_t* p_arg = ast_child(p_ta);
      ast_t* a_arg = ast_child(a_ta);

      while(p_arg != NULL && a_arg != NULL)
      {
        extract_nested(records, typeparams, other_typeparams,
          p_arg, a_arg, arg, undecided, opt);
        p_arg = ast_sibling(p_arg);
        a_arg = ast_sibling(a_arg);
      }
    }
    else
    {
      provides_walk(records, typeparams, other_typeparams,
        param_type, arg_type, arg, undecided, opt);
    }

    goto cleanup;
  }

  // Intersection argument: try each member.
  if(ast_id(arg_type) == TK_ISECTTYPE)
  {
    ast_t* member = ast_child(arg_type);
    while(member != NULL)
    {
      extract_nested(records, typeparams, other_typeparams,
        param_type, member, arg, undecided, opt);
      member = ast_sibling(member);
    }
    goto cleanup;
  }

  // TYPEPARAMREF argument at a nested position: retry against constraint.
  if(ast_id(arg_type) == TK_TYPEPARAMREF)
  {
    ast_t* arg_def = (ast_t*)ast_data(arg_type);
    if(arg_def == NULL)
      goto cleanup;

    ast_t* constraint = typeparam_constraint(arg_type);
    if(constraint != NULL && ast_id(constraint) != TK_NONE)
    {
      extract_nested(records, typeparams, other_typeparams,
        param_type, constraint, arg, undecided, opt);
    }
    goto cleanup;
  }

  // An argument can be one of several tuples if they are equivalent. They join
  // to one, or they can't be joined, such as `((U8, S[W]) | (U8, S[H]))` for a
  // struct S.
  if((ast_id(param_type) == TK_TUPLETYPE) && (ast_id(arg_type) == TK_UNIONTYPE))
  {
    ast_t* tuples;

    if(type_tuples_for_param(opt, arg_type, ast_childcount(param_type),
      &tuples) == GUARD_REL_INDETERMINATE)
    {
      report_undecided_tuples_once(opt, arg, arg_type);
      *undecided = true;
    }

    for(ast_t* t = (tuples != NULL) ? ast_child(tuples) : NULL; t != NULL;
      t = ast_sibling(t))
      extract_nested(records, typeparams, other_typeparams, param_type, t, arg,
        undecided, opt);

    ast_free_unattached(tuples);
    goto cleanup;
  }

  // Tuples: pairwise.
  if(ast_id(param_type) == TK_TUPLETYPE && ast_id(arg_type) == TK_TUPLETYPE)
  {
    ast_t* p_elem = ast_child(param_type);
    ast_t* a_elem = ast_child(arg_type);

    while(p_elem != NULL && a_elem != NULL)
    {
      extract_nested(records, typeparams, other_typeparams,
        p_elem, a_elem, arg, undecided, opt);
      p_elem = ast_sibling(p_elem);
      a_elem = ast_sibling(a_elem);
    }
    goto cleanup;
  }

cleanup:
  ast_free_unattached(p_tuple);
  if(p_unfolded != NULL)
    ast_free_unattached(p_unfolded);
  if(a_unfolded != NULL)
    ast_free_unattached(a_unfolded);
  ast_free_unattached(a_folded);
}

static void collect_evidence(infer_record_t* records, ast_t* typeparams,
  ast_t* other_typeparams, ast_t* param_type, ast_t* arg,
  bool* undecided, pass_opt_t* opt)
{
  bool direct = ast_id(param_type) == TK_TYPEPARAMREF;

  if(direct && !is_typeparam_of((ast_t*)ast_data(param_type), typeparams))
    return;

  // An iftype can narrow a type parameter in a viewpoint, and a recover can
  // change its right side, without reducing it. The same type from another
  // argument has to match, so reduce it here. reify does that even if there is
  // no type parameter to replace.
  ast_t* none = ast_from(arg, TK_NONE);
  ast_t* arg_type = reify(ast_type(arg), none, none, opt, true);
  ast_free(none);
  ast_t* held = fold_as_held_step(arg_type, opt);

  if(held != arg_type)
  {
    ast_free_unattached(arg_type);
    arg_type = held;
  }

  ast_t* evidence = alias(arg_type, opt);

  // If alias introduces TK_ALIASED, use the argument's own type
  // so the missing consume is reported by check_arg_types.
  if((evidence != NULL) && (ast_id(evidence) == TK_ALIASED))
  {
    ast_free_unattached(evidence);
    evidence = arg_type;
  }

  if(evidence != NULL)
  {
    if(direct)
      add_evidence(records, typeparams, (ast_t*)ast_data(param_type), evidence,
        arg, false);
    else
      extract_nested(records, typeparams, other_typeparams, param_type,
        evidence, arg, undecided, opt);
  }

  if(evidence != arg_type)
    ast_free_unattached(evidence);

  ast_free_unattached(arg_type);
}

// Report a continuation message that shows how to write the type arguments,
// in the form the call is written.
static void report_typeargs_hint(pass_opt_t* opt, ast_t* error_at,
  const char* what, const infer_names_t* names)
{
  bool show_method = names->separator != NULL;

  ast_error_continue(opt->check.errors, error_at,
    "%s, as in '%s%s%s[T]%s%s%s(...)'", what,
    (names->package != NULL) ? names->package : "",
    (names->package != NULL) ? "." : "",
    names->owner,
    show_method ? names->separator : "",
    show_method ? names->method : "",
    (show_method && names->method_typeargs) ? "[...]" : "");
}

// Report a continuation message for one unbound type parameter.
static void report_unbound(pass_opt_t* opt, ast_t* error_at,
  const infer_names_t* names, infer_record_t* rec)
{
  ast_t* tp = rec->typeparam;
  const char* tp_name = ast_name(ast_child(tp));

  ast_error_continue(opt->check.errors, tp,
    "type parameter '%s' could not be determined", tp_name);

  switch(rec->unbound.reason)
  {
    case REASON_NO_POSITION:
      ast_error_continue(opt->check.errors, tp,
        "'%s' is not mentioned by the type of any parameter of '%s'",
        tp_name, names->method);
      ast_error_continue(opt->check.errors, tp,
        "no argument can determine '%s'", tp_name);
      break;

    case REASON_NOT_BINDABLE:
      ast_error_continue(opt->check.errors, tp,
        "'%s' is mentioned by the type of a parameter of '%s', but only where "
        "no argument can determine it", tp_name, names->method);
      break;

    case REASON_NO_ARGUMENT:
      ast_error_continue(opt->check.errors, error_at,
        "no argument was given for any parameter whose type could determine "
        "'%s'", tp_name);
      break;

    case REASON_NO_EVIDENCE:
      ast_error_continue(opt->check.errors, rec->unbound.anchor,
        "'%s' could not be determined from the type of this argument, %s",
        tp_name, ast_print_type(ast_type(rec->unbound.anchor), opt->strtab));
      break;

    case REASON_LITERAL_ONLY:
      ast_error_continue(opt->check.errors, rec->unbound.anchor,
        "'%s' could only be determined by this argument", tp_name);
      ast_error_continue(opt->check.errors, rec->unbound.anchor,
        "a literal has no type of its own until the parameter type is known");
      ast_error_continue(opt->check.errors, rec->unbound.anchor,
        "give the literal a type, as in 'U8(1)'");
      break;

    case REASON_DEPENDENT:
      ast_error_continue(opt->check.errors, rec->unbound.anchor,
        "this argument cannot determine '%s'", tp_name);
      ast_error_continue(opt->check.errors, rec->unbound.anchor,
        iftype_waits_for_typearg(rec->unbound.anchor) ?
        "a value in this iftype has a type that is valid only in its branch, "
        "so the iftype has no type of its own" :
        "its type is inferred from the parameter");
      ast_error_continue(opt->check.errors, rec->unbound.anchor,
        "with the type argument written, this argument's type comes "
        "from the parameter");
      break;

    case REASON_UNTYPED_ARG:
      break;

    case REASON_DEFAULT_UNDECIDED:
      ast_error_continue(opt->check.errors, tp,
        "the default for '%s' refers to '%s', which could not be determined",
        tp_name, rec->unbound.detail);
      break;
  }
}

// Report the error for conflicting type evidence.
static void report_conflict(pass_opt_t* opt, ast_t* error_at,
  const infer_names_t* names, infer_record_t* rec)
{
  const char* tp_name = ast_name(ast_child(rec->typeparam));

  ast_error(opt->check.errors, error_at,
    "the arguments give conflicting types for type parameter '%s'", tp_name);

  bool nested = rec->nested != NULL;
  evidence_t* evidence[] = {rec->conflict.a, rec->conflict.b};

  for(size_t i = 0; i < 2; i++)
  {
    evidence_t* e = evidence[i];

    if(nested)
    {
      ast_error_continue(opt->check.errors, e->arg,
        "this argument gives %s for '%s', from %s",
        ast_print_type(e->type, opt->strtab), tp_name,
        ast_print_type(ast_type(e->arg), opt->strtab));
    }
    else
    {
      ast_error_continue(opt->check.errors, e->arg,
        "this argument gives %s for '%s'",
        ast_print_type(e->type, opt->strtab), tp_name);
    }
  }

  if(rec->conflict.equivalent)
  {
    ast_error_continue(opt->check.errors, error_at,
      "%s, but they aren't the same type", nested ?
      "each type is a subtype of the other" :
      "every argument fits both types");
  }
  else if(nested)
  {
    ast_error_continue(opt->check.errors, error_at,
      "the types must be exactly the same, because '%s' is only a part of the "
      "parameter's type", tp_name);
  }
  else
  {
    ast_error_continue(opt->check.errors, error_at,
      "the types must be the same, or one a subtype of the other");
    ast_error_continue(opt->check.errors, error_at,
      "the type that every argument fits is used");
  }

  report_typeargs_hint(opt, error_at,
    "write the type argument to choose between them", names);
}

static void free_records(infer_record_t* records, size_t count)
{
  for(size_t i = 0; i < count; i++)
  {
    free_evidence(records[i].direct);
    free_evidence(records[i].nested);
  }

  ponyint_pool_free_size(count * sizeof(infer_record_t), records);
}

static ast_t* widen_cap_to(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt);

// Whether `bound` is `type`, or is a union or intersection that has it.
static bool bound_has_type(ast_t* bound, ast_t* type, pass_opt_t* opt)
{
  if((ast_id(bound) != TK_UNIONTYPE) && (ast_id(bound) != TK_ISECTTYPE))
    return guard_types_merge(bound, type, opt);

  for(ast_t* child = ast_child(bound); child != NULL;
    child = ast_sibling(child))
  {
    if(bound_has_type(child, type, opt))
      return true;
  }

  return false;
}

// Whether the type parameter reference `ref` can only be `type`, as `T box` can
// only be `C box` if T's constraint is `C ref`. guard_types_merge doesn't merge
// those two.
static bool typeparam_is_type(ast_t* ref, ast_t* type, ast_t* pos,
  pass_opt_t* opt)
{
  if((ast_id(type) != TK_NOMINAL) || !is_eqtype(ref, type, NULL, opt))
    return false;

  // Equivalent types can be different types: G[I1] and G[I2], for interfaces
  // with the same methods. So the bound of `ref` has to name `type` too. In an
  // iftype, the bound is an intersection with the declared constraint.
  ast_t* upper = typeparam_upper(ref, opt);

  if(upper == NULL)
    return false;

  ast_t* bound = widen_cap_to(upper, type_cap(type), pos, opt);
  ast_free_unattached(upper);

  if(bound == NULL)
    return false;

  bool same = bound_has_type(bound, type, opt);
  ast_free_unattached(bound);
  return same;
}

// Appends `member` to `to`, a union, intersection or tuple that the caller
// builds. Takes ownership of `member`. Widening can make members of a union the
// same type, so a union gets each type once, and gets the members of a nested
// union instead of the union itself. A type parameter that can only be another
// member's type is left out.
static void append_widened(ast_t* to, ast_t* member, ast_t* pos,
  pass_opt_t* opt)
{
  if(ast_id(to) == TK_UNIONTYPE)
  {
    if(ast_id(member) == TK_UNIONTYPE)
    {
      for(ast_t* child = ast_child(member); child != NULL;
        child = ast_sibling(child))
        append_widened(to, ast_dup(child), pos, opt);

      ast_free_unattached(member);
      return;
    }

    bool is_param = ast_id(member) == TK_TYPEPARAMREF;
    ast_t* other = ast_child(to);

    while(other != NULL)
    {
      ast_t* next = ast_sibling(other);

      if(guard_types_merge(member, other, opt) ||
        (is_param && typeparam_is_type(member, other, pos, opt)))
      {
        ast_free_unattached(member);
        return;
      }

      if(!is_param && (ast_id(other) == TK_TYPEPARAMREF) &&
        typeparam_is_type(other, member, pos, opt))
        ast_remove(other);

      other = next;
    }
  }

  ast_append(to, member);
}

// Returns the only member of `type` if it is a union with one member, or else
// `type`. Takes ownership of `type`.
static ast_t* unwrap_union_of_one(ast_t* type)
{
  if((ast_id(type) != TK_UNIONTYPE) || (ast_childcount(type) != 1))
    return type;

  ast_t* only = ast_dup(ast_child(type));
  ast_free_unattached(type);
  return only;
}

// `type` with capability `cap`, or NULL if it can't have that. If ponyc can't
// tell, it's the type, and the caller has to check caps_undecided. A type
// parameter reference records the change, so reification replays it on the type
// argument; a start capability would be lost there.
static ast_t* widen_cap_to(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* r_type = ast_dup(type);
      type_clear_changes(r_type);
      ast_t* result = set_start_cap_and_ephemeral(r_type, cap, TK_NONE);
      ast_free_unattached(r_type);
      return result;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* result = ast_dup(type);
      type_convert(result, CAPENTRY_ALIAS, cap, cap, TK_NONE, TK_NONE, pos);
      type_set_eph(result, TK_NONE);
      typeparam_canonicalize_explicit_cap(result, pos);

      refused_cap_t refused;

      if(typeparam_cap_refused(result, pos, &refused, opt) &&
        (refused.reason == REFUSED_ALLOWS_BARE))
      {
        ast_free_unattached(result);
        return NULL;
      }

      return result;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* result = ast_from(type, ast_id(type));

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* r_child = widen_cap_to(child, cap, pos, opt);

        if(r_child == NULL)
        {
          ast_free_unattached(result);
          return NULL;
        }

        append_widened(result, r_child, pos, opt);
      }

      return unwrap_union_of_one(result);
    }

    case TK_ARROW:
      // L->R is R with a capability that L changes, so R with `cap` is the
      // arrow with `cap`.
      return widen_cap_to(ast_childidx(type, 1), cap, pos, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = widen_cap_to(unfolded, cap, pos, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    default: {}
  }

  return NULL;
}

// Whether each member of `constraint` has one capability. A viewpoint gives a
// capability for each one that `#any` stands for, and its bound has only one.
// With `follow`, this looks through aliases. It doesn't do that in a tuple,
// because an alias can lead back to itself through one.
static bool members_have_one_cap(ast_t* constraint, bool follow)
{
  if(constraint == NULL)
    return false;

  switch(ast_id(constraint))
  {
    case TK_NOMINAL:
      return !is_cap_set(type_cap(constraint));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      follow = follow && (ast_id(constraint) != TK_TUPLETYPE);

      for(ast_t* child = ast_child(constraint); child != NULL;
        child = ast_sibling(child))
      {
        if(!members_have_one_cap(child, follow))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      if(!follow)
        return false;

      ast_t* unfolded = typealias_unfold(constraint);
      bool one = members_have_one_cap(unfolded, true);
      ast_free_unattached(unfolded);
      return one;
    }

    default: {}
  }

  return false;
}

// The viewpoint `arrow` replaced as `wider` says, without the `^` that a
// consumed viewpoint can have. NULL if there is no such type.
static ast_t* wider_viewpoint(ast_t* arrow, wider_t wider, ast_t* pos,
  pass_opt_t* opt)
{
  bool consumed = (wider == WIDER_SETTLED) || (wider == WIDER_SETTLED_RECORD);
  bool record = (wider == WIDER_SETTLED_RECORD) ||
    (wider == WIDER_BOUND_RECORD);
  ast_t* view = consumed ? consume_type(arrow, TK_NONE, false, NULL, opt) :
    ast_dup(arrow);

  if(view == NULL)
    return NULL;

  ast_t* result;

  if(consumed && (ast_id(view) == TK_ARROW) && viewpoint_varies(view, opt))
  {
    bool changed;
    result = viewpoint_settle(view, false, &changed, opt);
  } else {
    result = viewpoint_upper(view, opt);
  }

  ast_free_unattached(view);

  // The type argument is written without a `^`. The record of a class type or
  // of an ephemeral type is never needed.
  if((result != NULL) && ((ast_id(result) == TK_NOMINAL) ||
    ((ast_id(result) == TK_TYPEPARAMREF) &&
    (!record || (type_eph(result) == TK_EPHEMERAL) ||
    !members_have_one_cap(typeparam_constraint(result), true)))))
  {
    ast_t* plain = widen_cap_to(result, type_cap(result), pos, opt);
    refused_cap_t refused;

    // If ponyc can't tell whether `plain` is the same type as the type
    // parameter itself, `plain` can't be a type argument. The bound with its
    // record (WIDER_SETTLED_RECORD, WIDER_BOUND_RECORD) still can.
    if((plain != NULL) && typeparam_cap_refused(plain, pos, &refused, opt) &&
      (refused.reason == REFUSED_UNDECIDED_CAPS))
    {
      ast_free_unattached(plain);
      plain = NULL;
    }

    ast_free_unattached(result);
    result = plain;
  }

  return result;
}

// `type` with each viewpoint in it replaced by wider_viewpoint, or NULL if one
// has no such type. With `only_varying`, a viewpoint that doesn't vary stays.
// Sets `changed` if it replaces one. The rest of the type keeps its
// capabilities, so an optional field read as (this->String ref | None) becomes
// (String box | None). An alias stays a reference if nothing in it is replaced,
// and `plain` has those aliases. The caller has to check caps_undecided.
static ast_t* viewpoints_to_wider(ast_t* type, wider_t wider, bool only_varying,
  bool* changed, alias_memo_t** plain, ast_t* pos, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      if(only_varying && !viewpoint_varies(type, opt))
        break;

      *changed = true;
      return wider_viewpoint(type, wider, pos, opt);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* result = ast_from(type, ast_id(type));

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* r_child = viewpoints_to_wider(child, wider, only_varying,
          changed, plain, pos, opt);

        if(r_child == NULL)
        {
          ast_free_unattached(result);
          return NULL;
        }

        append_widened(result, r_child, pos, opt);
      }

      return unwrap_union_of_one(result);
    }

    case TK_TYPEALIASREF:
    {
      const void* found;

      if(alias_memo_get(*plain, type, &found))
        break;

      unfold_scope_begin();
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
      {
        unfold_scope_end();
        return NULL;
      }

      bool in_alias = false;
      ast_t* result = viewpoints_to_wider(unfolded, wider, only_varying,
        &in_alias, plain, pos, opt);
      ast_free_unattached(unfolded);
      unfold_scope_end();

      if((result == NULL) || in_alias)
      {
        *changed = true;
        return result;
      }

      ast_free_unattached(result);
      alias_memo_add(plain, type, NULL);
      break;
    }

    default: {}
  }

  return ast_dup(type);
}

// Whether `typearg` satisfies `typeparam`'s constraint with `typeargs` for
// `typeparams`. `questions` is as for is_subtype_answered, but it can't be
// NULL.
static bool meets_constraint_answered(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, question_t** questions, pass_opt_t* opt)
{
  ast_t* constraint = reify(ast_childidx(typeparam, 1), typeparams, typeargs,
    opt, true);
  question_t* question = find_question(*questions, QUESTION_CONSTRAINT,
    NULL, typearg, constraint);
  bool ok;

  if(question != NULL)
  {
    ok = question->answer;
  } else {
    bool stopped;
    ok = typearg_meets_constraint_noting_guard(typeparam, typearg, typeparams,
      typeargs, &stopped, opt);

    if(stopped)
      add_question(questions, QUESTION_CONSTRAINT, typeparam, NULL, typearg,
        constraint);
  }

  ast_free_unattached(constraint);
  return ok;
}

// typearg_concrete_if_required, or the answer in `questions` if ponyc can't
// tell. `questions` can't be NULL.
static bool concrete_answered(ast_t* typeparam, ast_t* typearg,
  question_t** questions, pass_opt_t* opt)
{
  // Every constructable type parameter needs the same answer. If there is a
  // question about it, don't check again: that can take long.
  question_t* question = NULL;
  ast_t* members = NULL;

  if((*questions != NULL) && !is_concrete(typearg) &&
    is_constructable(typeparam))
  {
    members = one_concrete_members(typearg, opt);
    question = find_question(*questions, QUESTION_CONCRETE, NULL, typearg,
      members);
  }

  guard_rel_t concrete = (question != NULL) ? GUARD_REL_INDETERMINATE :
    typearg_concrete_if_required_3val(typeparam, typearg, opt);
  bool ok = concrete == GUARD_REL_YES;

  if(concrete == GUARD_REL_INDETERMINATE)
  {
    if(members == NULL)
      members = one_concrete_members(typearg, opt);

    ok = ask(questions, QUESTION_CONCRETE, NULL, typearg, members);
  }

  ast_free_unattached(members);
  return ok;
}

// Whether the constraints of the type parameters around `pos` together make
// `typearg` valid for `typeparam` (typearg_fits_by_constraints). `typeargs` are
// for `typeparams`. `pos` is as for infer_call_t.
static bool valid_by_constraints(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, ast_t* pos, pass_opt_t* opt)
{
  if(pos == NULL)
    return false;

  ast_t* constraint = reify(ast_childidx(typeparam, 1), typeparams, typeargs,
    opt, true);
  bool valid = typearg_fits_by_constraints(typeparam, typearg, constraint, pos,
    opt) == GUARD_REL_YES;
  ast_free_unattached(constraint);
  return valid;
}

// Whether `typearg` satisfies `typeparam`'s constraint at `pos` with `typeargs`
// for `typeparams`, and is concrete if it has to be.
static bool typearg_is_valid(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, ast_t* pos, question_t** questions,
  pass_opt_t* opt)
{
  question_t* before = *questions;

  // The constraint comes first because it rejects what can't be a type
  // argument, such as the type of a method that isn't called. is_concrete
  // asserts on that.
  if(meets_constraint_answered(typeparam, typearg, typeparams, typeargs,
    questions, opt) && concrete_answered(typeparam, typearg, questions, opt))
    return true;

  if(!valid_by_constraints(typeparam, typearg, typeparams, typeargs, pos, opt))
    return false;

  // The answers to these make no difference.
  free_questions_after(questions, before);
  return true;
}

// Whether `typearg` is valid at `pos` as the type argument after the decided
// `typeargs`.
static bool candidate_is_valid(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, ast_t* pos, question_t** questions,
  pass_opt_t* opt)
{
  ast_t* trial = ast_dup(typeargs);
  ast_append(trial, ast_dup(typearg));
  bool ok = typearg_is_valid(typeparam, typearg, typeparams, trial, pos,
    questions, opt);
  ast_free_unattached(trial);
  return ok;
}

// Returns `type` with each viewpoint at a wider type (viewpoints_to_wider) if
// `arg` can be passed as that and it can be the type argument for the type
// parameter. Otherwise returns NULL.
static ast_t* widen_viewpoints(ast_t* type, ast_t* typeparam,
  ast_t* typeparams, ast_t* typeargs, ast_t* arg, ast_t* pos,
  question_t** questions, pass_opt_t* opt)
{
  bool changed = false;
  alias_memo_t* plain = NULL;
  ast_t* result = NULL;

  // `type` has no `^` here, and the bound of an iso and a val is a tag. But the
  // argument is passed as the consumed type, and the bound of an iso^ and a val
  // is a val. So try the consumed viewpoint first.
  for(int i = 0; (i < WIDER_COUNT) && (result == NULL); i++)
  {
    ast_t* wider = viewpoints_to_wider(type, (wider_t)i, false, &changed,
      &plain, arg, opt);

    if(wider == NULL)
      continue;

    // There is no viewpoint to replace.
    if(!changed)
    {
      ast_free_unattached(wider);
      break;
    }

    ast_t* wp = consume_type(wider, TK_NONE, false, NULL, opt);

    if((wp != NULL) &&
      is_subtype_answered(ast_type(arg), wp, questions, opt) &&
      candidate_is_valid(typeparam, wider, typeparams, typeargs, pos, questions,
        opt) && !caps_undecided(wider, arg, questions, opt))
      result = wider;
    else
      ast_free_unattached(wider);

    ast_free_unattached(wp);
  }

  alias_memo_free(plain);
  return result;
}

// The most specific one of `caps` that `fits`, or -1 if there is no single one.
// Without `with_undecided`, those that are also in `undecided` don't count.
static int most_specific_cap(const token_id* caps, size_t count,
  ast_t* const* fits, const bool* undecided, bool with_undecided)
{
  for(size_t i = 0; i < count; i++)
  {
    if((fits[i] == NULL) || (undecided[i] && !with_undecided))
      continue;

    bool most_specific = true;

    for(size_t j = 0; most_specific && (j < count); j++)
    {
      most_specific = (fits[j] == NULL) || (undecided[j] && !with_undecided) ||
        is_cap_sub_cap(caps[i], TK_NONE, caps[j], TK_NONE);
    }

    if(most_specific)
      return (int)i;
  }

  return -1;
}

// Returns `type` widened so it can be the type argument for the type parameter
// (candidate_is_valid), or NULL if `type` already can or nothing wider fits. If
// `type` has viewpoints, also inside an alias, the result is `type` with only
// those at a wider type, if that fits (widen_viewpoints). Otherwise the result
// has one capability: the unique most specific one for which `arg` can be
// passed as the result and the result can be the type argument. For example,
// `[A: String box]` called with a `String ref` infers `A = String box`, and so
// does `[A: String #read]` called with a `(String ref | String val)`, because A
// needs a concrete type.
static ast_t* widen_direct_cap(ast_t* type, ast_t* typeparam,
  ast_t* typeparams, ast_t* typeargs, ast_t* arg, ast_t* pos,
  question_t** questions, pass_opt_t* opt)
{
  ast_t* constraint = ast_childidx(typeparam, 1);
  ast_t* arg_type = ast_type(arg);

  if((ast_id(constraint) == TK_NONE) || (arg_type == NULL))
    return NULL;

  // A constraint that names a later type parameter can't be judged yet.
  if(find_dangling_default_ref(constraint, typeparams,
    ast_childcount(typeargs) + 1) != NULL)
    return NULL;

  if(candidate_is_valid(typeparam, type, typeparams, typeargs, pos, questions,
    opt))
    return NULL;

  // First try each viewpoint at a wider type, which keeps the capabilities of
  // the type's other members.
  ast_t* upper = widen_viewpoints(type, typeparam, typeparams, typeargs, arg,
    pos, questions, opt);

  if(upper != NULL)
    return upper;

  static const token_id caps[] =
    {TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG};
  const size_t cap_count = sizeof(caps) / sizeof(caps[0]);
  ast_t* fits[sizeof(caps) / sizeof(caps[0])];
  bool undecided[sizeof(caps) / sizeof(caps[0])];

  for(size_t i = 0; i < cap_count; i++)
  {
    fits[i] = widen_cap_to(type, caps[i], arg, opt);
    undecided[i] = false;

    if(fits[i] == NULL)
      continue;

    // The call checks an argument against the parameter's ephemeral form,
    // so an iso^ argument fits box, but a trn local doesn't fit trn.
    ast_t* wp = consume_type(fits[i], TK_NONE, false, NULL, opt);

    if((wp == NULL) || !is_subtype_answered(arg_type, wp, questions, opt) ||
      !candidate_is_valid(typeparam, fits[i], typeparams, typeargs, pos,
        questions, opt))
    {
      ast_free_unattached(fits[i]);
      fits[i] = NULL;
    } else {
      undecided[i] = caps_undecided(fits[i], arg, NULL, opt);
    }

    ast_free_unattached(wp);
  }

  // If `val` fits and nothing more specific does, for example, it doesn't
  // matter if ponyc can't tell whether `box` is possible. Each undecided one
  // depends on the same type parameters, so they are all possible or none is.
  int best = most_specific_cap(caps, cap_count, fits, undecided, true);
  int decided = most_specific_cap(caps, cap_count, fits, undecided, false);

  for(size_t i = 0; (best != decided) && (i < cap_count); i++)
  {
    if(undecided[i] && caps_undecided(fits[i], arg, questions, opt))
      best = decided;
  }

  ast_t* result = (best >= 0) ? fits[best] : NULL;

  for(size_t i = 0; i < cap_count; i++)
  {
    if(fits[i] != result)
      ast_free_unattached(fits[i]);
  }

  return result;
}

// Whether `trial` has a type argument for each of `typeparams` that `type`
// names. `trial` holds a TK_NONE for a type parameter that has none.
static bool trial_covers_type(ast_t* type, ast_t* typeparams, ast_t* trial)
{
  ast_t* typearg = ast_child(trial);

  for(ast_t* typeparam = ast_child(typeparams); typeparam != NULL;
    typeparam = ast_sibling(typeparam), typearg = ast_sibling(typearg))
  {
    if((ast_id(typearg) == TK_NONE) &&
      type_mentions_one_typeparam(type, typeparam))
      return false;
  }

  return true;
}

// How a call can recover the constructor call `expr` for the type `target`.
// `recovered`, `resolved` and `undecided` are the results of
// recovered_newref_type_cached.
typedef struct newref_fit_t
{
  ast_t* expr;
  ast_t* outer;
  ast_t* target_pos;
  ast_t* target;
  ast_t* recovered;
  ast_t* resolved;
  bool undecided;

  // Whether it can fit `target` although ponyc can't tell which capability it
  // would have to recover to (see newref_may_recover_to_fit).
  bool may_fit;

  struct newref_fit_t* next;
} newref_fit_t;

// What is the same for every type parameter and argument of one call.
typedef struct
{
  // The constraints of the type parameters around this can make a type argument
  // valid. NULL if none can (see infer_names_t.partial_app).
  ast_t* pos;

  ast_t* typeparams;

  // A constructor's own type parameters, or NULL. They are inferred later,
  // with the method call.
  ast_t* other_typeparams;

  // `typeparams`, then `other_typeparams`, and a record for each of them.
  ast_t* all_typeparams;
  infer_record_t* records;
  size_t count;

  // Whether the call writes the type arguments for `other_typeparams`.
  bool other_written;

  ast_t* params;
  ast_t* positional;

  // Whether each argument's type depends on the parameter's type.
  const bool* dep_cache;

  // Whether a default also stays if an argument fits it only in one of these
  // ways: the call recovers a constructor call, each branch of a control-flow
  // expression fits by itself, or a literal takes the type of another branch.
  bool loose;

  // The checks without an answer that the result can depend on. `records` and
  // the resolution have to use the same list.
  question_t** questions;

  // The pairs of types that typeargs_agree has no answer for. It can be slow to
  // find that out, so every resolution of the call uses this list. Nothing uses
  // the `answer` of these.
  question_t* undecided_pairs;

  // The checks of literals that literal_fits_type_leaving has no answer for. As
  // for undecided_pairs, that can be slow to find out, and nothing uses the
  // `answer` of these.
  question_t* undecided_literals;

  // The pairs that agree_answered has opened an alias for, and that agree with
  // the current answers. An alias can name a second one twice, the second one a
  // third one twice, and so on. So there can be too many types to compare each
  // of them again. Nothing uses the `answer` of these either.
  question_t* agreed_pairs;

  // Checking one of these can also be slow, if ponyc can't tell whether the
  // arguments of the constructor let it recover. None depend on `questions`.
  newref_fit_t* newref_fits;
} infer_call_t;

// Appends to `trial`, which holds type arguments for the first of
// all_typeparams, one for each of the others: the type that the arguments give
// for it, or a TK_NONE if they give none.
static void append_inferred(infer_call_t* call, ast_t* trial)
{
  size_t own_count = ast_childcount(call->typeparams);

  for(size_t i = ast_childcount(trial); i < call->count; i++)
  {
    infer_record_t* rec = &call->records[i];
    ast_t* type = NULL;

    if(rec->state == REC_PINNED)
      type = rec->pinned.type;
    else if((rec->state == REC_BOUND) && (i < own_count))
      type = rec->bound.type;

    // The method call can choose another type for a constructor's own type
    // parameter than the arguments give, unless they give an exact type, and
    // it has no default and no written type argument.
    if((i >= own_count) && (call->other_written ||
      (ast_id(ast_childidx(rec->typeparam, 2)) != TK_NONE)))
      type = NULL;

    ast_append(trial,
      (type != NULL) ? ast_dup(type) : ast_from(trial, TK_NONE));
  }
}

// The type arguments for checking `typearg` as the one after the decided
// `typeargs`.
static ast_t* build_trial_typeargs(infer_call_t* call, ast_t* typearg,
  ast_t* typeargs)
{
  ast_t* trial = ast_dup(typeargs);
  ast_append(trial, ast_dup(typearg));
  append_inferred(call, trial);
  return trial;
}

// The type that a value has to fit for `param_type` with the type arguments in
// `trial`, or NULL if that isn't a legal parameter type. When `narrow_from` is
// non-NULL, narrows it by the enclosing `iftype` then-branches between
// `narrow_from` and `narrow_stop`, but only once it's known to be legal. The
// caller frees it with ast_free_unattached.
static ast_t* required_trial_type(infer_call_t* call, ast_t* trial,
  ast_t* param_type, ast_t* narrow_from, ast_t* narrow_stop, pass_opt_t* opt)
{
  ast_t* r_type = reify(param_type, call->all_typeparams, trial, opt, true);
  ast_t* wp = consume_binding_type(r_type, opt);

  // consume_binding_type returns its argument if that isn't the type of a
  // value, such as the type of a method that isn't called.
  if(wp != r_type)
  {
    pony_assert((wp == NULL) || (ast_parent(wp) == NULL));
    ast_free_unattached(r_type);
  }

  if((wp != NULL) && (narrow_from != NULL))
    control_narrow_by_enclosing_iftypes(wp, narrow_from, narrow_stop);

  return wp;
}

// Whether the constraints of the type parameters around `pos` together make
// `arg_type` fit `wp`. If nothing can satisfy them, every type would fit, so
// the answer is no then.
static bool arg_fits_by_constraints(infer_call_t* call, ast_t* arg_type,
  ast_t* wp, ast_t* pos, pass_opt_t* opt)
{
  return (call->pos != NULL) &&
    (fits_by_constraints(arg_type, wp, pos, NULL, opt) == GUARD_REL_YES) &&
    (type_has_unsatisfiable_typeparam(arg_type, pos, opt) != GUARD_REL_YES) &&
    (type_has_unsatisfiable_typeparam(wp, pos, opt) != GUARD_REL_YES);
}

// Whether `arg_type` fits `param_type` with the type arguments in `trial`, also
// if that's because of the constraints of the type parameters around `pos`.
// Only the parts of `param_type` that name `typeparam` count, and only if every
// type parameter that they name has a type. When `narrow_from` is non-NULL,
// narrows the consumed parameter type by enclosing `iftype` then-branches
// between `narrow_from` and `narrow_stop`.
static bool arg_fits_trial(infer_call_t* call, ast_t* typeparam, ast_t* trial,
  ast_t* param_type, ast_t* arg_type, ast_t* pos, ast_t* narrow_from,
  ast_t* narrow_stop, pass_opt_t* opt)
{
  if(!type_mentions_one_typeparam(param_type, typeparam))
    return true;

  if((ast_id(param_type) == TK_TYPEALIASREF) ||
    ((ast_id(param_type) == TK_TUPLETYPE) &&
    (ast_id(arg_type) == TK_TYPEALIASREF)))
  {
    bool unfold_param = ast_id(param_type) == TK_TYPEALIASREF;
    ast_t* unfolded = typealias_unfold(unfold_param ? param_type : arg_type);

    if(unfolded == NULL)
      return true;

    bool fits = arg_fits_trial(call, typeparam, trial,
      unfold_param ? unfolded : param_type, unfold_param ? arg_type : unfolded,
      pos, narrow_from, narrow_stop, opt);
    ast_free_unattached(unfolded);
    return fits;
  }

  if((ast_id(param_type) == TK_TUPLETYPE) &&
    (ast_id(arg_type) == TK_TUPLETYPE) &&
    (ast_childcount(param_type) == ast_childcount(arg_type)))
  {
    ast_t* p_elem = ast_child(param_type);
    ast_t* a_elem = ast_child(arg_type);

    while(p_elem != NULL)
    {
      if(!arg_fits_trial(call, typeparam, trial, p_elem, a_elem, pos,
        narrow_from, narrow_stop, opt))
        return false;

      p_elem = ast_sibling(p_elem);
      a_elem = ast_sibling(a_elem);
    }

    return true;
  }

  if(!trial_covers_type(param_type, call->all_typeparams, trial))
    return true;

  ast_t* wp = required_trial_type(call, trial, param_type, narrow_from,
    narrow_stop, opt);
  question_t** questions = call->questions;
  question_t* before = (questions != NULL) ? *questions : NULL;
  bool fits = (wp != NULL) &&
    is_subtype_answered(arg_type, wp, questions, opt);

  if(!fits && (wp != NULL) &&
    arg_fits_by_constraints(call, arg_type, wp, pos, opt))
  {
    // The answer to a new question makes no difference.
    if(questions != NULL)
      free_questions_after(questions, before);

    fits = true;
  }

  ast_free_unattached(wp);
  return fits;
}

static ast_t* unwrap_seq(ast_t* ast)
{
  while((ast != NULL) && (ast_id(ast) == TK_SEQ))
    ast = ast_childlast(ast);

  return ast;
}

// Whether `type`, the type of `expr`, fits `param_type` once it's written as it
// is outside of `outer` (see type_at_outer). The other parameters are as for
// arg_fits_trial.
static bool arg_fits_trial_leaving(infer_call_t* call, ast_t* typeparam,
  ast_t* trial, ast_t* param_type, ast_t* expr, ast_t* type, ast_t* outer,
  ast_t* narrow_from, ast_t* narrow_stop, pass_opt_t* opt)
{
  ast_t* outside = type_at_outer(opt, type, expr, outer);
  bool fits = (outside != NULL) && arg_fits_trial(call, typeparam, trial,
    param_type, outside, expr, narrow_from, narrow_stop, opt);

  if(outside != type)
    ast_free_unattached(outside);

  return fits;
}

// The type with which a typed value has to fit a parameter.
typedef enum fits_as_t
{
  // Its own type.
  FITS_AS_IS,

  // The alias of its type.
  FITS_AS_ALIAS,

  // Its own type or, for a constructor call, the type that the call recovers it
  // to for the parameter.
  FITS_AS_RECOVERED
} fits_as_t;

// How `call` can recover the constructor call `expr` for `target`. `outer` and
// `target_pos` are as for newref_may_recover_to_fit. The result belongs to
// `call`.
static newref_fit_t* find_newref_fit(infer_call_t* call, ast_t* expr,
  ast_t* target, ast_t* outer, ast_t* target_pos, pass_opt_t* opt)
{
  for(newref_fit_t* f = call->newref_fits; f != NULL; f = f->next)
  {
    if((f->expr == expr) && (f->outer == outer) &&
      (f->target_pos == target_pos) && type_same_tree(f->target, target))
      return f;
  }

  newref_fit_t* f = POOL_ALLOC(newref_fit_t);
  f->expr = expr;
  f->outer = outer;
  f->target_pos = target_pos;
  f->target = ast_dup(target);
  f->resolved = NULL;
  f->undecided = false;
  f->recovered = recovered_newref_type_cached(target, target_pos, expr, false,
    NULL, &f->undecided, NULL, &f->resolved, opt);
  f->may_fit = f->undecided && (f->recovered == NULL) &&
    newref_may_recover_to_fit(expr, target, outer, target_pos, opt);
  f->next = call->newref_fits;
  call->newref_fits = f;
  return f;
}

static void free_newref_fits(infer_call_t* call)
{
  while(call->newref_fits != NULL)
  {
    newref_fit_t* f = call->newref_fits;
    call->newref_fits = f->next;
    ast_free_unattached(f->target);
    ast_free_unattached(f->recovered);
    ast_free_unattached(f->resolved);
    POOL_FREE(newref_fit_t, f);
  }
}

// Whether the constructor call `expr` fits `param_type`, with the type
// arguments in `trial`, after the call recovers it for the parameter. The other
// parameters are as for arg_fits_trial_leaving.
static bool newref_fits_trial(infer_call_t* call, ast_t* typeparam,
  ast_t* trial, ast_t* param_type, ast_t* expr, ast_t* outer,
  ast_t* narrow_from, ast_t* narrow_stop, pass_opt_t* opt)
{
  if(!trial_covers_type(param_type, call->all_typeparams, trial))
    return false;

  ast_t* wp = required_trial_type(call, trial, param_type, narrow_from,
    narrow_stop, opt);
  ast_t* target_pos = (outer != NULL) ?
    outer : ((narrow_from != NULL) ? narrow_from : expr);

  if(wp == NULL)
    return false;

  newref_fit_t* f = find_newref_fit(call, expr, wp, outer, target_pos, opt);
  bool fits = (f->recovered != NULL) && arg_fits_trial_leaving(call, typeparam,
    trial, param_type, expr, f->recovered, outer, narrow_from, narrow_stop,
    opt);

  // Like newref_recovered_fits, passing call->questions to subtype checking.
  if(!fits && (f->recovered != NULL) && (f->resolved != NULL))
  {
    ast_t* outside = type_at_outer(opt, f->recovered, expr, outer);
    fits = (outside != NULL) &&
      is_subtype_answered(outside, f->resolved, call->questions, opt);

    if(outside != f->recovered)
      ast_free_unattached(outside);
  }

  if(f->undecided && (fits || f->may_fit))
  {
    expr_check_t check = {expr, NULL, SIBLINGS_NONE};
    fits = ask(call->questions, QUESTION_RECOVERY, &check, NULL, wp);
  }

  ast_free_unattached(wp);
  return fits;
}

// Whether `expr`, which has a type that isn't a literal type, fits
// `param_type`. If there is an error in `expr` already, it does. `as` is as for
// expr_fits_trial, and the other parameters are as for arg_fits_trial_leaving.
static bool value_fits_trial(infer_call_t* call, ast_t* typeparam, ast_t* trial,
  ast_t* param_type, ast_t* expr, ast_t* outer, ast_t* narrow_from,
  ast_t* narrow_stop, fits_as_t as, pass_opt_t* opt)
{
  ast_t* type = ast_type(expr);

  if(is_typecheck_error(type))
    return true;

  if(as == FITS_AS_ALIAS)
  {
    ast_t* aliased = alias(type, opt);
    bool fits = (aliased == NULL) || (ast_id(aliased) == TK_ALIASED) ||
      arg_fits_trial_leaving(call, typeparam, trial, param_type, expr, aliased,
        outer, narrow_from, narrow_stop, opt);
    ast_free_unattached(aliased);
    return fits;
  }

  return arg_fits_trial_leaving(call, typeparam, trial, param_type, expr, type,
      outer, narrow_from, narrow_stop, opt) ||
    ((as == FITS_AS_RECOVERED) && newref_fits_trial(call, typeparam, trial,
      param_type, expr, outer, narrow_from, narrow_stop, opt));
}

static bool parts_fit_trial(infer_call_t* call, ast_t* typeparam, ast_t* trial,
  ast_t* param_type, ast_t* expr, ast_t* narrow_from, ast_t* narrow_stop,
  bool allow_direct_iftype, fits_as_t as, const lit_siblings_t* siblings,
  pass_opt_t* opt);

typedef struct branch_trial_ctx_t
{
  infer_call_t* call;
  ast_t* typeparam;
  ast_t* trial;
  ast_t* param_type;
  ast_t* narrow_from;
  ast_t* narrow_stop;
  fits_as_t as;
} branch_trial_ctx_t;

static bool branch_fits_trial(pass_opt_t* opt, ast_t* branch,
  ast_t* then_branch, ast_t* outer, void* raw_ctx)
{
  branch_trial_ctx_t* ctx = (branch_trial_ctx_t*)raw_ctx;
  ast_t* type = ast_type(branch);

  // Only typed parts count here. If `branch` has one next to a literal, false
  // makes control_check_branches look at the branches of `branch`.
  if(is_type_literal(type))
    return ast_type(type) == NULL;

  if(then_branch == NULL)
  {
    then_branch = ctx->narrow_from;

    if(outer == NULL)
      outer = then_branch;
  }

  return value_fits_trial(ctx->call, ctx->typeparam, ctx->trial,
    ctx->param_type, branch, outer, then_branch, ctx->narrow_stop, ctx->as,
    opt);
}

// Whether `expr` is a control-flow expression and each of its typed branches
// fits `param_type` by itself. Always false without the loose rule for
// defaults. This isn't for an element of a tuple, because the call recovers no
// constructor call there. The other parameters are as for value_fits_trial.
static bool branches_fit_trial(infer_call_t* call, ast_t* typeparam,
  ast_t* trial, ast_t* param_type, ast_t* expr, ast_t* narrow_from,
  ast_t* narrow_stop, fits_as_t as, pass_opt_t* opt)
{
  branch_trial_ctx_t ctx = {call, typeparam, trial, param_type, narrow_from,
    narrow_stop, as};

  // The type of a match holds all its cases as one branch.
  if(ast_id(expr) == TK_CASES)
    expr = ast_parent(expr);

  return call->loose &&
    control_check_branches(opt, expr, branch_fits_trial, &ctx);
}

// Whether `expr`, an argument or a part of one, fits `param_type` with the type
// arguments in `trial`. Its type can be a literal type, even when only a part
// of it is a literal. The same parts count as in arg_fits_trial, except that a
// typed element of a tuple counts only if `param_type` is a tuple type too or
// `siblings->whole` is true.
// `narrow_from` is the innermost `iftype` `then` branch below `narrow_stop`
// whose value flows directly (through sequences or other such `iftype`s) to
// the argument, or NULL. When `allow_direct_iftype` is true, an `iftype` at
// `expr` narrows `param_type` for both typed and literal expressions in its
// `then` branch. Literal expressions and typed expressions inside any other
// `iftype` below `narrow_from` (or `narrow_stop` when `narrow_from` is NULL)
// are checked to fit the expected type at that boundary after leaving those
// `iftype` branches. `as` applies to `expr`. FITS_AS_RECOVERED also applies to
// each typed branch of `expr` (see branches_fit_trial). An element of a tuple
// has to fit as its own type. `siblings` are the types that the call gives a
// literal in `expr` if `param_type` gives it none, or NULL to use no such
// types.
static bool expr_fits_trial(infer_call_t* call, ast_t* typeparam, ast_t* trial,
  ast_t* param_type, ast_t* expr, ast_t* narrow_from, ast_t* narrow_stop,
  bool allow_direct_iftype, fits_as_t as, const lit_siblings_t* siblings,
  pass_opt_t* opt)
{
  ast_t* type = ast_type(expr);
  ast_t* value = unwrap_seq(expr);

  if((type == NULL) || (value == NULL) || is_typecheck_error(type) ||
    !type_mentions_one_typeparam(param_type, typeparam))
    return true;

  lit_fallback_t fallback;
  lit_siblings_t with_fallback;
  siblings = lit_siblings_add(value, siblings, NULL, &fallback, &with_fallback,
    opt);
  bool fits = parts_fit_trial(call, typeparam, trial, param_type, expr,
    narrow_from, narrow_stop, allow_direct_iftype, as, siblings, opt);
  ast_free_unattached(fallback.type);
  return fits;
}

// literal_fits_type_leaving, or the answer in `call->questions` if ponyc can't
// tell.
static bool literal_fits_answered(infer_call_t* call, ast_t* expr, ast_t* type,
  ast_t* outer, const lit_siblings_t* siblings, pass_opt_t* opt)
{
  ast_t* value = unwrap_seq(expr);

  // For a number that isn't in a branch, only `type` makes a difference. Equal
  // checks then count as one (see same_expr_check).
  if(is_plain_number(value) &&
    ((siblings == NULL) || (siblings->fallback == NULL)) &&
    ((outer == NULL) || (typeparam_then_iftype(expr, outer) == NULL)))
  {
    expr = value;
    outer = NULL;
    siblings = NULL;
  }

  expr_check_t check = {expr, outer, SIBLINGS_NONE};

  if(siblings != NULL)
    check.siblings = siblings->whole ? SIBLINGS_ONLY : SIBLINGS_TOO;

  if(find_question(call->undecided_literals, QUESTION_LITERAL, &check, NULL,
    type) == NULL)
  {
    guard_rel_t fits = literal_fits_type_leaving(expr, type, outer, siblings,
      opt);

    if(fits != GUARD_REL_INDETERMINATE)
      return fits == GUARD_REL_YES;

    add_question(&call->undecided_literals, QUESTION_LITERAL, NULL, &check,
      NULL, type);
  }

  return ask(call->questions, QUESTION_LITERAL, &check, NULL, type);
}

// expr_fits_trial for a `param_type` that names `typeparam`, after a control
// expression at `expr` added the types of its other branches to `siblings`.
static bool parts_fit_trial(infer_call_t* call, ast_t* typeparam, ast_t* trial,
  ast_t* param_type, ast_t* expr, ast_t* narrow_from, ast_t* narrow_stop,
  bool allow_direct_iftype, fits_as_t as, const lit_siblings_t* siblings,
  pass_opt_t* opt)
{
  ast_t* type = ast_type(expr);
  ast_t* value = unwrap_seq(expr);
  ast_t* outer = (narrow_from != NULL) ? narrow_from : narrow_stop;

  if(allow_direct_iftype && (ast_id(value) == TK_IFTYPE_SET))
  {
    AST_GET_CHILDREN(value, left_control, right);
    ast_t* left = ast_childidx(left_control, 2);

    if(!ast_checkflag(left, AST_FLAG_JUMPS_AWAY) &&
      !expr_fits_trial(call, typeparam, trial, param_type, left, left,
        narrow_stop, true, as, siblings, opt))
      return false;

    if(!ast_checkflag(right, AST_FLAG_JUMPS_AWAY) &&
      !expr_fits_trial(call, typeparam, trial, param_type, right, narrow_from,
        narrow_stop, true, as, siblings, opt))
      return false;

    return true;
  }

  // FITS_AS_IS can mean an element of a tuple, and branches_fit_trial isn't for
  // those.
  if(!is_type_literal(type))
    return value_fits_trial(call, typeparam, trial, param_type, expr, outer,
        narrow_from, narrow_stop, as, opt) ||
      ((as == FITS_AS_RECOVERED) && branches_fit_trial(call, typeparam, trial,
        param_type, expr, narrow_from, narrow_stop, as, opt));

  if(ast_id(param_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(param_type);

    if(unfolded == NULL)
      return true;

    bool fits = !type_mentions_one_typeparam(unfolded, typeparam) ||
      parts_fit_trial(call, typeparam, trial, unfolded, expr, narrow_from,
        narrow_stop, false, as, siblings, opt);
    ast_free_unattached(unfolded);
    return fits;
  }

  // The type of a control block or a sequence holds its literal branches as
  // children, and the type of its other branches as its own type.
  if(ast_child(type) != NULL)
  {
    for(ast_t* p = ast_child(type); p != NULL; p = ast_sibling(p))
    {
      if(!expr_fits_trial(call, typeparam, trial, param_type,
        (ast_t*)ast_data(p), narrow_from, narrow_stop, false, as, siblings,
        opt))
        return false;
    }

    ast_t* other_type = ast_type(type);
    return (other_type == NULL) || arg_fits_trial_leaving(call, typeparam,
        trial, param_type, expr, other_type, outer, narrow_from, narrow_stop,
        opt) ||
      ((as == FITS_AS_RECOVERED) && branches_fit_trial(call, typeparam, trial,
        param_type, expr, narrow_from, narrow_stop, as, opt));
  }

  if((ast_id(param_type) == TK_TUPLETYPE) && (ast_id(expr) == TK_TUPLE) &&
    (ast_childcount(param_type) == ast_childcount(expr)))
  {
    ast_t* p_elem = ast_child(param_type);
    ast_t* elem = ast_child(expr);
    lit_place_t place = {ast_childcount(expr), 0, NULL};
    lit_siblings_t elem_siblings = {NULL, &place, false, false};

    if(siblings != NULL)
    {
      place.outer = siblings->place;
      elem_siblings.fallback = siblings->fallback;
      elem_siblings.whole = siblings->whole;
    }

    while(p_elem != NULL)
    {
      if(!expr_fits_trial(call, typeparam, trial, p_elem, elem, narrow_from,
        narrow_stop, false, FITS_AS_IS,
        (siblings != NULL) ? &elem_siblings : NULL, opt))
        return false;

      p_elem = ast_sibling(p_elem);
      elem = ast_sibling(elem);
      place.index++;
    }

    return true;
  }

  if(!trial_covers_type(param_type, call->all_typeparams, trial))
    return true;

  ast_t* wp = required_trial_type(call, trial, param_type, narrow_from,
    narrow_stop, opt);
  bool ok = (wp != NULL) && literal_fits_answered(call, expr, wp, outer,
    siblings, opt);
  ast_free_unattached(wp);
  return ok;
}

// Whether the typed argument `arg` fits `param_type` with the type arguments in
// `trial`. With the loose rule for defaults, a control-flow expression also
// fits if each of its branches does.
static bool typed_arg_fits_trial(infer_call_t* call, ast_t* typeparam,
  ast_t* trial, ast_t* param_type, ast_t* arg, fits_as_t as, pass_opt_t* opt)
{
  return value_fits_trial(call, typeparam, trial, param_type, arg, NULL, NULL,
      NULL, as, opt) ||
    branches_fit_trial(call, typeparam, trial, param_type, arg, NULL, arg, as,
      opt);
}

typedef enum fit_t
{
  FIT_YES,

  // A part has no type yet, or the call can accept more than this check does.
  FIT_UNKNOWN,

  FIT_NO
} fit_t;

// Whether the type that the arguments give for `rec`, before widen_direct_cap,
// is a valid type argument after the decided `typeargs`. FIT_NO if they give no
// type.
static fit_t inferred_fit(infer_call_t* call, infer_record_t* rec,
  ast_t* typeargs, pass_opt_t* opt)
{
  ast_t* inferred = NULL;

  if(rec->state == REC_BOUND)
    inferred = rec->bound.type;
  else if(rec->state == REC_PINNED)
    inferred = rec->pinned.type;

  if(inferred == NULL)
    return FIT_NO;

  fit_t fit = FIT_UNKNOWN;
  ast_t* trial = build_trial_typeargs(call, inferred, typeargs);

  if(trial_covers_type(ast_childidx(rec->typeparam, 1), call->all_typeparams,
    trial))
    fit = typearg_is_valid(rec->typeparam, inferred, call->all_typeparams,
      trial, call->pos, call->questions, opt) ? FIT_YES : FIT_NO;

  ast_free_unattached(trial);
  return fit;
}

// Whether the default for `rec` can stay if an argument only fits it once the
// call recovers a constructor call: only with the loose rule, and only if the
// inferred type is known not to be a valid type argument. `typeargs` has the
// type arguments that are decided before this one.
static bool default_may_recover(infer_call_t* call, infer_record_t* rec,
  ast_t* typeargs, pass_opt_t* opt)
{
  return call->loose && (inferred_fit(call, rec, typeargs, opt) == FIT_NO);
}

// Whether the default for `typeparam` can only stay if `arg`, the argument at
// `index`, fits it. reject_default_for_literal checks one with a literal type.
static bool arg_checks_default(infer_call_t* call, size_t index, ast_t* param,
  ast_t* arg, ast_t* typeparam)
{
  ast_t* arg_type = (ast_id(arg) != TK_NONE) ? ast_type(arg) : NULL;
  return (arg_type != NULL) && !is_typecheck_error(arg_type) &&
    !call->dep_cache[index] &&
    type_mentions_one_typeparam(ast_childidx(param, 1), typeparam) &&
    !is_type_literal(arg_type);
}

// Whether an argument that has a type is known not to fit the type argument for
// `typeparam` in `trial` in any way, even if a call recovers it. Only checks
// the arguments from `first` on.
static bool typed_arg_misfits(infer_call_t* call, ast_t* typeparam,
  ast_t* trial, size_t first, pass_opt_t* opt)
{
  question_t** questions = call->questions;
  call->questions = NULL;
  bool misfits = false;
  ast_t* param = ast_child(call->params);
  ast_t* arg = ast_child(call->positional);

  for(size_t i = 0; !misfits && (param != NULL) && (arg != NULL);
    i++, param = ast_sibling(param), arg = ast_sibling(arg))
    misfits = (i >= first) &&
      arg_checks_default(call, i, param, arg, typeparam) &&
      !typed_arg_fits_trial(call, typeparam, trial, ast_childidx(param, 1), arg,
        FITS_AS_RECOVERED, opt);

  call->questions = questions;
  return misfits;
}

// Whether to keep the default type argument `defarg` of the type parameter
// after the decided `typeargs`, for which the arguments give a type. Arguments
// with a literal type, or whose type depends on the parameter's type, don't
// count.
static bool default_fits_args(infer_call_t* call, infer_record_t* rec,
  ast_t* defarg, ast_t* typeargs, pass_opt_t* opt)
{
  ast_t* typeparam = rec->typeparam;
  ast_t* trial = build_trial_typeargs(call, defarg, typeargs);
  question_t* before = *call->questions;

  // Arguments fit as their aliases and as their own types, which differ for
  // an iso^ or trn^ argument. A constructor call can also fit only after it's
  // recovered.
  bool own_ok = true;
  size_t first_asked = 0;
  ast_t* param = ast_child(call->params);
  ast_t* arg = ast_child(call->positional);

  for(size_t i = 0; own_ok && (param != NULL) && (arg != NULL);
    i++, param = ast_sibling(param), arg = ast_sibling(arg))
  {
    // The arguments before the first one that adds a question fit.
    if(*call->questions == before)
      first_asked = i;

    if(!arg_checks_default(call, i, param, arg, typeparam))
      continue;

    ast_t* param_type = ast_childidx(param, 1);

    // Only the argument's own type counts if its alias is the same type, or if
    // the parameter type names a type parameter that is inferred later, with
    // the method call, or not at all.
    bool alias_counts = type_tracks_eph(ast_type(arg)) &&
      ((call->other_typeparams == NULL) ||
      !type_mentions_typeparams(param_type, call->other_typeparams)) &&
      trial_covers_type(param_type, call->all_typeparams, trial);

    // If the alias of an iso^ or trn^ argument doesn't fit the default, use the
    // inferred type if it is known to be a valid type argument. The argument's
    // own type then doesn't matter, and checking it could have no answer.
    if(alias_counts && !typed_arg_fits_trial(call, typeparam, trial, param_type,
      arg, FITS_AS_ALIAS, opt) &&
      (inferred_fit(call, rec, typeargs, opt) == FIT_YES))
    {
      own_ok = false;
      break;
    }

    if(!typed_arg_fits_trial(call, typeparam, trial, param_type, arg,
      FITS_AS_IS, opt))
      own_ok = default_may_recover(call, rec, typeargs, opt) &&
        typed_arg_fits_trial(call, typeparam, trial, param_type, arg,
          FITS_AS_RECOVERED, opt);
  }

  // As in literal_arg_misfits, the new questions make no difference if an
  // argument is known not to fit.
  if((*call->questions != before) &&
    typed_arg_misfits(call, typeparam, trial, first_asked, opt))
  {
    free_questions_after(call->questions, before);
    own_ok = false;
  }

  ast_free_unattached(trial);
  return own_ok;
}

// Whether the type argument for `rec` in the last resolution is its default.
static bool uses_default(infer_record_t* rec)
{
  return rec->default_kept || (rec->state == REC_UNBOUND);
}

static bool type_depends_on_impl(infer_call_t* call, ast_t* type,
  ast_t* typeparam, size_t own_count, bool* visited)
{
  if(type_mentions_one_typeparam(type, typeparam))
    return true;

  for(size_t i = 0; i < own_count; i++)
  {
    if(visited[i])
      continue;

    infer_record_t* rec = &call->records[i];

    if(uses_default(rec) &&
      type_mentions_one_typeparam(type, rec->typeparam))
    {
      visited[i] = true;

      if(type_depends_on_impl(call, ast_childidx(rec->typeparam, 1),
          typeparam, own_count, visited) ||
        type_depends_on_impl(call, ast_childidx(rec->typeparam, 2),
          typeparam, own_count, visited))
        return true;
    }
  }

  return false;
}

// Whether `type` names `typeparam`, or reaches it through the default or
// constraint of type parameters that use their defaults.
static bool type_depends_on(infer_call_t* call, ast_t* type, ast_t* typeparam,
  size_t own_count)
{
  bool visited_stack[16];
  bool* visited = (own_count <= 16) ? visited_stack :
    (bool*)ponyint_pool_alloc_size(own_count * sizeof(bool));
  memset(visited, 0, own_count * sizeof(bool));
  bool found = type_depends_on_impl(call, type, typeparam, own_count, visited);

  if(own_count > 16)
    ponyint_pool_free_size(own_count * sizeof(bool), visited);

  return found;
}

// Whether the default or the constraint of `rec` depends on another kept
// default that violates its constraint.
static bool depends_on_violating_default(infer_call_t* call,
  infer_record_t* rec)
{
  size_t own_count = ast_childcount(call->typeparams);

  for(size_t i = 0; i < own_count; i++)
  {
    infer_record_t* other = &call->records[i];

    if((other != rec) && other->default_violates &&
      (type_depends_on(call, ast_childidx(rec->typeparam, 1),
        other->typeparam, own_count) ||
      type_depends_on(call, ast_childidx(rec->typeparam, 2),
        other->typeparam, own_count)))
      return true;
  }

  return false;
}

// If a kept default violates its type parameter's constraint with the resolved
// `typeargs`, rejects it and returns true. The type arguments then have to be
// resolved again. A default that depends on another violating default, or whose
// constraint does, can be valid without that one, so it is rejected only if
// every violating default is like that.
static bool reject_invalid_default(infer_call_t* call, ast_t* typeargs,
  pass_opt_t* opt)
{
  size_t own_count = ast_childcount(call->typeparams);
  ast_t* typearg = ast_child(typeargs);

  for(size_t i = 0; i < own_count; i++, typearg = ast_sibling(typearg))
  {
    infer_record_t* rec = &call->records[i];
    rec->default_violates = rec->default_kept &&
      !typearg_is_valid(rec->typeparam, typearg, call->typeparams, typeargs,
        call->pos, call->questions, opt);
  }

  infer_record_t* rejected = NULL;

  for(size_t i = 0; i < own_count; i++)
  {
    infer_record_t* rec = &call->records[i];

    if(!rec->default_violates)
      continue;

    if(!depends_on_violating_default(call, rec))
    {
      rejected = rec;
      break;
    }

    if(rejected == NULL)
      rejected = rec;
  }

  if(rejected == NULL)
    return false;

  rejected->default_rejected = true;
  return true;
}

// Whether the default type argument `defarg` of the type parameter after the
// decided `typeargs` violates its constraint, whatever the other type arguments
// are. reject_invalid_default would reject it too, but only after
// default_fits_args. That can have checks without an answer, and each of those
// doubles the resolutions to try.
static bool default_is_ruled_out(infer_call_t* call, infer_record_t* rec,
  ast_t* defarg, ast_t* typeargs, pass_opt_t* opt)
{
  ast_t* constraint = ast_childidx(rec->typeparam, 1);

  // Another type argument can still change.
  for(size_t i = 0; i < call->count; i++)
  {
    infer_record_t* other = &call->records[i];

    if((other != rec) &&
      (type_mentions_one_typeparam(constraint, other->typeparam) ||
      type_mentions_one_typeparam(ast_childidx(rec->typeparam, 2),
        other->typeparam)))
      return false;
  }

  ast_t* trial = build_trial_typeargs(call, defarg, typeargs);
  bool stopped = false;
  bool ok = typearg_meets_constraint_noting_guard(rec->typeparam, defarg,
    call->all_typeparams, trial, &stopped, opt) || stopped ||
    valid_by_constraints(rec->typeparam, defarg, call->all_typeparams, trial,
      call->pos, opt);
  ast_free_unattached(trial);
  return !ok;
}

// literal_arg_misfits, but an argument that comes before a misfit can add
// questions.
static bool any_literal_misfits(infer_call_t* call, ast_t* typeparam,
  ast_t* trial, fits_as_t as, const lit_siblings_t* siblings, pass_opt_t* opt)
{
  ast_t* param = ast_child(call->params);
  ast_t* arg = ast_child(call->positional);

  for(size_t i = 0; (param != NULL) && (arg != NULL);
    i++, param = ast_sibling(param), arg = ast_sibling(arg))
  {
    ast_t* arg_type = (ast_id(arg) != TK_NONE) ? ast_type(arg) : NULL;

    if((arg_type != NULL) && !call->dep_cache[i] &&
      is_type_literal(arg_type) &&
      !expr_fits_trial(call, typeparam, trial, ast_childidx(param, 1), arg,
        NULL, arg, true, as, siblings, opt))
      return true;
  }

  return false;
}

// Whether an argument with a literal type doesn't fit the type argument for
// `typeparam` in `trial`, which has a type argument, or a TK_NONE, for each of
// all_typeparams. `as` is for the typed branches of an argument with a literal
// type. `siblings` is as for expr_fits_trial.
static bool literal_arg_misfits(infer_call_t* call, ast_t* typeparam,
  ast_t* trial, fits_as_t as, const lit_siblings_t* siblings, pass_opt_t* opt)
{
  question_t** questions = call->questions;
  question_t* before = *questions;
  bool misfits = any_literal_misfits(call, typeparam, trial, as, siblings, opt);

  if(*questions == before)
    return misfits;

  // If an argument is known not to fit, the new questions make no difference.
  // Each of them can double the combinations of answers to try.
  call->questions = NULL;
  bool known = any_literal_misfits(call, typeparam, trial, as, siblings, opt);
  call->questions = questions;

  if(known)
    free_questions_after(questions, before);

  return known || misfits;
}

// A copy of `typeargs` with only the first `count` of them.
static ast_t* first_typeargs(ast_t* typeargs, size_t count)
{
  ast_t* first = ast_from(typeargs, TK_TYPEARGS);
  ast_t* typearg = ast_child(typeargs);

  for(size_t i = 0; i < count; i++, typearg = ast_sibling(typearg))
    ast_append(first, ast_dup(typearg));

  return first;
}

// If an argument with a literal type doesn't fit a default with the resolved
// `typeargs`, rejects the first kept default that this one is or depends on,
// and returns true. The type arguments then have to be resolved again. Returns
// false if there is no such kept default. The arguments give no type from a
// literal, so whether one fits depends on every type argument.
static bool reject_default_for_literal(infer_call_t* call, ast_t* typeargs,
  pass_opt_t* opt)
{
  size_t own_count = ast_childcount(call->typeparams);
  ast_t* trial = ast_dup(typeargs);
  append_inferred(call, trial);
  infer_record_t* rejected = NULL;
  lit_siblings_t siblings = {NULL, NULL, false, false};

  for(size_t i = 0; (rejected == NULL) && (i < own_count); i++)
  {
    infer_record_t* rec = &call->records[i];

    if(!uses_default(rec))
      continue;

    fits_as_t as = FITS_AS_IS;

    if(call->loose)
    {
      ast_t* decided = first_typeargs(typeargs, i);

      if(default_may_recover(call, rec, decided, opt))
        as = FITS_AS_RECOVERED;

      ast_free_unattached(decided);
    }

    if(!literal_arg_misfits(call, rec->typeparam, trial, as,
      call->loose ? &siblings : NULL, opt))
      continue;

    for(size_t j = 0; (rejected == NULL) && (j < own_count); j++)
    {
      infer_record_t* other = &call->records[j];

      if(other->default_kept && ((other == rec) ||
        type_depends_on(call, ast_childidx(rec->typeparam, 1),
          other->typeparam, own_count) ||
        type_depends_on(call, ast_childidx(rec->typeparam, 2),
          other->typeparam, own_count)))
        rejected = other;
    }
  }

  ast_free_unattached(trial);

  if(rejected == NULL)
    return false;

  rejected->default_rejected = true;
  return true;
}

// Reports the first argument that jumps away with no value. Returns false if
// there is none.
static bool report_jumping_arg(pass_opt_t* opt, ast_t* positional)
{
  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    if(jumps_away_no_value(opt, arg, "an argument"))
      return true;
  }

  return false;
}

// Resolves the type arguments from the records: default-first, in declaration
// order. Returns NULL if one can't be determined. Reports that, unless
// `call->loose` is true and the arguments give no type for it.
static ast_t* resolve_typeargs(pass_opt_t* opt, infer_call_t* call,
  bool has_untyped, ast_t* error_at, const infer_names_t* names)
{
  ast_t* typeparams = call->typeparams;
  ast_t* positional = call->positional;
  size_t tp_count = ast_childcount(typeparams);
  BUILD(typeargs, error_at, NODE(TK_TYPEARGS));

  bool ok = true;

  for(size_t i = 0; i < tp_count; i++)
  {
    infer_record_t* rec = &call->records[i];
    rec->default_kept = false;
    ast_t* resolved = NULL;
    bool resolved_is_owned = false;

    if(rec->state == REC_CONFLICT)
    {
      report_conflict(opt, error_at, names, rec);
      ok = false;
      break;
    }

    ast_t* tp_node = rec->typeparam;
    ast_t* defarg = ast_childidx(tp_node, 2);

    if(ast_id(defarg) != TK_NONE)
    {
      const char* dangling_name = NULL;
      ast_t* reified_default = reify_default(tp_node, typeparams,
        typeargs, i, opt, &dangling_name);

      if(reified_default != NULL)
      {
        bool default_ok = true;

        if((rec->state == REC_BOUND) || (rec->state == REC_PINNED))
        {
          default_ok = !rec->default_rejected &&
            !default_is_ruled_out(call, rec, reified_default, typeargs,
              opt) &&
            default_fits_args(call, rec, reified_default, typeargs, opt);
          rec->default_kept = default_ok;
        }

        if(default_ok)
        {
          resolved = reified_default;
          resolved_is_owned = true;
        }
        else
        {
          ast_free_unattached(reified_default);
          reified_default = NULL;

          if(rec->state == REC_BOUND)
            resolved = rec->bound.type;
          else if(rec->state == REC_PINNED)
            resolved = rec->pinned.type;
        }
      }
      else if(dangling_name != NULL)
      {
        if(rec->state == REC_BOUND || rec->state == REC_PINNED)
        {
          resolved = (rec->state == REC_BOUND) ?
            rec->bound.type : rec->pinned.type;
        }
        else
        {
          rec->state = REC_UNBOUND;
          rec->unbound.reason = REASON_DEFAULT_UNDECIDED;
          rec->unbound.anchor = tp_node;
          rec->unbound.detail = dangling_name;
          goto report_unbound_label;
        }
      }
      else if(rec->state == REC_BOUND || rec->state == REC_PINNED)
      {
        resolved = (rec->state == REC_BOUND) ?
          rec->bound.type : rec->pinned.type;
      }
    }
    else
    {
      if(rec->state == REC_BOUND)
        resolved = rec->bound.type;
      else if(rec->state == REC_PINNED)
        resolved = rec->pinned.type;
    }

report_unbound_label:
    if(resolved == NULL && rec->state == REC_UNBOUND)
    {
      // The type arguments from the strict rule are still there to use.
      if(call->loose)
      {
        ok = false;
        break;
      }

      // An argument has no type, or visit_waiting_args found an error in one.
      // That is already reported, except for an argument that jumps away with
      // no value. Report the first such argument, with the message a call to a
      // method with no type parameters gives. Add no inference message.
      if(has_untyped)
      {
        report_jumping_arg(opt, positional);
        ast_free_unattached(typeargs);
        return NULL;
      }

      ast_error(opt->check.errors, error_at, NOT_INFERRED_ERROR,
        (names->package != NULL) ? names->package : "",
        (names->package != NULL) ? "." : "",
        names->owner);

      report_unbound(opt, error_at, names, rec);
      report_typeargs_hint(opt, error_at, "write the type arguments explicitly",
        names);

      ok = false;
      break;
    }

    if(resolved == NULL)
    {
      // Should not get here — means conflict was already reported.
      ok = false;
      break;
    }

    ast_t* ta = NULL;

    if(!resolved_is_owned && (rec->state == REC_BOUND) &&
      (rec->bound.arg != NULL))
      ta = widen_direct_cap(resolved, tp_node, typeparams, typeargs,
        rec->bound.arg, call->pos, call->questions, opt);

    if(ta == NULL)
      ta = ast_dup(resolved);

    if(resolved_is_owned)
      ast_free_unattached(resolved);

    if(rec->state == REC_BOUND && rec->bound.arg != NULL)
    {
      ast_setpos(ta, ast_source(rec->bound.arg),
        ast_line(rec->bound.arg), ast_pos(rec->bound.arg));
    }
    else if(rec->state == REC_PINNED && rec->pinned.arg != NULL)
    {
      ast_setpos(ta, ast_source(rec->pinned.arg),
        ast_line(rec->pinned.arg), ast_pos(rec->pinned.arg));
    }

    ast_append(typeargs, ta);
  }

  if(!ok)
  {
    ast_free_unattached(typeargs);
    return NULL;
  }

  return typeargs;
}

// Resolves the type arguments as resolve_typeargs does, without the defaults
// that turn out not to work once every type argument is known.
static ast_t* resolve_defaults(pass_opt_t* opt, infer_call_t* call,
  bool has_untyped, ast_t* error_at, const infer_names_t* names)
{
  for(size_t i = 0; i < call->count; i++)
    call->records[i].default_rejected = false;

  // Each repeat rejects one more default, so this ends.
  while(true)
  {
    ast_t* typeargs = resolve_typeargs(opt, call, has_untyped, error_at, names);

    if((typeargs == NULL) ||
      (!reject_invalid_default(call, typeargs, opt) &&
      !reject_default_for_literal(call, typeargs, opt)))
      return typeargs;

    ast_free_unattached(typeargs);
  }
}

// Whether the last resolution used the type that the arguments give for a type
// parameter with a default.
static bool drops_default(infer_call_t* call)
{
  size_t own_count = ast_childcount(call->typeparams);

  for(size_t i = 0; i < own_count; i++)
  {
    infer_record_t* rec = &call->records[i];

    if(!uses_default(rec) &&
      (ast_id(ast_childidx(rec->typeparam, 2)) != TK_NONE))
      return true;
  }

  return false;
}

// Whether the call accepts the type argument for `typeparam`, one of its own
// type parameters, in `trial`, which has a type argument, or a TK_NONE, for
// each of all_typeparams. `error_at` is as for infer_typeargs.
static fit_t typearg_fits_call(infer_call_t* call, ast_t* typeparam,
  ast_t* trial, ast_t* error_at, pass_opt_t* opt)
{
  fit_t fit = FIT_YES;
  lit_siblings_t whole = {NULL, NULL, true, false};

  // Like the call, `whole` also checks a typed element of a tuple.
  if(literal_arg_misfits(call, typeparam, trial, FITS_AS_RECOVERED, &whole,
    opt))
    return FIT_NO;

  ast_t* param = ast_child(call->params);
  ast_t* arg = ast_child(call->positional);

  for(size_t i = 0; (param != NULL) && (arg != NULL);
    i++, param = ast_sibling(param), arg = ast_sibling(arg))
  {
    ast_t* param_type = ast_childidx(param, 1);

    if((ast_id(arg) == TK_NONE) ||
      !type_mentions_one_typeparam(param_type, typeparam))
      continue;

    ast_t* arg_type = ast_type(arg);

    if(call->dep_cache[i] ||
      !trial_covers_type(param_type, call->all_typeparams, trial))
      fit = FIT_UNKNOWN;

    if((arg_type != NULL) && !is_typecheck_error(arg_type) &&
      !call->dep_cache[i] && !is_type_literal(arg_type) &&
      !typed_arg_fits_trial(call, typeparam, trial, param_type, arg,
        FITS_AS_RECOVERED, opt))
    {
      // The call can still accept `arg`: it checks a `this` again with the type
      // of a complete object, and a bare call takes any Pointer for a
      // Pointer[None].
      if(!can_assume_complete_this(opt, arg) &&
        ((ast_id(error_at) != TK_CALL) || !is_bare_call(opt, error_at)))
        return FIT_NO;

      fit = FIT_UNKNOWN;
    }
  }

  if(call->other_typeparams == NULL)
    return fit;

  for(ast_t* p = ast_child(call->other_typeparams); p != NULL;
    p = ast_sibling(p))
  {
    if(type_mentions_one_typeparam(ast_childidx(p, 1), typeparam) ||
      type_mentions_one_typeparam(ast_childidx(p, 2), typeparam))
      fit = FIT_UNKNOWN;
  }

  return fit;
}

// Whether the call accepts `typeargs` as type arguments, whatever its arguments
// are. These are the checks that the call runs later, so they give the same
// answer for code that never runs and for intersections that no type satisfies.
// check_constraints accepts a type argument outside its constraint in code that
// never runs only if it reports errors, so this throws the errors away. If a
// check has no answer, this uses the one in `call->questions`.
// This doesn't refuse a type argument with a viewpoint that the compiler can't
// decide on (viewpoint_report_undecided), because the call would then get other
// type arguments instead of the error. check_method_typeargs skips that check
// here, because `typeargs` count as written (see written_typeargs).
static bool typeargs_are_valid(infer_call_t* call, ast_t* typeargs,
  ast_t* error_at, pass_opt_t* opt)
{
  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  bool ok = (ast_id(error_at) == TK_CALL) ?
    check_method_typeargs(opt, ast_child(error_at), typeargs) :
    check_constraints(error_at, call->typeparams, typeargs, true, opt);
  errors_free(opt->check.errors);
  opt->check.errors = errors;

  if(ok ||
    (typeargs_fault(call->typeparams, typeargs, opt) != TYPEARG_UNDECIDED))
    return ok;

  bool valid = true;
  ast_t* typearg = ast_child(typeargs);

  for(ast_t* typeparam = ast_child(call->typeparams); valid &&
    (typeparam != NULL); typeparam = ast_sibling(typeparam))
  {
    typearg_fault_t fault = typearg_fault(typeparam, typearg, call->typeparams,
      typeargs, NULL, opt);

    if((fault == TYPEARG_UNDECIDED) || (fault == TYPEARG_CONCRETE_UNDECIDED))
      valid = typearg_is_valid(typeparam, typearg, call->typeparams, typeargs,
        call->pos, call->questions, opt);

    typearg = ast_sibling(typearg);
  }

  return valid;
}

// Whether the call treats two types as the same type argument, or as the same
// part of one. GUARD_REL_INDETERMINATE if ponyc can't tell. Two equivalent
// types can differ: in an `iftype Q <: U8`, a literal can be a U8, but not a
// (U8 | Q).
static guard_rel_t typeargs_agree(infer_call_t* call, ast_t* typearg,
  ast_t* other, pass_opt_t* opt)
{
  if(type_same_tree(typearg, other))
    return GUARD_REL_YES;

  if(find_question(call->undecided_pairs, QUESTION_AGREE, NULL, typearg,
    other) != NULL)
    return GUARD_REL_INDETERMINATE;

  bool stopped = false;
  bool equivalent = is_eqtype_exact_noting_guard(typearg, other, &stopped, opt);

  if(!equivalent && !stopped)
    return GUARD_REL_NO;

  // What a recursive alias names can be too much to compare. But if two uses of
  // it have the same type arguments, they are the same type.
  if(equivalent && guard_equivalent_types_merge_as_written(typearg, other, opt))
    return GUARD_REL_YES;

  // Even if ponyc can't tell whether the two are equivalent, their structure
  // can show that they differ. It can't show that they are the same type,
  // because this comparison assumes that they are equivalent.
  guard_rel_t agree = guard_equivalent_types_agree_3val(typearg, other, opt);

  if(!equivalent && (agree != GUARD_REL_NO))
    agree = GUARD_REL_INDETERMINATE;

  // Two types that agree count as the same if ponyc can't tell whether they
  // have the same viewpoint origins (ponylang/ponyc#9633).
  if((agree == GUARD_REL_YES) &&
    (viewpoint_same_declared_unsat_origins(typearg, other, opt) ==
      GUARD_REL_NO))
    return GUARD_REL_NO;

  if(agree == GUARD_REL_INDETERMINATE)
  {
    add_question(&call->undecided_pairs, QUESTION_AGREE, NULL, NULL, typearg,
      other);
  }

  return agree;
}

// The node whose children are the types that `type` consists of. It can have no
// children, as for a U8. For a viewpoint, only the first two are types. NULL
// for the other kinds of types, such as a type parameter.
static ast_t* type_parts(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL: return ast_childidx(type, 2);
    case TK_TYPEALIASREF: return ast_childidx(type, 1);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW: return type;

    default: return NULL;
  }
}

static bool is_lambda_type(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) &&
    is_lambda_type_def((ast_t*)ast_data(type));
}

static bool same_tree(ast_t* a, ast_t* b, void* env)
{
  (void)env;
  return type_same_tree(a, b);
}

// Whether two types are the same, except for the types that they consist of.
static bool same_except_parts(ast_t* a, ast_t* b)
{
  if((ast_id(a) != ast_id(b)) || (ast_data(a) != ast_data(b)))
    return false;

  ast_t* parts_a = type_parts(a);
  ast_t* parts_b = type_parts(b);

  if((parts_a == NULL) || (parts_b == NULL) ||
    (ast_childcount(parts_a) != ast_childcount(parts_b)))
    return false;

  // Two viewpoints with different origins aren't compared part by part.
  if(parts_a == a)
    return (ast_id(a) != TK_ARROW) ||
      (type_same_tree(ast_child(a), ast_child(b)) &&
      viewpoint_arrow_same_marks(a, b, same_tree, NULL));

  // As in guard.c, how a class got its capability doesn't matter. Opening an
  // alias or applying a viewpoint records that.
  if(ast_id(a) == TK_NOMINAL)
    return (type_cap(a) == type_cap(b)) && (type_eph(a) == type_eph(b));

  // The capability and the ephemeral modifier of an alias.
  ast_t* rest_a = ast_sibling(parts_a);
  ast_t* rest_b = ast_sibling(parts_b);

  return type_same_tree(rest_a, rest_b) &&
    type_same_tree(ast_sibling(rest_a), ast_sibling(rest_b));
}

// Flags that would give two spellings of one type different questions. But a
// type with AST_FLAG_NOT_CONSTRUCTABLE is also another constraint than the one
// without it. guard_same_constructable compares that.
static const uint32_t place_flags = AST_FLAG_NOT_CONSTRUCTABLE |
  AST_FLAG_WRITTEN_AS_UNION | AST_FLAG_DEFAULT_TYPEARG;

// `type`, or a copy if it has one of the `place_flags`.
static ast_t* without_place_flags(ast_t* type)
{
  if(ast_checkflag(type, place_flags) == 0)
    return type;

  type = ast_dup(type);
  ast_clearflag(type, place_flags);
  return type;
}

static bool agree_answered(infer_call_t* call, ast_t* typearg, ast_t* other,
  bool add, pass_opt_t* opt);

// Whether `type` is an alias that isn't recursive.
static bool is_plain_alias(ast_t* type)
{
  return (ast_id(type) == TK_TYPEALIASREF) &&
    !typealias_is_recursive((ast_t*)ast_data(type));
}

// The type that `type` names, if it's an alias that isn't recursive. NULL if
// that can't be written as a type. Any other type is the result itself.
static ast_t* open_plain_alias(ast_t* type)
{
  return is_plain_alias(type) ? typealias_unfold_keep_recursive(type) : type;
}

static void free_opened(ast_t* opened, ast_t* type)
{
  if(opened != type)
    ast_free_unattached(opened);
}

// Whether `a` and `b` are aliases with the same capability and the same `^` or
// `!`, and have at least one of these.
static bool same_alias_cap(ast_t* a, ast_t* b)
{
  if((ast_id(a) != TK_TYPEALIASREF) || (ast_id(b) != TK_TYPEALIASREF))
    return false;

  AST_GET_CHILDREN(a, a_id, a_typeargs, a_cap, a_eph);
  AST_GET_CHILDREN(b, b_id, b_typeargs, b_cap, b_eph);

  return type_same_tree(a_cap, b_cap) && type_same_tree(a_eph, b_eph) &&
    ((ast_id(a_cap) != TK_NONE) || (ast_id(a_eph) != TK_NONE));
}

// Whether `a` and `b`, for which same_alias_cap is true, agree because they do
// without the capability, `^` or `!`, according to `call->questions`.
static bool agree_without_cap(infer_call_t* call, ast_t* a, ast_t* b, bool add,
  pass_opt_t* opt)
{
  ast_t* plain_a = ast_dup(a);
  ast_t* plain_b = ast_dup(b);

  for(size_t i = 2; i < 4; i++)
  {
    ast_setid(ast_childidx(plain_a, i), TK_NONE);
    ast_setid(ast_childidx(plain_b, i), TK_NONE);
  }

  bool agree = agree_answered(call, plain_a, plain_b, add, opt);
  ast_free_unattached(plain_a);
  ast_free_unattached(plain_b);
  return agree;
}

// The first of `member` and the members after it that isn't a member of the
// union or intersection `other` too. NULL if there is none.
static ast_t* own_member(ast_t* member, ast_t* other)
{
  for(; member != NULL; member = ast_sibling(member))
  {
    ast_t* plain = without_place_flags(member);
    bool shared = false;

    for(ast_t* m = ast_child(other); !shared && (m != NULL);
      m = ast_sibling(m))
    {
      ast_t* plain_m = without_place_flags(m);
      shared = type_same_tree(plain, plain_m);
      ast_free_unattached(plain_m);
    }

    ast_free_unattached(plain);

    if(!shared)
      return member;
  }

  return NULL;
}

// Whether `a` and `b`, for which same_except_parts is true, agree because the
// types that they consist of do, according to `call->questions`. If this is
// false, the two can still agree, unless they are tuples or nominal types other
// than interfaces.
static bool parts_agree(infer_call_t* call, ast_t* a, ast_t* b, bool add,
  pass_opt_t* opt)
{
  // The left sides are the same. A viewpoint's other children aren't types.
  if(ast_id(a) == TK_ARROW)
    return agree_answered(call, ast_childidx(a, 1), ast_childidx(b, 1), add,
      opt);

  ast_t* part_a = ast_child(type_parts(a));
  ast_t* part_b = ast_child(type_parts(b));
  bool any_order = (ast_id(a) == TK_UNIONTYPE) || (ast_id(a) == TK_ISECTTYPE);

  // A call treats a (V | V) and a V as the same type argument. But only the V
  // makes a type parameter constructable if it's the constraint.
  if(((ast_id(a) == TK_TYPEALIASREF) || is_lambda_type(a)) &&
    !guard_same_constructable(a, b))
    return false;

  while(true)
  {
    // The members that both have don't need to be in the same place.
    if(any_order)
    {
      part_a = own_member(part_a, b);
      part_b = own_member(part_b, a);
    }

    if((part_a == NULL) || (part_b == NULL))
      return part_a == part_b;

    ast_t* plain_a = without_place_flags(part_a);
    ast_t* plain_b = without_place_flags(part_b);
    bool agree = agree_answered(call, plain_a, plain_b, add, opt);
    ast_free_unattached(plain_a);
    ast_free_unattached(plain_b);

    if(!agree)
      return false;

    part_a = ast_sibling(part_a);
    part_b = ast_sibling(part_b);
  }
}

// Whether two type arguments agree, according to `call->questions` where
// typeargs_agree has no answer. If this needs a question that isn't there, it
// takes "no" as the answer, and adds the question if `add`.
//
// The questions about the types that the two consist of come first. Otherwise,
// two questions could get answers that can't both be right: if A and B are the
// same type, (A, U8) and (B, U8) are too.
static bool agree_answered(infer_call_t* call, ast_t* typearg, ast_t* other,
  bool add, pass_opt_t* opt)
{
  if(type_same_tree(typearg, other))
    return true;

  bool same_shape = same_except_parts(typearg, other);

  // Tuples, and nominal types other than interfaces, are the same only if all
  // their parts are. An alias or an interface, such as a lambda type, doesn't
  // have to use a type argument. A union or an intersection can have the same
  // members in another order. So those can agree even if their parts don't.
  if(same_shape && ((ast_id(typearg) == TK_TUPLETYPE) ||
    ((ast_id(typearg) == TK_NOMINAL) &&
    (ast_id((ast_t*)ast_data(typearg)) != TK_INTERFACE))))
    return parts_agree(call, typearg, other, add, opt);

  guard_rel_t agree = typeargs_agree(call, typearg, other, opt);

  if(agree != GUARD_REL_INDETERMINATE)
    return agree == GUARD_REL_YES;

  if(is_plain_alias(typearg) || is_plain_alias(other))
  {
    if(find_question(call->agreed_pairs, QUESTION_AGREE, NULL, typearg,
      other) != NULL)
      return true;

    ast_t* opened_a = open_plain_alias(typearg);
    ast_t* opened_b = open_plain_alias(other);

    if((opened_a != NULL) && (opened_b != NULL))
    {
      bool same = agree_answered(call, opened_a, opened_b, add, opt);

      if(same)
      {
        add_question(&call->agreed_pairs, QUESTION_AGREE, NULL, NULL, typearg,
          other);
      }

      free_opened(opened_a, typearg);
      free_opened(opened_b, other);
      return same;
    }

    free_opened(opened_a, typearg);
    free_opened(opened_b, other);
  }

  // Without its capability, an alias has the same parts.
  if(same_alias_cap(typearg, other) ?
    agree_without_cap(call, typearg, other, add, opt) :
    (same_shape && parts_agree(call, typearg, other, add, opt)))
    return true;

  question_t* question = find_question(*call->questions, QUESTION_AGREE,
    NULL, typearg, other);

  if(question != NULL)
    return question->answer;

  if(add)
    add_question(call->questions, QUESTION_AGREE, NULL, NULL, typearg, other);

  return false;
}

// Whether two lists of type arguments for a call agree, for each of its type
// parameters. typeargs_agree can take a long time, so the result for a type
// parameter is only added when something needs it.
typedef struct typeargs_agreement_t
{
  // The results of typeargs_agree for the first `count` type parameters.
  guard_rel_t* rels;
  size_t count;

  // Whether one of them is GUARD_REL_INDETERMINATE.
  bool undecided;
} typeargs_agreement_t;

// Whether the arguments fit the type arguments `typeargs`, which the caller has
// checked with typeargs_are_valid. `agree` has the results of comparing them
// with `others`. This function adds the missing results that it needs. It only
// checks the type parameters with the result `rel`, and what depends on them:
// arguments, and a constructor's own type parameters. `fit` is the result so
// far. A FIT_UNKNOWN only changes to FIT_NO.
//
// With GUARD_REL_INDETERMINATE, a type parameter only changes `fit` if
// agree_answered gives false for it. That can add questions.
//
// Needs `call->loose`: the call accepts an argument that only fits by the loose
// rule, and a strict check would give FIT_NO for it.
static fit_t typeargs_fit_call(infer_call_t* call, ast_t* typeargs,
  ast_t* others, typeargs_agreement_t* agree, guard_rel_t rel, fit_t fit,
  ast_t* error_at, pass_opt_t* opt)
{
  pony_assert(call->loose);
  pony_assert(rel != GUARD_REL_YES);

  ast_t* trial = ast_dup(typeargs);
  append_inferred(call, trial);
  ast_t* typeparam = ast_child(call->typeparams);
  ast_t* typearg = ast_child(typeargs);
  ast_t* other = ast_child(others);

  for(size_t i = 0; (typeparam != NULL) && (fit != FIT_NO); i++)
  {
    if(i == agree->count)
    {
      agree->rels[i] = typeargs_agree(call, typearg, other, opt);
      agree->count++;

      if(agree->rels[i] == GUARD_REL_INDETERMINATE)
        agree->undecided = true;
    }

    if(agree->rels[i] == rel)
    {
      fit_t typearg_fit = typearg_fits_call(call, typeparam, trial, error_at,
        opt);

      if((typearg_fit != FIT_YES) && (typearg_fit != fit) &&
        ((rel == GUARD_REL_NO) ||
        !agree_answered(call, typearg, other, true, opt)))
        fit = typearg_fit;
    }

    typeparam = ast_sibling(typeparam);
    typearg = ast_sibling(typearg);
    other = ast_sibling(other);
  }

  ast_free_unattached(trial);
  return fit;
}

// Whether `strict`, the type arguments without the loose rule for defaults, are
// valid, and no type argument that is known to differ from the one in `loose`
// is known not to fit the call.
static bool strict_may_fit(infer_call_t* call, ast_t* strict, ast_t* loose,
  typeargs_agreement_t* agree, ast_t* error_at, pass_opt_t* opt)
{
  return typeargs_are_valid(call, strict, error_at, opt) &&
    (typeargs_fit_call(call, strict, loose, agree, GUARD_REL_NO, FIT_YES,
      error_at, opt) != FIT_NO);
}

// Whether the type arguments `loose`, which are valid, replace `strict`, the
// ones without the loose rule for defaults. `agree` has no results yet.
static bool loose_replaces_strict(infer_call_t* call, ast_t* loose,
  ast_t* strict, typeargs_agreement_t* agree, ast_t* error_at, pass_opt_t* opt)
{
  // The type arguments that are known to differ come first, in both lists. If
  // they settle the result, it doesn't matter whether the others agree. Each
  // question about that can double the combinations of answers to try.
  fit_t loose_fit = typeargs_fit_call(call, loose, strict, agree, GUARD_REL_NO,
    FIT_YES, error_at, opt);

  if((loose_fit == FIT_NO) || ((loose_fit == FIT_YES) && !agree->undecided))
    return loose_fit == FIT_YES;

  bool strict_fits = strict_may_fit(call, strict, loose, agree, error_at, opt);

  // If the call doesn't accept `strict`, only a FIT_NO rules out `loose`. From
  // FIT_UNKNOWN, typeargs_fit_call adds a question only for a FIT_NO.
  if(!strict_fits)
    loose_fit = FIT_UNKNOWN;

  loose_fit = typeargs_fit_call(call, loose, strict, agree,
    GUARD_REL_INDETERMINATE, loose_fit, error_at, opt);

  if(loose_fit != FIT_UNKNOWN)
    return loose_fit == FIT_YES;

  return !strict_fits || (typeargs_fit_call(call, strict, loose, agree,
    GUARD_REL_INDETERMINATE, FIT_UNKNOWN, error_at, opt) == FIT_NO);
}

// Whether the receiver of the call at `error_at` rules out `loose`, so that the
// call needs `strict`, which has fewer defaults. `loose` stays if the receiver
// isn't known to allow `strict`, or if `strict` isn't valid or is known not to
// fit the arguments. Then the check of the receiver reports the error.
static bool receiver_needs_strict(infer_call_t* call, ast_t* loose,
  ast_t* strict, typeargs_agreement_t* agree, ast_t* error_at, pass_opt_t* opt)
{
  if(ast_id(error_at) != TK_CALL)
    return false;

  ast_t* result;
  bool must_be_sendable;
  guard_rel_t allows_loose = receiver_allows_typeargs(opt, error_at, loose,
    &result, &must_be_sendable);
  bool needs = false;

  if(allows_loose != GUARD_REL_YES)
    needs = (receiver_allows_typeargs(opt, error_at, strict, NULL, NULL) ==
      GUARD_REL_YES) &&
      strict_may_fit(call, strict, loose, agree, error_at, opt);

  // This question comes last. It only matters if nothing else rules out
  // `strict`.
  if(needs && (allows_loose == GUARD_REL_INDETERMINATE))
    needs = !ask(call->questions, must_be_sendable ? QUESTION_SENDABLE :
      QUESTION_RESULT, NULL, result, ast_type(ast_child(ast_child(error_at))));

  ast_free_unattached(result);
  return needs;
}

static void record_used_defaults(infer_call_t* call, bool* used_defaults,
  size_t tp_count)
{
  for(size_t i = 0; i < tp_count; i++)
  {
    infer_record_t* rec = &call->records[i];
    used_defaults[i] = uses_default(rec) &&
      (ast_id(ast_childidx(rec->typeparam, 2)) != TK_NONE);
  }
}

// Resolves the type arguments again, with the loose rule for defaults (see
// infer_call_t). `typeargs` is the result without that rule. Returns `typeargs`
// if the receiver of the call needs them (see receiver_needs_strict).
// Otherwise, returns the new result if the call is known to accept it, or if
// that isn't known and the call is known not to accept `typeargs`. In all other
// cases, returns `typeargs`. Frees the one that it doesn't return.
static ast_t* resolve_loosely(pass_opt_t* opt, infer_call_t* call,
  ast_t* typeargs, bool* used_defaults, size_t tp_count, bool has_untyped,
  ast_t* error_at, const infer_names_t* names)
{
  call->loose = true;
  ast_t* loose = resolve_defaults(opt, call, has_untyped, error_at, names);

  if(loose == NULL)
    return typeargs;

  if(!typeargs_are_valid(call, loose, error_at, opt))
  {
    ast_free_unattached(loose);
    return typeargs;
  }

  guard_rel_t rels[16];
  typeargs_agreement_t agree = {rels, 0, false};

  if(tp_count > 16)
    agree.rels = (guard_rel_t*)ponyint_pool_alloc_size(
      tp_count * sizeof(guard_rel_t));

  bool use_loose = loose_replaces_strict(call, loose, typeargs, &agree,
    error_at, opt) && !receiver_needs_strict(call, loose, typeargs, &agree,
    error_at, opt);

  if(tp_count > 16)
    ponyint_pool_free_size(tp_count * sizeof(guard_rel_t), agree.rels);

  if(use_loose)
  {
    record_used_defaults(call, used_defaults, tp_count);
    ast_free_unattached(typeargs);
    return loose;
  }

  ast_free_unattached(loose);
  return typeargs;
}

// Resolves the type arguments, and again with the loose rule for defaults if
// that can keep one more.
static ast_t* resolve_call(pass_opt_t* opt, infer_call_t* call,
  bool has_untyped, ast_t* error_at, const infer_names_t* names)
{
  size_t tp_count = ast_childcount(call->typeparams);
  bool used_stack[16];
  bool* used_defaults = (tp_count <= 16) ? used_stack :
    (bool*)ponyint_pool_alloc_size(tp_count * sizeof(bool));

  call->loose = false;
  ast_t* typeargs = resolve_defaults(opt, call, has_untyped, error_at, names);

  if(typeargs != NULL)
  {
    record_used_defaults(call, used_defaults, tp_count);

    if(!names->strict && drops_default(call))
      typeargs = resolve_loosely(opt, call, typeargs, used_defaults, tp_count,
        has_untyped, error_at, names);
  }

  if(typeargs != NULL)
  {
    for(size_t i = 0; i < tp_count; i++)
    {
      if(used_defaults[i] &&
        !reify_check_default_isects(call->records[i].typeparam,
          call->typeparams, typeargs, i, error_at, opt))
      {
        ast_free_unattached(typeargs);
        typeargs = NULL;
        break;
      }
    }
  }

  if(tp_count > 16)
    ponyint_pool_free_size(tp_count * sizeof(bool), used_defaults);

  return typeargs;
}

// Collects the evidence that the arguments give for the type parameters: a
// record for each of `typeparams`, then for each of `other_typeparams`, `count`
// in total. Sets `has_untyped` if an argument that could give evidence has no
// type, because of an error or because it jumps away. Sets `undecided` if ponyc
// can't tell which tuple an argument is. That's an error, and the evidence
// isn't complete. The caller frees the result with free_records.
static infer_record_t* record_args(pass_opt_t* opt, ast_t* typeparams,
  ast_t* other_typeparams, ast_t* params, ast_t* positional, size_t count,
  bool* has_untyped, question_t** questions, bool* undecided)
{
  size_t tp_count = ast_childcount(typeparams);
  size_t alloc_size = count * sizeof(infer_record_t);
  infer_record_t* records =
    (infer_record_t*)ponyint_pool_alloc_size(alloc_size);
  memset(records, 0, alloc_size);

  ast_t* tp = ast_child(typeparams);
  for(size_t i = 0; i < tp_count; i++)
  {
    records[i].state = REC_UNBOUND;
    records[i].typeparam = tp;
    records[i].unbound.reason = REASON_NO_POSITION;
    records[i].unbound.anchor = tp;
    records[i].unbound.detail = NULL;
    tp = ast_sibling(tp);
  }

  if(other_typeparams != NULL)
  {
    tp = ast_child(other_typeparams);
    for(size_t i = tp_count; i < count; i++)
    {
      records[i].typeparam = tp;
      tp = ast_sibling(tp);
    }
  }

  ast_t* param = ast_child(params);
  ast_t* arg = ast_child(positional);

  while(param != NULL && arg != NULL)
  {
    ast_t* p_type = ast_childidx(param, 1);

    ast_t* tp_node = ast_child(typeparams);
    for(size_t i = 0; i < tp_count; i++)
    {
      if(bindable_position_one(p_type, tp_node))
      {
        if((records[i].unbound.reason == REASON_NO_POSITION) ||
          (records[i].unbound.reason == REASON_NOT_BINDABLE))
        {
          // Upgrade to at least NO_ARGUMENT.
          if(type_mentions_one_typeparam(p_type, tp_node))
            records[i].unbound.reason = REASON_NO_ARGUMENT;
        }
      }
      else if((records[i].unbound.reason == REASON_NO_POSITION) &&
        type_mentions_one_typeparam(p_type, tp_node))
      {
        records[i].unbound.reason = REASON_NOT_BINDABLE;
      }

      tp_node = ast_sibling(tp_node);
    }

    if(ast_id(arg) == TK_NONE)
    {
      param = ast_sibling(param);
      arg = ast_sibling(arg);
      continue;
    }

    if(!infer_bindable_position(p_type, typeparams))
    {
      param = ast_sibling(param);
      arg = ast_sibling(arg);
      continue;
    }

    // Classification ORDER: (1) TK_NONE (above); (2) visited, but no type;
    // (3) dependent; (4) other type error; (5) literal; (6) evidence. (2) is
    // before (3) because an argument with no type can look dependent.
    if(!visited_without_type(arg) && is_antecedent_dependent(arg))
    {
      tp_node = ast_child(typeparams);
      for(size_t i = 0; i < tp_count; i++)
      {
        if(records[i].unbound.reason != REASON_DEPENDENT)
        {
          if(type_mentions_one_typeparam(p_type, tp_node))
          {
            records[i].unbound.reason = REASON_DEPENDENT;
            records[i].unbound.anchor = arg;
          }
        }
        tp_node = ast_sibling(tp_node);
      }

      param = ast_sibling(param);
      arg = ast_sibling(arg);
      continue;
    }

    ast_t* arg_type = ast_type(arg);
    if(is_typecheck_error(arg_type))
    {
      *has_untyped = true;
      tp_node = ast_child(typeparams);
      for(size_t i = 0; i < tp_count; i++)
      {
        if(type_mentions_one_typeparam(p_type, tp_node))
        {
          records[i].unbound.reason = REASON_UNTYPED_ARG;
          records[i].unbound.anchor = arg;
        }
        tp_node = ast_sibling(tp_node);
      }

      param = ast_sibling(param);
      arg = ast_sibling(arg);
      continue;
    }

    if(is_type_literal(arg_type))
    {
      tp_node = ast_child(typeparams);
      for(size_t i = 0; i < tp_count; i++)
      {
        if(records[i].unbound.reason != REASON_LITERAL_ONLY &&
          records[i].unbound.reason != REASON_DEPENDENT)
        {
          if(type_mentions_one_typeparam(p_type, tp_node))
          {
            records[i].unbound.reason = REASON_LITERAL_ONLY;
            records[i].unbound.anchor = arg;
          }
        }
        tp_node = ast_sibling(tp_node);
      }

      param = ast_sibling(param);
      arg = ast_sibling(arg);
      continue;
    }

    collect_evidence(records, typeparams, other_typeparams, p_type, arg,
      undecided, opt);

    if(other_typeparams != NULL)
      collect_evidence(&records[tp_count], other_typeparams, typeparams, p_type,
        arg, undecided, opt);

    // If no argument gives evidence for a type parameter at a bindable position
    // of this argument's parameter type, this argument is the reason that it's
    // undetermined, not a missing one.
    tp_node = ast_child(typeparams);
    for(size_t i = 0; i < tp_count; i++)
    {
      if((records[i].unbound.reason == REASON_NO_ARGUMENT) &&
        bindable_position_one(p_type, tp_node))
      {
        records[i].unbound.reason = REASON_NO_EVIDENCE;
        records[i].unbound.anchor = arg;
      }
      tp_node = ast_sibling(tp_node);
    }

    param = ast_sibling(param);
    arg = ast_sibling(arg);
  }

  settle_records(records, count, questions, opt);
  return records;
}

// Collects the evidence and resolves the type arguments, with the current
// answers. If the result can depend on a check that has no answer and isn't in
// `call->questions`, this adds it.
static ast_t* resolve_with_answers(pass_opt_t* opt, infer_call_t* call,
  bool has_untyped, ast_t* error_at, const infer_names_t* names)
{
  free_questions_after(&call->agreed_pairs, NULL);
  free_records(call->records, call->count);
  // infer_typeargs stops before this if an argument is undecided.
  bool ignored;
  call->records = record_args(opt, call->typeparams, call->other_typeparams,
    call->params, call->positional, call->count, &has_untyped, call->questions,
    &ignored);
  return resolve_call(opt, call, has_untyped, error_at, names);
}

// The index of the first type argument that differs in two results, or the
// number of type arguments if none does. If ponyc can't tell whether two of
// them differ, the answer of agree_answered counts. This adds no question.
static size_t first_difference(infer_call_t* call, ast_t* typeargs,
  ast_t* others, pass_opt_t* opt)
{
  size_t i = 0;
  ast_t* other = ast_child(others);

  for(ast_t* typearg = ast_child(typeargs); (typearg != NULL) &&
    agree_answered(call, typearg, other, false, opt);
    typearg = ast_sibling(typearg))
  {
    other = ast_sibling(other);
    i++;
  }

  return i;
}

// Reports that ponyc can't tell what the type arguments are. `question` is the
// check whose answer changed last. `yes` and `no` are the type arguments with
// each answer, or NULL for none. Both are NULL if there are too many
// combinations of answers.
static void report_undecided(pass_opt_t* opt, infer_call_t* call,
  ast_t* error_at, const infer_names_t* names, question_t* question,
  ast_t* yes, ast_t* no)
{
  errorframe_t frame = NULL;
  ast_error_frame(&frame, error_at, NOT_INFERRED_ERROR,
    (names->package != NULL) ? names->package : "",
    (names->package != NULL) ? "." : "",
    names->owner);

  ast_t* arg = NULL;
  size_t i = ((yes != NULL) && (no != NULL)) ?
    first_difference(call, yes, no, opt) : call->count;

  if(i < ast_childcount(call->typeparams))
  {
    infer_record_t* rec = &call->records[i];

    if(rec->state == REC_BOUND)
      arg = rec->bound.arg;
    else if(rec->state == REC_PINNED)
      arg = rec->pinned.arg;

    ast_error_frame(&frame, (arg != NULL) ? arg : error_at,
      "ponyc can't tell whether to use %s or %s for '%s'",
      ast_print_type(ast_childidx(yes, i), opt->strtab),
      ast_print_type(ast_childidx(no, i), opt->strtab),
      ast_name(ast_child(rec->typeparam)));
  }

  explain_question(question, (arg != NULL) ? arg : error_at, error_at, &frame,
    opt);
  errorframe_report(&frame, opt->check.errors);
  report_typeargs_hint(opt, error_at, "write the type arguments explicitly",
    names);
}

// Whether `call->typeparams` accept `typeargs` at `error_at`. If a check has no
// answer, this is true, whatever the answer in `call->questions` is.
static bool typeparams_may_accept(infer_call_t* call, ast_t* typeargs,
  ast_t* error_at, pass_opt_t* opt)
{
  if(typeargs_fault(call->typeparams, typeargs, opt) == TYPEARG_UNDECIDED)
    return true;

  // As in typeargs_are_valid.
  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  bool ok = check_constraints(error_at, call->typeparams, typeargs, true, opt);
  errors_free(opt->check.errors);
  opt->check.errors = errors;
  return ok;
}

// Whether two results of resolve_with_answers are the same for the call (see
// first_difference). Type arguments that aren't valid whatever the missing
// answers are count as none.
static bool same_result(infer_call_t* call, ast_t* typeargs, ast_t* others,
  ast_t* error_at, pass_opt_t* opt)
{
  ast_t* lists[] = {typeargs, others};
  bool valid[2];

  for(size_t i = 0; i < 2; i++)
  {
    valid[i] = (lists[i] != NULL) &&
      typeparams_may_accept(call, lists[i], error_at, opt);
  }

  return (valid[0] == valid[1]) && (!valid[0] ||
    (first_difference(call, typeargs, others, opt) ==
    ast_childcount(typeargs)));
}

// The most combinations of answers to try for one call.
#define MAX_COMBINATIONS 64

// Resolves the type arguments with each combination of answers to the checks
// that have none. If the result is always the same, returns it. The type
// arguments can still have a fault then. If there are none, reports why and
// returns NULL. If the results differ, or there are too many combinations, sets
// `*undecided`, reports that, and returns NULL.
static ast_t* resolve_decided(pass_opt_t* opt, infer_call_t* call,
  bool has_untyped, ast_t* error_at, const infer_names_t* names,
  bool* undecided)
{
  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  ast_t* typeargs = resolve_call(opt, call, has_untyped, error_at, names);
  ast_t* others = NULL;
  question_t* question = NULL;
  *undecided = false;

  for(size_t i = 1; !*undecided && next_answers(call->questions); i++)
  {
    question = *call->questions;

    if(i == MAX_COMBINATIONS)
    {
      ast_free_unattached(typeargs);
      ast_free_unattached(others);
      typeargs = NULL;
      others = NULL;
      *undecided = true;
      break;
    }

    ast_free_unattached(others);
    others = resolve_with_answers(opt, call, has_untyped, error_at, names);
    *undecided = !same_result(call, typeargs, others, error_at, opt);
  }

  errors_free(opt->check.errors);
  opt->check.errors = errors;

  if(*undecided)
  {
    // If an argument has no type and doesn't jump away, there is an error for
    // it already.
    if(!report_jumping_arg(opt, call->positional) && !has_untyped)
      report_undecided(opt, call, error_at, names, question, others, typeargs);

    ast_free_unattached(typeargs);
    typeargs = NULL;
  } else if(typeargs == NULL) {
    // Again, for the errors.
    typeargs = resolve_with_answers(opt, call, has_untyped, error_at, names);
    pony_assert(typeargs == NULL);
  }

  ast_free_unattached(others);
  return typeargs;
}

// Whether an argument for a parameter of type `p_type` may determine a type
// parameter that has no default and is still undetermined.
static bool may_determine_unbound(infer_record_t* records, ast_t* typeparams,
  ast_t* p_type)
{
  if(!infer_bindable_position(p_type, typeparams))
    return false;

  size_t i = 0;

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp), i++)
  {
    if((records[i].state == REC_UNBOUND) &&
      (ast_id(ast_childidx(tp, 2)) == TK_NONE) &&
      type_mentions_one_typeparam(p_type, tp))
      return true;
  }

  return false;
}

// Visits the arguments that the caller skipped and that may determine a type
// parameter that has no default and is still undetermined. The call is an
// error if it stays undetermined. Sets `visited` if an argument was visited
// completely, and `has_untyped` if a visit reported an error. Returns false if
// the expr pass must stop.
static bool visit_waiting_args(pass_opt_t* opt, infer_record_t* records,
  ast_t* typeparams, ast_t* params, ast_t* positional, ast_t* namedargs,
  bool* visited, bool* has_untyped)
{
  size_t errors = errors_get_count(opt->check.errors);
  call_arg_order_t ao;
  call_arg_order_init(&ao, params, positional, namedargs);

  bool ok = true;

  for(size_t step = 0; ok && (step < ao.order_count); step++)
  {
    size_t idx = ao.order[step];

    if((ast_id(ao.arg_nodes[idx]) == TK_NONE) ||
      !may_determine_unbound(records, typeparams,
        ast_childidx(ao.param_nodes[idx], 1)) ||
      !infer_needs_antecedent_type(ao.arg_nodes[idx]) ||
      subtree_needs_antecedent(ao.arg_nodes[idx], ao.arg_nodes[idx], true))
      continue;

    if(has_this_that_may_become_complete(opt, ao.arg_nodes[idx]) &&
      !infer_visit_earlier_args_before_type(opt, &ao, step))
    {
      ok = false;
      break;
    }

    if(!infer_flush_deferred_args(opt, &ao, step, ao.arg_nodes[idx]))
    {
      ok = false;
      break;
    }

    bool stopped = false;

    if(!visit_to_needed(opt, &ao.arg_nodes[idx], ao.arg_nodes[idx], &stopped))
    {
      ok = false;
      break;
    }

    if(!stopped)
      *visited = true;
  }

  call_arg_order_free(&ao);

  if(errors_get_count(opt->check.errors) > errors)
    *has_untyped = true;

  return ok;
}

ast_t* infer_typeargs(pass_opt_t* opt, ast_t* typeparams,
  ast_t* other_typeparams, ast_t* params, ast_t* positional,
  ast_t* namedargs, ast_t* error_at, const infer_names_t* names,
  bool visit_args, bool* undecided)
{
  pony_assert(ast_id(typeparams) == TK_TYPEPARAMS);
  pony_assert(ast_child(typeparams) != NULL);

  bool ignored;

  if(undecided == NULL)
    undecided = &ignored;

  *undecided = false;

  // `typeparams`, then `other_typeparams`.
  ast_t* all_typeparams = ast_dup(typeparams);

  if(other_typeparams != NULL)
  {
    for(ast_t* other = ast_child(other_typeparams); other != NULL;
      other = ast_sibling(other))
      ast_append(all_typeparams, ast_dup(other));
  }

  size_t count = ast_childcount(all_typeparams);
  bool has_untyped = false;
  question_t* questions = NULL;
  infer_record_t* records = record_args(opt, typeparams, other_typeparams,
    params, positional, count, &has_untyped, &questions, undecided);

  if(visit_args && !*undecided)
  {
    bool visited = false;

    if(!visit_waiting_args(opt, records, typeparams, params, positional,
      namedargs, &visited, &has_untyped))
    {
      free_questions_after(&questions, NULL);
      free_records(records, count);
      ast_free_unattached(all_typeparams);
      return NULL;
    }

    if(visited)
    {
      free_questions_after(&questions, NULL);
      free_records(records, count);
      records = record_args(opt, typeparams, other_typeparams, params,
        positional, count, &has_untyped, &questions, undecided);
    }
  }

  // There is an error for the argument already.
  if(*undecided)
  {
    free_questions_after(&questions, NULL);
    free_records(records, count);
    ast_free_unattached(all_typeparams);
    return NULL;
  }

  // Cache is_antecedent_dependent per argument for the default-first loop.
  size_t arg_count = ast_childcount(positional);
  bool* dep_cache = NULL;
  if(arg_count > 0)
  {
    size_t dep_size = arg_count * sizeof(bool);
    dep_cache = (bool*)ponyint_pool_alloc_size(dep_size);
    ast_t* a = ast_child(positional);
    for(size_t k = 0; k < arg_count; k++)
    {
      dep_cache[k] = is_antecedent_dependent(a);
      a = ast_sibling(a);
    }
  }

  infer_call_t call;
  memset(&call, 0, sizeof(infer_call_t));
  call.pos = names->partial_app ? NULL : error_at;
  call.typeparams = typeparams;
  call.other_typeparams = other_typeparams;
  call.all_typeparams = all_typeparams;
  call.records = records;
  call.count = count;
  call.other_written = names->method_typeargs;
  call.params = params;
  call.positional = positional;
  call.dep_cache = dep_cache;
  call.questions = &questions;
  ast_t* typeargs = resolve_decided(opt, &call, has_untyped, error_at, names,
    undecided);
  free_questions_after(&questions, NULL);
  free_questions_after(&call.undecided_pairs, NULL);
  free_questions_after(&call.undecided_literals, NULL);
  free_questions_after(&call.agreed_pairs, NULL);
  free_newref_fits(&call);
  free_records(call.records, count);
  ast_free_unattached(all_typeparams);
  if(dep_cache != NULL)
    ponyint_pool_free_size(arg_count * sizeof(bool), dep_cache);

  return typeargs;
}

bool infer_stopped_by_other_arg(ast_t* ast)
{
  ast_t* arg = ast;

  for(ast_t* p = ast; p != NULL; p = antecedent_parent(p, true))
    arg = p;

  if(!antecedent_is_argument(ast, arg, true))
    return false;

  ast_t* args = ast_parent(arg);

  if(ast_id(args) == TK_NAMEDARG)
  {
    arg = args;
    args = ast_parent(arg);
  }

  if((ast_id(args) != TK_POSITIONALARGS) && (ast_id(args) != TK_NAMEDARGS))
    return false;

  ast_t* call = ast_parent(args);

  // A call whose arguments still have to be visited has no type yet.
  if((ast_type(call) == NULL) || (ast_id(ast_type(call)) != TK_ERRORTYPE))
    return false;

  AST_GET_CHILDREN(call, lhs, positional, namedargs);

  for(ast_t* other = ast_child(positional); other != NULL;
    other = ast_sibling(other))
  {
    if((other != arg) && visited_without_type(other))
      return true;
  }

  // Once the named arguments have a place in `positional`, a TK_ARGORDER
  // replaces the TK_NAMEDARGS.
  if(ast_id(namedargs) != TK_NAMEDARGS)
    return false;

  for(ast_t* named = ast_child(namedargs); named != NULL;
    named = ast_sibling(named))
  {
    if((named != arg) && visited_without_type(ast_childidx(named, 1)))
      return true;
  }

  return false;
}
