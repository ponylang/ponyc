#include "reference.h"
#include "../pass/traits.h"
#include "literal.h"
#include "postfix.h"
#include "call.h"
#include "../pass/expr.h"
#include "../pass/flatten.h"
#include "../pass/names.h"
#include "../pass/refer.h"
#include "../type/subtype.h"
#include "../type/assemble.h"
#include "../type/alias.h"
#include "../type/viewpoint.h"
#include "../type/cap.h"
#include "../type/reify.h"
#include "../type/lookup.h"
#include "../type/typeparam.h"
#include "../type/typealias.h"
#include "../ast/astbuild.h"
#include "ponyassert.h"

static bool check_provides(pass_opt_t* opt, ast_t* type, ast_t* provides,
  errorframe_t* errorf)
{
  bool ok = true;

  switch(ast_id(provides))
  {
    case TK_NONE:
      return true;

    case TK_PROVIDES:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(provides);
        child != NULL;
        child = ast_sibling(child))
      {
        ok = check_provides(opt, type, child, errorf) && ok;
      }

      return ok;
    }

    case TK_NOMINAL:
      return is_sub_provides(type, provides, errorf, opt);

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_legal_dontcare_read(ast_t* ast)
{
  // Unwrap only single-child TK_SEQ (parentheses) so multi-statement sequences
  // do not match as targets.
  token_id id = ast_id(ast);
  ast_t* node = ast;
  ast_t* parent = ast_parent(node);

  while((ast_id(parent) == TK_SEQ) && (ast_childcount(parent) == 1))
  {
    node = parent;
    parent = ast_parent(node);
  }

  switch(ast_id(parent))
  {
    case TK_ASSIGN:
    {
      AST_GET_CHILDREN(parent, left, right);
      if(node == left)
        return true;
      return false;
    }
    case TK_CASE:
    {
      // expr_case rejects a bare `_` case pattern in favor of an else clause
      // by checking ast_id(pattern) == TK_DONTCAREREF directly. Require
      // ast == case_pattern so parenthesized `(_)` does not bypass that check.
      AST_GET_CHILDREN(parent, case_pattern);
      if((id == TK_DONTCAREREF) && (ast == case_pattern))
        return true;
      return false;
    }
    case TK_TUPLE:
    {
      ast_t* grandparent = ast_parent(parent);

      while((ast_id(grandparent) == TK_TUPLE) ||
        ((ast_id(grandparent) == TK_SEQ) && (ast_childcount(grandparent) == 1)))
      {
        parent = grandparent;
        grandparent = ast_parent(parent);
      }

      switch(ast_id(grandparent))
      {
        case TK_ASSIGN:
        {
          AST_GET_CHILDREN(grandparent, left, right);

          if(parent == left)
            return true;

          break;
        }

        case TK_CASE:
        {
          AST_GET_CHILDREN(grandparent, pattern, guard, body);

          if((id == TK_DONTCAREREF) && (parent == pattern))
            return true;

          break;
        }

        default: {}
      }

      break;
    }

    default: {}
  }

  return false;
}

bool expr_provides(pass_opt_t* opt, ast_t* ast)
{
  // Check that the type actually provides everything it declares.
  // Since the traits pass has completed, all method imports have already
  // happened. At this point, we need to check that the type is a structural
  // subtype of all traits and interfaces it declares as provided.
  AST_GET_CHILDREN(ast, id, typeparams, cap, provides);

  ast_t* def = opt->check.frame->type;
  ast_t* type = type_for_class(opt, def, ast, TK_REF, TK_NONE, true);
  errorframe_t err = NULL;

  if(!check_provides(opt, type, provides, &err))
  {
    errorframe_t err2 = NULL;
    ast_error_frame(&err2, ast, "type does not implement its provides list");
    errorframe_append(&err2, &err);
    errorframe_report(&err2, opt->check.errors);
    return false;
  }

  return true;
}

bool expr_param(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, id, type, init);
  ast_settype(ast, type);
  bool ok = true;

  if(ast_id(init) != TK_NONE)
  {
    // Initialiser type must match declared type.
    if(!coerce_literals(&init, type, opt))
    {
      // An error type, so a call that uses this default reports nothing more.
      ast_settype(init, ast_from(init, TK_ERRORTYPE));
      return false;
    }

    if(jumps_away_no_value(opt, init, "a default argument"))
      return false;

    ast_t* init_type = ast_type(init);

    if(is_typecheck_error(init_type))
      return false;

    ast_t* declared_type = type;
    type = consume_type(type, TK_NONE, false, NULL, opt);
    errorframe_t err = NULL;
    errorframe_t err2 = NULL;

    if(type == NULL)
    {
      ast_error_frame(&err2, declared_type,
        "invalid parameter type for a parameter with a default argument: %s",
        ast_print_type(declared_type, opt->strtab));
      errorframe_append(&err2, &err);
      errorframe_report(&err2, opt->check.errors);
      ok = false;
    }
    else if(!is_subtype(init_type, type, &err, opt))
    {
      ast_error_frame(&err2, init,
        "default argument is not a subtype of the parameter type");
      errorframe_append(&err2, &err);
      errorframe_report(&err2, opt->check.errors);
      ok = false;
    }

    ast_free_unattached(type);

    if(!ok)
      ast_settype(init, ast_from(init, TK_ERRORTYPE));
  }

  return ok;
}

bool expr_field(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  AST_GET_CHILDREN(ast, id, type, init);
  ast_settype(ast, type);
  return true;
}

static bool expr_contained_in_recover(ast_t* ast, ast_t* expected_recover)
{
  token_id id = ast_id(ast);
  ast_t* def;
  ast_t* def_recover = NULL;
  while(true)
  {
    switch (id)
    {
      case TK_DOT:
      case TK_FLETREF:
      case TK_FVARREF:
      case TK_EMBEDREF:
        ast = ast_child(ast);
        id = ast_id(ast);
        continue;

      case TK_LETREF:
      case TK_VARREF:
      case TK_PARAMREF:
        def = (ast_t*)ast_data(ast);
        pony_assert( def != NULL );
        def_recover = ast_nearest(def, TK_RECOVER);
        return def_recover == expected_recover;

      case TK_REFERENCE:
        pony_assert(0);
        return false;

      case TK_THIS:
        return false;

      default:
        return false;
    }
  }
}


// Whether a receiver whose type is a viewpoint, written or behind a type
// alias, can be a tag. A viewpoint whose upper bound can't be computed can be.
static bool receiver_can_be_tag(pass_opt_t* opt, ast_t* type)
{
  ast_t* unfolded = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return false;

    type = unfolded;
  }

  bool can_be_tag = false;

  if(ast_id(type) == TK_ARROW)
  {
    ast_t* upper = viewpoint_upper(type, opt);

    // An alias on either side of the arrow can leave another arrow.
    while((upper != NULL) && (ast_id(upper) == TK_ARROW))
    {
      ast_t* next = viewpoint_upper(upper, opt);
      ast_free_unattached(upper);
      upper = next;
    }

    // A union or intersection upper bound counts as readable: field lookup
    // already rejects a receiver of either kind.
    if(upper == NULL)
      can_be_tag = true;
    else if(((ast_id(upper) == TK_NOMINAL) ||
      (ast_id(upper) == TK_TYPEPARAMREF)) && (type_cap(upper) == TK_TAG))
      can_be_tag = true;

    ast_free_unattached(upper);
  }

  ast_free_unattached(unfolded);
  return can_be_tag;
}

bool expr_fieldref(pass_opt_t* opt, ast_t* ast, ast_t* find, token_id tid)
{
  AST_GET_CHILDREN(ast, left, right);
  ast_t* l_type = ast_type(left);

  if(is_typecheck_error(l_type))
    return false;

  // A receiver typed as a viewpoint can be a tag, such as box->Z with Z an
  // iso. Any viewpoint of a val or tag field is that field's type, so the
  // check on the adapted field type below can't see such a receiver.
  if(receiver_can_be_tag(opt, l_type))
  {
    ast_error(opt->check.errors, ast, "can't read a field through %s",
      ast_print_type(l_type, opt->strtab));
    return false;
  }

  AST_GET_CHILDREN(find, id, f_type, init);

  f_type = typeparam_current(opt, f_type, ast);

  // Viewpoint adapted type of the field.
  ast_t* type = viewpoint_type(l_type, f_type, opt);

  if(ast_id(type) == TK_ARROW)
  {
    ast_t* upper = viewpoint_upper(type, opt);

    if(upper == NULL)
    {
      ast_error(opt->check.errors, ast, "can't read a field through %s",
        ast_print_type(l_type, opt->strtab));
      ast_free_unattached(type);
      ast_free_unattached(f_type);
      return false;
    }

    ast_free_unattached(upper);
  }

  // In a recover expression, we can access obj.field if field is sendable
  // and not being assigned to, even if obj isn't sendable.

  ast_t* nearest_recover = opt->check.frame->recover;
  if(nearest_recover != NULL && !expr_contained_in_recover(left, nearest_recover))
  {
    if(!sendable(type, opt))
    {
      if(!sendable(l_type, opt))
      {
        errorframe_t frame = NULL;
        ast_error_frame(&frame, ast, "can't access non-sendable field of "
            "non-sendable object inside of a recover expression");
        errorframe_report(&frame, opt->check.errors);
        ast_free_unattached(type);
        ast_free_unattached(f_type);
        return false;
      }
    }
    else
    {
      ast_t* parent = ast_parent(ast);
      ast_t* current = ast;
      while(ast_id(parent) != TK_RECOVER && ast_id(parent) != TK_ASSIGN)
      {
        current = parent;
        parent = ast_parent(parent);
      }
      if(ast_id(parent) == TK_ASSIGN && ast_childidx(parent, 1) != current)
      {
        errorframe_t frame = NULL;
        ast_error_frame(&frame, ast, "can't assign to field of non-sendable "
            "object inside of a recover expression");
        errorframe_report(&frame, opt->check.errors);
        ast_free_unattached(type);
        ast_free_unattached(f_type);
        return false;
      }
    }
  }

  // Set the unadapted field type.
  ast_settype(right, f_type);

  // Set the type so that it isn't free'd as unattached.
  ast_setid(ast, tid);
  ast_settype(ast, type);

  return true;
}

static bool report_unqualified_typeref_access_error(pass_opt_t* opt,
  ast_t* ast, ast_t* ref_def, const char* type_name)
{
  ast_t* parent = ast_parent(ast);

  if(parent == NULL)
    return false;

  token_id parent_id = ast_id(parent);
  const char* member_name = NULL;
  ast_t* err_node = parent;

  switch(parent_id)
  {
    case TK_QUALIFY:
      return false;

    case TK_DOT:
    case TK_TILDE:
    case TK_CHAIN:
    {
      if(ast_child(parent) != ast)
        return false;

      ast_t* right = ast_sibling(ast);

      if((right == NULL) || (ast_id(right) != TK_ID))
        return false;

      member_name = ast_name(right);
      break;
    }

    case TK_CALL:
      if(ast_child(parent) != ast)
        return false;

      member_name = stringtab(opt->strtab, "create");
      err_node = ast;
      break;

    default:
      member_name = stringtab(opt->strtab, "create");
      err_node = ast;
      break;
  }

  ast_t* member = lookup_member_def(ref_def, member_name);

  if(member == NULL)
  {
    ast_error(opt->check.errors, err_node,
      "couldn't find '%s' in '%s'", member_name, type_name);
    return true;
  }

  if((parent_id == TK_CHAIN) && (ast_id(member) == TK_NEW))
  {
    if(!lookup_check_private_method(opt, parent, ref_def, member_name, true))
      return true;

    ast_error(opt->check.errors, parent,
      "can't do method chaining on a constructor");
    return true;
  }

  return false;
}

bool expr_typeref(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_TYPEREF);
  AST_GET_CHILDREN(ast, module, id, typeargs);

  ast_t* type = ast_type(ast);
  if(type == NULL || (ast_id(type) == TK_INFERTYPE))
  {
    const char* name = ast_name(id);
    const char* module_name =
      (ast_id(module) != TK_NONE) ? ast_name(ast_child(module)) : NULL;
    ast_t* ref_def = (ast_t*)ast_data(ast);

    if(!lookup_check_private_type(opt, id, ref_def, name, true))
    {
      ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
      return false;
    }

    if(ast_id(typeargs) == TK_NONE)
    {
      if(ref_def != NULL)
      {
        switch(ast_id(ref_def))
        {
          case TK_PRIMITIVE:
          case TK_STRUCT:
          case TK_CLASS:
          case TK_ACTOR:
          {
            ast_t* def_typeparams = ast_childidx(ref_def, 1);

            if(ast_id(def_typeparams) == TK_TYPEPARAMS)
            {
              if(!defaults_supply_all_typeargs(def_typeparams, opt))
              {
                if(!report_unqualified_typeref_access_error(opt, ast, ref_def,
                  name))
                {
                  ast_error(opt->check.errors, ast,
                    "not enough type arguments");
                  ast_error_continue(opt->check.errors, def_typeparams,
                    "definition is here");
                  ast_error_continue(opt->check.errors, ast,
                    "type arguments are inferred only from the arguments"
                    " of a constructor call");
                }

                ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
                return false;
              }
            }

            break;
          }

          default:
            break;
        }
      }
    }

    // Assemble the type node from the module name and type name strings.
    type = type_sugar_args(ast, module_name, name, typeargs, opt);
    ast_settype(ast, type);

    if(is_typecheck_error(type))
      return false;

    // The reference already names its definition, which for inherited code
    // was found where the code is written. Looking the name up again here
    // would search the scope the code was copied into.
    if((ref_def != NULL) && (ast_id(type) == TK_NOMINAL) &&
      (ast_data(type) == NULL))
    {
      if(!names_nominal_def(opt, &type, ref_def, true))
      {
        ast_settype(ast, ast_from(type, TK_ERRORTYPE));
        return false;
      }
    }

    // Has to be valid.
    if(!expr_nominal(opt, &type))
    {
      ast_settype(ast, ast_from(type, TK_ERRORTYPE));
      return false;
    }
  }

  // Handle cases where we just want to transform a typeref for type purposes.
  if(ast_parent(ast) == NULL)
    return true;

  switch(ast_id(ast_parent(ast)))
  {
    case TK_QUALIFY:
    case TK_DOT:
    case TK_TILDE:
    case TK_CHAIN:
      break;

    case TK_CALL:
    {
      // Transform to a default constructor.
      ast_t* dot = ast_from(ast, TK_DOT);
      ast_add(dot, ast_from_string(ast, "create", opt->strtab));
      ast_swap(ast, dot);
      *astp = dot;
      ast_add(dot, ast);

      if(!expr_dot(opt, astp))
      {
        ast_settype(ast, ast_from(type, TK_ERRORTYPE));
        return false;
      }

      ast_t* ast = *astp;

      // If the default constructor has no parameters, transform to an apply
      // call.
      if((ast_id(ast) == TK_NEWREF) || (ast_id(ast) == TK_NEWBEREF))
      {
        type = ast_type(ast);

        if(is_typecheck_error(type))
          return false;

        pony_assert(ast_id(type) == TK_FUNTYPE);
        AST_GET_CHILDREN(type, cap, typeparams, params, result);

        if(ast_id(params) == TK_NONE)
        {
          // Add a call node.
          ast_t* call = ast_from(ast, TK_CALL);
          ast_add(call, ast_from(call, TK_NONE)); // Call partiality
          ast_add(call, ast_from(call, TK_NONE)); // Named
          ast_add(call, ast_from(call, TK_NONE)); // Positional
          ast_swap(ast, call);
          *astp = call;
          ast_add(call, ast);

          if(!expr_call(opt, &call))
          {
            ast_settype(ast, ast_from(type, TK_ERRORTYPE));
            return false;
          }

          // Add a dot node.
          ast_t* apply = ast_from(call, TK_DOT);
          ast_add(apply, ast_from_string(call, "apply", opt->strtab));
          ast_swap(call, apply);
          *astp = apply;
          ast_add(apply, call);

          if(!expr_dot(opt, &apply))
          {
            ast_settype(ast, ast_from(type, TK_ERRORTYPE));
            return false;
          }
        }
      }

      return true;
    }

    default:
    {
      // Transform to a default constructor.
      ast_t* dot = ast_from(ast, TK_DOT);
      ast_add(dot, ast_from_string(ast, "create", opt->strtab));
      ast_swap(ast, dot);
      ast_add(dot, ast);

      // Call the default constructor with no arguments.
      ast_t* call = ast_from(ast, TK_CALL);
      ast_swap(dot, call);
      ast_add(call, ast_from(ast, TK_NONE)); // Call partiality.
      ast_add(call, ast_from(ast, TK_NONE)); // Named args.
      ast_add(call, ast_from(ast, TK_NONE)); // Positional args.
      ast_add(call, dot);

      *astp = call;

      if(!expr_dot(opt, &dot))
      {
        ast_settype(ast, ast_from(type, TK_ERRORTYPE));
        return false;
      }

      if(!expr_call(opt, astp))
      {
        ast_settype(ast, ast_from(type, TK_ERRORTYPE));
        return false;
      }
      break;
    }
  }

  return true;
}

bool expr_dontcare(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_DONTCARE) || (ast_id(ast) == TK_DONTCAREREF));

  if(is_result_needed(ast, opt) && !is_legal_dontcare_read(ast))
  {
    ast_error(opt->check.errors, ast, "can't read from '_'");
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return false;
  }

  if(ast_id(ast) == TK_DONTCAREREF)
    ast_settype(ast, ast_from(ast, TK_DONTCARETYPE));

  return true;
}

bool expr_local(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  (void)ast;
  pony_assert(ast_type(ast) != NULL);

  return true;
}

// Returns type with cap tag and no ephemeral, recording the change at `pos`.
// Frees type unless it is attached.
static ast_t* replace_with_tag(ast_t* type, ast_t* pos)
{
  ast_t* tag_type = convert_cap_and_ephemeral(type, TK_TAG, TK_NONE,
    CAPENTRY_RECOVER_OUTER, pos);
  ast_free_unattached(type);
  return tag_type;
}

// Sets the type of a reference to a local or parameter. A reference that is
// the method's result is consumed automatically. `declared` is the type of
// the local or parameter as written, and `type` is the type at this
// reference, after any iftype narrowing or recover adjustment. Takes `type`
// when nothing owns it.
static bool set_reference_type(pass_opt_t* opt, ast_t* ast, ast_t* declared,
  ast_t* type)
{
  if(is_method_return(&opt->check, ast))
  {
    ast_t* r_type = consume_type(type, TK_NONE, false, NULL, opt);

    if(r_type == NULL)
    {
      // `consume_type` returns NULL for a type that can't be consumed, such
      // as an intersection of incompatible capabilities or an `iso^` type.
      // When the declared type can't be consumed either, the compiler rejects
      // the local's declaration or the assignment to it, and verify rejects
      // the parameter. Keep the unconsumed type so that one of those errors
      // is reported.
      ast_t* d_type = consume_type(declared, TK_NONE, false, NULL, opt);

      if(d_type == NULL)
      {
        ast_settype(ast, type);
        return true;
      }

      ast_free_unattached(d_type);
      ast_error(opt->check.errors, ast,
        "can't return this value: its type %s can't be consumed",
        ast_print_type(type, opt->strtab));
      ast_free_unattached(type);
      return false;
    }

    // consume_type can return its argument unchanged.
    if(r_type != type)
      ast_free_unattached(type);

    type = r_type;
  }

  ast_settype(ast, type);
  return true;
}

bool expr_localref(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_VARREF) || (ast_id(ast) == TK_LETREF));

  ast_t* def = (ast_t*)ast_data(ast);
  pony_assert(def != NULL);

  ast_t* type = ast_type(def);

  if(type != NULL && ast_id(type) == TK_INFERTYPE)
  {
    ast_error(opt->check.errors, ast, "cannot infer type of %s\n",
      ast_nice_name(ast_child(def)));
    ast_settype(def, ast_from(def, TK_ERRORTYPE));
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return false;
  }

  if(is_typecheck_error(type))
    return false;

  type = typeparam_current(opt, type, ast);

  if(!sendable(type, opt))
  {
    if(opt->check.frame->recover != NULL)
    {
      ast_t* def_recover = ast_nearest(def, TK_RECOVER);

      if(opt->check.frame->recover != def_recover)
      {
        ast_t* parent = ast_parent(ast);
        if((ast_id(parent) != TK_DOT) && (ast_id(parent) != TK_CHAIN))
          type = replace_with_tag(type, ast);

        if(ast_id(ast) == TK_VARREF)
        {
          ast_t* current = ast;
          while(ast_id(parent) != TK_RECOVER && ast_id(parent) != TK_ASSIGN)
          {
            current = parent;
            parent = ast_parent(parent);
          }
          if(ast_id(parent) == TK_ASSIGN && ast_childidx(parent, 1) != current)
          {
            ast_error(opt->check.errors, ast, "can't access a non-sendable "
              "local defined outside of a recover expression from within "
              "that recover epression");
            ast_error_continue(opt->check.errors, parent, "this would be "
              "possible if the local wasn't assigned to");
            ast_free_unattached(type);
            return false;
          }
        }
      }
    }
  }

  // Get the type of the local and attach it to our reference.
  return set_reference_type(opt, ast, ast_type(def), type);
}

bool expr_paramref(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_PARAMREF);

  ast_t* def = (ast_t*)ast_data(ast);
  pony_assert(def != NULL);

  ast_t* type = ast_type(def);

  if(is_typecheck_error(type))
    return false;

  type = typeparam_current(opt, type, ast);

  if(!sendable(type, opt) && (opt->check.frame->recover != NULL))
  {
    ast_t* parent = ast_parent(ast);
    if((ast_id(parent) != TK_DOT) && (ast_id(parent) != TK_CHAIN))
      type = replace_with_tag(type, ast);
  }

  // Get the type of the parameter and attach it to our reference.
  return set_reference_type(opt, ast, ast_type(def), type);
}

bool expr_addressof(pass_opt_t* opt, ast_t* ast)
{
  // Check if we're in an FFI call.
  ast_t* parent = ast_parent(ast);
  bool ok = false;

  if(ast_id(parent) == TK_SEQ)
  {
    parent = ast_parent(parent);

    if(ast_id(parent) == TK_POSITIONALARGS)
    {
      parent = ast_parent(parent);

      if(ast_id(parent) == TK_FFICALL)
        ok = true;
    }
  }

  if(!ok)
  {
    ast_error(opt->check.errors, ast,
      "the addressof operator can only be used for FFI arguments");
    return false;
  }

  ast_t* expr = ast_child(ast);

  switch(ast_id(expr))
  {
    case TK_FVARREF:
    case TK_VARREF:
    case TK_FUNREF:
    case TK_BEREF:
      break;

    case TK_FLETREF:
      ast_error(opt->check.errors, ast,
        "can't take the address of a let field");
      return false;

    case TK_EMBEDREF:
      ast_error(opt->check.errors, ast,
        "can't take the address of an embed field");
      return false;

    case TK_TUPLEELEMREF:
      ast_error(opt->check.errors, ast,
        "can't take the address of a tuple element");
      return false;

    case TK_LETREF:
      ast_error(opt->check.errors, ast,
        "can't take the address of a let local");
      return false;

    case TK_PARAMREF:
      ast_error(opt->check.errors, ast,
        "can't take the address of a function parameter");
      return false;

    default:
      ast_error(opt->check.errors, ast,
        "can only take the address of a local, field or method");
      return false;
  }

  ast_t* expr_type = ast_type(expr);

  if(is_typecheck_error(expr_type))
    return false;

  ast_t* type = NULL;

  switch(ast_id(expr))
  {
    case TK_FUNREF:
    case TK_BEREF:
    {
      if(!method_check_type_params(opt, &expr))
        return false;

      AST_GET_CHILDREN(expr, receiver, method);
      if(ast_id(receiver) == ast_id(expr))
        AST_GET_CHILDREN_NO_DECL(receiver, receiver, method);

      deferred_reification_t* def = lookup(opt, expr, ast_type(receiver),
        ast_name(method));
      pony_assert((ast_id(def->ast) == TK_FUN) || (ast_id(def->ast) == TK_BE));

      ast_t* r_def = deferred_reify_method_def(def, def->ast, opt);

      // Set the type to a bare lambda type equivalent to the function type.
      bool bare = ast_id(ast_child(r_def)) == TK_AT;

      // The function's first parameter has the receiver's type, so that type
      // must allow a call to the method.
      if(!bare && !check_method_ref_receiver(opt, ast, expr))
      {
        ast_free_unattached(r_def);
        deferred_reify_free(def);
        return false;
      }

      ast_t* params = ast_childidx(r_def, 3);
      ast_t* result = ast_sibling(params);
      ast_t* partial = ast_sibling(result);

      ast_t* lambdatype_params = ast_from(params, TK_NONE);
      if(ast_id(params) != TK_NONE)
      {
        ast_setid(lambdatype_params, TK_PARAMS);
        ast_t* param = ast_child(params);
        while(param != NULL)
        {
          ast_t* param_type = ast_childidx(param, 1);
          ast_append(lambdatype_params, param_type);
          param = ast_sibling(param);
        }
      }

      if(!bare)
      {
        ast_setid(lambdatype_params, TK_PARAMS);
        ast_t* receiver_type = ast_type(receiver);

        // In a box method, `this` and the fields read through it have types
        // that view through `this`. A bare function's parameter can't refer to
        // a receiver, so view them through the method's receiver capability.
        if(type_contains_thistype(receiver_type))
        {
          ast_t* this_cap = ast_from(receiver_type,
            cap_for_this(&opt->check));
          receiver_type = viewpoint_replacethis(receiver_type, this_cap, true,
            opt);
          ast_free_unattached(this_cap);
        }

        ast_add(lambdatype_params, receiver_type);
      }

      BUILD_NO_DECL(type, expr_type,
        NODE(TK_BARELAMBDATYPE,
          NONE // receiver cap
          NONE // id
          NONE // type parameters
          TREE(lambdatype_params)
          TREE(result)
          TREE(partial)
          NODE(TK_VAL) // object cap
          NONE)); // object cap mod

      ast_free_unattached(r_def);
      deferred_reify_free(def);

      if(!ast_passes_subtree(&type, opt, PASS_EXPR))
        return false;

      break;
    }

    default:
      // Set the type to Pointer[ast_type(expr)].
      type = type_pointer_to(opt, expr_type);
      break;
  }

  ast_settype(ast, type);
  return true;
}

bool expr_digestof(pass_opt_t* opt, ast_t* ast)
{
  ast_t* expr = ast_child(ast);

  switch(ast_id(expr))
  {
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    case TK_TUPLEELEMREF:
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
    case TK_THIS:
      break;

    default:
      ast_error(opt->check.errors, ast,
        "can only get the digest of a field, local, parameter or this");
      return false;
  }

  // Set the type to USize.
  ast_t* type = type_builtin(opt, expr, "USize");
  ast_settype(ast, type);
  return true;
}

bool expr_this(pass_opt_t* opt, ast_t* ast)
{
  if(opt->check.frame->def_arg != NULL)
  {
    ast_error(opt->check.errors, ast,
      "can't reference 'this' in a default argument");
    return false;
  }

  if(ast_id(ast_child(opt->check.frame->method)) == TK_AT)
  {
    ast_error(opt->check.errors, ast,
      "can't reference 'this' in a bare method");
    return false;
  }

  token_id cap = cap_for_this(&opt->check);

  if(!cap_sendable(cap) && (opt->check.frame->recover != NULL))
  {
    ast_t* parent = ast_parent(ast);
    if((ast_id(parent) != TK_DOT) && (ast_id(parent) != TK_CHAIN))
      cap = TK_TAG;
  }

  bool make_arrow = false;

  if(cap == TK_BOX)
  {
    cap = TK_REF;
    make_arrow = true;
  }

  ast_t* type = type_for_this(opt, ast, cap, TK_NONE);

  if(make_arrow)
  {
    BUILD(arrow, ast, NODE(TK_ARROW, NODE(TK_THISTYPE) TREE(type)));
    type = arrow;
  }

  // Get the nominal type, which may be the right side of an arrow type.
  ast_t* nominal;
  bool arrow;

  if(ast_id(type) == TK_NOMINAL)
  {
    nominal = type;
    arrow = false;
  } else {
    nominal = ast_childidx(type, 1);
    arrow = true;
  }

  ast_t* typeargs = ast_childidx(nominal, 2);
  ast_t* typearg = ast_child(typeargs);

  while(typearg != NULL)
  {
    if(!expr_nominal(opt, &typearg))
    {
      ast_error(opt->check.errors, ast, "couldn't create a type for 'this'");
      ast_free(type);
      return false;
    }

    typearg = ast_sibling(typearg);
  }

  // The class is the frame's type; looking its name up from here could find
  // a method type parameter with the same name.
  if((ast_data(nominal) == NULL) &&
    !names_nominal_def(opt, &nominal, opt->check.frame->type, true))
  {
    ast_error(opt->check.errors, ast, "couldn't create a type for 'this'");
    ast_free(type);
    return false;
  }

  if(!expr_nominal(opt, &nominal))
  {
    ast_error(opt->check.errors, ast, "couldn't create a type for 'this'");
    ast_free(type);
    return false;
  }

  // Handle cases in constructors where the type is incomplete (not all fields
  // have been defined yet); in these cases, we consider `this` to be a tag,
  // But if we're using it for accessing a field, we can allow the normal refcap
  // because if the field is defined, we're allowed to read it and if it's
  // undefined we'll be allowed to write to it to finish defining it.
  // The AST_FLAG_INCOMPLETE flag is set during the refer pass.
  if(ast_checkflag(ast, AST_FLAG_INCOMPLETE))
  {
    bool incomplete_ok = false;

    // We consider it to be okay to be incomplete if on the left side of a dot,
    // where the dot points to a field reference.
    ast_t* parent = ast_parent(ast);
    if((ast_id(parent) == TK_DOT) && (ast_child(parent) == ast))
    {
      ast_t* def = (ast_t*)ast_data(parent);
      pony_assert(def != NULL);

      switch(ast_id(def))
      {
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED: incomplete_ok = true; break;
        default: {}
      }
    }

    // If it's not considered okay to be incomplete, set the refcap to TK_TAG.
    if(!incomplete_ok)
    {
      ast_t* tag_type = set_start_cap_and_ephemeral(nominal, TK_TAG, TK_NONE);
      ast_setflag(tag_type, AST_FLAG_INCOMPLETE);
      ast_replace(&nominal, tag_type);
    }
  }

  if(arrow)
    type = ast_parent(nominal);
  else
    type = nominal;

  ast_settype(ast, type);
  return true;
}

bool expr_tuple(pass_opt_t* opt, ast_t* ast)
{
  ast_t* child = ast_child(ast);
  ast_t* type;

  if(ast_sibling(child) == NULL)
  {
    type = ast_type(child);
  } else {
    type = ast_from(ast, TK_TUPLETYPE);

    // A tuple can't contain an expression that jumps away with no value. Check
    // every child up front: the literal short-circuit below returns before the
    // type-building loop visits later children, so an earlier literal element
    // would otherwise hide a later jumps-away element.
    for(ast_t* c = child; c != NULL; c = ast_sibling(c))
    {
      if(ast_checkflag(c, AST_FLAG_JUMPS_AWAY))
      {
        ast_error(opt->check.errors, c,
          "a tuple can't contain an expression that jumps away with no value");
        return false;
      }
    }

    while(child != NULL)
    {
      ast_t* c_type = ast_type(child);

      if((c_type == NULL) || (ast_id(c_type) == TK_ERRORTYPE))
        return false;

      if(is_type_literal(c_type))
      {
        // At least one tuple member is literal, so whole tuple is
        ast_free(type);
        make_literal_type(ast);
        return true;
      }

      ast_append(type, c_type);
      child = ast_sibling(child);
    }
  }

  ast_settype(ast, type);
  return true;
}

bool expr_nominal(pass_opt_t* opt, ast_t** astp)
{
  // Resolve type aliases and typeparam references.
  if(!names_nominal(opt, *astp, astp, true))
    return false;

  ast_t* ast = *astp;

  switch(ast_id(ast))
  {
    case TK_TYPEPARAMREF:
      return flatten_typeparamref(opt, ast) == AST_OK;

    case TK_TYPEALIASREF:
      // Constraint checking is handled by names_typealias(expr=true) for
      // the direct-call paths (expr_typeref, expr_this), and by pass_expr
      // for nodes created during the names pass. Keep the alias in place.
      return true;

    case TK_NOMINAL:
      break;

    default:
      return true;
  }

  // If still nominal, check constraints.
  ast_t* def = (ast_t*)ast_data(ast);

  if(def == NULL)
    return false;

  // Special case: don't check the constraint of a Pointer or an Array. These
  // builtin types have no contraint on their type parameter, and it is safe
  // to bind a struct as a type argument (which is not safe on any user defined
  // type, as that type might then be used for pattern matching).
  if(is_pointer(ast) || is_literal(ast, "Array"))
    return true;

  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(ast, 2);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  if(is_nullable_pointer(ast))
  {
    // NullablePointer[A] must be bound to a struct.
    pony_assert(ast_childcount(typeargs) == 1);
    ast_t* typeparam = ast_child(typeparams);
    ast_t* typearg = ast_child(typeargs);
    bool ok = false;

    switch(ast_id(typearg))
    {
      case TK_NOMINAL:
      {
        ast_t* def = (ast_t*)ast_data(typearg);

        ok = (def != NULL) && (ast_id(def) == TK_STRUCT);
        break;
      }

      case TK_TYPEPARAMREF:
      {
        ast_t* def = (ast_t*)ast_data(typearg);

        ok = (def != NULL) && (def == typeparam);
        break;
      }

      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(typearg);

        if(unfolded != NULL)
        {
          if(ast_id(unfolded) == TK_NOMINAL)
          {
            ast_t* def = (ast_t*)ast_data(unfolded);
            ok = (def != NULL) && (ast_id(def) == TK_STRUCT);
          }

          ast_free_unattached(unfolded);
        }
        break;
      }

      default: {}
    }

    if(!ok)
    {
      ast_error(opt->check.errors, ast,
        "%s is not allowed: "
        "the type argument to NullablePointer must be a struct",
        ast_print_type(ast, opt->strtab));

      return false;
    }

    return true;
  }

  return check_constraints(typeargs, typeparams, typeargs, true, opt);
}

static bool check_iftype_return(pass_opt_t* opt, ast_t* iftype_set,
  ast_t* return_type)
{
  pony_assert(ast_id(iftype_set) == TK_IFTYPE_SET);
  AST_GET_CHILDREN(iftype_set, left_control, right);
  AST_GET_CHILDREN(left_control, sub, super, left);

  if(!ast_checkflag(left, AST_FLAG_JUMPS_AWAY))
  {
    ast_t* left_type = ast_type(left);
    if(is_typecheck_error(left_type))
      return false;

    ast_t* typeparam_store = typeparam_narrowing_store(left_control);
    if(ast_id(typeparam_store) == TK_NONE)
      return false;

    ast_t* narrowed = ast_dup(return_type);
    if(!typeparam_narrow(narrowed, typeparam_store))
    {
      ast_free_unattached(narrowed);
      return false;
    }

    bool ok = is_subtype(left_type, narrowed, NULL, opt);

    if(!ok)
    {
      ast_t* left_last = ast_childlast(left);
      if(ast_id(left_last) == TK_IFTYPE_SET)
      {
        ok = check_iftype_return(opt, left_last, narrowed);
        if(ok)
        {
          ast_settype(left_last, ast_dup(narrowed));
          ast_settype(left, ast_dup(narrowed));
        }
      }
    }

    ast_free_unattached(narrowed);
    if(!ok)
      return false;
  }

  if(!ast_checkflag(right, AST_FLAG_JUMPS_AWAY))
  {
    if(ast_id(right) == TK_IFTYPE_SET)
    {
      bool rok = check_iftype_return(opt, right, return_type);
      if(rok)
        ast_settype(right, ast_dup(return_type));
      return rok;
    }

    ast_t* right_type = ast_type(right);
    if(is_typecheck_error(right_type))
      return false;
    return is_subtype(right_type, return_type, NULL, opt);
  }

  return true;
}

static bool check_return_type(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, cap, id, typeparams, params, type, guard, can_error,
    body);

  // The last statement is an error, and we've already checked any return
  // expressions in the method.
  if(ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
    return true;

  ast_t* body_type = ast_type(body);
  if(is_typecheck_error(body_type))
    return false;

  // If it's a compiler intrinsic, ignore it.
  if(ast_id(body_type) == TK_COMPILE_INTRINSIC)
    return true;

  bool ok = true;

  errorframe_t info = NULL;
  if(!is_subtype(body_type, type, &info, opt))
  {
    ast_t* last = ast_childlast(body);

    if(ast_id(last) == TK_IFTYPE_SET)
    {
      ok = check_iftype_return(opt, last, type);
      if(ok)
      {
        // Override the union type that expr_iftype computed from the branch
        // types. Codegen reifies ast_type to decide boxing/unboxing; leaving
        // the concrete union causes gen_assign_cast to miscast machine words.
        ast_settype(last, ast_dup(type));
        ast_settype(body, ast_dup(type));
      }
    }
    else
      ok = false;

    if(!ok)
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, last, "function body isn't the result type");
      ast_error_frame(&frame, type, "function return type: %s",
        ast_print_type(type, opt->strtab));
      ast_error_frame(&frame, body_type, "function body type: %s",
        ast_print_type(body_type, opt->strtab));
      errorframe_append(&frame, &info);
      errorframe_report(&frame, opt->check.errors);
    }
  }
  return ok;
}

bool expr_fun(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, cap, id, typeparams, params, type, guard, can_error,
    body);

  if(ast_id(body) == TK_NONE)
    return true;

  if(!coerce_literals(&body, type, opt))
    return false;

  switch(ast_id(ast))
  {
    case TK_NEW:
    {
      bool ok = true;

      if(is_machine_word(type))
      {
        if(!check_return_type(opt, ast))
         ok = false;
      }

      return ok;
    }

    case TK_FUN:
      return check_return_type(opt, ast);

    default: {}
  }

  return true;
}

bool expr_compile_intrinsic(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  ast_settype(ast, ast_from(ast, TK_COMPILE_INTRINSIC));
  return true;
}
