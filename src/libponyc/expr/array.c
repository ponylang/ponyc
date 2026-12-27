#include "array.h"
#include "infer.h"
#include "literal.h"
#include "reference.h"
#include "../ast/astbuild.h"
#include "../pkg/package.h"
#include "../pass/names.h"
#include "../pass/expr.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../type/cap.h"
#include "../type/guard.h"
#include "../type/lookup.h"
#include "../type/typealias.h"
#include "../type/viewpoint.h"
#include "../type/typeparam.h"
#include "ponyassert.h"
#include <string.h>

static char lowered_array_literal;

// The data of a TK_ARRAY without an element type in the source, once the expr
// pass has inferred one from where the literal is used. Also the data of the
// type arguments of the `Array` that expr_array builds for a literal without
// one. See written_typeargs.
static char inferred_element_type;

ast_t* array_literal_constructor(ast_t* seq)
{
  if(ast_data(seq) != &lowered_array_literal)
    return NULL;

  pony_assert(ast_id(seq) == TK_SEQ);
  ast_t* assign = ast_child(seq);
  pony_assert(ast_id(assign) == TK_ASSIGN);
  ast_t* call = ast_childidx(assign, 1);
  pony_assert(ast_id(call) == TK_CALL && ast_id(ast_child(call)) == TK_NEWREF);
  return call;
}

static ast_t* build_array_type(pass_opt_t* opt, ast_t* scope, ast_t* elem_type,
  token_id cap, token_id eph)
{
  elem_type = ast_dup(elem_type);

  BUILD(typeargs, elem_type,
    NODE(TK_TYPEARGS, TREE(elem_type)));

  ast_t* array_type = type_builtin_args(opt, scope, "Array", typeargs);
  type_set_start_cap(array_type, cap);
  type_set_eph(array_type, eph);

  return array_type;
}

static ast_t* strip_this_arrow(pass_opt_t* opt, ast_t* ast)
{
  if((ast_id(ast) == TK_ARROW) &&
    (ast_id(ast_child(ast)) == TK_THISTYPE))
    return ast_childidx(ast, 1);

  switch(ast_id(ast))
  {
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* new_ast = ast_from(ast, ast_id(ast));

      for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
        ast_append(new_ast, strip_this_arrow(opt, c));

      return new_ast;
    }

    default:
      break;
  }

  return ast;
}

static ast_t* detect_apply_element_type(pass_opt_t* opt, ast_t* ast, ast_t* def)
{
  // The interface must have an apply method for us to find it.
  ast_t* apply = ast_get(def, stringtab(opt->strtab, "apply"));

  if((apply != NULL) && (ast_id(apply) == TK_METHODGROUP))
    apply = ast_child(apply);

  if((apply == NULL) || (ast_id(apply) != TK_FUN))
    return NULL;

  // The apply method must match the signature we're expecting.
  AST_GET_CHILDREN(apply, receiver_cap, apply_name, type_params, params,
    ret_type, guard, question);
  if((ast_id(receiver_cap) != TK_BOX) ||
    (ast_id(type_params) != TK_NONE) ||
    (ast_childcount(params) != 1) ||
    (ast_id(question) != TK_QUESTION))
    return NULL;

  (void)guard;

  ast_t* param = ast_child(params);
  ast_t* param_type = ast_childidx(param, 1);
  if((ast_id(param_type) != TK_NOMINAL) ||
    (ast_name(ast_childidx(param_type, 1)) != stringtab(opt->strtab, "USize")))
    return NULL;

  // Based on the return type we try to figure out the element type.
  ast_t* elem_type = ret_type;

  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(ast, 2);
  if(ast_id(typeparams) == TK_TYPEPARAMS)
    elem_type = reify(elem_type, typeparams, typeargs, opt, true);

  return strip_this_arrow(opt, elem_type);
}

static ast_t* detect_values_element_type(pass_opt_t* opt, ast_t* ast,
  ast_t* def)
{
  // The interface must have an apply method for us to find it.
  ast_t* values = ast_get(def, stringtab(opt->strtab, "values"));

  if((values != NULL) && (ast_id(values) == TK_METHODGROUP))
    values = ast_child(values);

  if((values == NULL) || (ast_id(values) != TK_FUN))
    return NULL;

  // The values method must match the signature we're expecting.
  AST_GET_CHILDREN(values, receiver_cap, apply_name, type_params, params,
    ret_type, guard_v, question);
  if((ast_id(receiver_cap) != TK_BOX) ||
    (ast_id(type_params) != TK_NONE) ||
    (ast_childcount(params) != 0) ||
    (ast_id(question) != TK_NONE))
    return NULL;

  (void)guard_v;

  if((ast_id(ret_type) != TK_NOMINAL) ||
    (ast_name(ast_childidx(ret_type, 1)) != stringtab(opt->strtab, "Iterator")) ||
    (ast_childcount(ast_childidx(ret_type, 2)) != 1))
    return NULL;

  // Based on the return type we try to figure out the element type.
  ast_t* elem_type = ast_child(ast_childidx(ret_type, 2));

  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(ast, 2);
  if(ast_id(typeparams) == TK_TYPEPARAMS)
    elem_type = reify(elem_type, typeparams, typeargs, opt, true);

  // Strip `this->` viewpoint arrows, including any that were distributed
  // into a union/intersection/tuple when a type alias was expanded.
  elem_type = strip_this_arrow(opt, elem_type);
  ast_t* opened = viewpoint_open_members(elem_type, opt);
  return (opened != NULL) ? opened : elem_type;
}

static void find_possible_element_types(pass_opt_t* opt, ast_t* ast,
  astlist_t** list)
{
  switch(ast_id(ast))
  {
    case TK_NOMINAL:
    {
      AST_GET_CHILDREN(ast, module, name, typeargs, cap, eph);

      // If it's an actual Array type, note it as a possibility and move on.
      if(stringtab(opt->strtab, "Array") == ast_name(name))
      {
        ast_t* arg = ast_child(typeargs);
        ast_t* opened = viewpoint_open_members(arg, opt);
        *list = astlist_push(*list, (opened != NULL) ? opened : arg);
        return;
      }

      // Otherwise, an Array-matching type must be an interface.
      ast_t* def = (ast_t*)ast_data(ast);
      if((def == NULL) || (ast_id(def) != TK_INTERFACE))
        return;

      // Try to find an element type by looking for an apply method.
      ast_t* elem_type = detect_apply_element_type(opt, ast, def);

      // Otherwise, try to find an element type by looking for a values method.
      if(elem_type == NULL)
        elem_type = detect_values_element_type(opt, ast, def);

      // If we haven't found an element type by now, give up.
      if(elem_type == NULL)
        return;

      // Construct a guess of the corresponding Array type.
      // Use iso^ so that the object cap isn't a concern for subtype checking.
      ast_t* array_type = build_array_type(opt, ast, elem_type, TK_ISO, TK_EPHEMERAL);

      // The guess type must be a subtype of the interface type.
      if(!is_subtype(array_type, ast, NULL, opt))
      {
        ast_free_unattached(array_type);
        return;
      }

      ast_free_unattached(array_type);

      // Note this as a possible element type and move on.
      *list = astlist_push(*list, elem_type);
      return;
    }

    case TK_ARROW:
      find_possible_element_types(opt, ast_childidx(ast, 1), list);
      return;

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(ast);

      if(constraint != NULL)
        find_possible_element_types(opt, constraint, list);

      return;
    }

    case TK_TYPEALIASREF:
    {
      // Don't free the unfolded AST: the TK_NOMINAL case stores pointers
      // into it (ast_child(typeargs) for Array element types) that the
      // caller uses.
      ast_t* unfolded = typealias_unfold(ast);

      if(unfolded != NULL)
        find_possible_element_types(opt, unfolded, list);

      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
        find_possible_element_types(opt, c, list);
      return;
    }

    default:
      break;
  }
}

static void find_possible_iterator_element_types(pass_opt_t* opt, ast_t* ast,
  astlist_t** list)
{
  switch(ast_id(ast))
  {
    case TK_NOMINAL:
    {
      AST_GET_CHILDREN(ast, module, name, typeargs, cap, eph);

      if(stringtab(opt->strtab, "Iterator") == ast_name(name))
      {
        ast_t* arg = ast_child(typeargs);
        ast_t* opened = viewpoint_open_members(arg, opt);
        *list = astlist_push(*list, (opened != NULL) ? opened : arg);
      }
      return;
    }

    case TK_ARROW:
      find_possible_iterator_element_types(opt, ast_childidx(ast, 1), list);
      return;

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(ast);

      if(constraint != NULL)
        find_possible_iterator_element_types(opt, constraint, list);

      return;
    }

    case TK_TYPEALIASREF:
    {
      // Don't free: same reason as find_possible_element_types above.
      ast_t* unfolded = typealias_unfold(ast);

      if(unfolded != NULL)
        find_possible_iterator_element_types(opt, unfolded, list);

      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
        find_possible_iterator_element_types(opt, c, list);
    }

    default:
      break;
  }
}

// Combines the candidates that are equivalent, so that their order doesn't
// matter. Those that are one type are replaced by one of them. Others, such as
// two interfaces that name a parameter differently, are replaced by their
// union, which is a subtype of each. Equivalent structs or bare types, or
// tuples with those, can't be combined, so they stay as they are. Frees
// `candidates`, and adds each union to `unions`, which the caller frees.
static astlist_t* combine_equivalent_types(pass_opt_t* opt,
  astlist_t* candidates, astlist_t** unions)
{
  astlist_t* combined = NULL;

  for(astlist_t* cursor = candidates; cursor != NULL;
    cursor = astlist_next(cursor))
  {
    ast_t* candidate = astlist_data(cursor);
    astlist_t* rest = NULL;
    bool same = false;

    for(astlist_t* c = combined; c != NULL; c = astlist_next(c))
    {
      ast_t* other = astlist_data(c);

      if(guard_types_merge(candidate, other, opt))
      {
        same = true;
      } else if(is_eqtype_exact(candidate, other, NULL, opt) &&
        types_can_combine(candidate, other, opt)) {
        ast_t* joined = type_join(opt, TK_UNIONTYPE, false, other,
          candidate);

        if(joined != NULL)
        {
          *unions = astlist_push(*unions, joined);
          candidate = joined;
          continue;
        }
      }

      rest = astlist_push(rest, other);
    }

    if(!same)
      rest = astlist_push(rest, candidate);

    astlist_free(combined);
    combined = rest;
  }

  astlist_free(candidates);
  return combined;
}

static void free_unions(astlist_t* unions)
{
  // ast_free_unattached leaves the one that became the element type alone.
  for(astlist_t* c = unions; c != NULL; c = astlist_next(c))
    ast_free_unattached(astlist_data(c));

  astlist_free(unions);
}

bool is_receiver_of_values(ast_t* array)
{
  ast_t* parent = ast_parent(array);
  ast_t* rhs = ast_sibling(array);

  return (ast_id(parent) == TK_DOT) && (ast_child(parent) == array) &&
    (rhs != NULL) && (ast_id(rhs) == TK_ID) &&
    (strcmp(ast_name(rhs), "values") == 0);
}

typedef enum
{
  ARRAY_RECOVER_NO,
  ARRAY_RECOVER_YES,
  ARRAY_RECOVER_INDETERMINATE
} array_recover_t;

typedef enum
{
  ARRAY_INFER_RECOVER_NONE,
  ARRAY_INFER_RECOVER_WRAP,
  ARRAY_INFER_RECOVER_VISITED_OUTSIDE
} array_infer_recover_t;

static array_recover_t array_needs_recover(pass_opt_t* opt, ast_t* ast,
  ast_t* elem_type, ast_t* antecedent_type)
{
  ast_t* array_type = build_array_type(opt, ast, elem_type, TK_REF, TK_NONE);
  bool sub_stopped = false;
  bool is_sub = is_subtype_noting_guard(array_type, antecedent_type,
    &sub_stopped, opt);

  if(is_sub)
  {
    ast_free_unattached(array_type);
    return ARRAY_RECOVER_NO;
  }

  bool ignore_stopped = false;
  bool is_sub_ignore = is_subtype_ignore_cap_noting_guard(array_type,
    antecedent_type, &ignore_stopped, opt);
  ast_free_unattached(array_type);

  // If the capability-ignored check fails without stopping, recovery cannot
  // satisfy the antecedent even when is_sub stopped.
  if(!is_sub_ignore && !ignore_stopped)
    return ARRAY_RECOVER_NO;

  if(sub_stopped || ignore_stopped)
    return ARRAY_RECOVER_INDETERMINATE;

  return ARRAY_RECOVER_YES;
}

static ast_result_t wrap_array_in_recover(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;

  // An array literal whose elements were visited early contains a direct
  // assignment to a field of `this` in a constructor, where `this` is `ref`
  // and cannot be mutated inside `recover iso`.
  if(ast_has_annotation(ast, EARLY_VISITED_ARRAY_ANNOTATION, opt->strtab))
  {
    pony_assert((opt->check.frame->method != NULL) &&
      (ast_id(opt->check.frame->method) == TK_NEW));

    ast_t* target = find_this_field_assignment(ast);

    if(target == NULL)
      target = ast;

    bool already_errored =
      ((pass_id)ast_checkflag(target, AST_FLAG_PASS_MASK) >= PASS_EXPR) &&
      is_typecheck_error(ast_type(target));

    if(!already_errored)
    {
      ast_error(opt->check.errors, target,
        "can't assign to field of non-sendable object inside of a recover "
        "expression");
    }

    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return AST_IGNORE;
  }

  BUILD(recover, ast,
    NODE(TK_RECOVER,
      NODE(TK_ISO)
      NODE(TK_SEQ, AST_SCOPE)));

  // Move, not copy: see ast_take.
  ast_swap(ast, recover);
  ast_add(ast_childidx(recover, 1), ast);
  *astp = recover;

  // Run the expr pass on this recover block.
  ast_result_t res = ast_visit(astp, pass_pre_expr, pass_expr, opt, PASS_EXPR);
  if(res != AST_OK)
    return res;

  // We've already processed the expr pass for the array, so ignore it now.
  return AST_IGNORE;
}

static ast_result_t infer_element_type(pass_opt_t* opt, ast_t* ast,
  ast_t** type_spec_p, ast_t* antecedent_type, bool is_recovered,
  array_infer_recover_t* out_recover)
{
  *out_recover = ARRAY_INFER_RECOVER_NONE;
  astlist_t* possible_element_types = NULL;
  ast_t* dot_owner = NULL;

  if(antecedent_type != NULL)
  {
    // List the element types of all array-matching types in the antecedent.
    find_possible_element_types(opt, antecedent_type, &possible_element_types);
  } else {
    // If the ast parent is a call to values() and the antecedent of that call
    // is an Iterator, then we can get possible element types that way.
    if(is_receiver_of_values(ast))
    {
      ast_t* dot = ast_parent(ast);
      ast_t* dot_antecedent = find_antecedent_type(opt, dot, NULL, &dot_owner);
      if(dot_antecedent != NULL)
        find_possible_iterator_element_types(opt, dot_antecedent,
          &possible_element_types);
    }
  }

  bool has_elements = (ast_child(ast_childidx(ast, 1)) != NULL);

  astlist_t* unions = NULL;

  if(astlist_length(possible_element_types) > 1)
  {
    possible_element_types = combine_equivalent_types(opt,
      possible_element_types, &unions);
  }

  // Drop candidates that violate Array[A]'s non-ephemeral #any constraint.
  if(possible_element_types != NULL)
  {
    astlist_t* new_list = NULL;

    for(astlist_t* cursor = possible_element_types; cursor != NULL;
      cursor = astlist_next(cursor))
    {
      ast_t* candidate = astlist_data(cursor);
      ast_t* cursor_type = consume_binding_type(candidate, opt);

      if(cursor_type != NULL)
      {
        if(cursor_type != candidate)
          ast_free_unattached(cursor_type);

        new_list = astlist_push(new_list, candidate);
      }
    }

    astlist_free(possible_element_types);
    possible_element_types = new_list;
  }

  // Test against typed elements before strict-supertype elimination so a
  // supertype candidate required by the elements is kept.
  if((astlist_length(possible_element_types) > 1) && has_elements)
  {
    // If the antecedent requires recovery, wrap before visiting elements so
    // recover-block capability rules apply when PASS_EXPR checks them.
    if((antecedent_type != NULL) && !is_recovered)
    {
      ast_t* array_def = ast_get(ast, stringtab(opt->strtab, "Array"));

      if((array_def != NULL) && (ast_id(array_def) == TK_CLASS))
      {
        class_antecedent_caps_t caps = classify_class_antecedent_caps(opt,
          array_def, antecedent_type);

        if(!caps.can_accept_ref && caps.can_accept_iso_eph)
        {
          *out_recover = ARRAY_INFER_RECOVER_WRAP;
          pony_assert(dot_owner == NULL);
          astlist_free(possible_element_types);
          free_unions(unions);
          return AST_OK;
        }
      }
    }

    bool visited_any = false;
    bool skipped_skippable = false;
    ast_t* elements = ast_childidx(ast, 1);

    for(ast_t* elem = ast_child(elements); elem != NULL;
      elem = ast_sibling(elem))
    {
      if(expr_visit_done(elem))
        continue;

      if(is_pure_numeric_literal_expr(elem))
        continue;

      if(infer_needs_antecedent_type(elem) ||
        (skipped_skippable &&
          (has_this_completeness_may_change(opt, elem) ||
            has_assign_previous_value_may_change(opt, elem))))
      {
        if(infer_has_scope_decl(elem))
          break;

        if(has_untyped_skippable(opt, elem))
          skipped_skippable = true;

        continue;
      }

      visited_any = true;
      ast_result_t elem_res = ast_visit(&elem, pass_pre_expr, pass_expr, opt,
        PASS_EXPR);

      if(elem_res != AST_OK)
      {
        astlist_free(possible_element_types);
        free_unions(unions);
        if(dot_owner != NULL)
          ast_free_unattached(dot_owner);
        return elem_res;
      }
    }

    if(!is_recovered && visited_any)
      *out_recover = ARRAY_INFER_RECOVER_VISITED_OUTSIDE;

    astlist_t* new_list = NULL;

    for(astlist_t* cursor = possible_element_types; cursor != NULL;
      cursor = astlist_next(cursor))
    {
      ast_t* candidate = astlist_data(cursor);
      ast_t* cursor_type = consume_binding_type(candidate, opt);
      pony_assert(cursor_type != NULL);

      bool supertype_of_all = true;

      for(ast_t* elem = ast_child(elements); elem != NULL;
        elem = ast_sibling(elem))
      {
        if(!expr_visit_done(elem) || ast_checkflag(elem, AST_FLAG_JUMPS_AWAY))
          continue;

        ast_t* elem_type = ast_type(elem);

        if(is_typecheck_error(elem_type) || is_type_literal(elem_type))
          continue;

        if(!is_subtype(elem_type, cursor_type, NULL, opt))
        {
          supertype_of_all = false;
          break;
        }
      }

      if(supertype_of_all)
        new_list = astlist_push(new_list, candidate);

      if(cursor_type != candidate)
        ast_free_unattached(cursor_type);
    }

    astlist_free(possible_element_types);
    possible_element_types = new_list;
  }

  if(astlist_length(possible_element_types) > 1)
  {
    astlist_t* new_list = NULL;

    for(astlist_t* super_cursor = possible_element_types; super_cursor != NULL;
      super_cursor = astlist_next(super_cursor))
    {
      bool supertype_of_any = false;
      ast_t* super = astlist_data(super_cursor);

      for(astlist_t* sub_cursor = possible_element_types; sub_cursor != NULL;
        sub_cursor = astlist_next(sub_cursor))
      {
        ast_t* sub = astlist_data(sub_cursor);

        if((sub_cursor != super_cursor) && is_subtype(sub, super, NULL, opt) &&
          !is_subtype(super, sub, NULL, opt))
        {
          supertype_of_any = true;
          break;
        }
      }

      if(!supertype_of_any)
        new_list = astlist_push(new_list, super);
    }

    astlist_free(possible_element_types);
    possible_element_types = new_list;
  }

  if(astlist_length(possible_element_types) == 1)
    ast_replace(type_spec_p, astlist_data(possible_element_types));

  astlist_free(possible_element_types);
  free_unions(unions);

  if(dot_owner != NULL)
    ast_free_unattached(dot_owner);

  return AST_OK;
}

static ast_result_t report_indeterminate_recover(pass_opt_t* opt, ast_t* ast)
{
  ast_error(opt->check.errors, ast,
    "can't determine whether this array literal requires recovery: "
    "a check of its types stopped before it decided");
  ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
  return AST_IGNORE;
}

ast_result_t expr_pre_array(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;

  pony_assert(ast_id(ast) == TK_ARRAY);
  AST_GET_CHILDREN(ast, type_spec, elements);

  // Try to find an antecedent type, or bail out if none was found.
  bool is_recovered = false;
  ast_t* antecedent_owner = NULL;
  size_t error_count = errors_get_count(opt->check.errors);
  ast_t* antecedent_type =
    find_antecedent_type(opt, ast, &is_recovered, &antecedent_owner);

  if(antecedent_type != NULL)
  {
    ast_t* narrowed = typeparam_current(opt, antecedent_type, ast);

    if(narrowed != antecedent_type)
    {
      ast_free_unattached(antecedent_owner);
      antecedent_owner = narrowed;
      antecedent_type = narrowed;
    }
  }

  // If we don't have an explicit element type, try to infer it.
  array_infer_recover_t infer_recover = ARRAY_INFER_RECOVER_NONE;
  if(ast_id(type_spec) == TK_NONE)
  {
    ast_result_t infer_res = infer_element_type(opt, ast, &type_spec,
      antecedent_type, is_recovered, &infer_recover);
    if(infer_res != AST_OK)
    {
      ast_free_unattached(antecedent_owner);
      return infer_res;
    }

    if(infer_recover == ARRAY_INFER_RECOVER_WRAP)
    {
      ast_free_unattached(antecedent_owner);
      return wrap_array_in_recover(opt, astp);
    }

    if(ast_id(type_spec) != TK_NONE)
      ast_setdata(ast, &inferred_element_type);
  }

  // If we still don't have an element type, bail out.
  if(ast_id(type_spec) == TK_NONE)
  {
    ast_free_unattached(antecedent_owner);

    // Searching for the antecedent reported an error, such as a default
    // argument that doesn't type-check on the method this is passed to. An
    // empty literal can't get its element type, so stop without a second
    // error.
    if((ast_childcount(elements) == 0) &&
      (errors_get_count(opt->check.errors) != error_count))
    {
      ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
      return AST_IGNORE;
    }

    return AST_OK;
  }

  // Do not wrap the array after visiting its elements outside `recover`:
  // `PASS_EXPR` does not revisit those elements to enforce recover-block rules.
  array_recover_t rec =
    ((antecedent_type != NULL) && !is_recovered &&
      (infer_recover != ARRAY_INFER_RECOVER_VISITED_OUTSIDE)) ?
    array_needs_recover(opt, ast, type_spec, antecedent_type) :
    ARRAY_RECOVER_NO;

  ast_free_unattached(antecedent_owner);

  switch(rec)
  {
    case ARRAY_RECOVER_INDETERMINATE:
      return report_indeterminate_recover(opt, ast);

    case ARRAY_RECOVER_YES:
      return wrap_array_in_recover(opt, astp);

    case ARRAY_RECOVER_NO:
      return AST_OK;
  }

  pony_assert(0);
  return AST_OK;
}

bool expr_array(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;
  ast_t* type = NULL;
  bool told_type = false;

  pony_assert(ast_id(ast) == TK_ARRAY);
  AST_GET_CHILDREN(ast, type_spec, elements);
  size_t size = ast_childcount(elements);

  if(ast_id(type_spec) != TK_NONE)
  {
    type = type_spec;
    told_type = true;
  }

  bool is_written = told_type && (ast_data(ast) != &inferred_element_type);

  if(!told_type && (size == 0))
  {
    ast_error(opt->check.errors, ast, "an empty array literal must specify "
      "the element type or it must be inferable from context");
    return false;
  }

  for(ast_t* ele = ast_child(elements); ele != NULL; ele = ast_sibling(ele))
  {
    if(ast_checkflag(ele, AST_FLAG_JUMPS_AWAY))
    {
      ast_error(opt->check.errors, ele,
          "an array can't contain an expression that jumps away with no value");
      ast_free_unattached(type);
      return false;
    }

    ast_t* c_type = ast_type(ele);
    if(is_typecheck_error(c_type))
    {
      ast_free_unattached(type);
      return false;
    }

    if(told_type)
    {
      // Don't need to free type here on exit
      if(!coerce_literals(&ele, type, opt))
        return false;

      c_type = ast_type(ele); // May have changed due to literals
      ast_t* w_type = consume_type(type, TK_NONE, false, NULL, opt);

      errorframe_t info = NULL;
      errorframe_t frame = NULL;
      if(w_type == NULL)
      {
        ast_error_frame(&frame, ele,
          "invalid specified array element type: %s",
          ast_print_type(type, opt->strtab));
        errorframe_append(&frame, &info);
        errorframe_report(&frame, opt->check.errors);
        return false;
      }

      bool fits = is_subtype(c_type, w_type, &info, opt);

      if(!fits && assume_complete_this(opt, ele))
      {
        errorframe_discard(&info);
        c_type = ast_type(ele);
        fits = is_subtype(c_type, w_type, &info, opt);
      }

      if(!fits)
      {
        ast_error_frame(&frame, ele,
          "array element not a subtype of specified array type");
        ast_error_frame(&frame, type_spec, "array type: %s",
          ast_print_type(type, opt->strtab));
        ast_error_frame(&frame, c_type, "element type: %s",
          ast_print_type(c_type, opt->strtab));
        add_maybe_consumed_notes(opt, &frame, &info, ele);
        errorframe_append(&frame, &info);

        if(((ast_id(ele) == TK_VARREF) || (ast_id(ele) == TK_LETREF) ||
          (ast_id(ele) == TK_PARAMREF)) &&
          (opt->check.frame->recover != NULL))
        {
          ast_t* def = (ast_t*)ast_data(ele);
          ast_t* def_type = ast_type(def);

          if((def_type != NULL) && !is_typecheck_error(def_type) &&
            (ast_id(def_type) == TK_NOMINAL) &&
            (ast_id(c_type) == TK_NOMINAL) &&
            (cap_single(def_type) != cap_single(c_type)))
          {
            ast_error_frame(&frame, ele,
              "%s is %s but is treated as %s because it is used inside a "
              "recover block",
              ast_nice_name(ast_child(def)),
              ast_print_type(def_type, opt->strtab),
              ast_print_type(c_type, opt->strtab));
          }
        }

        errorframe_report(&frame, opt->check.errors);
        ast_free_unattached(w_type);
        return false;
      }

      ast_free_unattached(w_type);
    }
    else
    {
      if(is_type_literal(c_type))
      {
        // At least one array element is literal, so whole array is
        ast_free_unattached(type);
        make_literal_type(ast);
        return true;
      }

      ast_t* prev_type = type;
      type = type_union(opt, prev_type, c_type);

      // type_union may return prev_type, c_type, or a freshly-built tree.
      // Free any input it did not return as-is: ast_free_unattached is a
      // no-op on aliases (still parented) and on NULL, so no ownership
      // tracking is needed.
      if(type != prev_type)
        ast_free_unattached(prev_type);
      if(type != c_type)
        ast_free_unattached(c_type);
    }
  }

  if(!told_type && (ast_id(type) == TK_UNIONTYPE))
  {
    union_member_t kind;

    if(typeexpr_forbidden_member(type, opt, &kind, NULL) != NULL)
    {
      ast_error(opt->check.errors, ast,
        "the elements of this array literal would have the type %s, and %s "
        "can't be a member of a union type", ast_print_type(type, opt->strtab),
        union_member_desc(kind));
      ast_free_unattached(type);
      return false;
    }
  }

  if(!told_type)
  {
    ast_t* aliasable_type = type;
    type = alias(aliasable_type, opt);

    if(type == NULL)
    {
      ast_free_unattached(aliasable_type);
      return false;
    }

    if(type != aliasable_type)
      ast_free_unattached(aliasable_type);
  }

  // When every element is a constant literal of a machine-word type, codegen
  // can emit the array as a single global constant instead of N push() calls.
  bool const_array = (size > 0) && is_machine_word(type);
  if(const_array)
  {
    for(ast_t* ele = ast_child(elements); ele != NULL; ele = ast_sibling(ele))
    {
      token_id id = ast_id(ele);
      if((id != TK_INT) && (id != TK_FLOAT) &&
         (id != TK_TRUE) && (id != TK_FALSE))
      {
        const_array = false;
        break;
      }
    }
  }

  // Desugar the literal to a flat sequence that fills the array through a temp
  // local:
  //   (let $array = Array[T].create(N); $array.push(e1); ...; $array)
  // rather than the left-nested `Array[T].create(N).>push(e1).>push(e2)...`
  // chain this used to build. The chain deepened by one level per element, and
  // re-attaching the growing expression each iteration made building it O(N^2):
  // TREE() duplicates an already-parented node and ast_replace() frees one, so
  // both touched the whole accumulated tree every time. The flat form touches
  // only fixed-size nodes per element, so the build is O(N). The sequence is
  // left unprocessed and run through ast_passes_subtree, which sets up the temp
  // local and resolves its references through the normal front-end passes
  // (sugar through expr).
  BUILD(array_create, ast,
    NODE(TK_CALL,
      NODE(TK_DOT,
        NODE(TK_QUALIFY,
          NODE(TK_REFERENCE, ID("Array"))
          NODE(TK_TYPEARGS,
            DATA(is_written ? NULL : &inferred_element_type) TREE(type)))
        ID("create"))
      NODE(TK_POSITIONALARGS, NODE(TK_SEQ, INT(size)))
      NONE
      NONE));

  if(size == 0)
  {
    ast_replace(astp, array_create);
  }
  else
  {
    const char* tmp_name = module_hygienic_id(&opt->check, opt);

    // No AST_SCOPE on the sequence: an expression-position sequence is a
    // rawseq, exactly as Pony represents a parenthesised `(let x = ...; x)`.
    // The temp local is defined in the enclosing scope; its hygienic name
    // rules out any collision. A scope here would make the node a scoped seq,
    // which the tree-check `expr` group rejects in expression position.
    BUILD(seq, ast,
      NODE(TK_SEQ,
        DATA(&lowered_array_literal)
        NODE(TK_ASSIGN,
          NODE(TK_LET, NICE_ID(tmp_name, "array literal") NONE)
          TREE(array_create))));

    // Track the last sibling so each push is appended in O(1) instead of
    // walking to the end of the sequence's child list.
    ast_t* last = ast_child(seq); // the TK_ASSIGN
    for(ast_t* ele = ast_pop(elements); ele != NULL; ele = ast_pop(elements))
    {
      BUILD(push, ast,
        NODE(TK_CALL,
          NODE(TK_DOT, NODE(TK_REFERENCE, ID(tmp_name)) ID("push"))
          NODE(TK_POSITIONALARGS, NODE(TK_SEQ, TREE(ele)))
          NONE
          NONE));
      last = ast_add_sibling(last, push);
    }

    BUILD(array_ref, ast, NODE(TK_REFERENCE, ID(tmp_name)));
    ast_add_sibling(last, array_ref);

    ast_replace(astp, seq);

    if(const_array)
      ast_setflag(*astp, AST_FLAG_CONST_ARRAY);
  }

  // Run the front-end passes over the spliced-in nodes. The already-processed
  // elements carry the expr pass flag, so each pass skips them; only the new
  // structural nodes (the let, references, push calls and sequence) are
  // processed.
  return ast_passes_subtree(astp, opt, PASS_EXPR);
}
