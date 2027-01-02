#include "array.h"
#include "call.h"
#include "control.h"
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
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

static char lowered_array_literal;

// The data of a TK_ARRAY without an element type in the source, once the expr
// pass has inferred one from where the literal is used. Also the data of the
// type arguments of the `Array` that expr_array builds for a literal without
// one. See written_typeargs.
static char inferred_element_type;

// The data of a TK_ARRAY without an element type that the compiler put in a
// `recover` before it typed the elements. That's allowed only if one element
// type is inferred from where the literal is used. See expr_array.
static char recover_needs_inferred_type;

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

// Whether `type`, from the signature of a method of an interface, names the
// `this` of that method. The `this` of the method around the literal has
// AST_FLAG_ENCLOSING_THIS here.
static bool names_own_this(ast_t* type)
{
  if(ast_id(type) == TK_THISTYPE)
    return !ast_checkflag(type, AST_FLAG_ENCLOSING_THIS);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(names_own_this(child))
      return true;
  }

  return false;
}

// A copy of `type` without the viewpoints through the `this` of the interface's
// own method, in `type` itself and in the members and the elements of it. The
// result can still name that `this`, for example in a type argument.
static ast_t* strip_own_this(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if((ast_id(left) == TK_THISTYPE) && names_own_this(left) &&
        arrow_mods_empty(type))
        return strip_own_this(right);

      return ast_dup(type);
    }

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* result = ast_from(type, ast_id(type));

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        typeexpr_hoist_same_kind_child(ast_append(result, strip_own_this(c)));

      return result;
    }

    case TK_TYPEALIASREF:
    {
      // A type argument of the alias can have the viewpoint.
      ast_t* unfolded = names_own_this(type) ? typealias_unfold(type) : NULL;

      if(unfolded == NULL)
        return ast_dup(type);

      ast_t* result = strip_own_this(unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return ast_dup(type);
  }
}

// Whether `*astp` is the same type for each capability that the `this` of the
// interface's own method can have: an alias can have that `this` in a type
// argument that it doesn't use. Unless the answer is no, replaces a `*astp`
// that names that `this` with the type for a ref `this`, which doesn't name it.
// `*astp` has to be unattached.
static guard_rel_t remove_own_this(pass_opt_t* opt, ast_t** astp)
{
  if(!names_own_this(*astp))
    return GUARD_REL_YES;

  static const token_id caps[] = {TK_REF, TK_VAL, TK_BOX};
  const size_t count = sizeof(caps) / sizeof(caps[0]);
  ast_t* types[sizeof(caps) / sizeof(caps[0])];
  guard_rel_t same = GUARD_REL_YES;

  for(size_t i = 0; i < count; i++)
  {
    ast_t* cap = ast_from(*astp, caps[i]);
    types[i] = viewpoint_replacethis_binding(*astp, cap, false, true, opt);
    ast_free_unattached(cap);

    if(types[i] == NULL)
      same = GUARD_REL_NO;
  }

  for(size_t i = 1; (i < count) && (same != GUARD_REL_NO); i++)
  {
    same = guard_rel_and(same,
      guard_equivalent_types_agree_3val(types[0], types[i], opt));
    same = guard_rel_and(same, guard_is_subtype_3val(types[0], types[i], opt));
    same = guard_rel_and(same, guard_is_subtype_3val(types[i], types[0], opt));
  }

  if(same != GUARD_REL_NO)
  {
    ast_set_scope(types[0], ast_scope_parent(*astp));
    ast_free_unattached(*astp);
    *astp = types[0];
    types[0] = NULL;
  }

  for(size_t i = 0; i < count; i++)
    ast_free_unattached(types[i]);

  return same;
}

// `type` if it isn't an alias, and otherwise what it stands for. `type` has to
// be unattached. Frees it if it isn't the result.
static ast_t* unfold_owned(ast_t* type)
{
  if(ast_id(type) != TK_TYPEALIASREF)
    return type;

  ast_t* unfolded = typealias_unfold(type);

  if(unfolded == NULL)
    return type;

  ast_free_unattached(type);
  return unfolded;
}

static bool is_nominal_named(pass_opt_t* opt, ast_t* type, const char* name)
{
  return (ast_id(type) == TK_NOMINAL) &&
    (ast_name(ast_childidx(type, 1)) == stringtab(opt->strtab, name));
}

// The element types that an array literal can have.
typedef struct elem_types_t
{
  ast_t* literal;
  astlist_t* list;

  // The types for which a check whether they can be the element type stopped
  // before it decided, also if they aren't in `list` any more.
  astlist_t* uncertain;

  // Each type that was made for `list`, also if it isn't there any more.
  astlist_t* owned;

  // Whether ponyc can't tell if there is another type.
  bool unknown;
} elem_types_t;

static void free_elem_types(elem_types_t* types)
{
  // ast_free_unattached leaves the one that became the element type alone.
  for(astlist_t* c = types->owned; c != NULL; c = astlist_next(c))
    ast_free_unattached(astlist_data(c));

  astlist_free(types->owned);
  astlist_free(types->uncertain);
  astlist_free(types->list);
  types->owned = NULL;
  types->uncertain = NULL;
  types->list = NULL;
}

// Adds `type`, the type argument of an `Array` or an `Iterator`, with its
// viewpoints opened.
static void add_elem_type(pass_opt_t* opt, ast_t* type, elem_types_t* types)
{
  ast_t* elem_type = viewpoint_open_members(type, opt);

  if(elem_type == NULL)
    elem_type = ast_dup(type);

  ast_set_scope(elem_type, types->literal);
  types->owned = astlist_push(types->owned, elem_type);
  types->list = astlist_push(types->list, elem_type);
}

// The element type R that the method `name` of the interface `type` gives for
// an array. NULL unless the method is `fun box apply(i: USize): R ?` or
// `fun box values(): Iterator[R]`, without type parameters. R doesn't have the
// viewpoints through the method's own `this` (strip_own_this). It's also NULL
// if R isn't the same for each capability of that `this`. `*decided` is
// GUARD_REL_INDETERMINATE if a check of this stopped before it decided, and
// otherwise GUARD_REL_YES. The caller frees the result.
static ast_t* interface_elem_type(pass_opt_t* opt, ast_t* literal, ast_t* type,
  const char* name, guard_rel_t* decided)
{
  *decided = GUARD_REL_YES;

  // A `this` in a type argument is that of the method around the literal.
  ast_t* marked = ast_dup(type);
  mark_enclosing_this(ast_childidx(marked, 2));

  bool unresolved;
  ast_t* method = effective_method(marked, stringtab(opt->strtab, name),
    &unresolved, opt);

  if(unresolved)
    *decided = GUARD_REL_INDETERMINATE;

  ast_t* elem_type = NULL;

  if((method != NULL) && (ast_id(method) == TK_FUN))
  {
    bool is_apply = strcmp(name, "apply") == 0;
    AST_GET_CHILDREN(method, receiver_cap, id, type_params, params, ret_type,
      guard, question);

    if((ast_id(receiver_cap) == TK_BOX) &&
      (ast_id(type_params) == TK_NONE) &&
      (ast_childcount(params) == (is_apply ? 1 : 0)) &&
      (ast_id(question) == (is_apply ? TK_QUESTION : TK_NONE)))
    {
      bool matches = true;

      if(is_apply)
      {
        ast_t* param_type =
          unfold_owned(ast_dup(ast_childidx(ast_child(params), 1)));
        matches = is_nominal_named(opt, param_type, "USize");
        ast_free_unattached(param_type);
      }

      if(matches)
      {
        ast_t* result = unfold_owned(ast_dup(ret_type));

        if(is_apply)
          elem_type = strip_own_this(result);
        else if(is_nominal_named(opt, result, "Iterator"))
          elem_type = strip_own_this(ast_child(ast_childidx(result, 2)));

        ast_free_unattached(result);
      }
    }
  }

  if(elem_type != NULL)
  {
    // Its scope can be a part of a type that is freed.
    ast_set_scope(elem_type, literal);
    guard_rel_t same = remove_own_this(opt, &elem_type);

    if(same == GUARD_REL_NO)
    {
      ast_free_unattached(elem_type);
      elem_type = NULL;
    } else {
      *decided = guard_rel_and(*decided, same);
    }
  }

  ast_free_unattached(method);
  ast_free_unattached(marked);

  if(elem_type == NULL)
    return NULL;

  clear_enclosing_this(elem_type);
  ast_t* opened = viewpoint_open_members(elem_type, opt);

  if(opened == NULL)
    return elem_type;

  ast_free_unattached(elem_type);
  ast_set_scope(opened, literal);
  return opened;
}

// Whether an array of `elem_type` can be the interface `type`, with a
// capability that fits.
static guard_rel_t array_fits_interface(pass_opt_t* opt, ast_t* literal,
  ast_t* elem_type, ast_t* type)
{
  // The type parameter of Array doesn't take an ephemeral type.
  ast_t* held = consume_binding_type(elem_type, opt);

  if(held == NULL)
    return GUARD_REL_NO;

  if(held != elem_type)
    ast_free_unattached(held);

  // Use iso^ so that the object cap isn't a concern for subtype checking.
  ast_t* array_type = build_array_type(opt, literal, elem_type, TK_ISO,
    TK_EPHEMERAL);
  guard_rel_t fits = guard_is_subtype_3val(array_type, type, opt);
  ast_free_unattached(array_type);
  return fits;
}

// Whether an array of some type can be the interface `type`. If `types` isn't
// NULL, adds the element types of those arrays to it. `apply` and `values` can
// both give one, and then it's enough that an array of one of them fits.
static guard_rel_t interface_takes_array(pass_opt_t* opt, ast_t* literal,
  ast_t* type, elem_types_t* types)
{
  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || (ast_id(def) != TK_INTERFACE))
    return GUARD_REL_NO;

  ast_t* elem_types[2];
  guard_rel_t decided[2];
  elem_types[0] = interface_elem_type(opt, literal, type, "apply",
    &decided[0]);
  elem_types[1] = interface_elem_type(opt, literal, type, "values",
    &decided[1]);

  if((elem_types[0] != NULL) && (elem_types[1] != NULL) &&
    type_same_tree(elem_types[0], elem_types[1]))
  {
    decided[0] = guard_rel_or(decided[0], decided[1]);
    ast_free_unattached(elem_types[1]);
    elem_types[1] = NULL;
  }

  guard_rel_t result = GUARD_REL_NO;

  for(size_t i = 0; i < 2; i++)
  {
    ast_t* elem_type = elem_types[i];

    if(elem_type == NULL)
    {
      if(decided[i] == GUARD_REL_INDETERMINATE)
      {
        result = guard_rel_or(result, GUARD_REL_INDETERMINATE);

        if(types != NULL)
          types->unknown = true;
      }

      continue;
    }

    guard_rel_t fits = guard_rel_and(decided[i],
      array_fits_interface(opt, literal, elem_type, type));
    result = guard_rel_or(result, fits);

    if((types == NULL) || (fits == GUARD_REL_NO))
    {
      ast_free_unattached(elem_type);
      continue;
    }

    types->owned = astlist_push(types->owned, elem_type);
    types->list = astlist_push(types->list, elem_type);

    if(fits == GUARD_REL_INDETERMINATE)
      types->uncertain = astlist_push(types->uncertain, elem_type);
  }

  return result;
}

// Adds to `types` the element type of each type in `type` that an array can
// fit. If `iterator` is true, adds the one of each Iterator instead, for a
// literal that is the receiver of `values`.
static void find_possible_element_types(pass_opt_t* opt, ast_t* type,
  bool iterator, elem_types_t* types)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      if(is_nominal_named(opt, type, iterator ? "Iterator" : "Array"))
        add_elem_type(opt, ast_child(ast_childidx(type, 2)), types);
      else if(!iterator)
        interface_takes_array(opt, types->literal, type, types);

      return;

    case TK_ARROW:
      find_possible_element_types(opt, ast_childidx(type, 1), iterator, types);
      return;

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);

      if(constraint != NULL)
        find_possible_element_types(opt, constraint, iterator, types);

      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
        find_possible_element_types(opt, unfolded, iterator, types);

      ast_free_unattached(unfolded);
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        find_possible_element_types(opt, c, iterator, types);

      return;

    default: {}
  }
}

// Combines the types in `types` that are equivalent, so that their order
// doesn't matter. Those that are one type are replaced by one of them. Others,
// such as two interfaces that name a parameter differently, are replaced by
// their union, which is a subtype of each, or by the more specific one (see
// type_join_gather). Other equivalent structs or bare types can't be combined,
// so they stay as they are. A combined type stays uncertain only if each of its
// parts is. Returns false if a comparison stopped before it decided.
static bool combine_equivalent_types(pass_opt_t* opt, elem_types_t* types)
{
  astlist_t* combined = NULL;
  bool stopped = false;

  for(astlist_t* cursor = types->list; cursor != NULL;
    cursor = astlist_next(cursor))
  {
    ast_t* candidate = astlist_data(cursor);
    astlist_t* rest = NULL;
    bool same = false;

    for(astlist_t* c = combined; c != NULL; c = astlist_next(c))
    {
      ast_t* other = astlist_data(c);

      bool eq_stopped = false;

      if(guard_types_merge(candidate, other, opt))
      {
        // Keep the one that isn't uncertain.
        if(astlist_find(types->uncertain, other) != NULL)
          continue;

        same = true;
      } else if(is_eqtype_exact_noting_guard(candidate, other, &eq_stopped,
        opt)) {
        ast_t* joined = type_join_gather(opt, other, candidate);

        if(joined != NULL)
        {
          ast_set_scope(joined, types->literal);
          types->owned = astlist_push(types->owned, joined);

          if((astlist_find(types->uncertain, candidate) != NULL) &&
            (astlist_find(types->uncertain, other) != NULL))
            types->uncertain = astlist_push(types->uncertain, joined);

          candidate = joined;
          continue;
        }
      }

      stopped = stopped || eq_stopped;
      rest = astlist_push(rest, other);
    }

    if(!same)
      rest = astlist_push(rest, candidate);

    astlist_free(combined);
    combined = rest;
  }

  astlist_free(types->list);
  types->list = NULL;

  for(astlist_t* c = combined; c != NULL; c = astlist_next(c))
  {
    ast_t* type = astlist_data(c);
    ast_t* complete = type_join_complete(opt, ast_dup(type), &stopped);
    types->owned = astlist_push(types->owned, complete);
    ast_set_scope(complete, types->literal);

    if(astlist_find(types->uncertain, type) != NULL)
      types->uncertain = astlist_push(types->uncertain, complete);

    types->list = astlist_append(types->list, complete);
  }

  astlist_free(combined);
  return !stopped;
}

bool is_receiver_of_values(ast_t* array)
{
  ast_t* parent = ast_parent(array);
  ast_t* rhs = ast_sibling(array);

  return (ast_id(parent) == TK_DOT) && (ast_child(parent) == array) &&
    (rhs != NULL) && (ast_id(rhs) == TK_ID) &&
    (strcmp(ast_name(rhs), "values") == 0);
}

typedef guard_rel_t bound_test_t(pass_opt_t* opt, ast_t* literal,
  ast_t* array_type, ast_t* type, ast_t* param);

// Whether `test` holds for each member of `bound`, a union in a bound of the
// type parameter `param`, that a type argument can be.
static guard_rel_t holds_for_possible_members(bound_test_t* test,
  pass_opt_t* opt, ast_t* literal, ast_t* array_type, ast_t* bound,
  ast_t* param)
{
  guard_rel_t result = GUARD_REL_YES;
  bool any = false;

  for(ast_t* c = ast_child(bound); c != NULL; c = ast_sibling(c))
  {
    if((param != NULL) && !typeparam_can_be(param, c, opt))
      continue;

    any = true;
    result = guard_rel_and(result, test(opt, literal, array_type, c, param));
  }

  return any ? result : GUARD_REL_NO;
}

// A bound_test_t. Whether `type` is an Array or an interface that an array can
// be. A type parameter is one if each type argument is. `param` is the type
// parameter that has `type` in its constraint, or NULL. This doesn't use
// `array_type`.
static guard_rel_t is_array_type(pass_opt_t* opt, ast_t* literal,
  ast_t* array_type, ast_t* type, ast_t* param)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return is_nominal_named(opt, type, "Array") ? GUARD_REL_YES :
        interface_takes_array(opt, literal, type, NULL);

    case TK_ARROW:
      return is_array_type(opt, literal, array_type, ast_childidx(type, 1),
        param);

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);
      return (constraint != NULL) ? is_array_type(opt, literal, array_type,
        constraint, (ast_t*)ast_data(type)) : GUARD_REL_NO;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      guard_rel_t result = (unfolded != NULL) ?
        is_array_type(opt, literal, array_type, unfolded, param) :
        GUARD_REL_NO;
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_UNIONTYPE:
      return holds_for_possible_members(is_array_type, opt, literal,
        array_type, type, param);

    case TK_ISECTTYPE:
    {
      guard_rel_t result = GUARD_REL_NO;

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        result = guard_rel_or(result,
          is_array_type(opt, literal, array_type, c, param));
      }

      return result;
    }

    default:
      return GUARD_REL_NO;
  }
}

static guard_rel_t is_subtype_ignore_cap_3val(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  bool stopped = false;

  if(is_subtype_ignore_cap_noting_guard(sub, super, &stopped, opt))
    return GUARD_REL_YES;

  return stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

// A bound_test_t. Whether `array_type` is a `type` for each type argument that
// a type parameter in `type` can have, when capabilities don't count. `param`
// is the type parameter that has `type` in a bound, or NULL.
static guard_rel_t is_always_subtype_ignore_cap(pass_opt_t* opt,
  ast_t* literal, ast_t* array_type, ast_t* type, ast_t* param)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return is_always_subtype_ignore_cap(opt, literal, array_type,
        ast_childidx(type, 1), param);

    case TK_TYPEPARAMREF:
    {
      ast_t* lower = typeparam_lower(type, opt);
      guard_rel_t result = (lower != NULL) ?
        is_always_subtype_ignore_cap(opt, literal, array_type, lower,
          (ast_t*)ast_data(type)) : GUARD_REL_NO;
      ast_free_unattached(lower);
      return result;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      guard_rel_t result = (unfolded != NULL) ?
        is_always_subtype_ignore_cap(opt, literal, array_type, unfolded,
          param) : GUARD_REL_NO;
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_UNIONTYPE:
      return holds_for_possible_members(is_always_subtype_ignore_cap, opt,
        literal, array_type, type, param);

    case TK_ISECTTYPE:
    {
      guard_rel_t result = GUARD_REL_YES;

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        result = guard_rel_and(result,
          is_always_subtype_ignore_cap(opt, literal, array_type, c, param));
      }

      return result;
    }

    default:
      return is_subtype_ignore_cap_3val(array_type, type, opt);
  }
}

// Whether `array_type` fits `type` through an array type in `type` (see
// is_array_type), when capabilities don't count. One member of a union is
// enough. An intersection needs one that is an array type, and the array has to
// fit the others too.
static guard_rel_t takes_as_array(pass_opt_t* opt, ast_t* literal,
  ast_t* array_type, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      guard_rel_t result = GUARD_REL_NO;

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        result = guard_rel_or(result,
          takes_as_array(opt, literal, array_type, c));
      }

      if((ast_id(type) == TK_ISECTTYPE) && (result != GUARD_REL_NO))
      {
        result = guard_rel_and(result,
          is_subtype_ignore_cap_3val(array_type, type, opt));
      }

      return result;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      guard_rel_t result = (unfolded != NULL) ?
        takes_as_array(opt, literal, array_type, unfolded) : GUARD_REL_NO;
      ast_free_unattached(unfolded);
      return result;
    }

    default:
    {
      guard_rel_t result = is_array_type(opt, literal, array_type, type, NULL);

      if(result != GUARD_REL_NO)
      {
        result = guard_rel_and(result, is_always_subtype_ignore_cap(opt,
          literal, array_type, type, NULL));
      }

      return result;
    }
  }
}

// Whether `array_type`, which is a ref, needs a `recover` to fit one of
// `types`, a union of types to choose from (see is_one_of_types). If
// takes_as_array holds for some of them, only those count, because a type such
// as Any also takes the array without a `recover`. Otherwise, all of them
// count. If takes_as_array can't decide, there is only an answer if both cases
// give the same one.
static guard_rel_t needs_recover_for_one_of(pass_opt_t* opt, ast_t* literal,
  ast_t* array_type, ast_t* types)
{
  bool any_array = false;
  guard_rel_t fits_array = GUARD_REL_NO;
  guard_rel_t fits_any = GUARD_REL_NO;
  guard_rel_t can_fit_any = GUARD_REL_NO;
  size_t size = ast_childcount(types) * sizeof(guard_rel_t);
  guard_rel_t* maybe_fits = (guard_rel_t*)ponyint_pool_alloc_size(size);
  size_t maybe_count = 0;

  for(ast_t* t = ast_child(types); t != NULL; t = ast_sibling(t))
  {
    guard_rel_t fits = guard_is_subtype_3val(array_type, t, opt);
    guard_rel_t as_array = takes_as_array(opt, literal, array_type, t);

    if(as_array == GUARD_REL_YES)
    {
      any_array = true;
      fits_array = guard_rel_or(fits_array, fits);
    } else if(as_array == GUARD_REL_INDETERMINATE) {
      maybe_fits[maybe_count++] = fits;
    }

    fits_any = guard_rel_or(fits_any, fits);
    can_fit_any = guard_rel_or(can_fit_any,
      is_subtype_ignore_cap_3val(array_type, t, opt));
  }

  guard_rel_t result = any_array ? guard_rel_not(fits_array) :
    guard_rel_and(guard_rel_not(fits_any), can_fit_any);

  for(size_t i = 0; i < maybe_count; i++)
  {
    // Assume that the array can be this array type. Then it fits with a
    // `recover`.
    guard_rel_t with_it = guard_rel_not(any_array ?
      guard_rel_or(fits_array, maybe_fits[i]) : maybe_fits[i]);

    if(with_it != result)
      result = GUARD_REL_INDETERMINATE;
  }

  ponyint_pool_free_size(size, maybe_fits);
  return result;
}

// Whether an array of `elem_type` needs a `recover` to be an `antecedent_type`.
// It's no if the array can't be one with a `recover` either.
static guard_rel_t array_needs_recover(pass_opt_t* opt, ast_t* ast,
  ast_t* elem_type, ast_t* antecedent_type)
{
  ast_t* array_type = build_array_type(opt, ast, elem_type, TK_REF, TK_NONE);
  guard_rel_t result;

  if(is_one_of_types(antecedent_type))
  {
    result = needs_recover_for_one_of(opt, ast, array_type, antecedent_type);
  } else {
    result = guard_rel_not(guard_is_subtype_3val(array_type, antecedent_type,
      opt));

    if(result != GUARD_REL_NO)
    {
      result = guard_rel_and(result,
        is_subtype_ignore_cap_3val(array_type, antecedent_type, opt));
    }
  }

  ast_free_unattached(array_type);
  return result;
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

// The type that is expected where the array literal `ast` is used, as
// find_antecedent_type gives it, with the narrowings of the iftypes around it.
static ast_t* array_antecedent_type(pass_opt_t* opt, ast_t* ast,
  bool* is_recovered, ast_t** owner)
{
  bool needs_type = ast_id(ast_child(ast)) == TK_NONE;
  ast_t* type = find_antecedent_type(opt, ast, is_recovered,
    needs_type ? ast : NULL, owner);

  if(type == NULL)
    return NULL;

  ast_t* narrowed = typeparam_current(opt, type, ast);

  if(narrowed != type)
  {
    ast_free_unattached(*owner);
    *owner = narrowed;
  }

  return narrowed;
}

// False if `type`, the type that an array literal goes to, is an intersection
// that a value can't have (see param_types_dont_combine). It can be the result
// type of a method, so it can have an iso^ or a trn^ in it.
static bool types_combine(pass_opt_t* opt, ast_t* type)
{
  ast_t* consumed = consume_type(type, TK_NONE, true, NULL, opt);
  bool combine = !param_types_dont_combine(opt, type, consumed);

  if(consumed != type)
    ast_free_unattached(consumed);

  return combine;
}

// Whether `candidate` accepts each of `elements` that has a type.
static guard_rel_t accepts_elements(pass_opt_t* opt, ast_t* candidate,
  ast_t* elements)
{
  ast_t* cursor_type = consume_binding_type(candidate, opt);
  pony_assert(cursor_type != NULL);
  guard_rel_t answer = GUARD_REL_YES;

  for(ast_t* elem = ast_child(elements);
    (elem != NULL) && (answer != GUARD_REL_NO); elem = ast_sibling(elem))
  {
    if(!expr_visit_done(elem) || ast_checkflag(elem, AST_FLAG_JUMPS_AWAY))
      continue;

    ast_t* elem_type = ast_type(elem);

    if(is_typecheck_error(elem_type) || is_type_literal(elem_type))
      continue;

    answer = guard_rel_and(answer,
      guard_is_subtype_3val(elem_type, cursor_type, opt));
  }

  if(cursor_type != candidate)
    ast_free_unattached(cursor_type);

  return answer;
}

// Whether a branch of `iftype` that has been visited has an error.
// visit_before_type (expr/infer.c) can visit the branches before visit_element
// does, and that visit reports their errors.
static bool has_branch_with_error(ast_t* iftype)
{
  pony_assert(ast_id(iftype) == TK_IFTYPE_SET);

  for(ast_t* child = ast_child(iftype); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* branch = (ast_id(child) == TK_IFTYPE) ?
      ast_childidx(child, 2) : child;

    if(!ast_checkflag(branch, AST_FLAG_JUMPS_AWAY) &&
      is_typecheck_error(ast_type(branch)))
      return true;
  }

  return false;
}

// Visits `*node`, an element or a part of one that gives it its value, in the
// expr pass. If the branches of an iftype don't combine into one type, the
// iftype can still fit the element type, once there is one. Then this visits
// the branches but leaves the iftype and what is around it for a later visit.
static ast_result_t visit_element(pass_opt_t* opt, ast_t** node)
{
  if(expr_visit_done(*node))
    return AST_OK;

  if(iftype_of_value(*node) == NULL)
    return ast_visit(node, pass_pre_expr, pass_expr, opt, PASS_EXPR);

  bool pop = frame_push(&opt->check, *node);
  ast_t* last = (ast_id(*node) == TK_IFTYPE_SET) ? NULL :
    ast_childlast(*node);
  ast_result_t result = AST_OK;
  bool done = true;

  for(ast_t* child = ast_child(*node);
    (child != NULL) && (result != AST_FATAL); child = ast_sibling(child))
  {
    ast_result_t r;

    if(ast_id(child) == TK_IFTYPE)
    {
      ast_t* then_branch = ast_childidx(child, 2);
      r = visit_element(opt, &then_branch);

      if((r == AST_OK) && expr_visit_done(then_branch))
        r = ast_visit(&child, pass_pre_expr, pass_expr, opt, PASS_EXPR);
    } else if((last == NULL) || (child == last)) {
      r = visit_element(opt, &child);
    } else {
      r = ast_visit(&child, pass_pre_expr, pass_expr, opt, PASS_EXPR);
    }

    if(r != AST_OK)
      result = r;

    done = done && expr_visit_done(child);
  }

  if(pop)
    frame_pop(&opt->check);

  if((result != AST_OK) || !done)
    return result;

  if(ast_id(*node) != TK_IFTYPE_SET)
    return ast_visit(node, pass_pre_expr, pass_expr, opt, PASS_EXPR);

  if(has_branch_with_error(*node))
    return AST_ERROR;

  // An error can leave some of the literals in the iftype with a type, and a
  // later visit skips those. So the first visit is on a copy.
  errors_t* errors = opt->check.errors;
  opt->check.errors = errors_alloc();
  ast_t* copy = ast_dup_closed(*node);
  ast_swap(*node, copy);
  result = ast_visit(&copy, pass_pre_expr, pass_expr, opt, PASS_EXPR);
  ast_swap(copy, *node);
  ast_free_unattached(copy);
  errors_free(opt->check.errors);
  opt->check.errors = errors;
  pony_assert(result != AST_FATAL);

  // The later visit reports the error if there still is one.
  return (result == AST_OK) ?
    ast_visit(node, pass_pre_expr, pass_expr, opt, PASS_EXPR) : AST_OK;
}

// Chooses the element type from `types`: the only one that accepts each
// element in `elements` that has a type, and that isn't a strict supertype of
// another one that does. A single candidate is chosen without a check of the
// elements. `*chosen` is NULL if there isn't exactly one.
// Returns false if that depends on a check that stopped before it decided.
static bool choose_element_type(pass_opt_t* opt, elem_types_t* types,
  ast_t* elements, ast_t** chosen)
{
  *chosen = NULL;
  astlist_t* candidates = types->list;
  astlist_t* uncertain = types->uncertain;
  size_t count = astlist_length(candidates);

  if(count == 0)
    return true;

  if(count == 1)
  {
    *chosen = astlist_data(candidates);

    if(astlist_find(uncertain, *chosen) == NULL)
      return true;

    *chosen = NULL;
    return false;
  }

  size_t size = count * sizeof(guard_rel_t);
  guard_rel_t* accepts = (guard_rel_t*)ponyint_pool_alloc_size(size);
  size_t i = 0;

  for(astlist_t* c = candidates; c != NULL; c = astlist_next(c))
  {
    accepts[i] = accepts_elements(opt, astlist_data(c), elements);

    if(astlist_find(uncertain, astlist_data(c)) != NULL)
      accepts[i] = guard_rel_and(accepts[i], GUARD_REL_INDETERMINATE);

    i++;
  }

  size_t yes = 0;
  size_t unknown = 0;
  i = 0;

  for(astlist_t* c = candidates; c != NULL; c = astlist_next(c), i++)
  {
    guard_rel_t stays = accepts[i];
    size_t j = 0;

    for(astlist_t* o = candidates; (o != NULL) && (stays != GUARD_REL_NO);
      o = astlist_next(o), j++)
    {
      if((i == j) || (accepts[j] == GUARD_REL_NO))
        continue;

      guard_rel_t strict_super = guard_is_subtype_3val(astlist_data(o),
        astlist_data(c), opt);

      if(strict_super != GUARD_REL_NO)
      {
        strict_super = guard_rel_and(strict_super,
          guard_rel_not(guard_is_subtype_3val(astlist_data(c),
          astlist_data(o), opt)));
      }

      stays = guard_rel_and(stays,
        guard_rel_not(guard_rel_and(accepts[j], strict_super)));
    }

    if(stays == GUARD_REL_YES)
    {
      yes++;
      *chosen = astlist_data(c);
    } else if(stays == GUARD_REL_INDETERMINATE) {
      unknown++;
    }
  }

  ponyint_pool_free_size(size, accepts);

  if((yes == 1) && (unknown == 0))
    return true;

  *chosen = NULL;
  return (yes > 1) || (unknown == 0);
}

// What is needed to type an array literal again from the start.
typedef struct
{
  // A copy of the literal from before its elements were typed, or NULL.
  ast_t* literal;

  // A copy of the type that the loop around the literal had then, or NULL. A
  // `break` in an element adds the type of its value to the loop's.
  ast_t* loop_type;

  // Whether elements were typed outside a `recover` where the array can need
  // one. If there is no copy, the literal can't get a `recover` any more.
  bool typed_outside;
} untyped_t;

static void save_untyped(pass_opt_t* opt, ast_t* ast, untyped_t* untyped)
{
  untyped->literal = ast_dup_closed(ast);
  ast_t* loop = opt->check.frame->loop;

  if((loop != NULL) && (ast_type(loop) != NULL))
    untyped->loop_type = ast_dup(ast_type(loop));
}

static void free_untyped(untyped_t* untyped)
{
  ast_free_unattached(untyped->literal);
  ast_free_unattached(untyped->loop_type);
  untyped->literal = NULL;
  untyped->loop_type = NULL;
}

// Replaces `*astp` with the saved literal, with `elem_type` as its inferred
// element type.
static void restore_untyped(pass_opt_t* opt, ast_t** astp, untyped_t* untyped,
  ast_t* elem_type)
{
  ast_t* type_spec = ast_child(untyped->literal);
  ast_replace(&type_spec, ast_dup(elem_type));
  ast_setdata(untyped->literal, &inferred_element_type);

  if(opt->check.frame->loop != NULL)
    ast_settype(opt->check.frame->loop, untyped->loop_type);

  ast_replace(astp, untyped->literal);
  untyped->literal = NULL;
  untyped->loop_type = NULL;
}

// Infers the element type of `ast` from `antecedent_type`, and sets
// `*type_spec_p` to it if there is one. That can type the elements outside a
// `recover`. `add_recover` is whether the compiler adds a `recover` if the
// array needs one. If it's true and the array can need one after that, saves
// `*untyped` first. If it's true, there are several candidates, and each array
// type in `antecedent_type` needs a `recover`, sets `*wrap` and infers nothing.
static ast_result_t infer_element_type(pass_opt_t* opt, ast_t* ast,
  ast_t** type_spec_p, ast_t* antecedent_type, bool add_recover, bool* wrap,
  untyped_t* untyped)
{
  *wrap = false;
  elem_types_t types = {ast, NULL, NULL, NULL, false};

  if(antecedent_type != NULL)
  {
    // List the element types of all array-matching types in the antecedent.
    find_possible_element_types(opt, antecedent_type, false, &types);
  } else {
    // If the ast parent is a call to values() and the antecedent of that call
    // is an Iterator, then we can get possible element types that way.
    if(is_receiver_of_values(ast))
    {
      ast_t* dot = ast_parent(ast);
      ast_t* dot_owner = NULL;
      ast_t* dot_antecedent = find_antecedent_type(opt, dot, NULL, ast,
        &dot_owner);

      if(dot_antecedent != NULL)
        find_possible_element_types(opt, dot_antecedent, true, &types);

      ast_free_unattached(dot_owner);
    }
  }

  bool has_elements = (ast_child(ast_childidx(ast, 1)) != NULL);

  bool stopped = types.unknown || ((astlist_length(types.list) > 1) &&
    !combine_equivalent_types(opt, &types));

  // Drop candidates that violate Array[A]'s non-ephemeral #any constraint.
  if(types.list != NULL)
  {
    astlist_t* new_list = NULL;

    for(astlist_t* cursor = types.list; cursor != NULL;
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

    astlist_free(types.list);
    types.list = new_list;
  }

  size_t error_count = errors_get_count(opt->check.errors);

  if((astlist_length(types.list) > 1) && has_elements && !stopped)
  {
    // The capability rules of a `recover` apply when the expr pass visits the
    // elements. If each branch of the antecedent needs one, add it first. If
    // only some do, that depends on the element type.
    bool may_recover = false;

    if(add_recover)
    {
      ast_t* array_def = ast_get(ast, stringtab(opt->strtab, "Array"));

      if((array_def != NULL) && (ast_id(array_def) == TK_CLASS))
      {
        class_antecedent_caps_t caps = classify_class_antecedent_caps(opt,
          array_def, antecedent_type);

        if(!caps.can_accept_ref && caps.can_accept_iso_eph)
        {
          *wrap = true;
          free_elem_types(&types);
          return AST_OK;
        }

        for(astlist_t* cursor = types.list;
          !may_recover && (cursor != NULL); cursor = astlist_next(cursor))
        {
          may_recover = array_needs_recover(opt, ast, astlist_data(cursor),
            antecedent_type) == GUARD_REL_YES;
        }
      }
    }

    bool skipped_skippable = false;
    bool declares_local = false;
    ast_result_t visited = AST_OK;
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
        {
          declares_local = true;
          break;
        }

        if(has_untyped_skippable(opt, elem))
          skipped_skippable = true;

        continue;
      }

      if(may_recover && (untyped->literal == NULL))
        save_untyped(opt, ast, untyped);

      declares_local = declares_local || infer_has_scope_decl(elem);

      ast_result_t elem_res = visit_element(opt, &elem);

      if(elem_res != AST_OK)
        visited = elem_res;

      if(elem_res == AST_FATAL)
        break;
    }

    if(visited != AST_OK)
    {
      free_elem_types(&types);

      if(visited == AST_FATAL)
        return visited;

      // The array has no element type, so an enclosing expression would report
      // a second error for a literal element.
      ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
      return AST_IGNORE;
    }

    untyped->typed_outside = untyped->literal != NULL;

    // Code after the literal can refer to a local that an element declares, and
    // the copy would declare another one. Such a literal is an error anyway,
    // because the declaration has no value, so it needs no `recover`.
    if(declares_local)
      free_untyped(untyped);
  }

  ast_t* chosen = NULL;
  ast_result_t result = AST_OK;

  if(stopped || !choose_element_type(opt, &types,
    ast_childidx(ast, 1), &chosen))
  {
    if(errors_get_count(opt->check.errors) == error_count)
    {
      ast_error(opt->check.errors, ast,
        "can't determine the element type of this array literal: a check of "
        "its types stopped before it decided");
    }

    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    result = AST_IGNORE;
  }

  if(chosen != NULL)
    ast_replace(type_spec_p, chosen);

  free_elem_types(&types);
  return result;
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
    array_antecedent_type(opt, ast, &is_recovered, &antecedent_owner);

  // The members of a union can take types that don't combine into one, such as
  // Array[U8] val and Array[U8] ref. Then there is no one type to recover the
  // array to.
  bool add_recover = !is_recovered && (antecedent_type != NULL) &&
    types_combine(opt, antecedent_type);

  // If we don't have an explicit element type, try to infer it.
  untyped_t untyped = {NULL, NULL, false};

  if(ast_id(type_spec) == TK_NONE)
  {
    bool wrap;
    ast_result_t infer_res = infer_element_type(opt, ast, &type_spec,
      antecedent_type, add_recover, &wrap, &untyped);
    if(infer_res != AST_OK)
    {
      free_untyped(&untyped);
      ast_free_unattached(antecedent_owner);
      return infer_res;
    }

    if(wrap)
    {
      ast_free_unattached(antecedent_owner);
      ast_setdata(ast, &recover_needs_inferred_type);
      return wrap_array_in_recover(opt, astp);
    }

    if(ast_id(type_spec) != TK_NONE)
      ast_setdata(ast, &inferred_element_type);
  }

  // If we still don't have an element type, bail out.
  if(ast_id(type_spec) == TK_NONE)
  {
    free_untyped(&untyped);
    ast_free_unattached(antecedent_owner);

    // Searching for the antecedent reported an error, such as a default
    // argument that doesn't type-check on the method this is passed to, or
    // methods that take types that don't combine. Stop without a second error
    // for the element type.
    if(errors_get_count(opt->check.errors) != error_count)
    {
      ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
      return AST_IGNORE;
    }

    return AST_OK;
  }

  guard_rel_t rec = add_recover ?
    array_needs_recover(opt, ast, type_spec, antecedent_type) :
    GUARD_REL_NO;

  ast_free_unattached(antecedent_owner);

  // The elements were typed outside a `recover`. The expr pass doesn't visit
  // them again, so the rules of a `recover` wouldn't apply. Start again from
  // the copy.
  if((rec == GUARD_REL_YES) && untyped.typed_outside)
  {
    if(untyped.literal != NULL)
      restore_untyped(opt, astp, &untyped, type_spec);
    else
      rec = GUARD_REL_NO;
  }

  free_untyped(&untyped);

  switch(rec)
  {
    case GUARD_REL_INDETERMINATE:
      return report_indeterminate_recover(opt, ast);

    case GUARD_REL_YES:
      return wrap_array_in_recover(opt, astp);

    case GUARD_REL_NO:
      return AST_OK;
  }

  pony_assert(0);
  return AST_OK;
}

// The compiler put `ast` in a `recover`, but inferred no element type for it.
// Returns false after an error if the array, with elements of type `elem_type`,
// needs that `recover` to fit where it's used, or if the check of that stopped
// before it decided.
static bool check_recover_not_needed(pass_opt_t* opt, ast_t* ast,
  ast_t* elem_type)
{
  ast_t* owner = NULL;
  ast_t* antecedent_type = array_antecedent_type(opt, ast, NULL, &owner);
  pony_assert(antecedent_type != NULL);
  guard_rel_t rec = array_needs_recover(opt, ast, elem_type,
    antecedent_type);

  if(rec == GUARD_REL_INDETERMINATE)
  {
    report_indeterminate_recover(opt, ast);
  } else if(rec == GUARD_REL_YES) {
    errorframe_t frame = NULL;
    ast_error_frame(&frame, ast,
      "this array literal needs a recover to be %s, and the compiler adds one "
      "only if it can infer the element type",
      ast_print_type(antecedent_type, opt->strtab));
    ast_error_frame(&frame, ast,
      "write the element type with `as`, or put the literal in a recover");
    errorframe_report(&frame, opt->check.errors);
  }

  ast_free_unattached(owner);
  return rec == GUARD_REL_NO;
}

// Whether an array literal's element has a type. Reports an error if the
// element jumps away. For any other element without a type, the error is
// reported already.
static bool element_has_type(pass_opt_t* opt, ast_t* ele)
{
  if(ast_checkflag(ele, AST_FLAG_JUMPS_AWAY))
  {
    ast_error(opt->check.errors, ele,
      "an array can't contain an expression that jumps away with no value");
    return false;
  }

  return !is_typecheck_error(ast_type(ele));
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
    if(infer_stopped_by_other_arg(ast))
      return false;

    ast_error(opt->check.errors, ast, "an empty array literal must specify "
      "the element type or it must be inferable from context");
    return false;
  }

  ast_t* w_type = told_type ?
    consume_type(type, TK_NONE, false, NULL, opt) : NULL;
  newref_target_cache_t target_cache = { NEWREF_TARGET_UNCHECKED, NULL };

  for(ast_t* ele = ast_child(elements); ele != NULL; ele = ast_sibling(ele))
  {
    if(!element_has_type(opt, ele))
    {
      newref_target_cache_free(&target_cache);
      ast_free_unattached(w_type);
      ast_free_unattached(type);
      return false;
    }

    ast_t* c_type = ast_type(ele);

    if(told_type)
    {
      // Don't need to free type here on exit
      if(!coerce_literals(&ele, type, opt))
      {
        newref_target_cache_free(&target_cache);
        ast_free_unattached(w_type);
        return false;
      }

      c_type = ast_type(ele); // May have changed due to literals

      errorframe_t info = NULL;
      errorframe_t frame = NULL;
      if(w_type == NULL)
      {
        ast_error_frame(&frame, ele,
          "invalid specified array element type: %s",
          ast_print_type(type, opt->strtab));
        errorframe_append(&frame, &info);
        errorframe_report(&frame, opt->check.errors);
        newref_target_cache_free(&target_cache);
        return false;
      }

      control_value_fit_t fit_res = control_or_newref_fits_cached(opt, ele,
        &c_type, w_type, NULL, elements, true, &target_cache, &info);

      if(fit_res == CONTROL_VALUE_FIT_ERROR)
      {
        newref_target_cache_free(&target_cache);
        ast_free_unattached(w_type);
        return false;
      }

      if(fit_res == CONTROL_VALUE_FIT_NO)
      {
        ast_error_frame(&frame, ele,
          "array element not a subtype of specified array type");
        ast_error_frame(&frame, type_spec, "array type: %s",
          ast_print_type(type, opt->strtab));
        ast_error_frame(&frame, c_type, "element type: %s",
          ast_print_type(c_type, opt->strtab));
        suggest_consume(opt, ele, w_type, &info);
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
        newref_target_cache_free(&target_cache);
        ast_free_unattached(w_type);
        return false;
      }
    }
    else
    {
      if(is_type_literal(c_type))
      {
        // At least one array element is literal, so whole array is. The numeric
        // literals get one type from where the array is used, so the element
        // type is inferred too.
        if(ast_data(ast) == &recover_needs_inferred_type)
          ast_setdata(ast, NULL);

        ast_free_unattached(type);

        // If a later element has an error, the array gets no type, so an
        // enclosing expression reports no second error for the literals.
        for(ast_t* e = ast_sibling(ele); e != NULL; e = ast_sibling(e))
        {
          if(!element_has_type(opt, e))
            return false;
        }

        make_literal_type(ast);
        return true;
      }

      ast_t* prev_type = type;
      type = type_union_gather(opt, prev_type, c_type);

      // type_union_gather may return prev_type, c_type, or a freshly-built
      // tree. Free any input it did not return as-is: ast_free_unattached is a
      // no-op on aliases (still parented) and on NULL, so no ownership
      // tracking is needed.
      if(type != prev_type)
        ast_free_unattached(prev_type);
      if(type != c_type)
        ast_free_unattached(c_type);
    }
  }

  newref_target_cache_free(&target_cache);
  ast_free_unattached(w_type);

  if(!told_type)
    type = type_union_complete(opt, type);

  if(!told_type && type_union_is_undecided(type))
  {
    report_undecided_union(opt, ast, "element type of this array literal",
      "write the element type, as in [as T: x; y]", type);
    ast_free_unattached(type);
    return false;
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
    ast_t* aliased = alias_held(type, opt);

    if(aliased != type)
      ast_free_unattached(type);

    if(aliased == NULL)
      return false;

    type = aliased;

    if((ast_data(ast) == &recover_needs_inferred_type) &&
      !check_recover_not_needed(opt, ast, type))
    {
      ast_free_unattached(type);
      return false;
    }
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
