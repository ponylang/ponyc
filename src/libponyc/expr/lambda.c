#include "lambda.h"
#include "infer.h"
#include "literal.h"
#include "reference.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/printbuf.h"
#include "../pass/expr.h"
#include "../pass/flatten.h"
#include "../pass/names.h"
#include "../pass/pass.h"
#include "../pass/refer.h"
#include "../pass/scope.h"
#include "../pass/sugar.h"
#include "../pass/syntax.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/reify.h"
#include "../type/lookup.h"
#include "../type/sanitise.h"
#include "../pass/traits.h"
#include "../pkg/program.h"
#include "../type/subtype.h"
#include "../type/guard.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/union_fold.h"
#include "../type/viewpoint.h"
#include "../pkg/ifdef.h"
#include "../pkg/package.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// The internal annotation on the object literal a lambda becomes when all the
// lambda's types are written.
#define TYPED_LAMBDA_ANNOTATION "ponyint_typed_lambda"

// The internal annotations on a literal when a bare eq or ne, written where
// the literal is, names a variable the literal could capture.
#define SITE_EQ_VARIABLE_ANNOTATION "ponyint_site_eq_variable"
#define SITE_NE_VARIABLE_ANNOTATION "ponyint_site_ne_variable"


const char* literal_consume_path(pass_opt_t* opt, ast_t* term, ast_t** root)
{
  switch(ast_id(term))
  {
    case TK_REFERENCE:
      *root = ast_child(term);
      return ast_nice_name(*root);

    case TK_DOT:
    {
      AST_GET_CHILDREN(term, left, right);

      if(ast_id(right) != TK_ID)
        return NULL;

      const char* prefix = literal_consume_path(opt, left, root);

      if(prefix == NULL)
        return NULL;

      const char* field = ast_name(right);
      size_t len = strlen(prefix) + strlen(field) + 2;
      char* buf = (char*)ponyint_pool_alloc_size(len);
      snprintf(buf, len, "%s.%s", prefix, field);
      const char* path = stringtab(opt->strtab, buf);
      ponyint_pool_free_size(len, buf);
      return path;
    }

    default:
      return NULL;
  }
}


bool is_literal_field_def(ast_t* def)
{
  if(def == NULL)
    return false;

  token_id id = ast_id(def);

  if(id == TK_LAMBDACAPTURE)
    return true;

  if((id != TK_FVAR) && (id != TK_FLET) && (id != TK_EMBED))
    return false;

  ast_t* members = ast_parent(def);
  return (members != NULL) && (ast_parent(members) != NULL) &&
    (ast_id(ast_parent(members)) == TK_OBJECT);
}


ast_t* literal_field_for_decl(pass_opt_t* opt, ast_t* decl)
{
  if(decl == NULL)
    return NULL;

  if(is_literal_field_def(decl))
    return decl;

  if(((ast_id(decl) == TK_LET) || (ast_id(decl) == TK_VAR)) &&
    ast_has_annotation(decl, LITERAL_FIELD_BINDING_ANNOTATION, opt->strtab))
    return (ast_t*)ast_data(decl);

  return NULL;
}


void expr_assign_literal_field_type(pass_opt_t* opt, ast_t* assign_ast)
{
  pony_assert(ast_id(assign_ast) == TK_ASSIGN);
  AST_GET_CHILDREN(assign_ast, left, right);
  ast_t* l_type = ast_type(left);

  if(((ast_id(left) != TK_VAR) && (ast_id(left) != TK_LET)) ||
    (l_type == NULL) ||
    (ast_id(l_type) != TK_INFERTYPE) ||
    (ast_id(right) != TK_CONSUME) ||
    !ast_has_annotation(left, LITERAL_FIELD_BINDING_ANNOTATION, opt->strtab))
    return;

  ast_t* consumed = ast_sibling(ast_child(right));
  ast_t* tmp_type = (consumed != NULL) ? ast_type(consumed) : NULL;

  if((tmp_type == NULL) || is_typecheck_error(tmp_type))
    return;

  ast_t* exact = ast_dup(tmp_type);
  set_local_type(left, exact);
  // The local stands for a literal field, and the source gives a type for
  // every field, so the local doesn't get AST_FLAG_INFERRED_TYPE.
  ast_t* speced_type = ast_childidx(left, 1);
  pony_assert(ast_id(speced_type) == TK_NONE);
  ast_replace(&speced_type, exact);
}


static void strip_internal_annotation(ast_t** annotationp, const char* name,
  strtable_t* strtab)
{
  ast_t* annotation = *annotationp;

  if((annotation == NULL) || (ast_id(annotation) != TK_ANNOTATION))
    return;

  const char* target = stringtab(strtab, name);

  for(ast_t* elem = ast_child(annotation); elem != NULL; )
  {
    ast_t* next = ast_sibling(elem);

    if(ast_name(elem) == target)
      ast_remove(elem);

    elem = next;
  }

  if(ast_child(annotation) == NULL)
  {
    ast_free_unattached(annotation);
    *annotationp = NULL;
  }
}


#define CAPTURE_TYPE_HELP \
  "you can write the type of a lambda's capture, as in `{()(x: T = x) => " \
  "...}`, or the type of a field in an object literal that isn't an actor, " \
  "as in `let x: T = x`"

// Reports that `capture`, whose type is `type`, can't be a field of the
// literal's class, and returns NULL. `fault` is as for
// typeparam_write_outside.
static ast_t* capture_type_unwritable(pass_opt_t* opt, ast_t* capture,
  ast_t* type, const leaving_fault_t* fault)
{
  const char* type_text = ast_print_type(type, opt->strtab);

  if(leaving_type_undecided(fault))
  {
    errorframe_t frame = NULL;
    leaving_error_undecided(opt, &frame, capture, fault);
    ast_error_frame(&frame, capture,
      "this value can't be captured: the class built for the lambda, object "
      "literal, or partial application is defined outside the enclosing "
      "iftype, and ponyc can't tell which type the value has there");
    ast_error_frame(&frame, capture, CAPTURE_TYPE_HELP);
    ast_error_frame(&frame, capture, UNKNOWN_TYPE_HELP);
    errorframe_report(&frame, opt->check.errors);
    return NULL;
  }

  if(fault->reason == LEAVING_TOO_LARGE)
  {
    ast_error(opt->check.errors, capture,
      "this value of type %s can't be captured: the class built for the "
      "lambda, object literal, or partial application is defined outside the "
      "enclosing iftype, and the type that the value has there is too large to "
      "work out: %s", type_text, fault->limit);
    ast_error_continue(opt->check.errors, capture, CAPTURE_TYPE_HELP);
    ast_error_continue(opt->check.errors, capture, UNKNOWN_TYPE_HELP);
    return NULL;
  }

  ast_error(opt->check.errors, capture,
    "this value can't be captured: the class built for the lambda, object "
    "literal, or partial application is defined outside the enclosing "
    "iftype, and there the value's type, %s, has a type argument outside "
    "its constraint", type_text);
  return NULL;
}

static bool type_args_contain_thistype(ast_t* type)
{
  if(ast_id(type) == TK_TYPEARGS)
    return type_contains_thistype(type);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(type_args_contain_thistype(child))
      return true;
  }

  return false;
}

// The type of a value of type `type` that a literal captures in the current
// method, before the value is aliased. The caller owns it, and has to mark what
// it makes from it (mark_enclosing_this). In the literal's class, `this` is the
// literal, and a `this` in this type is the current method's.
//
// If the current method is itself one of a literal, a `this` takes the
// capability of the receiver, box, which gives a supertype. If each literal in a
// nest of them kept its own `this`, the innermost one would be compiled for
// every combination of their capabilities. A `this` in a type argument stays,
// because the type would be a different one.
static ast_t* captured_through_this(pass_opt_t* opt, ast_t* type)
{
  ast_t* entity = opt->check.frame->type;

  if((entity != NULL) && ast_checkflag(entity, AST_FLAG_OBJECT_LITERAL) &&
    type_contains_thistype(type) && !type_args_contain_thistype(type))
    return viewpoint_this_as_receiver(type, opt);

  return ast_dup(type);
}

static bool contains_this(ast_t* ast, bool enclosing_only)
{
  if(ast == NULL)
    return false;

  switch(ast_id(ast))
  {
    case TK_CAPENTRY:
    case TK_VIEWMODS:
      return false;

    case TK_THISTYPE:
      return !enclosing_only || ast_checkflag(ast, AST_FLAG_ENCLOSING_THIS);

    default:
      break;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(contains_this(child, enclosing_only))
      return true;
  }

  return false;
}

static ast_t* simplify_this_with_mode(ast_t* type, bool enclosing_only,
  pass_opt_t* opt)
{
  bool saved_comparing = opt->check.comparing_methods;

  if(enclosing_only)
    opt->check.comparing_methods = true;

  ast_t* simp = viewpoint_simplify_in_type(type, opt);
  opt->check.comparing_methods = saved_comparing;
  return simp;
}

#define DEAD_THIS_ALIAS_UNFOLD_BUDGET 64

static ast_t* drop_dead_this_aliases_impl(ast_t* type, bool enclosing_only,
  size_t* budget, pass_opt_t* opt);

static ast_t* drop_dead_this_aliases_children(ast_t* type, bool enclosing_only,
  size_t* budget, pass_opt_t* opt)
{
  ast_t* copy = NULL;
  ast_t* dst = NULL;
  size_t idx = 0;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child), idx++)
  {
    ast_t* simp = drop_dead_this_aliases_impl(child, enclosing_only, budget,
      opt);

    if(simp != child)
    {
      if(copy == NULL)
      {
        copy = ast_dup(type);
        dst = ast_childidx(copy, idx);
      }

      ast_t* slot = dst;
      ast_replace(&slot, simp);
      dst = ast_sibling(slot);
    } else if(dst != NULL) {
      dst = ast_sibling(dst);
    }
  }

  return (copy != NULL) ? copy : type;
}

static bool alias_retains_unmodified_this_arg(ast_t* ref, bool enclosing_only)
{
  if((type_cap(ref) != TK_NONE) || (type_eph(ref) != TK_NONE))
    return false;

  ast_t* typeargs = ast_childidx(ref, 1);

  if(ast_id(typeargs) != TK_TYPEARGS)
    return false;

  for(ast_t* arg = ast_child(typeargs); arg != NULL; arg = ast_sibling(arg))
  {
    if(!contains_this(arg, enclosing_only))
      continue;

    alias_paths_t paths = 0;
    bool ref_modified = false;

    if(typealias_typearg_paths(typeargs, arg, &paths, &ref_modified) &&
      !ref_modified &&
      (alias_paths_without(paths,
        ALIAS_PATH_MODIFIED | ALIAS_PATH_ARROW_LEFT) != 0))
      return true;
  }

  return false;
}

static ast_t* try_drop_alias_this(ast_t* cur, bool enclosing_only,
  size_t* budget, pass_opt_t* opt)
{
  if(*budget == 0)
    return NULL;

  ast_t* def = (ast_t*)ast_data(cur);

  if((def == NULL) || (ast_id(def) != TK_TYPE) ||
    typealias_is_recursive(def) ||
    !contains_this(ast_childidx(cur, 1), enclosing_only) ||
    alias_retains_unmodified_this_arg(cur, enclosing_only))
    return NULL;

  (*budget)--;
  unfold_scope_begin();
  ast_t* unfolded = typealias_unfold_keep_recursive(cur);
  ast_t* result = NULL;

  if((unfolded != NULL) && !is_typecheck_error(unfolded))
  {
    ast_t* simp = simplify_this_with_mode(unfolded, enclosing_only, opt);

    if(simp != unfolded)
    {
      ast_free_unattached(unfolded);
      unfolded = simp;
    }

    ast_t* rec = drop_dead_this_aliases_impl(unfolded, enclosing_only, budget,
      opt);

    if(rec != unfolded)
    {
      ast_free_unattached(unfolded);
      unfolded = rec;
    }

    if(!contains_this(unfolded, enclosing_only))
    {
      result = unfolded;
      unfolded = NULL;
    }
  }

  ast_free_unattached(unfolded);
  unfold_scope_end();
  return result;
}

// Unfolds non-recursive type aliases whose `this->` arguments are discarded or
// simplified away, avoiding dead `$This` parameters on anonymous types.
// Returns `type` unchanged if nothing changed, or a new AST owned by the
// caller.
static ast_t* drop_dead_this_aliases_impl(ast_t* type, bool enclosing_only,
  size_t* budget, pass_opt_t* opt)
{
  if((type == NULL) || !contains_this(type, enclosing_only))
    return type;

  switch(ast_id(type))
  {
    case TK_CAPENTRY:
    case TK_VIEWMODS:
    case TK_VIEWCTX:
      return type;

    case TK_ISECTTYPE:
    {
      bool saved_isect = opt->check.in_isect_norm;
      bool set_isect = !saved_isect &&
        viewpoint_entity_has_restricted_this(opt);

      if(set_isect)
        opt->check.in_isect_norm = true;

      ast_t* res = drop_dead_this_aliases_children(type, enclosing_only,
        budget, opt);

      if(set_isect)
        opt->check.in_isect_norm = saved_isect;

      return res;
    }

    case TK_TYPEALIASREF:
    {
      bool saved_isect = opt->check.in_isect_norm;
      bool set_isect = !saved_isect &&
        viewpoint_entity_has_restricted_this(opt) &&
        typealias_contains_isect(type);

      if(set_isect)
        opt->check.in_isect_norm = true;

      ast_t* cur = drop_dead_this_aliases_children(type, enclosing_only,
        budget, opt);
      ast_t* dropped = try_drop_alias_this(cur, enclosing_only, budget, opt);

      if(set_isect)
        opt->check.in_isect_norm = saved_isect;

      if(dropped != NULL)
      {
        if(cur != type)
          ast_free_unattached(cur);

        return dropped;
      }

      return cur;
    }

    case TK_ARROW:
    {
      ast_t* cur = drop_dead_this_aliases_children(type, enclosing_only,
        budget, opt);

      if(cur != type)
      {
        ast_t* simp = simplify_this_with_mode(cur, enclosing_only, opt);

        if(simp != cur)
        {
          if(!contains_this(simp, enclosing_only))
          {
            ast_free_unattached(cur);
            return simp;
          }

          ast_free_unattached(simp);
        }
      }

      return cur;
    }

    default:
      return drop_dead_this_aliases_children(type, enclosing_only, budget, opt);
  }
}

static ast_t* drop_dead_this_aliases(ast_t* type, bool enclosing_only,
  pass_opt_t* opt)
{
  size_t budget = DEAD_THIS_ALIAS_UNFOLD_BUDGET;
  return drop_dead_this_aliases_impl(type, enclosing_only, &budget, opt);
}

static void simplify_this_viewpoints(ast_t** typep, pass_opt_t* opt)
{
  ast_t* cleaned = drop_dead_this_aliases(*typep, false, opt);

  if(cleaned != *typep)
  {
    ast_free_unattached(*typep);
    *typep = cleaned;
  }

  if(!viewpoint_may_simplify_in_scope(opt))
    return;

  ast_t* simplified = viewpoint_simplify_in_type(*typep, opt);

  if(simplified != *typep)
  {
    ast_free_unattached(*typep);
    *typep = simplified;
  }
}

// The type that a literal's class gives to a captured value of type `type`,
// which is one that the class can name. The caller owns the result.
static ast_t* captured_alias(pass_opt_t* opt, ast_t* type)
{
  ast_t* seen = captured_through_this(opt, type);
  ast_t* a_type = alias_held(seen, opt);

  if(a_type != seen)
    ast_free_unattached(seen);

  return a_type;
}

ast_t* captured_value_type(pass_opt_t* opt, ast_t* type, ast_t* scope,
  leaving_fault_t* fault)
{
  ast_t* a_type = captured_alias(opt, type);

  if(is_typecheck_error(a_type))
    return a_type;

  // The field is in the literal's class, outside every iftype.
  ast_t* written = typeparam_write_for_literal(opt, a_type, scope, fault);
  ast_free_unattached(a_type);

  if((written != NULL) && !is_typecheck_error(written))
    simplify_this_viewpoints(&written, opt);

  return written;
}

// For an enclosing-type field definition, return the aliased type as seen
// through `this` in the current method (viewpoint-adapted). For a local,
// parameter, or earlier literal field/capture, return its aliased type,
// written for the literal's class, which is outside every iftype
// (typeparam_write_for_literal). Inside a recover, a local or parameter from
// outside it with a non-sendable type is a tag (reads_outer_non_sendable);
// earlier literal fields/captures keep their type so expr_localref rejects
// them like named-class fields. `scope` is where the literal is written.
static ast_t* capture_type(pass_opt_t* opt, ast_t* capture, ast_t* def,
  ast_t* scope)
{
  switch(ast_id(def))
  {
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      if(!is_literal_field_def(def))
      {
        token_id cap = cap_for_this(&opt->check);
        leaving_fault_t fault = LEAVING_FAULT_NONE;
        ast_t* f_type = typeparam_write_for_literal(opt, ast_type(def),
          scope, &fault);

        if(f_type == NULL)
          return capture_type_unwritable(opt, capture, ast_type(def),
            &fault);

        // As in a read of the field, before the viewpoint changes the members.
        ast_t* held = fold_as_held(f_type, NULL, opt);

        if(held != f_type)
        {
          ast_free_unattached(f_type);
          f_type = held;
        }

        // In a box method, a field is read through `this->` (expr_this).
        BUILD(cap_ast, f_type, NODE((cap == TK_BOX) ? TK_THISTYPE : cap));
        ast_t* adapted = viewpoint_type(cap_ast, f_type, opt);
        ast_free_unattached(cap_ast);
        ast_free_unattached(f_type);

        if(adapted == NULL)
          return NULL;

        if(!viewpoint_can_be_read(adapted, opt))
        {
          ast_t* this_type = type_for_this(opt, capture, cap, TK_NONE);
          ast_error(opt->check.errors, capture,
            "can't read a field through %s",
            ast_print_type(this_type, opt->strtab));
          ast_free_unattached(this_type);
          ast_free_unattached(adapted);
          return NULL;
        }

        // In a class's `_final`, a captured field gets the type, and the
        // errors, that a read of that field on `this` gets there.
        if(final_restricts_this(opt))
        {
          const char* name = ast_name(ast_child(def));

          if(ast_id(def) == TK_EMBED)
          {
            ast_error(opt->check.errors, capture,
              "in a class's _final, a lambda or object literal can't capture "
              "the embed field '%s'; capture the field you need from it "
              "instead, as in {()(x = %s.x) => ...}", name, name);
            ast_free_unattached(adapted);
            return NULL;
          }

          adapted = final_field_read_type(opt, capture, name, ast_type(def),
            adapted);

          if(adapted == NULL)
            return NULL;
        }

        if(!is_typecheck_error(adapted))
          simplify_this_viewpoints(&adapted, opt);

        ast_t* result = captured_alias(opt, adapted);
        ast_free_unattached(adapted);

        if((result != NULL) && !is_typecheck_error(result))
          simplify_this_viewpoints(&result, opt);

        return result;
      }
      // A literal-owned earlier field takes the general path below.
      // fallthrough

    default:
    {
      ast_t* type = ast_type(def);

      if((type != NULL) && (ast_id(type) == TK_INFERTYPE))
      {
        ast_error(opt->check.errors, capture, "cannot infer type of %s",
          ast_nice_name(ast_child(def)));
        ast_settype(def, ast_from(def, TK_ERRORTYPE));
        return NULL;
      }

      if(is_typecheck_error(type))
        return NULL;

      leaving_fault_t fault = LEAVING_FAULT_NONE;
      ast_t* written = typeparam_write_for_literal(opt, type, scope,
        &fault);

      if(written == NULL)
        return capture_type_unwritable(opt, capture, type, &fault);

      simplify_this_viewpoints(&written, opt);

      ast_t* result = captured_alias(opt, written);
      ast_free_unattached(written);

      if((literal_field_for_decl(opt, def) == NULL) &&
        reads_outer_non_sendable(opt, def, result))
      {
        result = recover_outer_tag(opt, result, capture);

        if(result == NULL)
          return NULL;
      }

      if((result != NULL) && !is_typecheck_error(result))
        simplify_this_viewpoints(&result, opt);

      return result;
    }
  }
}


bool is_capturable_def(ast_t* def)
{
  switch(ast_id(def))
  {
    case TK_PARAM:
    case TK_VAR:
    case TK_LET:
    case TK_MATCH_CAPTURE:
    case TK_LAMBDACAPTURE:
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      return true;

    default: {}
  }

  return false;
}

// Why code in the current frame can't read the variable `def`, or NULL.
static const char* capture_def_unreachable(pass_opt_t* opt, ast_t* def)
{
  switch(ast_id(def))
  {
    case TK_PARAM:
      if(opt->check.frame->def_arg != NULL)
        return "can't reference a parameter in a default argument";
      break;

    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      if(is_literal_field_def(def))
        break;

      if(opt->check.frame->def_arg != NULL)
        return "can't reference 'this' in a default argument";

      if((opt->check.frame->method != NULL) &&
        (ast_id(ast_child(opt->check.frame->method)) == TK_AT))
        return "can't reference 'this' in a bare method";
      break;

    default: {}
  }

  return NULL;
}

// Reports capture-rule errors at `err_ast`. Checks declaration order and
// reports forward-reference errors at `use_ast`.
static bool validate_capture_def(pass_opt_t* opt, ast_t* err_ast,
  ast_t* use_ast, ast_t* def, const char* name)
{
  if(!is_capturable_def(def))
  {
    ast_error(opt->check.errors, err_ast, "cannot capture \"%s\", can only "
      "capture fields, parameters and local variables", name);
    return false;
  }

  const char* unreachable = capture_def_unreachable(opt, def);

  if(unreachable != NULL)
  {
    ast_error(opt->check.errors, err_ast, "%s", unreachable);
    return false;
  }

  switch(ast_id(def))
  {
    case TK_PARAM:
      // After trait body adoption, the parameter definition and the body
      // reference can originate from different traits, so their line numbers
      // are not comparable.
      if((opt->check.frame->method != NULL) &&
        (ast_data(opt->check.frame->method) == opt->check.frame->type))
      {
        if(!def_before_use(opt, def, use_ast, name))
          return false;
      }
      return true;

    case TK_LAMBDACAPTURE:
      return true;

    default:
      return def_before_use(opt, def, use_ast, name);
  }
}


bool expr_lambdacapture(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_LAMBDACAPTURE);
  AST_GET_CHILDREN(ast, id_node, type, value);
  const char* name = ast_name(id_node);
  bool is_dontcare = is_name_dontcare(name);
  ast_t* captures = ast_parent(ast);
  ast_t* lambda = ast_parent(captures);

  ast_t* computed_type = NULL;
  bool ok = true;

  if(jumps_away_no_value(opt, value, "a lambda capture"))
  {
    ok = false;
  }
  else if(ast_id(value) == TK_NONE)
  {
    pony_assert(ast_id(type) == TK_NONE);

    if(!is_dontcare)
    {
      // Look up from `lambda`, because `captures` holds the earlier captures.
      ast_t* def = ast_get(lambda, name);

      if(def == NULL)
      {
        ast_error(opt->check.errors, id_node,
          "cannot capture \"%s\", variable not defined", name);
        refer_ended_local_info(opt, captures, ast, name);
        ok = false;
      }
      else if(!validate_capture_def(opt, id_node, ast, def, name))
      {
        ok = false;
      }
      else
      {
        computed_type = capture_type(opt, ast, def, ast);
        if(is_typecheck_error(computed_type))
          ok = false;
      }
    }
  }
  else if(ast_id(type) == TK_NONE)
  {
    if(is_typecheck_error(ast_type(value)))
    {
      ok = false;
    }
    else if(!coerce_literals(&value, NULL, opt))
    {
      ok = false;
    }
    else if(is_dontcare)
    {
      computed_type = ast_type(value);
    }
    else
    {
      leaving_fault_t fault = LEAVING_FAULT_NONE;
      computed_type = captured_value_type(opt, ast_type(value), ast,
        &fault);

      if(computed_type == NULL)
      {
        capture_type_unwritable(opt, ast, ast_type(value), &fault);
        ok = false;
      }
      else if(is_typecheck_error(computed_type))
      {
        ok = false;
      }
    }
  }
  else
  {
    if(is_typecheck_error(type))
    {
      ok = false;
    }
    else if(!coerce_literals(&value, type, opt))
    {
      ok = false;
    }
    else
    {
      computed_type = type;
    }
  }

  if(!ok)
  {
    ast_free_unattached(computed_type);
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
  } else if(computed_type != NULL) {
    ast_settype(ast, computed_type);
  }

  // Partial-application lambdas leave captures unscoped.
  if(ast_has_scope(captures) && !is_dontcare)
  {
    symtab_t* tab = ast_get_symtab(captures);

    if(symtab_find(tab, name, NULL) == NULL)
      symtab_add(tab, name, ast, SYM_DEFINED, opt->strtab);
  }

  return ok;
}


// Preserve `_ = expr` captures as dontcare TK_FVAR entries so expr_object
// lowers them in declaration order and checks them for member shadowing.
static bool make_capture_field(pass_opt_t* opt, ast_t* capture,
  ast_t** out_field)
{
  pony_assert(capture != NULL);
  pony_assert(out_field != NULL);

  AST_GET_CHILDREN(capture, id_node, explicit_type, value);
  const char* name = ast_name(id_node);
  bool is_dontcare = is_name_dontcare(name);

  if(is_dontcare && (ast_id(value) == TK_NONE))
  {
    *out_field = NULL;
    return true;
  }

  ast_t* cap_type = ast_type(capture);

  if(is_typecheck_error(cap_type))
    return false;

  if(ast_id(value) == TK_NONE)
  {
    // The refer pass replaces the reference, so the mark goes on a sequence
    // around it.
    BUILD(capture_rhs, id_node, NODE(TK_SEQ, NODE(TK_REFERENCE, ID(name))));

    ast_add_internal_annotation(capture_rhs, NAMED_CAPTURE_ANNOTATION,
      opt->strtab);

    value = capture_rhs;
  }

  ast_t* field_type;

  if(is_dontcare)
  {
    field_type = (ast_id(explicit_type) != TK_NONE) ?
      sanitise_type(explicit_type, opt) : ast_from(id_node, TK_NONE);
  }
  else
  {
    field_type = sanitise_type(cap_type, opt);
  }

  // The sequence built for a capture with no value has no parent yet.
  if(ast_parent(value) != NULL)
    ast_take(value);

  // The field is at the name, like those that `capture_by_name` builds.
  // `Literals.is_capture` and `Literals.is_implicit_capture` in
  // tools/pony-lsp/literals.pony match this position. If it differs, pony-lsp
  // shows inlay hints where a captured variable is used, or none in a capture
  // list.
  BUILD(field, id_node,
    NODE(TK_FVAR,
      TREE(id_node)
      TREE(field_type)
      TREE(value)
      NONE));

  if(!is_dontcare && (ast_id(explicit_type) == TK_NONE))
    ast_add_internal_annotation(field, INFERRED_CAPTURE_ANNOTATION,
      opt->strtab);

  *out_field = field;
  return true;
}


typedef struct ast_rebind_pair_t
{
  ast_t* from;
  ast_t* to;
} ast_rebind_pair_t;


static void rebind_ast_data_many(ast_t* ast, const ast_rebind_pair_t* pairs,
  size_t count)
{
  if((ast == NULL) || (count == 0))
    return;

  ast_t* data = (ast_t*)ast_data(ast);

  if(data != NULL)
  {
    for(size_t i = 0; i < count; i++)
    {
      if(data == pairs[i].from)
      {
        ast_setdata(ast, pairs[i].to);
        break;
      }
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    rebind_ast_data_many(child, pairs, count);
}


static bool lambda_has_captures(pass_opt_t* opt, ast_t* lambda);
static token_id lambda_effective_cap(pass_opt_t* opt, ast_t* lambda);

// A callable type that the context of a lambda expects, or one of several.
typedef struct candidate_t
{
  // The method of the interface, with the interface's type arguments.
  ast_t* def;

  // The interface, seen through the viewpoints on it in the expected type. For
  // a type parameter there, this has the interface from its constraint.
  ast_t* type;

  // The member of the expected type: a type parameter, with the viewpoints on
  // it, or the same as `type`.
  ast_t* member;

  // A node with the capability that a lambda needs to be a `type`. NULL if that
  // isn't one capability, or if the lambda has the node now.
  ast_t* obj_cap;

  // Whether the interface can have several capabilities, because of the
  // constraint or an iftype of a type parameter.
  bool has_cap_set;

  // Whether the origins of the viewpoints in `type` can exist.
  guard_rel_t has_origin;

  // Whether the lambda can be a `type`, and the reason if it can't.
  guard_rel_t fits;
  const char* why_not;

  struct candidate_t* next;
} candidate_t;

static void candidate_free(candidate_t* c)
{
  ast_free_unattached(c->def);
  ast_free_unattached(c->type);
  ast_free_unattached(c->member);
  ast_free_unattached(c->obj_cap);
  POOL_FREE(candidate_t, c);
}

static void candidates_free(candidate_t* list)
{
  while(list != NULL)
  {
    candidate_t* next = list->next;
    candidate_free(list);
    list = next;
  }
}

// The type of a new `fn` object with the capability `cap`. The caller frees it.
static ast_t* new_object_type(ast_t* fn, token_id cap)
{
  ast_t* object = ast_dup(fn);
  type_clear_changes(object);
  ast_t* result = set_start_cap_and_ephemeral(object, cap, TK_EPHEMERAL);
  ast_free_unattached(object);
  return result;
}

// The capability that a lambda needs to be a `type`, which is the interface
// `fn` with viewpoints on it. Of the capabilities that a new object can have to
// be a `type`, this is the one that all the others are subtypes of. Returns
// TK_NONE if there is no such capability, or if that isn't decided, and then
// also sets `*stopped`.
static token_id viewed_lambda_cap(ast_t* type, ast_t* fn, bool* stopped,
  pass_opt_t* opt)
{
  static const token_id caps[] =
    {TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG};
  const size_t count = sizeof(caps) / sizeof(caps[0]);
  bool fits[sizeof(caps) / sizeof(caps[0])];

  for(size_t i = 0; i < count; i++)
  {
    ast_t* object = new_object_type(fn, caps[i]);
    guard_rel_t result = guard_is_subtype_3val(object, type, opt);
    ast_free_unattached(object);

    if(result == GUARD_REL_INDETERMINATE)
    {
      *stopped = true;
      return TK_NONE;
    }

    fits[i] = result == GUARD_REL_YES;
  }

  for(size_t i = 0; i < count; i++)
  {
    bool weakest = fits[i];

    for(size_t j = 0; weakest && (j < count); j++)
    {
      weakest = !fits[j] ||
        is_cap_sub_cap(caps[j], TK_EPHEMERAL, caps[i], TK_EPHEMERAL);
    }

    if(weakest)
      return caps[i];
  }

  return TK_NONE;
}

// The method of the interface `type` for `lambda`, if the interface has only
// that one and if it's the kind that `lambda` makes: a bare one of a bare
// lambda type for a bare lambda, and otherwise a fun or a be that isn't bare.
// Returns NULL if there is none. The caller frees the result.
static ast_t* callable_method(pass_opt_t* opt, ast_t* lambda, ast_t* type,
  bool* unresolved)
{
  ast_t* def = (ast_t*)ast_data(type);

  if(ast_id(def) != TK_INTERFACE)
    return NULL;

  ast_t* members = ast_childidx(def, 4);
  pony_assert(ast_id(members) == TK_MEMBERS);

  if(ast_childcount(members) != 1)
    return NULL;

  ast_t* member = ast_child(members);

  if(ast_id(member) == TK_METHODGROUP)
    member = ast_child(member);

  if((ast_id(member) != TK_FUN) && (ast_id(member) != TK_BE))
    return NULL;

  bool bare = ast_id(ast_child(member)) == TK_AT;

  if((ast_id(lambda) == TK_BARELAMBDA) ? !is_bare(type, opt) : bare)
    return NULL;

  // A `this` in a type argument is that of the method around the lambda. One
  // that the interface's method has itself is the lambda's own.
  ast_t* marked = ast_dup(type);
  ast_t* typeargs = ast_childidx(marked, 2);

  if(ast_id(typeargs) == TK_TYPEARGS)
  {
    typeargs = ast_dup(typeargs);

    if(opt->check.frame->iftype_body != NULL)
    {
      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        ast_t* narrowed = typeparam_current(opt, arg, lambda);

        if(narrowed != arg)
          ast_replace(&arg, narrowed);
      }
    }

    simplify_this_viewpoints(&typeargs, opt);
    mark_enclosing_this(typeargs);
    ast_t* old = ast_childidx(marked, 2);
    ast_replace(&old, typeargs);
  }

  bool saved_comparing = opt->check.comparing_methods;
  opt->check.comparing_methods = true;
  ast_t* method = effective_method(marked, ast_name(ast_childidx(member, 1)),
    unresolved, opt);
  opt->check.comparing_methods = saved_comparing;
  ast_free_unattached(marked);
  return method;
}

// Whether `type`, the subject of an iftype condition or a part of it, is the
// type parameter with the root `root` and has a `!` or a `^`.
static bool modifies_typeparam(ast_t* type, ast_t* root)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    return (typeparam_root((ast_t*)ast_data(type)) == root) &&
      ((type_eph(type) != TK_NONE) || !cap_series_empty(type));
  }

  if(ast_id(type) != TK_TUPLETYPE)
    return false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(modifies_typeparam(child, root))
      return true;
  }

  return false;
}

// Whether a condition that narrows the type parameter `def` is about it with a
// `!` or a `^`, as in `iftype A^ <: F iso^`.
static bool has_modified_subject(ast_t* def)
{
  ast_t* root = typeparam_root(def);

  for(ast_t* origin = typeparam_origin(def); origin != NULL;
    origin = typeparam_origin(def))
  {
    if(modifies_typeparam(ast_child(origin), root))
      return true;

    def = typeparam_parent(def);
  }

  return false;
}

// Merges the ones in `list` that are one interface with several capabilities.
// An `iftype A^ <: F iso^` makes A a union of an F with each capability for
// which the condition holds, but A is still one type.
static void merge_capabilities(candidate_t* list)
{
  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    ast_t* fn = viewpoint_right_end(c->type);
    candidate_t** next = &c->next;

    while(*next != NULL)
    {
      candidate_t* other = *next;
      ast_t* other_fn = viewpoint_right_end(other->type);

      if((ast_data(fn) != ast_data(other_fn)) ||
        !type_same_tree(ast_childidx(fn, 2), ast_childidx(other_fn, 2)))
      {
        next = &other->next;
        continue;
      }

      c->has_cap_set = true;
      ast_free_unattached(c->obj_cap);
      c->obj_cap = NULL;
      *next = other->next;
      candidate_free(other);
    }
  }
}

// Adds each type in `type` that `lambda` could implement to `list`. `view` is
// the viewpoint that `type` is the right end of, or NULL. `member` is the type
// parameter that has `type` in its constraint, with the viewpoints on it, or
// NULL.
static void find_candidates(pass_opt_t* opt, ast_t* lambda, ast_t* type,
  ast_t* view, ast_t* member, candidate_t** list)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      bool unresolved = false;
      ast_t* def = callable_method(opt, lambda, type, &unresolved);

      if(def == NULL)
        return;

      ast_t* viewed = (view != NULL) ? viewpoint_view_as(view, type, opt) :
        ast_dup(type);

      if(viewed == NULL)
      {
        ast_free_unattached(def);
        return;
      }

      candidate_t* c = POOL_ALLOC(candidate_t);
      memset(c, 0, sizeof(candidate_t));
      c->def = def;
      c->type = viewed;
      ast_set_scope(c->type, lambda);
      c->member = ast_dup((member != NULL) ? member : viewed);
      ast_set_scope(c->member, lambda);
      c->has_origin = GUARD_REL_YES;
      c->fits = unresolved ? GUARD_REL_INDETERMINATE : GUARD_REL_YES;

      token_id cap = type_cap(type);
      c->has_cap_set = is_cap_set(cap);

      if(view != NULL)
      {
        bool stopped = false;

        if(viewpoint_type_has_declared_unsat_ex(view, false, &stopped, opt))
          c->has_origin = GUARD_REL_NO;
        else if(stopped)
          c->has_origin = GUARD_REL_INDETERMINATE;
      }

      if(c->has_cap_set || (c->has_origin == GUARD_REL_NO))
      {
        cap = TK_NONE;
      } else if(view != NULL) {
        bool stopped = false;
        cap = viewed_lambda_cap(viewed, type, &stopped, opt);

        // This only matters for a lambda without a written capability.
        if((stopped || (c->has_origin == GUARD_REL_INDETERMINATE)) &&
          (ast_id(ast_childidx(lambda, 8)) == TK_NONE))
          c->fits = GUARD_REL_INDETERMINATE;
      }

      if(cap != TK_NONE)
      {
        c->obj_cap = ast_from(type_cap_pos(type), cap);
        ast_set_scope(c->obj_cap, NULL);
      }

      c->next = *list;
      *list = c;
      return;
    }

    case TK_ARROW:
    {
      ast_t* both = (view != NULL) ? viewpoint_view_as(view, type, opt) : type;

      if(both == NULL)
        return;

      find_candidates(opt, lambda, viewpoint_right_end(both), both, member,
        list);

      if(both != type)
        ast_free_unattached(both);

      return;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);

      if(constraint == NULL)
        return;

      // In `F #read & F val`, which an iftype can make, the lambda can only be
      // an F val.
      ast_t* combined = NULL;

      if(ast_id(constraint) == TK_ISECTTYPE)
        typeparam_combine_constraint_caps(constraint, &combined);

      // A capability on the type parameter replaces the one of the constraint.
      ast_t* bound = typeparam_apply_series(
        (combined != NULL) ? combined : constraint, type, opt);
      ast_free_unattached(combined);

      if(member == NULL)
        member = (view != NULL) ? view : type;

      if(bound == NULL)
        return;

      candidate_t* found = NULL;
      find_candidates(opt, lambda, bound, view, member, &found);
      ast_free_unattached(bound);

      if(has_modified_subject((ast_t*)ast_data(type)))
        merge_capabilities(found);

      while(found != NULL)
      {
        candidate_t* next = found->next;
        found->next = *list;
        *list = found;
        found = next;
      }

      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
        find_candidates(opt, lambda, unfolded, view, member, list);

      ast_free_unattached(unfolded);
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        find_candidates(opt, lambda, c, view, member, list);

      return;

    default: {}
  }
}


// Replaces `type` with its union with `other`, or with the more specific one
// (see type_join). Returns false if they aren't equivalent, or if there is no
// such type. Sets `*stopped` if that wasn't decided.
static bool join_type(pass_opt_t* opt, ast_t* type, ast_t* other,
  bool* stopped)
{
  guard_rel_t same = guard_rel_and(guard_is_subtype_3val(type, other, opt),
    guard_is_subtype_3val(other, type, opt));

  if(same == GUARD_REL_INDETERMINATE)
    *stopped = true;

  ast_t* joined = (same == GUARD_REL_YES) ?
    type_join(opt, TK_UNIONTYPE, false, type, other) : NULL;

  if(joined == NULL)
    return false;

  ast_replace(&type, joined);
  return true;
}

static bool omits_param_type(ast_t* param)
{
  return ast_id(ast_childidx(param, 1)) == TK_NONE;
}

// Whether a lambda with the parameters `params` can be a type whose method has
// only the first ones of them, `def_params`. See method_arity_compatible.
static bool can_omit_params(ast_t* params, ast_t* def_params)
{
  size_t count = ast_childcount(def_params);

  if(ast_childcount(params) < count)
    return false;

  for(ast_t* p = ast_childidx(params, count); p != NULL; p = ast_sibling(p))
  {
    if(omits_param_type(p) || (param_default_kind(p) != DEFAULT_CALLEE))
      return false;
  }

  return true;
}

// What a lambda has in the source, to compare with the methods that it could
// implement.
typedef struct lambda_shape_t
{
  pass_opt_t* opt;
  ast_t* lambda;

  // The capability that the lambda has as a new object, if one is written, and
  // otherwise TK_NONE.
  token_id cap;

  // The capability that automatic recovery gives the lambda where it's used,
  // or TK_NONE.
  token_id recovered_cap;

  // Whether ponyc can't tell if there is automatic recovery.
  bool recovery_undecided;

  // As written_param_types gives them. NULL if they aren't compared, or if one
  // isn't valid.
  ast_t* written;
} lambda_shape_t;

static bool has_method_name(const lambda_shape_t* shape, ast_t* def)
{
  ast_t* name = ast_childidx(shape->lambda, 1);
  return strcmp((ast_id(name) == TK_NONE) ? "apply" : ast_name(name),
    ast_name(ast_childidx(def, 1))) == 0;
}

// Whether `def` is partial if the lambda is.
static bool is_as_partial(const lambda_shape_t* shape, ast_t* def)
{
  AST_GET_CHILDREN(shape->lambda, receiver_cap, name, t_params, params,
    captures, ret_type, raises);
  AST_GET_CHILDREN(def, def_receiver_cap, def_name, def_t_params, def_params,
    def_ret_type, def_guard, def_raises);
  return (ast_id(raises) != TK_QUESTION) || (ast_id(def_raises) == TK_QUESTION);
}

static bool has_typeparam_count(const lambda_shape_t* shape, ast_t* def)
{
  return ast_childcount(ast_childidx(shape->lambda, 2)) ==
    ast_childcount(ast_childidx(def, 2));
}

static bool has_param_count(const lambda_shape_t* shape, ast_t* def)
{
  ast_t* params = ast_childidx(shape->lambda, 3);
  ast_t* def_params = ast_childidx(def, 3);
  return (ast_childcount(params) == ast_childcount(def_params)) ||
    ((ast_id(shape->lambda) != TK_BARELAMBDA) &&
      can_omit_params(params, def_params));
}

// Whether a call through `def` can have the receiver that the lambda needs, if
// that's written.
static bool takes_receiver(const lambda_shape_t* shape, ast_t* def)
{
  token_id cap = ast_id(ast_child(shape->lambda));
  return (cap == TK_NONE) || (cap == TK_AT) ||
    is_cap_sub_cap(ast_id(ast_child(def)), TK_NONE, cap, TK_NONE);
}

// Whether `type`, which no pass has processed yet, names one of `t_params`.
static bool names_own_typeparam(ast_t* type, ast_t* t_params)
{
  if(ast_id(type) == TK_NOMINAL)
  {
    AST_GET_CHILDREN(type, package, id);

    if(ast_id(package) == TK_NONE)
    {
      for(ast_t* t = ast_child(t_params); t != NULL; t = ast_sibling(t))
      {
        if(ast_name(ast_child(t)) == ast_name(id))
          return true;
      }
    }
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(names_own_typeparam(c, t_params))
      return true;
  }

  return false;
}

// A copy of `written`, the type of a parameter in the source, after the passes.
// The caller frees it. NULL if the type isn't valid. `report` says whether to
// report the error. This doesn't check for undecided viewpoints.
static ast_t* resolve_written_type(pass_opt_t* opt, ast_t* written,
  bool report)
{
  errors_t* errors = opt->check.errors;

  if(!report)
    opt->check.errors = errors_alloc();

  // Name resolution looks at what is around a type, such as an iftype. So the
  // copy takes the place of the written type for that time.
  ast_t* type = ast_dup(written);
  bool saved_ignore = opt->check.ignore_undecided_views;
  opt->check.ignore_undecided_views = true;
  ast_swap(written, type);
  bool ok = ast_passes_subtree(&type, opt, PASS_EXPR);
  ast_swap(type, written);
  opt->check.ignore_undecided_views = saved_ignore;

  if(!report)
  {
    errors_free(opt->check.errors);
    opt->check.errors = errors;
  }

  if(ok)
    return type;

  ast_free_unattached(type);
  return NULL;
}

// Sets `*type` to the type of `param` in the source if it names a type
// parameter of `lambda`. Those don't have a definition yet, so it names the
// ones of `def` at the same place instead. The caller frees it. Sets NULL if
// the type can't be compared. Returns false if the type isn't valid with the
// constraints of `def`.
static bool written_type_for_def(pass_opt_t* opt, ast_t* lambda,
  ast_t* param, ast_t* def, ast_t** type)
{
  *type = NULL;
  ast_t* written = ast_childidx(param, 1);
  ast_t* t_params = ast_childidx(lambda, 2);
  ast_t* def_t_params = ast_childidx(def, 2);

  if((ast_id(written) == TK_NONE) || !names_own_typeparam(written, t_params))
    return true;

  // check_candidate compares the numbers first.
  pony_assert(ast_childcount(t_params) == ast_childcount(def_t_params));

  pony_assert(!ast_has_scope(param));
  ast_scope(param);
  ast_t* def_t = ast_child(def_t_params);

  for(ast_t* t = ast_child(t_params); t != NULL; t = ast_sibling(t))
  {
    ast_set(param, ast_name(ast_child(t)), def_t, SYM_NONE, true, opt->strtab);
    def_t = ast_sibling(def_t);
  }

  *type = resolve_written_type(opt, written, false);
  ast_unscope(param);
  return *type != NULL;
}

// The types that the parameters of `lambda` have in the source, as a
// TK_TUPLETYPE. It has a TK_NONE for each one that is left out, and for one
// that names a type parameter of the lambda. The caller frees the result. NULL
// if a type isn't valid.
static ast_t* written_param_types(pass_opt_t* opt, ast_t* lambda)
{
  AST_GET_CHILDREN(lambda, receiver_cap, name, t_params, params);
  ast_t* types = ast_from(params, TK_TUPLETYPE);

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    ast_t* written = ast_childidx(p, 1);
    ast_t* type;

    if(ast_id(written) == TK_NONE)
      type = ast_from(p, TK_NONE);
    else if(names_own_typeparam(written, t_params))
      type = ast_from(p, TK_NONE);
    else
      type = resolve_written_type(opt, written, false);

    if(type == NULL)
    {
      ast_free_unattached(types);
      return NULL;
    }

    ast_append(types, type);
  }

  return types;
}

// Makes each type parameter in `type` the declared one. In an iftype, it's one
// with a tighter constraint.
static void use_declared_typeparams(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* root = typeparam_root(def);

    if(def != root)
    {
      ast_setdata(type, root);
      typeparam_set_cap(type);
    }
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    use_declared_typeparams(child);
}

// Like check_written_views, for `type` and each type in it.
static bool check_all_written_views(pass_opt_t* opt, ast_t* type)
{
  if(!check_written_views(opt, type))
    return false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!check_all_written_views(opt, child))
      return false;
  }

  return true;
}

// Reports the errors in the written parameter types of `lambda`. Returns false
// if there is one. This leaves out a type that names one of the lambda's own
// type parameters.
static bool check_written_param_types(pass_opt_t* opt, ast_t* lambda)
{
  AST_GET_CHILDREN(lambda, receiver_cap, name, t_params, params);
  size_t count = errors_get_count(opt->check.errors);

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    ast_t* written = ast_childidx(p, 1);

    if((ast_id(written) == TK_NONE) || names_own_typeparam(written, t_params))
      continue;

    ast_t* type = resolve_written_type(opt, written, true);

    if(type != NULL)
    {
      // The object that the lambda becomes has its own type parameters, with
      // the declared constraints.
      use_declared_typeparams(type);
      check_all_written_views(opt, type);
      ast_free_unattached(type);
    }
  }

  return errors_get_count(opt->check.errors) == count;
}

// Whether each parameter with a written type takes the arguments of `def`. In a
// bare lambda, the types have to be statically equivalent. If the answer is no,
// sets `*why_not` to the reason.
static guard_rel_t takes_written_types(const lambda_shape_t* shape,
  ast_t* def, const char** why_not)
{
  if(shape->written == NULL)
    return GUARD_REL_YES;

  pass_opt_t* opt = shape->opt;
  ast_t* written = ast_child(shape->written);
  ast_t* own_param = ast_child(ast_childidx(shape->lambda, 3));
  bool bare = (ast_id(shape->lambda) == TK_BARELAMBDA);
  guard_rel_t result = GUARD_REL_YES;

  for(ast_t* p = ast_child(ast_childidx(def, 3));
    (result != GUARD_REL_NO) && (p != NULL); p = ast_sibling(p))
  {
    ast_t* type = written;

    // The constraints of the lambda have to accept each type argument that
    // those of `def` do. So a type that isn't valid with those of `def` isn't
    // valid with the lambda's either, or the lambda can't have this method.
    if((ast_id(written) == TK_NONE) && !written_type_for_def(opt,
      shape->lambda, own_param, def, &type))
    {
      *why_not = "a parameter type of the lambda isn't valid with the "
        "constraints of the method's type parameters";
      return GUARD_REL_NO;
    }

    if(type != NULL)
    {
      // These are the rules for parameters in type/subtype.c: the one in
      // check_fun_params, and for bare types the one in bare_methods_match. If
      // they differ, this can rule out a type that the lambda can have.
      ast_t* arg = ast_childidx(p, 1);
      guard_rel_t fits = GUARD_REL_YES;
      bool stopped = false;

      if(bare)
      {
        if(!is_eqtype_exact_noting_guard(arg, type, &stopped, opt))
          fits = stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
      } else {
        arg = consume_type(arg, TK_NONE, false, NULL, opt);
        ast_t* param = consume_type(type, TK_NONE, false, NULL, opt);

        if((arg != NULL) && (param != NULL))
          fits = guard_is_subtype_3val(arg, param, opt);

        ast_free_unattached(arg);
        ast_free_unattached(param);
      }

      if(fits == GUARD_REL_NO)
      {
        *why_not = "its method takes other parameter types";
      } else if(!guard_types_merge(ast_childidx(p, 1), type, opt)) {
        // If no type argument fits a type parameter in these types, or one of
        // `def`, the check above holds for any type. So that rules `def` out.
        guard_rel_t unmet = guard_rel_or(
          type_has_unsatisfiable_typeparam(ast_childidx(p, 1), shape->lambda,
            opt),
          type_has_unsatisfiable_typeparam(type, shape->lambda, opt));

        for(ast_t* t = ast_child(ast_childidx(def, 2)); t != NULL;
          t = ast_sibling(t))
        {
          unmet = guard_rel_or(unmet,
            guard_constraint_unsatisfiable_rel(ast_childidx(t, 1), opt));
        }

        if(unmet == GUARD_REL_YES)
        {
          *why_not = "no type argument meets the constraints of a type "
            "parameter in the parameter types";
        }

        fits = guard_rel_and(fits, guard_rel_not(unmet));
      }

      result = guard_rel_and(result, fits);

      if(type != written)
        ast_free_unattached(type);
    }

    written = ast_sibling(written);
    own_param = ast_sibling(own_param);
  }

  return result;
}

// Whether the lambda, with its written capability, is a `c->type` where it's
// used.
static guard_rel_t has_fitting_cap(const lambda_shape_t* shape,
  candidate_t* c)
{
  guard_rel_t result = c->has_origin;

  if((result == GUARD_REL_NO) || c->has_cap_set)
    return result;

  pass_opt_t* opt = shape->opt;
  bool lifted = shape->recovered_cap != TK_NONE;
  ast_t* object = new_object_type(viewpoint_right_end(c->type),
    lifted ? shape->recovered_cap : shape->cap);

  for(ast_t* ast = shape->lambda; (ast != NULL) && (object != NULL);
    ast = antecedent_parent(ast, false))
  {
    if(ast_id(ast) != TK_RECOVER)
      continue;

    ast_t* recovered = recover_type(object, ast_id(ast_child(ast)), ast, opt);

    if(recovered != object)
      ast_free_unattached(object);

    object = recovered;
  }

  if(object == NULL)
    return GUARD_REL_NO;

  guard_rel_t fits = guard_is_subtype_3val(object, c->type, opt);
  ast_free_unattached(object);

  // Recovery can only make the difference if the lambda doesn't fit without it.
  if(shape->recovery_undecided && (fits == GUARD_REL_NO))
    fits = GUARD_REL_INDETERMINATE;

  return guard_rel_and(result, fits);
}

// Sets what automatic recovery does to the lambda, which goes to an `expected`.
static void find_recovered_cap(lambda_shape_t* shape, ast_t* expected)
{
  // Recovery doesn't change any other capability.
  if(is_one_of_types(expected) || ((shape->cap != TK_REF) &&
    (shape->cap != TK_TRN) && (shape->cap != TK_BOX)))
    return;

  for(ast_t* ast = shape->lambda; ast != NULL;
    ast = antecedent_parent(ast, false))
  {
    if((ast_id(ast) == TK_RECOVER) || (ast_id(ast) == TK_TUPLE))
      return;
  }

  ast_t* target = newref_target_type_ex(expected, shape->lambda,
    &shape->recovery_undecided, shape->opt);

  if((target != NULL) && cap_lifts_to_target(shape->cap, type_cap(target)))
    shape->recovered_cap = type_cap(target);

  ast_free_unattached(target);
}

// Checks whether the lambda can be a `c->type`, and puts the answer in `c`.
// This doesn't look at the types that the lambda writes for its result and its
// type parameters. A lambda that differs there gets its other types from `c`,
// and then maybe isn't a `c->type`.
static void check_candidate(const lambda_shape_t* shape, candidate_t* c)
{
  c->why_not = NULL;

  if(!has_method_name(shape, c->def))
    c->why_not = "its method has another name";
  else if(!has_typeparam_count(shape, c->def))
    c->why_not = "its method has a different number of type parameters";
  else if(!has_param_count(shape, c->def))
    c->why_not = "its method has a different number of parameters";
  else if(!is_as_partial(shape, c->def))
    c->why_not = "its method isn't partial";
  else if(!takes_receiver(shape, c->def))
    c->why_not = "its method has another receiver capability";

  if(c->why_not != NULL)
  {
    c->fits = GUARD_REL_NO;
    return;
  }

  if(shape->cap != TK_NONE)
  {
    // Here, each `this->` in `c->type` is that of the method around the lambda.
    pass_opt_t* opt = shape->opt;
    bool saved_comparing = opt->check.comparing_methods;
    opt->check.comparing_methods = false;
    guard_rel_t has_cap = has_fitting_cap(shape, c);
    opt->check.comparing_methods = saved_comparing;
    c->fits = guard_rel_and(c->fits, has_cap);

    if(has_cap == GUARD_REL_NO)
    {
      c->why_not = (c->has_origin == GUARD_REL_NO) ?
        "no value can have this viewpoint" :
        "the lambda's capability doesn't fit";
      return;
    }
  }

  c->fits = guard_rel_and(c->fits,
    takes_written_types(shape, c->def, &c->why_not));
}

static guard_rel_t is_subtype_constraint_3val(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  bool stopped = false;

  if(is_subtype_constraint_noting_guard(sub, super, &stopped, opt))
    return GUARD_REL_YES;

  return stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

// Whether the type parameters of two methods admit the same types, and code can
// construct the same ones. The constraints of both name the type parameters in
// `def_args`.
static guard_rel_t typeparams_agree(pass_opt_t* opt, ast_t* def_args,
  ast_t* a, ast_t* b)
{
  guard_rel_t result = GUARD_REL_YES;
  a = ast_child(a);
  b = ast_child(b);

  for(ast_t* arg = ast_child(def_args); arg != NULL; arg = ast_sibling(arg))
  {
    ast_t* a_constraint = ast_childidx(a, 1);
    ast_t* b_constraint = ast_childidx(b, 1);

    // A type parameter without a constraint has itself as the constraint. The
    // subtype check would use the constraint of the one in `def_args` for it.
    ast_t* def = (ast_t*)ast_data(arg);
    bool a_any = is_own_constraint(a_constraint, def);
    bool b_any = is_own_constraint(b_constraint, def);

    if((a_any != b_any) || (is_constructable(a) != is_constructable(b)))
      return GUARD_REL_NO;

    if(!a_any && !type_same_tree(a_constraint, b_constraint))
    {
      result = guard_rel_and(result, is_subtype_constraint_3val(a_constraint,
        b_constraint, opt));
      result = guard_rel_and(result, is_subtype_constraint_3val(b_constraint,
        a_constraint, opt));

      // Each type that nothing meets is a subtype of each other one.
      result = guard_rel_and(result, guard_rel_not(guard_rel_or(
        guard_constraint_unsatisfiable_rel(a_constraint, opt),
        guard_constraint_unsatisfiable_rel(b_constraint, opt))));
    }

    a = ast_sibling(a);
    b = ast_sibling(b);
  }

  return result;
}

static candidate_t* candidate_dup(candidate_t* c)
{
  candidate_t* result = POOL_ALLOC(candidate_t);
  *result = *c;
  result->def = ast_dup(c->def);
  result->type = ast_dup(c->type);
  result->member = ast_dup(c->member);
  result->obj_cap = (c->obj_cap != NULL) ? ast_dup(c->obj_cap) : NULL;
  result->next = NULL;
  return result;
}

// Combines `a` and `b`, two types that a lambda could get its types from. For
// each type that the lambda leaves out, the result has the union of the two, or
// the more specific one (see type_join), so their order doesn't matter. Returns
// NULL if they are different types and one of these holds:
// - Two types that the lambda leaves out can't be joined.
// - The lambda would get a different capability from each of them, or one of
//   them doesn't give it one.
// - The lambda leaves out a type, and the type parameters of the methods don't
//   agree (see typeparams_agree).
// - The lambda is bare. A bare lambda type stands for exactly one signature.
// Sets `*stopped` if that wasn't decided. `def_args` names the type parameters
// that both methods use. It's NULL if the lambda has none. The caller frees the
// result.
static candidate_t* join_candidates(pass_opt_t* opt, ast_t* lambda,
  ast_t* def_args, candidate_t* a, candidate_t* b, bool* stopped)
{
  AST_GET_CHILDREN(lambda, receiver_cap, name, t_params, params, captures,
    ret_type, raises, body, obj_cap);

  bool bare = (ast_id(lambda) == TK_BARELAMBDA);
  bool omits_cap = !bare && (ast_id(obj_cap) == TK_NONE);

  if(bare || (omits_cap && ((a->obj_cap == NULL) || (b->obj_cap == NULL))))
  {
    // One constraint can have several interfaces, and one interface can be in
    // several constraints.
    guard_rel_t same = guard_rel_and(
      guard_types_agree_3val(a->member, NULL, NULL, b->member, NULL, NULL,
        opt),
      guard_types_agree_3val(a->type, NULL, NULL, b->type, NULL, NULL, opt));

    if(same == GUARD_REL_INDETERMINATE)
      *stopped = true;

    if(same != GUARD_REL_YES)
      return NULL;
  }

  if(omits_cap && (a->obj_cap != NULL) && (b->obj_cap != NULL) &&
    (ast_id(a->obj_cap) != ast_id(b->obj_cap)))
    return NULL;

  if((ast_id(receiver_cap) == TK_NONE) &&
    (ast_id(ast_child(a->def)) != ast_id(ast_child(b->def))))
    return NULL;

  bool omits_type = ast_id(ret_type) == TK_NONE;

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
    omits_type = omits_type || omits_param_type(p);

  if(omits_type && (def_args != NULL))
  {
    guard_rel_t agree = typeparams_agree(opt, def_args,
      ast_childidx(a->def, 2), ast_childidx(b->def, 2));

    if(agree == GUARD_REL_INDETERMINATE)
      *stopped = true;

    if(agree != GUARD_REL_YES)
      return NULL;
  }

  ast_t* joined = ast_dup(a->def);
  bool ok = bare || (ast_id(ret_type) != TK_NONE) ||
    join_type(opt, ast_childidx(joined, 4), ast_childidx(b->def, 4), stopped);
  ast_t* a_param = ast_child(ast_childidx(joined, 3));
  ast_t* b_param = ast_child(ast_childidx(b->def, 3));

  for(ast_t* param = ast_child(params); ok && !bare && (param != NULL);
    param = ast_sibling(param))
  {
    // can_omit_params accepts only defs that have a parameter for this one.
    if(omits_param_type(param))
    {
      ok = join_type(opt, ast_childidx(a_param, 1), ast_childidx(b_param, 1),
        stopped);
    }

    a_param = (a_param != NULL) ? ast_sibling(a_param) : NULL;
    b_param = (b_param != NULL) ? ast_sibling(b_param) : NULL;
  }

  if(!ok)
  {
    ast_free_unattached(joined);
    return NULL;
  }

  candidate_t* result = candidate_dup(a);
  ast_free_unattached(result->def);
  result->def = joined;
  return result;
}

// Combines the ones in `list` that fit the lambda (see join_candidates). Of
// those for which that wasn't decided, `maybe` counts if it isn't NULL, and all
// do if `all_maybes` is true. The caller frees the result.
static candidate_t* combine_candidates(pass_opt_t* opt, ast_t* lambda,
  ast_t* def_args, candidate_t* list, candidate_t* maybe, bool all_maybes,
  bool* stopped)
{
  candidate_t* result = NULL;

  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    if((c->fits == GUARD_REL_NO) || ((c->fits == GUARD_REL_INDETERMINATE) &&
      !all_maybes && (c != maybe)))
      continue;

    candidate_t* current = candidate_dup(c);

    // A joined one can be joined with one that its parts couldn't be joined
    // with, so go through the others again after a join.
    bool again = true;

    while(again)
    {
      again = false;

      for(candidate_t** other = &result; *other != NULL;
        other = &(*other)->next)
      {
        candidate_t* joined = join_candidates(opt, lambda, def_args, *other,
          current, stopped);

        if(joined == NULL)
          continue;

        candidate_t* old = *other;
        *other = old->next;
        candidate_free(old);
        candidate_free(current);
        current = joined;
        again = true;
        break;
      }
    }

    current->next = result;
    result = current;
  }

  return result;
}

// Whether the lambda gets the same from `a` as from `b`. NULL stands for no
// expected type, which gives the lambda its defaults.
static bool gives_same(pass_opt_t* opt, ast_t* lambda, candidate_t* a,
  candidate_t* b)
{
  AST_GET_CHILDREN(lambda, receiver_cap, name, t_params, params, captures,
    ret_type, raises, body, obj_cap);

  if((a == NULL) && (b == NULL))
    return true;

  candidate_t* one = (a != NULL) ? a : b;
  candidate_t* other = (a != NULL) ? b : NULL;
  bool bare = (ast_id(lambda) == TK_BARELAMBDA);

  if(!bare && (ast_id(obj_cap) == TK_NONE))
  {
    token_id standalone = lambda_has_captures(opt, lambda) ? TK_REF : TK_VAL;
    token_id one_cap = (one->obj_cap != NULL) ? ast_id(one->obj_cap) :
      standalone;
    token_id other_cap = ((other != NULL) && (other->obj_cap != NULL)) ?
      ast_id(other->obj_cap) : standalone;

    if(one_cap != other_cap)
      return false;
  }

  if(!bare && (ast_id(receiver_cap) == TK_NONE) &&
    (ast_id(ast_child(one->def)) !=
      ((other != NULL) ? ast_id(ast_child(other->def)) : TK_BOX)))
    return false;

  if((ast_id(ret_type) == TK_NONE) && ((other == NULL) ||
    !guard_types_merge(ast_childidx(one->def, 4), ast_childidx(other->def, 4),
      opt)))
    return false;

  ast_t* one_param = ast_child(ast_childidx(one->def, 3));
  ast_t* other_param = (other != NULL) ?
    ast_child(ast_childidx(other->def, 3)) : NULL;

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    if(omits_param_type(p) && ((other == NULL) ||
      !guard_types_merge(ast_childidx(one_param, 1),
        ast_childidx(other_param, 1), opt)))
      return false;

    one_param = (one_param != NULL) ? ast_sibling(one_param) : NULL;
    other_param = (other_param != NULL) ? ast_sibling(other_param) : NULL;
  }

  return true;
}

static candidate_t* only_candidate(candidate_t* list)
{
  return ((list != NULL) && (list->next == NULL)) ? list : NULL;
}

// Chooses what the lambda gets its types from out of `list`, in which
// check_candidate has looked at each one. Sets `*chosen` to what is left after
// combining: one if the lambda gets its types from that, and otherwise none or
// several. The caller frees it. Returns false if that depends on a check that
// stopped before it decided.
static bool choose_candidate(pass_opt_t* opt, ast_t* lambda, ast_t* def_args,
  candidate_t* list, candidate_t** chosen)
{
  bool stopped = false;
  *chosen = combine_candidates(opt, lambda, def_args, list, NULL, true,
    &stopped);
  bool decided = !stopped;

  // Without the ones that only maybe fit, and with each of them alone, the
  // result has to be the same.
  bool any_maybe = false;

  for(candidate_t* c = list; decided && (c != NULL); c = c->next)
  {
    if(c->fits != GUARD_REL_INDETERMINATE)
      continue;

    any_maybe = true;
    candidate_t* with = combine_candidates(opt, lambda, def_args, list, c,
      false, &stopped);
    decided = !stopped && gives_same(opt, lambda, only_candidate(*chosen),
      only_candidate(with));
    candidates_free(with);
  }

  if(decided && any_maybe)
  {
    candidate_t* without = combine_candidates(opt, lambda, def_args, list,
      NULL, false, &stopped);
    decided = !stopped && gives_same(opt, lambda, only_candidate(*chosen),
      only_candidate(without));
    candidates_free(without);
  }

  return decided;
}

// Makes the type `*astp`, from a method's signature, use the type parameters of
// a lambda, `t_params`. `def_args` names the method's type parameters. A
// reference to one of those becomes the name of the lambda's type parameter at
// the same place, unresolved, like a type that's written in the lambda (keeping
// a concrete non-view explicit capability when present). Returns false, with
// `*astp` possibly changed in part, if a reference can't become a name, because
// it has recorded capability changes (such as a trailing viewpoint or
// multi-step ephemerality) that a written name can't express.
static bool name_lambda_typeparams(ast_t** astp, ast_t* def_args,
  ast_t* t_params)
{
  ast_t* ast = *astp;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* root = typeparam_root((ast_t*)ast_data(ast));

    for(size_t i = 0; i < ast_childcount(def_args); i++)
    {
      ast_t* arg = ast_childidx(def_args, i);

      if(typeparam_root((ast_t*)ast_data(arg)) == root)
      {
        AST_GET_CHILDREN(ast, id, cap, eph);

        // A lambda only gets types from a method with as many.
        pony_assert(ast_childcount(def_args) == ast_childcount(t_params));

        if(cap_series_empty(ast))
        {
          REPLACE(astp,
            NODE(TK_NOMINAL,
              NONE
              TREE(ast_child(ast_childidx(t_params, i)))
              NONE
              NONE
              TREE(eph)));
          return true;
        }

        token_id c_cap = TK_NONE;
        token_id c_eph = TK_NONE;

        if(cap_series_ends_in_view(ast) ||
          !cap_series_last_conversion_resolved(ast, &c_cap, &c_eph) ||
          (c_cap == TK_NONE) || is_cap_set(c_cap))
          return false;

        REPLACE(astp,
          NODE(TK_NOMINAL,
            NONE
            TREE(ast_child(ast_childidx(t_params, i)))
            NONE
            NODE(c_cap)
            NODE(c_eph)));
        return true;
      }
    }

    return true;
  }

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
  {
    if(!name_lambda_typeparams(&c, def_args, t_params))
      return false;
  }

  return true;
}

// Replaces `*astp`, a type that a lambda leaves out, with a copy of `type`,
// from a method's signature, that uses the lambda's type parameters,
// `t_params`. `def_args` names the method's type parameters, and is NULL if the
// method has none. Changes nothing if the lambda's type parameters can't
// express `type`.
static void infer_lambda_type(ast_t** astp, ast_t* type, ast_t* def_args,
  ast_t* t_params, pass_opt_t* opt)
{
  ast_t* cleaned = drop_dead_this_aliases(type, true, opt);
  ast_t* copy = sanitise_type(cleaned, opt);

  if(cleaned != type)
    ast_free_unattached(cleaned);

  if((def_args == NULL) || name_lambda_typeparams(&copy, def_args, t_params))
    ast_replace(astp, copy);
  else
    ast_free_unattached(copy);
}

// Reports an error and returns false if the compiler can't decide whether a
// viewpoint simplifies in a type that the lambda leaves out and that is in one
// of `list` that can fit the lambda.
static bool check_inferred_views(pass_opt_t* opt, ast_t* lambda,
  candidate_t* list)
{
  AST_GET_CHILDREN(lambda, receiver_cap, name, t_params, params, captures,
    ret_type);

  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    ast_t* fun_def = c->def;

    if(c->fits == GUARD_REL_NO)
      continue;

    AST_GET_CHILDREN(fun_def, cap, id, def_t_params, def_params, def_result);
    ast_t* def_param = ast_child(def_params);

    for(ast_t* param = ast_child(params);
      (param != NULL) && (def_param != NULL); param = ast_sibling(param))
    {
      if(omits_param_type(param) && viewpoint_report_undecided(opt, lambda,
        ast_childidx(def_param, 1)))
        return false;

      def_param = ast_sibling(def_param);
    }

    if((ast_id(ret_type) == TK_NONE) &&
      viewpoint_report_undecided(opt, lambda, def_result))
      return false;
  }

  return true;
}

// Adds to the last error why a lambda gets no types from its context. If
// `chosen` has several, the lambda can be each of them. It can't be the ones in
// `candidates` that have a reason.
static void add_candidate_notes(pass_opt_t* opt, candidate_t* candidates,
  candidate_t* chosen)
{
  if(only_candidate(chosen) == NULL)
  {
    for(candidate_t* c = chosen; c != NULL; c = c->next)
    {
      ast_error_continue(opt->check.errors, c->def,
        "this lambda interface is inferred, but it's not the only one");
    }
  }

  for(candidate_t* c = candidates; c != NULL; c = c->next)
  {
    if(c->why_not != NULL)
    {
      ast_error_continue(opt->check.errors, c->def,
        "the lambda can't be this type, because %s", c->why_not);
    }
  }
}

// Whether `ast`, a part of a lambda, names the `this` of the lambda's own
// method in a viewpoint.
static bool names_lambdas_this(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_THISTYPE:
      return !ast_checkflag(ast, AST_FLAG_ENCLOSING_THIS);

    case TK_LAMBDA:
      // Capture values and `_` capture types evaluate in the enclosing lambda.
      return names_lambdas_this(ast_childidx(ast, 4));

    case TK_BARELAMBDA:
    case TK_FUN:
    case TK_NEW:
    case TK_BE:
      return false;

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(names_lambdas_this(child))
      return true;
  }

  return false;
}

bool expr_lambda(pass_opt_t* opt, ast_t** astp)
{
  pony_assert(astp != NULL);
  ast_t* ast = *astp;
  pony_assert(ast != NULL);

  AST_GET_CHILDREN(ast, receiver_cap, name, t_params, params, captures,
    ret_type, raises, body, obj_cap);

  // Whether every parameter type is written, before inference fills any in from
  // the lambda's context.
  bool written_params = true;
  for(ast_t* p = ast_child(params); written_params && (p != NULL);
    p = ast_sibling(p))
  {
    if(ast_id(ast_childidx(p, 1)) == TK_NONE)
      written_params = false;
  }
  bool written_types = written_params && (ast_id(ret_type) != TK_NONE);

  // Only a box method can have a viewpoint through its own `this`.
  if((ast_id(ast) == TK_LAMBDA) && (ast_id(receiver_cap) == TK_NONE) &&
    (names_lambdas_this(t_params) || names_lambdas_this(params) ||
      names_lambdas_this(ret_type) || names_lambdas_this(body)))
    ast_setid(receiver_cap, TK_BOX);

  // The lambda is in a call argument, and an error in another argument leaves
  // its parameters without a type. That error is reported already.
  if(!written_params && infer_stopped_by_other_arg(ast))
  {
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return true;
  }

  bool is_partial_app =
    ast_has_annotation(ast, PARTIAL_APP_ANNOTATION, opt->strtab);

  // Try to find an antecedent type, and find possible lambda interfaces in it.
  ast_t* antecedent_owner = NULL;
  size_t error_count = errors_get_count(opt->check.errors);
  bool needs_context = !written_types || is_partial_app ||
    ((ast_id(ast) == TK_LAMBDA) && ((ast_id(receiver_cap) == TK_NONE) ||
    (ast_id(obj_cap) == TK_NONE)));
  ast_t* antecedent_type = find_antecedent_type(opt, ast, NULL,
    needs_context ? ast : NULL, &antecedent_owner);

  // Searching for the antecedent reported an error, such as a default argument
  // that doesn't type-check on the method this is passed to. A parameter left
  // without a type below is then not a second error.
  bool antecedent_reported = errors_get_count(opt->check.errors) != error_count;

  if(needs_context && antecedent_reported && (antecedent_type == NULL))
  {
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return true;
  }

  // The error above needs to know that this is a partial application.
  ast_t* annotation = ast_consumeannotation(ast);
  strip_internal_annotation(&annotation, PARTIAL_APP_ANNOTATION, opt->strtab);
  candidate_t* candidates = NULL;

  // A lambda that leaves nothing out takes nothing from its context.
  if(needs_context && !is_typecheck_error(antecedent_type))
    find_candidates(opt, ast, antecedent_type, NULL, NULL, &candidates);

  // Names the type parameters that the types of the candidates use.
  ast_t* def_args = NULL;
  candidate_t* chosen = NULL;

  if(candidates != NULL)
  {
    token_id cap = (ast_id(ast) == TK_LAMBDA) ?
      lambda_effective_cap(opt, ast) : TK_NONE;
    lambda_shape_t shape = {opt, ast, cap, TK_NONE, false, NULL};

    if(shape.cap != TK_NONE)
      find_recovered_cap(&shape, antecedent_type);

    // The types of a partial application are the ones of the method that it
    // applies, and aren't written in the source.
    if(!is_partial_app)
      shape.written = written_param_types(opt, ast);

    // The checks compare each interface's own `this->` over {ref, val, box}
    // while keeping any enclosing `this->` at the enclosing method's range.
    bool saved_comparing = opt->check.comparing_methods;
    opt->check.comparing_methods = true;

    for(candidate_t* c = candidates; c != NULL; c = c->next)
      check_candidate(&shape, c);

    ast_free_unattached(shape.written);

    // Make the methods use the type parameters of the first one, so that their
    // types can be compared.
    for(candidate_t* c = candidates; c != NULL; c = c->next)
    {
      ast_t* def_t_params = ast_childidx(c->def, 2);

      if((c->fits == GUARD_REL_NO) || (ast_id(def_t_params) == TK_NONE))
        continue;

      if(def_args == NULL)
      {
        def_args = typeargs_naming_typeparams(def_t_params);
      } else {
        ast_t* reified = reify_method_def(c->def, def_t_params, def_args, opt);
        ast_free_unattached(c->def);
        c->def = reified;
      }
    }

    bool decided = choose_candidate(opt, ast, def_args, candidates, &chosen);
    opt->check.comparing_methods = saved_comparing;

    // An error in a written type can be the reason, and says more.
    if(!decided && (is_partial_app || check_written_param_types(opt, ast)))
    {
      ast_error(opt->check.errors, ast,
        "can't determine the types that this lambda gets from its context: a "
        "check of its types stopped before it decided");

      for(candidate_t* c = candidates; c != NULL; c = c->next)
      {
        if(c->fits == GUARD_REL_INDETERMINATE)
        {
          ast_error_continue(opt->check.errors, c->def,
            "ponyc can't tell whether the lambda can be this type");
        }
      }

      ast_error_continue(opt->check.errors, ast, "write the types of the "
        "lambda's parameters, its result type, and its capabilities, as in "
        "{box(x: U8): U8 => x} val");
    } else if(decided && (only_candidate(chosen) != NULL)) {
      // Combining can keep either of two types, so this also checks the
      // candidates from before that. Otherwise their order would matter.
      decided = check_inferred_views(opt, ast, candidates) &&
        check_inferred_views(opt, ast, chosen);
    }

    if(!decided)
    {
      candidates_free(chosen);
      candidates_free(candidates);
      ast_free_unattached(def_args);
      ast_free_unattached(annotation);
      ast_free_unattached(antecedent_owner);
      ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
      return true;
    }
  }

  candidate_t* only = only_candidate(chosen);

  if(only != NULL)
  {
    ast_t* fun_def = only->def;

    // Infer the object cap, receiver cap, and return type if unspecified. If
    // `only` doesn't give one capability, `obj_cap` stays empty, and the lambda
    // gets its default.
    if((ast_id(obj_cap) == TK_NONE) && (ast_id(ast) == TK_LAMBDA) &&
      (only->obj_cap != NULL))
    {
      // The lambda owns the node now, and is freed before the candidate.
      ast_replace(&obj_cap, only->obj_cap);
      only->obj_cap = NULL;
      // This capability is written in the expected type, not in the lambda.
      // With that position, the range of the lambda in pony-lsp can end
      // there. See `Literals.code` in tools/pony-lsp/literals.pony.
      ast_setpos(obj_cap, ast_source(ast), ast_line(ast), ast_pos(ast));
    }

    if(ast_id(receiver_cap) == TK_NONE)
      ast_replace(&receiver_cap, ast_child(fun_def));

    if(ast_id(ret_type) == TK_NONE)
      infer_lambda_type(&ret_type, ast_childidx(fun_def, 4), def_args, t_params,
        opt);

    // Infer the type of any parameters that were left unspecified. The method
    // can have fewer parameters than the lambda. See can_omit_params.
    ast_t* param = ast_child(params);
    ast_t* def_param = ast_child(ast_childidx(fun_def, 3));

    while(param != NULL)
    {
      ast_t* param_type = ast_childidx(param, 1);

      // Give a type-unspecified parameter the type of the expected parameter.
      if((ast_id(param_type) == TK_NONE) && (def_param != NULL))
      {
        infer_lambda_type(&param_type, ast_childidx(def_param, 1), def_args,
          t_params, opt);
      }

      param = ast_sibling(param);
      def_param = (def_param != NULL) ? ast_sibling(def_param) : NULL;
    }
  }

  ast_free_unattached(def_args);

  if(antecedent_owner != NULL)
    ast_free_unattached(antecedent_owner);

  // If any parameters still have no type specified, it's an error.
  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    if(ast_id(ast_childidx(param, 1)) != TK_NONE)
      continue;

    if(!antecedent_reported)
    {
      ast_error(opt->check.errors, param,
        "a lambda parameter must specify a type or be inferable from context");
      add_candidate_notes(opt, candidates, chosen);
    }

    candidates_free(chosen);
    candidates_free(candidates);
    ast_free_unattached(annotation);
    return false;
  }

  // A method can't have a parameter named "_". The name of the expected
  // parameter could be the name of another parameter here, or a name that the
  // body uses.
  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    ast_t* param_id = ast_child(param);

    if(is_name_dontcare(ast_name(param_id)))
    {
      ast_t* new_id = ast_from_string(param_id,
        module_hygienic_id(&opt->check, opt), opt->strtab);
      ast_set_nice_name(new_id, "_", opt->strtab);
      ast_replace(&param_id, new_id);
    }
  }

  bool bare = ast_id(ast) == TK_BARELAMBDA;
  ast_t* members = ast_from(ast, TK_MEMBERS);
  ast_t* last_member = NULL;
  bool failed = false;

  ast_unscope(captures);

  if(bare)
    pony_assert(ast_id(captures) == TK_NONE);

  size_t cap_count = (ast_id(captures) == TK_LAMBDACAPTURES) ?
    ast_childcount(captures) : 0;
  ast_rebind_pair_t* pairs = NULL;
  size_t mapped = 0;

  if(cap_count > 0)
    pairs = (ast_rebind_pair_t*)ponyint_pool_alloc_size(
      cap_count * sizeof(ast_rebind_pair_t));

  // Process captures
  for(ast_t* p = ast_child(captures); p != NULL; p = ast_sibling(p))
  {
    ast_t* field = NULL;
    bool ok = make_capture_field(opt, p, &field);

    if(field != NULL)
    {
      ast_list_append(members, &last_member, field);

      if(pairs != NULL)
      {
        pairs[mapped].from = p;
        pairs[mapped].to = field;
        mapped++;
      }
    }
    else if(!ok)
    {
      // An error occurred, just keep going to potentially find more errors
      failed = true;
    }
  }

  // Remap ast_data references from earlier TK_LAMBDACAPTURE nodes to their
  // newly created TK_FVAR fields before ast_replace frees the TK_LAMBDA.
  if(mapped > 1)
  {
    for(size_t i = 1; i < mapped; i++)
      rebind_ast_data_many(ast_childidx(pairs[i].to, 2), pairs, i);
  }

  if(pairs != NULL)
    ponyint_pool_free_size(cap_count * sizeof(ast_rebind_pair_t), pairs);

  if(failed)
  {
    candidates_free(chosen);
    candidates_free(candidates);

    // members holds the capture values that already moved. Freeing a value
    // also frees the scope that holds its locals.
    ast_free(members);
    ast_free_unattached(annotation);
    return false;
  }

  // Stop the various elements being marked as preserve
  ast_clearflag(t_params, AST_FLAG_PRESERVE);
  ast_clearflag(params, AST_FLAG_PRESERVE);
  ast_clearflag(ret_type, AST_FLAG_PRESERVE);
  ast_clearflag(body, AST_FLAG_PRESERVE);

  const char* fn_name = "apply";

  if(ast_id(name) == TK_ID)
    fn_name = ast_name(name);

  // Copy params and body as closed subtrees so internal references (default
  // argument locals, iftype narrowings) stay paired after the lambda is freed.
  ast_t* params_copy = ast_dup_closed(params);
  ast_t* body_copy = ast_dup_closed(body);

  // Make the apply function
  BUILD(apply, ast,
    NODE(TK_FUN, AST_SCOPE
      ANNOTATE(annotation)
      TREE(receiver_cap)
      ID(fn_name)
      TREE(t_params)
      TREE(params_copy)
      TREE(ret_type)
      NONE
      TREE(raises)
      TREE(body_copy)
      NONE)); // Doc string

  if(ast_checkflag(ast, AST_FLAG_WRITES_THIS_VIEW))
    ast_setflag(apply, AST_FLAG_WRITES_THIS_VIEW);

  ast_list_append(members, &last_member, apply);
  ast_setflag(members, AST_FLAG_PRESERVE);

  BUILD(object, ast,
    NODE(TK_OBJECT, DATA(ast_print_lambda(ast, opt->strtab))
      TREE(obj_cap)
      NONE  // Provides list
      TREE(members)));

  ast_replace(astp, object);

  if(bare)
  {
    BUILD(bare_annotation, *astp,
      NODE(TK_ANNOTATION,
        ID("ponyint_bare")));

    // Record the syntax pass as done to avoid the error about internal
    // annotations.
    ast_pass_record(bare_annotation, PASS_SYNTAX);
    ast_setannotation(*astp, bare_annotation);
  }

  // A lambda with all its types written takes no types from its context.
  if(written_types)
    ast_add_internal_annotation(*astp, TYPED_LAMBDA_ANNOTATION, opt->strtab);

  if(is_partial_app)
    ast_add_internal_annotation(*astp, PARTIAL_APP_ANNOTATION, opt->strtab);

  ast_add_internal_annotation(*astp, LAMBDA_OBJECT_ANNOTATION, opt->strtab);

  // Catch up passes
  size_t before = errors_get_count(opt->check.errors);
  bool ok = (ast_visit(astp, pass_syntax, NULL, opt, PASS_SYNTAX) == AST_OK) &&
    ast_passes_subtree(astp, opt, PASS_EXPR);

  // The lambda can have an error because it has no types from its context.
  if(!ok && !written_types && (only_candidate(chosen) == NULL) &&
    (errors_get_count(opt->check.errors) > before))
    add_candidate_notes(opt, candidates, chosen);

  candidates_free(chosen);
  candidates_free(candidates);
  return ok;
}


static void literal_add_method_names(symtab_t* names, ast_t* members)
{
  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    switch(ast_id(m))
    {
      case TK_FUN:
      case TK_BE:
      case TK_NEW:
      {
        const char* mname = ast_name(ast_childidx(m, 1));
        if(!is_name_dontcare(mname))
          symtab_set_status(names, mname, SYM_DEFINED);
        break;
      }

      case TK_METHODGROUP:
      {
        for(ast_t* gm = ast_child(m); gm != NULL; gm = ast_sibling(gm))
        {
          const char* mname = ast_name(ast_childidx(gm, 1));
          if(!is_name_dontcare(mname))
            symtab_set_status(names, mname, SYM_DEFINED);
        }
        break;
      }

      default: {}
    }
  }
}

// A type that is written once in the program: the body of a type alias, or the
// default type argument of one of its type parameters.
typedef struct walked_type_t
{
  ast_t* type;
  // The type parameters that it leads to.
  astlist_t* typeparams;
  struct walked_type_t* next;
} walked_type_t;

// A walk over a provides list. It visits each reached trait or interface
// through `visit`, going through each alias body once however often aliases
// use each other.
typedef struct provides_walk_t
{
  bool (*visit)(void* ctx, ast_t* def);
  void* ctx;
  bool stop;
  walked_type_t* walked;
} provides_walk_t;

static void walk_provided_type(provides_walk_t* walk, ast_t* type,
  astlist_t** typeparams);

// Walks `type`, unless the walk did that before. Returns the type parameters
// that it leads to. The walk keeps the list.
static astlist_t* walk_written_type(provides_walk_t* walk, ast_t* type)
{
  for(walked_type_t* w = walk->walked; w != NULL; w = w->next)
  {
    if(w->type == type)
      return w->typeparams;
  }

  // The type alias recursion pass has already rejected an alias that reaches
  // itself this way, so this ends.
  astlist_t* typeparams = NULL;
  walk_provided_type(walk, type, &typeparams);

  walked_type_t* w = POOL_ALLOC(walked_type_t);
  w->type = type;
  w->typeparams = typeparams;
  w->next = walk->walked;
  walk->walked = w;
  return typeparams;
}

// Walks the type arguments of a reference to the alias `def`, for the type
// parameters in `reached`. `followed` has the ones that this did already for
// the reference. The type arguments can lead to type parameters of the alias
// that the reference is in, which this adds to `typeparams`.
static void walk_typearg_provided_types(provides_walk_t* walk, ast_t* def,
  ast_t* typeargs, astlist_t* reached, astlist_t** followed,
  astlist_t** typeparams)
{
  size_t index = 0;

  for(ast_t* param = ast_child(ast_childidx(def, 1));
    !walk->stop && (param != NULL); param = ast_sibling(param), index++)
  {
    if((astlist_find(reached, param) == NULL) ||
      (astlist_find(*followed, param) != NULL))
      continue;

    *followed = astlist_push(*followed, param);
    ast_t* arg = ast_childidx(typeargs, index);

    if(arg != NULL)
    {
      walk_provided_type(walk, arg, typeparams);
      continue;
    }

    // An argument left out takes the parameter's default, which can use the
    // other type parameters of the alias.
    ast_t* default_type = ast_childidx(param, 2);

    if(ast_id(default_type) != TK_NONE)
      walk_typearg_provided_types(walk, def, typeargs,
        walk_written_type(walk, default_type), followed, typeparams);
  }
}

// Walks `type`. Adds the type parameters that it leads to, apart from those of
// the aliases in it, to `typeparams`.
static void walk_provided_type(provides_walk_t* walk, ast_t* type,
  astlist_t** typeparams)
{
  if(walk->stop)
    return;

  switch(ast_id(type))
  {
    // A literal can only provide a union if its members are all the same type,
    // as in type U[A] is (A | T) with T for A.
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); !walk->stop && (child != NULL);
        child = ast_sibling(child))
        walk_provided_type(walk, child, typeparams);
      break;

    // A type alias can be for a viewpoint such as box->T, which is T box.
    case TK_ARROW:
      walk_provided_type(walk, ast_childidx(type, 1), typeparams);
      break;

    case TK_TYPEPARAMREF:
    {
      ast_t* param = (ast_t*)ast_data(type);

      if((param != NULL) && (astlist_find(*typeparams, param) == NULL))
        *typeparams = astlist_push(*typeparams, param);
      break;
    }

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
    {
      bool nominal = ast_id(type) == TK_NOMINAL;
      ast_t* def = nominal ? names_def(type) : (ast_t*)ast_data(type);

      if(def == NULL)
        break;

      switch(ast_id(def))
      {
        case TK_TYPE:
        {
          ast_t* body = typealias_body(def);

          if(body == NULL)
            break;

          astlist_t* followed = NULL;
          walk_typearg_provided_types(walk, def,
            ast_childidx(type, nominal ? 2 : 1), walk_written_type(walk, body),
            &followed, typeparams);
          astlist_free(followed);
          break;
        }

        // Every named trait and interface has finished the traits pass, so
        // its members include the methods it inherits.
        case TK_TRAIT:
        case TK_INTERFACE:
          if(walk->visit(walk->ctx, def))
            walk->stop = true;
          break;

        default: {}
      }
      break;
    }

    default: {}
  }
}

static void walk_provides_list(ast_t* provides,
  bool (*visit)(void* ctx, ast_t* def), void* ctx)
{
  provides_walk_t walk = {visit, ctx, false, NULL};
  // The type parameters that the provides list leads to. They reach no traits
  // or interfaces, because a literal can't provide a type parameter.
  astlist_t* typeparams = NULL;

  for(ast_t* p = ast_child(provides); !walk.stop && (p != NULL);
    p = ast_sibling(p))
    walk_provided_type(&walk, p, &typeparams);

  astlist_free(typeparams);

  while(walk.walked != NULL)
  {
    walked_type_t* w = walk.walked;
    walk.walked = w->next;
    astlist_free(w->typeparams);
    POOL_FREE(walked_type_t, w);
  }
}

static bool visit_add_method_names(void* ctx, ast_t* def)
{
  literal_add_method_names((symtab_t*)ctx, ast_childidx(def, 4));
  return false;
}

void literal_add_provided_method_names(symtab_t* names, ast_t* provides)
{
  walk_provides_list(provides, visit_add_method_names, names);
}

static bool local_overrides_provided_be(ast_t* members, const char* name)
{
  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if((ast_id(m) == TK_FUN) && (ast_name(ast_childidx(m, 1)) == name) &&
      (ast_id(ast_child(m)) == TK_TAG) &&
      (ast_id(ast_childidx(m, 5)) == TK_NONE))
      return true;
  }

  return false;
}

typedef struct actor_provides_ctx_t
{
  ast_t* members;
  bool inherits_be;
} actor_provides_ctx_t;

static bool visit_check_inherited_be(void* ctx_ptr, ast_t* def)
{
  actor_provides_ctx_t* ctx = (actor_provides_ctx_t*)ctx_ptr;
  ast_t* provided_members = ast_childidx(def, 4);

  for(ast_t* pm = ast_child(provided_members); pm != NULL; pm = ast_sibling(pm))
  {
    switch(ast_id(pm))
    {
      case TK_BE:
      {
        const char* name = ast_name(ast_childidx(pm, 1));

        if(!local_overrides_provided_be(ctx->members, name))
        {
          ctx->inherits_be = true;
          return true;
        }
        break;
      }

      case TK_METHODGROUP:
      {
        // Only lift for an unguarded behaviour in the group: guarded iftype
        // specializations may be eliminated for the literal's concrete type
        // arguments during PASS_TRAITS.
        for(ast_t* gm = ast_child(pm); gm != NULL; gm = ast_sibling(gm))
        {
          if((ast_id(gm) == TK_BE) && (ast_id(ast_childidx(gm, 5)) == TK_NONE))
          {
            const char* name = ast_name(ast_childidx(gm, 1));

            if(!local_overrides_provided_be(ctx->members, name))
            {
              ctx->inherits_be = true;
              return true;
            }
          }
        }
        break;
      }

      default: {}
    }
  }

  return false;
}

bool object_literal_is_actor(ast_t* literal)
{
  pony_assert(ast_id(literal) == TK_OBJECT);
  ast_t* members = ast_childidx(literal, 2);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == TK_BE)
      return true;
  }

  ast_t* provides = ast_childidx(literal, 1);

  if((provides == NULL) || (ast_id(provides) == TK_NONE))
    return false;

  actor_provides_ctx_t ctx = {members, false};
  walk_provides_list(provides, visit_check_inherited_be, &ctx);
  return ctx.inherits_be;
}

// The literal and the state of the capture scan of its methods and, for an
// actor literal, its field initialisers.
typedef struct capture_scan_t
{
  // The literal where it is written, and its lowered field initialisers or,
  // when it has none, the arguments of its constructor call.
  ast_t* ctx;
  ast_t* inits;

  // The names of the methods the literal inherits. The traits pass adds them
  // to the literal after the scan, so the literal's own scope lacks them.
  symtab_t* inherited;

  // Whether the literal becomes a primitive with synthesized eq and ne if
  // the scan captures nothing.
  bool may_synthesize_comparable;

  // Set when the scan didn't capture a bare eq or ne, because the literal's
  // synthesized method may define it.
  bool deferred_comparable;

  // Set for the second scan, which reports an error for each bare eq or ne
  // the first scan deferred.
  bool reporting_comparable;

  // The field of an actor literal whose initialiser the scan is in, or NULL.
  ast_t* init_field;

  // The parameters of the literal's create. An actor literal's consuming
  // captures are among them (CONSUMING_CAPTURE_ANNOTATION).
  ast_t* create_params;

  // Whether the scan is in a field initialiser or a method of an object literal
  // nested in the literal, or in the body of a nested lambda. ast_get doesn't
  // find what they declare.
  bool in_nested_literal;
} capture_scan_t;

// Whether def is the field whose initialiser the scan is in, or a later field
// of the same literal. Only the earlier fields are visible in a field's
// initialiser, so such a name refers to a variable outside the literal. The
// literal's methods are visible there, wherever they are written.
static bool is_current_or_later_field(capture_scan_t* scan, ast_t* def)
{
  if((scan->init_field == NULL) || (def == NULL))
    return false;

  switch(ast_id(def))
  {
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      break;

    default:
      return false;
  }

  for(ast_t* f = scan->init_field; f != NULL; f = ast_sibling(f))
  {
    if(f == def)
      return true;
  }

  return false;
}

// Returns the parameter of create that holds the outer variable or field path
// `name`, which a field initialiser of the actor literal consumes, or NULL.
static ast_t* consuming_capture_param(pass_opt_t* opt, capture_scan_t* scan,
  const char* name)
{
  for(ast_t* p = ast_child(scan->create_params); p != NULL;
    p = ast_sibling(p))
  {
    if(ast_has_annotation(p, CONSUMING_CAPTURE_ANNOTATION, opt->strtab) &&
      (ast_nice_name(ast_child(p)) == name))
      return p;
  }

  return NULL;
}

// Make ast, a reference or a lambda capture without a value, refer to the
// captured field or the create parameter c_id.
static void refer_to_capture(pass_opt_t* opt, ast_t* ast, ast_t* c_id,
  const char* name)
{
  ast_t* id = ast_setdata(ast_from_string(ast, ast_name(c_id), opt->strtab),
    (void*)name);

  if(ast_id(ast) == TK_REFERENCE)
  {
    ast_t* old_id = ast_child(ast);
    ast_replace(&old_id, id);
  } else {
    pony_assert(ast_id(ast) == TK_LAMBDACAPTURE);
    BUILD(ref, ast, NODE(TK_REFERENCE, TREE(id)));
    ast_t* value = ast_childidx(ast, 2);
    ast_replace(&value, ref);
  }
}

// Whether `name`, used at `site`, is something the literal, or a literal
// nested in it, defines. If not, sets `renamed` to whether it is also a field
// of the literal that isn't visible at `site`, so that a capture of it needs
// another name. `replaced` is whether the caller gives the use another name in
// any case.
static bool literal_defines(pass_opt_t* opt, capture_scan_t* scan, ast_t* site,
  const char* name, bool replaced, bool* renamed)
{
  ast_t* def = ast_get(site, name);
  *renamed = is_current_or_later_field(scan, def);

  if((def != NULL) && !*renamed)
    return true;

  // If a capture keeps the name and a local has it too, the scope pass reports
  // that. It can't if the use gets another name. In a shared `match` body, such
  // a use isn't captured if one of the cases declares the name, and a copy that
  // needs the outer variable is then an error.
  shared_body_t shared = (replaced || *renamed) ? SHARED_BODY_ANY_CASE :
    SHARED_BODY_EVERY_CASE;

  if(scan->in_nested_literal && literal_declares_at(opt, site, NULL, name,
    shared))
    return true;

  // An inherited method blocks capturing, as a declared one does.
  sym_status_t inherited;
  symtab_find(scan->inherited, name, &inherited);
  return inherited != SYM_NONE;
}

static bool is_comparable_name(pass_opt_t* opt, const char* name)
{
  return (name == stringtab(opt->strtab, "eq")) ||
    (name == stringtab(opt->strtab, "ne"));
}

// The annotation on a literal whose site has a variable it could capture for
// a bare `name`, eq or ne.
static const char* site_variable_annotation(pass_opt_t* opt, const char* name)
{
  return (name == stringtab(opt->strtab, "eq")) ?
    SITE_EQ_VARIABLE_ANNOTATION : SITE_NE_VARIABLE_ANNOTATION;
}

// The object literal whose method holds `ast`, or NULL.
static ast_t* enclosing_literal(ast_t* ast)
{
  for(ast_t* p = ast_parent(ast); p != NULL; p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_CLASS:
      case TK_ACTOR:
      case TK_PRIMITIVE:
        return ast_checkflag(p, AST_FLAG_OBJECT_LITERAL) ? p : NULL;

      case TK_STRUCT:
      case TK_TRAIT:
      case TK_INTERFACE:
      case TK_TYPE:
      case TK_MODULE:
        return NULL;

      default: {}
    }
  }

  return NULL;
}

static bool is_inside(ast_t* ast, ast_t* outer)
{
  for(ast_t* p = ast; p != NULL; p = ast_parent(p))
  {
    if(p == outer)
      return true;
  }

  return false;
}

// Whether a bare eq or ne written at `site` names a variable a literal there
// could capture. `refdef` is what the name means at `site`. A lookup from an
// enclosing literal's method reaches the enclosing literal's members and then
// the file it is added to, never where the enclosing literal is written. So
// when the name is not a member or local of that enclosing literal, or is the
// eq or ne it synthesizes, the answer is false in code that doesn't capture,
// and otherwise the one recorded where the enclosing literal is written.
static bool is_comparable_variable(pass_opt_t* opt, ast_t* site,
  ast_t* refdef, const char* name)
{
  ast_t* literal = enclosing_literal(site);

  if((literal != NULL) &&
    ((refdef == NULL) || !is_inside(refdef, literal) ||
      ((ast_id(refdef) == TK_FUN) &&
        ast_checkflag(refdef, AST_FLAG_SYNTHESIZED))))
  {
    // A default argument, a bare method and a constructor's own code don't
    // capture, so a name in them never reaches where the enclosing literal is
    // written. An actor literal's field initialisers capture, and they are in
    // its constructors.
    ast_t* method = opt->check.frame->method;

    if((opt->check.frame->def_arg != NULL) || ((method != NULL) &&
      (((ast_id(method) == TK_NEW) && !ast_in_type_field_init(site)) ||
        (ast_id(ast_child(method)) == TK_AT))))
      return false;

    return ast_has_annotation(literal, site_variable_annotation(opt, name),
      opt->strtab);
  }

  if(refdef == NULL)
    return false;

  return is_capturable_def(refdef) &&
    (capture_def_unreachable(opt, refdef) == NULL);
}

// Capture the variable `name` from where the literal is written, if the
// literal doesn't define it. `ast` is a bare reference (`reference` true) or
// a nested lambda's explicit capture without a value.
static bool capture_by_name(pass_opt_t* opt, capture_scan_t* scan,
  ast_t* ast, const char* name, bool reference, ast_t* captures,
  ast_t** last_capture)
{
  if(is_name_dontcare(name))
    return true;

  bool comparable = reference && is_comparable_name(opt, name);
  ast_t* ctx = scan->ctx;
  ast_t* inits = scan->inits;
  ast_t* refdef = ast_get(ctx, name);

  // There's no variable to capture. The passes that run on the nested literal
  // report the name if it means nothing there. A bare eq or ne can be the one
  // that the nested literal synthesizes, also when it is a method where the
  // outer literal is written. This is before literal_defines because that
  // searches the whole body of a nested literal.
  if(scan->in_nested_literal && ((refdef == NULL) ||
    (comparable && !is_comparable_variable(opt, ctx, refdef, name))))
    return true;

  // A variable that a field initialiser consumes is a parameter of create,
  // not a field. The initialisers use the parameter. A method can't.
  const char* nice = ast_nice_name(ast_child(ast));
  ast_t* consumed = consuming_capture_param(opt, scan, nice);
  bool replaced = (consumed != NULL) && (scan->init_field != NULL);
  bool renamed;

  if(literal_defines(opt, scan, ast, name, replaced, &renamed))
    return true;

  if(consumed != NULL)
  {
    if(scan->reporting_comparable)
      return true;

    if(replaced)
    {
      refer_to_capture(opt, ast, ast_child(consumed), nice);
      return true;
    }

    ast_error(opt->check.errors, ast,
      "cannot capture \"%s\", a field initialiser of this object literal "
      "consumes it", name);
    ast_error_continue(opt->check.errors, consumed,
      "a field initialiser consumes it here");
    return false;
  }

  if(scan->reporting_comparable && !comparable)
    return true;

  // With no outer variable to capture, a bare eq or ne calls the literal's
  // own synthesized method, if the literal becomes a primitive.
  bool deferred = comparable && scan->may_synthesize_comparable &&
    !is_comparable_variable(opt, ctx, refdef, name);

  if(scan->reporting_comparable)
  {
    // The first scan checked every other name.
    if(!deferred)
      return true;
  } else if(deferred) {
    scan->deferred_comparable = true;
    return true;
  }

  if(refdef == NULL)
  {
    ast_error(opt->check.errors, ast,
      "cannot capture \"%s\", variable not defined", name);
    // Look in the method that uses the name, then in the literal's own field
    // initialisers and the code before the literal.
    if(!refer_ended_local_info(opt, NULL, ast, name))
      refer_ended_local_info(opt, inits, ctx, name);
    return false;
  }

  if(!validate_capture_def(opt, ast, ast, refdef, name))
    return false;

  // Check if we've already captured it
  for(ast_t* p = ast_child(captures); p != NULL; p = ast_sibling(p))
  {
    AST_GET_CHILDREN(p, c_name, c_type, c_value);
    bool c_renamed = ast_name(c_name) != ast_name(ast_child(c_value));

    if((name != ast_name(ast_child(c_value))) || (renamed != c_renamed))
      continue;

    // The field has the position of the first use of it, because a use that is
    // written before the field is an error.
    if((ast_line(ast) < ast_line(p)) || ((ast_line(ast) == ast_line(p)) &&
      (ast_pos(ast) < ast_pos(p))))
    {
      ast_setpos(p, NULL, ast_line(ast), ast_pos(ast));
      ast_setpos(c_name, NULL, ast_line(ast), ast_pos(ast));
      ast_setpos(c_value, NULL, ast_line(ast), ast_pos(ast));
    }

    if(renamed)
      refer_to_capture(opt, ast, c_name, nice);

    return true;
  }

  ast_t* type = capture_type(opt, ast, refdef, ctx);

  if(is_typecheck_error(type))
  {
    ast_free_unattached(type);
    return false;
  }

  ast_t* sanitised = sanitise_type(type, opt);
  ast_free_unattached(type);
  type = sanitised;
  mark_enclosing_this(type);

  const char* field_name =
    renamed ? module_hygienic_id(&opt->check, opt) : name;

  // The field is at the use. `Literals.is_capture` and
  // `Literals.is_implicit_capture` in tools/pony-lsp/literals.pony match this
  // position. If it differs, pony-lsp shows inlay hints where a captured
  // variable is used.
  BUILD(field, ast,
    NODE(TK_FVAR,
      NICE_ID(field_name, nice)
      TREE(type)
      NODE(TK_REFERENCE, NICE_ID(name, nice))
      NONE));

  if(renamed)
    refer_to_capture(opt, ast, ast_child(field), nice);

  ast_list_append(captures, last_capture, field);
  return true;
}


// A field initialiser's consume of a field path from an outer variable, such
// as `consume h.b`, is a consuming capture: make it consume the parameter of
// create that holds the value. If the literal also consumes the variable, the
// path isn't one: it is a path from the parameter that holds the variable.
// Returns whether `consume` is a consuming capture of a path. A consume of
// an outer variable itself is a reference, which capture_by_name handles.
static bool refer_to_consumed_path(pass_opt_t* opt, capture_scan_t* scan,
  ast_t* consume)
{
  ast_t* term = ast_childidx(consume, 1);

  if(ast_id(term) != TK_DOT)
    return false;

  ast_t* root_id;
  const char* path = literal_consume_path(opt, term, &root_id);

  if(path == NULL)
    return false;

  ast_t* param = consuming_capture_param(opt, scan, path);

  if(param == NULL)
    return false;

  // The path starts at an outer variable only if the literal doesn't define
  // its first name.
  bool renamed;

  if(literal_defines(opt, scan, root_id, ast_name(root_id), true, &renamed))
    return false;

  BUILD(ref, ast_parent(root_id),
    NODE(TK_REFERENCE, NICE_ID(ast_name(ast_child(param)), path)));
  ast_replace(&term, ref);
  return true;
}

static bool capture_from_reference(pass_opt_t* opt, capture_scan_t* scan,
  ast_t* ast, ast_t* captures, ast_t** last_capture)
{
  // A pre-bound definition may not be in local scope.
  ast_t* bound = (ast_t*)ast_data(ast);
  if((bound != NULL) && is_written_binding(bound))
    return true;

  return capture_by_name(opt, scan, ast, ast_name(ast_child(ast)), true,
    captures, last_capture);
}


static bool capture_from_expr(pass_opt_t* opt, capture_scan_t* scan,
  ast_t* ast, ast_t* capture, ast_t** last_capture);

// Scan the body of a nested lambda or of a method of a nested object literal.
// When the nested one becomes a class, it captures from the literal, not from
// where the literal is written, so the literal captures what the body names.
static bool capture_from_nested_body(pass_opt_t* opt, capture_scan_t* scan,
  ast_t* body, ast_t* capture, ast_t** last_capture)
{
  bool in_nested_literal = scan->in_nested_literal;
  scan->in_nested_literal = true;
  bool ok = true;

  // The body itself can be preserved (AST_FLAG_PRESERVE).
  for(ast_t* p = ast_child(body); p != NULL; p = ast_sibling(p))
  {
    if(!capture_from_expr(opt, scan, p, capture, last_capture))
      ok = false;
  }

  scan->in_nested_literal = in_nested_literal;
  return ok;
}

// Keep in sync with lambda_expr_captures_outer: changes to implicit capture
// rules here also affect whether a box/tag lambda becomes a val primitive.
static bool capture_from_expr(pass_opt_t* opt, capture_scan_t* scan,
  ast_t* ast, ast_t* capture, ast_t** last_capture)
{
  // Skip preserved ASTs.
  if(ast_checkflag(ast, AST_FLAG_PRESERVE))
    return true;

  bool ok = true;

  if((ast_id(ast) == TK_CONSUME) && (scan->init_field != NULL) &&
    refer_to_consumed_path(opt, scan, ast))
    return true;

  if(ast_id(ast) == TK_REFERENCE)
  {
    // Try to capture references.
    if(!capture_from_reference(opt, scan, ast, capture, last_capture))
      ok = false;
  }
  else if(ast_id(ast) == TK_LAMBDA)
  {
    // Process nested lambda captures sequentially with a transient scope so
    // references to earlier captures of the inner lambda are not captured
    // from the outer context.
    ast_t* cap_list = ast_childidx(ast, 4);
    bool scoped = false;

    if((ast_id(cap_list) == TK_LAMBDACAPTURES) && !ast_has_scope(cap_list))
    {
      ast_scope(cap_list);
      scoped = true;
    }

    for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
    {
      if(p == cap_list)
      {
        for(ast_t* c = ast_child(cap_list); c != NULL; c = ast_sibling(c))
        {
          ast_t* val = ast_childidx(c, 2);
          const char* cname = ast_name(ast_child(c));

          if(ast_id(val) == TK_NONE)
          {
            if(!capture_by_name(opt, scan, c, cname, false, capture,
              last_capture))
              ok = false;
          }
          else if(!capture_from_expr(opt, scan, val, capture,
            last_capture))
          {
            ok = false;
          }

          if(scoped && !is_name_dontcare(cname))
          {
            symtab_t* tab = ast_get_symtab(cap_list);

            if(symtab_find(tab, cname, NULL) == NULL)
              symtab_add(tab, cname, c, SYM_DEFINED, opt->strtab);
          }
        }
      }
      else if(!capture_from_expr(opt, scan, p, capture, last_capture))
      {
        ok = false;
      }
    }

    if(scoped)
      ast_unscope(cap_list);

    if(!capture_from_nested_body(opt, scan, ast_childidx(ast, 7), capture,
      last_capture))
      ok = false;
  }
  else if(ast_id(ast) == TK_OBJECT)
  {
    // A nested literal that isn't an actor has its field initialisers run
    // where it is written. One that is an actor captures the variables that its
    // field initialisers name there. A bare method can't capture.
    bool in_nested_literal = scan->in_nested_literal;
    scan->in_nested_literal = true;

    for(ast_t* m = ast_child(ast_childidx(ast, 2)); m != NULL;
      m = ast_sibling(m))
    {
      switch(ast_id(m))
      {
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
          if(!capture_from_expr(opt, scan, ast_childidx(m, 2), capture,
            last_capture))
            ok = false;

          break;

        case TK_FUN:
        case TK_BE:
          if((ast_id(ast_child(m)) != TK_AT) &&
            !capture_from_nested_body(opt, scan, ast_childidx(m, 7), capture,
              last_capture))
            ok = false;

          break;

        default: {}
      }
    }

    scan->in_nested_literal = in_nested_literal;
  }
  else if(ast_id(ast) == TK_IFDEF)
  {
    // The names in the condition are build flags. In a nested literal they can
    // still be references, because sugar hasn't run on all of it.
    for(ast_t* p = ast_childidx(ast, 1); p != NULL; p = ast_sibling(p))
    {
      if(!capture_from_expr(opt, scan, p, capture, last_capture))
        ok = false;
    }
  }
  else
  {
    // Proceed down through all child ASTs.
    for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
    {
      if(!capture_from_expr(opt, scan, p, capture, last_capture))
        ok = false;
    }
  }

  return ok;
}


// The sugar pass moves an actor literal's field initialisers into its
// constructors. Scan each one with the field it initialises.
static bool capture_from_field_inits(pass_opt_t* opt, capture_scan_t* scan,
  ast_t* members, ast_t* ctor, ast_t* capture, ast_t** last_capture)
{
  bool ok = true;
  ast_t* body = ast_childidx(ctor, 7);

  for(ast_t* e = ast_child(body); e != NULL; e = ast_sibling(e))
  {
    if(ast_id(e) != TK_ASSIGN)
      continue;

    AST_GET_CHILDREN(e, left, right);

    if(!ast_is_type_field_init(right))
      continue;

    const char* fname = ast_name(ast_child(left));
    ast_t* field = NULL;

    for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
    {
      token_id mid = ast_id(m);

      if(((mid == TK_FVAR) || (mid == TK_FLET) || (mid == TK_EMBED)) &&
        (ast_name(ast_child(m)) == fname))
      {
        field = m;
        break;
      }
    }

    pony_assert(field != NULL);
    scan->init_field = field;

    if(!capture_from_expr(opt, scan, right, capture, last_capture))
      ok = false;

    scan->init_field = NULL;
  }

  return ok;
}


static bool capture_from_methods(pass_opt_t* opt, capture_scan_t* scan,
  ast_t* members, ast_t* capture, ast_t** last_capture)
{
  bool ok = true;

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    switch(ast_id(p))
    {
      case TK_NEW:
      {
        if(!capture_from_field_inits(opt, scan, members, p, capture,
          last_capture))
          ok = false;

        break;
      }

      case TK_FUN:
      case TK_BE:
      {
        if(ast_id(ast_child(p)) != TK_AT)
        {
          ast_t* body = ast_childidx(p, 7);

          if(!capture_from_expr(opt, scan, body, capture, last_capture))
            ok = false;
        }

        break;
      }

      case TK_METHODGROUP:
      {
        ast_t* mg_child = ast_child(p);
        while(mg_child != NULL)
        {
          if(ast_id(mg_child) == TK_NEW)
          {
            if(!capture_from_field_inits(opt, scan, members, mg_child, capture,
              last_capture))
              ok = false;
          }
          else if(ast_id(ast_child(mg_child)) != TK_AT)
          {
            ast_t* body = ast_childidx(mg_child, 7);

            if(!capture_from_expr(opt, scan, body, capture, last_capture))
              ok = false;
          }
          mg_child = ast_sibling(mg_child);
        }
        break;
      }

      default: {}
    }
  }

  return ok;
}


static bool capture_from_type(pass_opt_t* opt, ast_t* ctx, ast_t* inits,
  ast_t** def, ast_t* create_params, bool may_synthesize_comparable,
  ast_t* capture, ast_t** last_capture)
{
  // Turn any free variables into fields.
  if(!ast_passes_type(def, opt, PASS_SCOPE))
    return false;

  capture_scan_t scan = {ctx, inits, symtab_new(), may_synthesize_comparable,
    false, false, NULL, create_params, false};
  literal_add_provided_method_names(scan.inherited, ast_childidx(*def, 3));

  ast_t* members = ast_childidx(*def, 4);
  bool ok = capture_from_methods(opt, &scan, members, capture, last_capture);

  // A capture gives the literal a field, so it is not a primitive and has no
  // synthesized eq or ne. Check the bare eq and ne names again as captures.
  if(scan.deferred_comparable && (ast_child(capture) != NULL))
  {
    scan.reporting_comparable = true;

    if(!capture_from_methods(opt, &scan, members, capture, last_capture))
      ok = false;
  }

  symtab_free(scan.inherited);

  // Reset the scope. This empties every symtab in the subtree, so the scope
  // pass re-runs over it during the catch up. Passes that establish scope
  // bindings must therefore be idempotent on re-entry and must re-establish
  // those bindings here — see scope_field_init, which runs the scope pass again
  // on a nested literal's field initialisers and a nested lambda's capture
  // values.
  ast_clear(*def);
  return ok;
}


static ast_t* add_field_param_to_object(pass_opt_t* opt, ast_t* field,
  ast_t* assign_from, ast_t* arg, ast_t* class_members, ast_t* create_params,
  ast_t* create_body, ast_t* call_args, ast_t** out_class_field)
{
  AST_GET_CHILDREN(field, id, type);
  ast_t* p_id = ast_from_string(id, module_hygienic_id(&opt->check, opt),
    opt->strtab);

  // The field and the parameter each get a copy of the type. The type of an
  // inferred capture has no mark yet.
  ast_mark_copied(type, COPY_SAME);

  BUILD(param, field,
    NODE(TK_PARAM,
      TREE(p_id)
      TREE(type)
      NONE));

  BUILD(assign, assign_from,
    NODE(TK_ASSIGN,
      NODE(TK_REFERENCE, TREE(id))
      NODE(TK_CONSUME, NODE(TK_NONE) NODE(TK_REFERENCE, TREE(p_id)))));

  ast_t* class_field = ast_add(class_members, field);
  if(out_class_field != NULL)
    *out_class_field = class_field;
  ast_append(create_params, param);
  ast_append(create_body, assign);
  ast_append(call_args, arg);
  return arg;
}


// A consumed trn value has no other mutable alias, so it can go to another
// actor as a val. Give each trn part of `*typep`, which the caller owns, the
// type that `consume val` gives it. An alias of a trn stays as it is. A type
// that still has a part that isn't sendable is rejected as a parameter of the
// actor's create. `pos` is the consume. Returns whether the type changed.
static bool widen_trn_to_val(pass_opt_t* opt, ast_t** typep, ast_t* pos)
{
  ast_t* type = *typep;
  bool changed = false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* c = child;

        if(widen_trn_to_val(opt, &c, pos))
          changed = true;

        child = c;
      }

      if(changed && (ast_id(type) == TK_UNIONTYPE))
        merge_same_members(typep, opt);

      break;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if((type_cap(type) != TK_TRN) || (type_eph(type) == TK_ALIASED))
        break;

      ast_t* val = consume_type(type, TK_VAL, true, pos, opt);

      if(val == NULL)
        break;

      type_set_eph(val, TK_NONE);
      ast_replace(typep, val);
      changed = true;
      break;
    }

    case TK_TYPEALIASREF:
    {
      // An alias means what its body means. Keep the alias when its body has
      // no trn part.
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        break;

      if(widen_trn_to_val(opt, &unfolded, pos))
      {
        ast_replace(typep, unfolded);
        changed = true;
      } else {
        ast_free_unattached(unfolded);
      }

      break;
    }

    default: {}
  }

  return changed;
}

// Give the actor literal's create a parameter for a consuming capture, and
// its constructor call the consume as the argument. The refer pass checked
// the consume where the literal is written (add_consuming_captures in
// pass/refer.c).
static bool add_consuming_capture(pass_opt_t* opt, ast_t* literal,
  ast_t* capture, ast_t* create_params, ast_t* call_args)
{
  AST_GET_CHILDREN(capture, id, c_type, init);

  // The type of create's parameter is an alias of the type that the consume
  // gives. If it were ephemeral, an initialiser could read the parameter and
  // then consume it, and get two unaliased references to one iso. The declared
  // type of what is consumed isn't enough: what a field gives depends on the
  // capability of the object it is taken from.
  if(!ast_passes_subtree(&init, opt, PASS_EXPR))
    return false;

  ast_t* consume = ast_child(init);
  ast_t* term = ast_childidx(consume, 1);
  ast_t* type = ast_type(consume);

  if((type == NULL) || is_typecheck_error(type))
    return false;

  // The parameter is at the first name of the operand, which is where the
  // program names what it holds.
  ast_t* at = term;

  while((ast_child(at) != NULL) && (ast_id(ast_child(at)) != TK_ID))
    at = ast_child(at);

  // The type is written for the literal's class, as a captured field's is
  // (capture_type).
  leaving_fault_t fault = LEAVING_FAULT_NONE;
  ast_t* written = typeparam_write_for_literal(opt, type, literal, &fault);

  if(written == NULL)
  {
    capture_type_unwritable(opt, term, type, &fault);

    // Without a parameter, the name would be captured as if the literal didn't
    // consume it, and get a second error.
    BUILD(failed, at,
      NODE(TK_PARAM,
        NICE_ID(ast_name(id), ast_nice_name(id))
        NODE(TK_ERRORTYPE)
        NONE));
    ast_add_internal_annotation(failed, CONSUMING_CAPTURE_ANNOTATION,
      opt->strtab);
    ast_append(create_params, failed);
    return false;
  }

  ast_t* seen = captured_through_this(opt, written);
  ast_free_unattached(written);
  written = seen;

  simplify_this_viewpoints(&written, opt);

  mark_enclosing_this(written);
  widen_trn_to_val(opt, &written, consume);

  ast_t* aliased = alias(written, opt);

  if(aliased != written)
    ast_free_unattached(written);

  if(aliased == NULL)
    return false;

  written = aliased;
  ast_t* p_type = sanitise_type(written, opt);
  ast_free_unattached(written);

  BUILD(param, at,
    NODE(TK_PARAM,
      NICE_ID(ast_name(id), ast_nice_name(id))
      TREE(p_type)
      NONE));

  ast_add_internal_annotation(param, CONSUMING_CAPTURE_ANNOTATION,
    opt->strtab);
  ast_append(create_params, param);
  ast_append(call_args, ast_take(init));
  return true;
}


// Returns the argument of the literal's constructor call that holds the
// field's initialiser.
static ast_t* add_field_to_object(pass_opt_t* opt, ast_t* field,
  ast_t* class_members, ast_t* create_params, ast_t* create_body,
  ast_t* call_args)
{
  ast_t* init = ast_childidx(field, 2);
  ast_take(init);

  // Reuse the initialiser's scope seq when it has one.
  ast_t* arg = init;

  if(!ast_has_annotation(init, FIELD_INIT_ANNOTATION, opt->strtab))
  {
    BUILD(seq, init,
      NODE(TK_SEQ,
        TREE(init)));
    arg = seq;
  }

  return add_field_param_to_object(opt, field, init, arg, class_members,
    create_params, create_body, call_args, NULL);
}


// Bring each trait or interface a literal provides directly to the expr pass,
// so the signatures of the methods it provides are typed. Intersections,
// aliases and viewpoints are flattened; the parents of the provided traits are
// not walked. A trait whose check is running, such as the one the literal is
// written in, is not entered again. Other types are skipped here and rejected
// in the flatten pass.
static bool catch_up_provided(pass_opt_t* opt, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!catch_up_provided(opt, child))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      if(ast_data(type) == NULL)
        return true;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool ok = catch_up_provided(opt, unfolded);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return catch_up_provided(opt, ast_childidx(type, 1));

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((def == NULL) || ((ast_id(def) != TK_TRAIT) &&
        (ast_id(def) != TK_INTERFACE)) ||
        program_trait_check_in_progress(def))
        return true;

      // While a default argument is checked, no trait check is started: a
      // trait check could need that same default. The trait is brought to the
      // refer pass, and its check waits for the class's drain.
      return ast_passes_type(&def, opt,
        program_any_default_check(def) ? PASS_REFER : PASS_EXPR);
    }

    default:
      return true;
  }
}

static bool catch_up_provides(pass_opt_t* opt, ast_t* provides)
{
  for(ast_t* child = ast_child(provides); child != NULL;
    child = ast_sibling(child))
  {
    if(!ast_passes_subtree(&child, opt, PASS_EXPR))
      return false;

    if(!catch_up_provided(opt, child))
      return false;
  }

  return true;
}

bool drain_deferred_classes(pass_opt_t* opt, ast_t* ast)
{
  if(program_draining(ast) || program_any_default_check(ast))
    return true;

  program_set_draining(ast, true);
  bool ok = true;
  ast_t* def;

  // Classes made while the queued classes are checked join the queue and are
  // checked by this loop.
  while(ok && ((def = program_next_deferred(ast)) != NULL))
  {
    if(!catch_up_provides(opt, ast_childidx(def, 3)) ||
      !ast_passes_type(&def, opt, PASS_EXPR))
      ok = false;
  }

  program_set_draining(ast, false);
  return ok;
}

// The method a node is written in, or NULL.
static ast_t* enclosing_method(ast_t* ast)
{
  ast_t* method = ast_parent(ast);

  while((method != NULL) && (ast_id(method) != TK_FUN) &&
    (ast_id(method) != TK_BE) && (ast_id(method) != TK_NEW))
    method = ast_parent(method);

  return method;
}

static ast_t* new_literal_typeparam(ast_t* def, ast_t* t_params)
{
  ast_t* root = typeparam_root(def);

  for(ast_t* p = ast_child(t_params); p != NULL; p = ast_sibling(p))
  {
    if(typeparam_root((ast_t*)ast_data(p)) == root)
      return p;
  }

  return NULL;
}

// Point the references in an anonymous type's text to the type parameters it
// takes from its literal's enclosing type and method at the anonymous type's
// own parameters, which were made from those (each new parameter's data is
// the one it was made from). A reference to a narrowing that an iftype around
// the literal makes becomes the parameter too, because the anonymous type is
// defined outside every iftype. A narrowing that an iftype in that text
// declares is kept, and is made a narrowing of the new parameter.
static void remap_literal_typeparams(ast_t* ast, ast_t* literal,
  ast_t* t_params)
{
  if(ast == NULL)
    return;

  // A reference to a parameter declared outside the literal, as a type or as
  // a value, and a narrowing declared inside it of such a parameter.
  token_id id = ast_id(ast);
  ast_t* def = ((id == TK_TYPEPARAMREF) || (id == TK_TYPEPARAM) ||
    (id == TK_REFERENCE)) ? (ast_t*)ast_data(ast) : NULL;

  if((id == TK_REFERENCE) && (def != NULL) && (ast_id(def) != TK_TYPEPARAM))
    def = NULL;

  if((def != NULL) && (def != ast) &&
    ((id == TK_TYPEPARAM) || !ast_is_within(def, literal)))
  {
    ast_t* p = new_literal_typeparam(def, t_params);
    if(p != NULL)
      ast_setdata(ast, p);
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    remap_literal_typeparams(child, literal, t_params);

  remap_literal_typeparams(ast_type(ast), literal, t_params);
}

// The annotation recording the kind of class a literal makes (see
// ANON_TRAIT_ANNOTATION in traits.h), or NULL for a literal in ordinary code.
static const char* literal_kind(ast_t* ast, pass_opt_t* opt)
{
  ast_t* method = enclosing_method(ast);

  if(method == NULL)
    return NULL;

  ast_t* entity = method_entity(method);

  if(entity == NULL)
    return NULL;

  // A literal in such a class's own text is of its class's kind.
  if(ast_has_annotation(entity, ANON_TRAIT_ANNOTATION, opt->strtab))
    return ANON_TRAIT_ANNOTATION;

  // A literal written in a trait's methods is checked once, with the trait.
  if((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE))
    return ANON_TRAIT_ANNOTATION;

  return NULL;
}

static bool mark_used_typeparams_in(ast_t* ast, ast_t* t_params, bool* used,
  ast_t* def, astlist_t** walked)
{
  if(ast == NULL)
    return false;

  bool changed = false;
  token_id id = ast_id(ast);

  // The anonymous type's own type, such as its constructor's result, passes
  // its parameters on and doesn't count as mentioning them.
  if((id == TK_NOMINAL) && ((ast_data(ast) == def) ||
    (ast_name(ast_childidx(ast, 1)) == ast_name(ast_child(def)))))
    return false;

  if((id == TK_TYPEPARAMREF) || (id == TK_TYPEPARAM))
  {
    ast_t* ref_def = (ast_t*)ast_data(ast);
    size_t i = 0;

    for(ast_t* p = ast_child(t_params); p != NULL; p = ast_sibling(p), i++)
    {
      if((p == ref_def) && !used[i])
      {
        used[i] = true;
        changed = true;
      }
    }

    // A narrowing an iftype declares has the narrowed constraint, which can
    // mention other parameters: in `iftype Z <: Array[A]`, a value of the
    // narrowed Z needs A. The constraint can refer to the narrowing itself,
    // so each narrowing is walked once.
    if((id == TK_TYPEPARAMREF) && (ref_def != NULL) &&
      (ast_id(ref_def) == TK_TYPEPARAM) &&
      (typeparam_root(ref_def) != ref_def) &&
      (astlist_find(*walked, ref_def) == NULL))
    {
      *walked = astlist_push(*walked, ref_def);

      if(mark_used_typeparams_in(ast_childidx(ref_def, 1), t_params, used,
        def, walked))
        changed = true;
    }
  } else if((id == TK_REFERENCE) && (ast_data(ast) != NULL) &&
    (ast_id((ast_t*)ast_data(ast)) == TK_TYPEPARAM)) {
    // A value use (`A.create()`) that the compiler bound to a type parameter,
    // as in a partial application: matched by the parameter it is bound to.
    ast_t* root = typeparam_root((ast_t*)ast_data(ast));
    size_t i = 0;

    for(ast_t* p = ast_child(t_params); p != NULL; p = ast_sibling(p), i++)
    {
      if((typeparam_root((ast_t*)ast_data(p)) == root) && !used[i])
      {
        used[i] = true;
        changed = true;
      }
    }
  } else if(((id == TK_NOMINAL) && (ast_id(ast_child(ast)) == TK_NONE)) ||
    ((id == TK_REFERENCE) && (ast_data(ast) == NULL))) {
    // A name in literal text that the names or refer pass has not resolved
    // yet, as a type or as a value (`A.create()`).
    const char* name = (id == TK_NOMINAL) ?
      ast_name(ast_childidx(ast, 1)) : ast_name(ast_child(ast));
    size_t i = 0;

    for(ast_t* p = ast_child(t_params); p != NULL; p = ast_sibling(p), i++)
    {
      if((ast_name(ast_child(p)) == name) && !used[i])
      {
        used[i] = true;
        changed = true;
      }
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(mark_used_typeparams_in(child, t_params, used, def, walked))
      changed = true;
  }

  if(mark_used_typeparams_in(ast_type(ast), t_params, used, def,
    walked))
    changed = true;

  return changed;
}

static bool mark_used_typeparams(ast_t* ast, ast_t* t_params, bool* used,
  ast_t* def)
{
  astlist_t* walked = NULL;
  bool changed = mark_used_typeparams_in(ast, t_params, used, def, &walked);
  astlist_free(walked);
  return changed;
}

// Remove the argument at `index` from every reference to the anonymous type
// itself in its own text, such as a constructor's result.
static void drop_self_typearg(ast_t* ast, ast_t* def, size_t index)
{
  if(ast == NULL)
    return;

  if((ast_id(ast) == TK_NOMINAL) && ((ast_data(ast) == def) ||
    (ast_name(ast_childidx(ast, 1)) == ast_name(ast_child(def)))))
  {
    ast_t* typeargs = ast_childidx(ast, 2);

    if(ast_id(typeargs) == TK_TYPEARGS)
    {
      ast_t* arg = ast_childidx(typeargs, index);
      if(arg != NULL)
        ast_remove(arg);

      if(ast_child(typeargs) == NULL)
        ast_setid(typeargs, TK_NONE);
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    drop_self_typearg(child, def, index);

  drop_self_typearg(ast_type(ast), def, index);
}

// Keep only the collected type parameters the anonymous type's text mentions
// or a type parameter declared in it shadows, with any parameter their
// constraints mention, and drop the matching type arguments of the call that
// makes it.
static void drop_unused_typeparams(pass_opt_t* opt,
  ast_t* def, ast_t* t_params, ast_t* call)
{
  size_t count = ast_childcount(t_params);
  bool* used = (bool*)ponyint_pool_alloc_size(count * sizeof(bool));
  memset(used, 0, count * sizeof(bool));

  mark_used_typeparams(ast_childidx(def, 3), t_params, used, def);
  mark_used_typeparams(ast_childidx(def, 4), t_params, used, def);

  // The scope pass checks a nested literal's text only inside this anonymous
  // type. Keep each collected type parameter that a type parameter declared
  // in the members shadows, so the scope pass can report the shadowing.
  size_t k = 0;

  for(ast_t* p = ast_child(t_params); p != NULL; p = ast_sibling(p), k++)
  {
    if(!used[k] &&
      declares_typeparam_named(ast_childidx(def, 4), ast_name(ast_child(p)),
        opt))
      used[k] = true;
  }

  bool changed = true;
  while(changed)
  {
    changed = false;
    size_t i = 0;

    for(ast_t* p = ast_child(t_params); p != NULL; p = ast_sibling(p), i++)
    {
      if(used[i] &&
        mark_used_typeparams(ast_childidx(p, 1), t_params, used, def))
        changed = true;
    }
  }

  ast_t* qualify = ast_child(ast_child(call));
  ast_t* typeargs = (ast_id(qualify) == TK_QUALIFY) ?
    ast_childidx(qualify, 1) : NULL;

  // Remove from the end so the indices of the rest stay put.
  for(size_t i = count; i > 0; i--)
  {
    if(used[i - 1])
      continue;

    ast_t* p = ast_childidx(t_params, i - 1);
    ast_remove(p);
    drop_self_typearg(ast_childidx(def, 4), def, i - 1);

    if(typeargs != NULL)
      ast_remove(ast_childidx(typeargs, i - 1));
  }

  ponyint_pool_free_size(count * sizeof(bool), used);

  if(ast_child(t_params) == NULL)
  {
    ast_setid(t_params, TK_NONE);

    if(typeargs != NULL)
    {
      ast_t* type_ref = ast_child(qualify);
      ast_replace(&qualify, ast_dup(type_ref));
    }
  }
}

typedef struct lowered_field_t
{
  ast_t* field;
  ast_t* class_field;
  ast_t* init;
  ast_t* src_type;
  ast_t* local_decl;
  const char* name;
  token_id kind;
  bool is_dontcare;
} lowered_field_t;

static ast_t* lower_literal_fields(pass_opt_t* opt, ast_t* ast,
  lowered_field_t* fields, size_t field_count, ast_t* call)
{
  BUILD(root_seq, ast, NODE(TK_SEQ, AST_SCOPE));
  ast_add_internal_annotation(root_seq, LITERAL_FIELDS_ANNOTATION,
    opt->strtab);
  ast_t* cur_seq = root_seq;

  for(size_t k = 0; k < field_count; k++)
  {
    lowered_field_t* lf = &fields[k];

    if(lf->is_dontcare)
    {
      if(lf->src_type != NULL)
      {
        ast_t* field_id = ast_child(lf->field);
        BUILD(let_dc, lf->field,
          NODE(TK_LET,
            TREE(ast_from_string(field_id, "_", opt->strtab))
            TREE(lf->src_type)));
        BUILD(assign, lf->init,
          NODE(TK_ASSIGN, TREE(let_dc) TREE(lf->init)));
        ast_append(cur_seq, assign);
      }
      else
      {
        ast_append(cur_seq, lf->init);
      }
      continue;
    }

    // `FieldInitializer` in tools/pony-lsp/field_initializer.pony matches
    // `tmp_let = init` and the sequence after it, which starts with
    // `local_decl = consume tmp`. If they differ, pony-lsp leaves out the field
    // when the selection grows from `init`, and the field ends after its type.
    const char* tmp_name = module_hygienic_id(&opt->check, opt);
    ast_t* tmp_type = (lf->src_type != NULL) ?
      lf->src_type : ast_from(lf->field, TK_NONE);

    BUILD(tmp_let, lf->field,
      NODE(TK_LET, ID(tmp_name) TREE(tmp_type)));
    ast_add_internal_annotation(tmp_let, LITERAL_FIELD_BINDING_ANNOTATION,
      opt->strtab);
    BUILD(assign_tmp, lf->init,
      NODE(TK_ASSIGN,
        TREE(tmp_let)
        TREE(lf->init)));
    ast_append(cur_seq, assign_tmp);

    BUILD(next_seq, lf->field, NODE(TK_SEQ, AST_SCOPE));
    ast_add_internal_annotation(next_seq, LITERAL_FIELDS_ANNOTATION,
      opt->strtab);

    // Leave the declared type as NONE so expr_assign_literal_field_type copies
    // tmp_let's exact type without infer_locals simplifying intersection types.
    ast_t* field_id = ast_child(lf->field);
    token_id local_tok = (lf->kind == TK_FVAR) ? TK_VAR : TK_LET;
    BUILD(local_decl, lf->field,
      NODE(local_tok,
        TREE(ast_from_string(field_id, lf->name, opt->strtab))
        NONE));
    ast_add_internal_annotation(local_decl, LITERAL_FIELD_BINDING_ANNOTATION,
      opt->strtab);
    // `ast_data(local_decl)` stores the canonical `TK_FLET`/`TK_FVAR`/
    // `TK_EMBED` on the anonymous class; read by `AST.literal_field_def` in
    // `tools/lib/ponylang/pony_compiler/pony_compiler/ast.pony` (dropping it
    // causes `AST.literal_field_def` to return None).
    ast_setdata(local_decl, lf->class_field);

    // The identifier was already validated by check_id_field; skip
    // syntax_local so private field names starting with '_' are accepted.
    ast_pass_record(local_decl, PASS_SYNTAX);

    bool installed = ast_set(next_seq, lf->name, local_decl,
      SYM_DEFINED, true, opt->strtab);
    pony_assert(installed);
    (void)installed;

    lf->local_decl = local_decl;

    BUILD(assign_field, lf->init,
      NODE(TK_ASSIGN,
        TREE(local_decl)
        NODE(TK_CONSUME, NODE(TK_NONE) NODE(TK_REFERENCE, ID(tmp_name)))));
    ast_add_internal_annotation(assign_field,
      LITERAL_FIELD_BINDING_ANNOTATION, opt->strtab);
    ast_append(next_seq, assign_field);
    ast_append(cur_seq, next_seq);
    cur_seq = next_seq;
  }

  ast_append(cur_seq, call);

  if(field_count > 1)
  {
    ast_rebind_pair_t* pairs = (ast_rebind_pair_t*)ponyint_pool_alloc_size(
      field_count * sizeof(ast_rebind_pair_t));
    size_t pair_count = 0;

    for(size_t i = 0; i < field_count; i++)
    {
      if(pair_count > 0)
        rebind_ast_data_many(fields[i].init, pairs, pair_count);

      if(fields[i].local_decl != NULL)
      {
        pairs[pair_count].from = fields[i].field;
        pairs[pair_count].to = fields[i].local_decl;
        pair_count++;
      }
    }

    ponyint_pool_free_size(field_count * sizeof(ast_rebind_pair_t), pairs);
  }

  return root_seq;
}

// Whether a literal is an anonymous primitive: one with no fields, no
// behaviours and no mutating capability.
static bool literal_becomes_primitive(bool has_fields, bool has_behaviours,
  token_id cap_id)
{
  return !has_fields && !has_behaviours &&
    ((cap_id == TK_NONE) || (cap_id == TK_TAG) || (cap_id == TK_BOX) ||
      (cap_id == TK_VAL));
}

// Mirrors capture_by_name / capture_from_expr before expr_object lowers the
// lambda and runs PASS_SCOPE. If the two walks diverge, union inference
// misclassifies whether a box/tag lambda becomes a val primitive via
// literal_becomes_primitive.
static bool lambda_name_captures_outer(pass_opt_t* opt, ast_t* lambda,
  ast_t* site, const char* name, bool reference)
{
  if(is_name_dontcare(name) || (name == stringtab(opt->strtab, "create")))
    return false;

  if(literal_declares_at(opt, site, ast_parent(lambda), name,
    SHARED_BODY_EVERY_CASE))
    return false;

  ast_t* refdef = ast_get(lambda, name);

  if(refdef == NULL)
    return false;

  if(reference && is_comparable_name(opt, name) &&
    !is_comparable_variable(opt, lambda, refdef, name))
    return false;

  return is_capturable_def(refdef) &&
    (capture_def_unreachable(opt, refdef) == NULL);
}

static bool lambda_expr_captures_outer(pass_opt_t* opt, ast_t* lambda,
  ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_REFERENCE:
    {
      ast_t* bound = (ast_t*)ast_data(ast);

      if((bound != NULL) && is_written_binding(bound))
        return false;

      return lambda_name_captures_outer(opt, lambda, ast,
        ast_name(ast_child(ast)), true);
    }

    case TK_BARELAMBDA:
      return false;

    case TK_LAMBDA:
    {
      ast_t* cap_list = ast_childidx(ast, 4);

      if(ast_id(cap_list) == TK_LAMBDACAPTURES)
      {
        for(ast_t* c = ast_child(cap_list); c != NULL; c = ast_sibling(c))
        {
          ast_t* val = ast_childidx(c, 2);

          if(ast_id(val) == TK_NONE)
          {
            if(lambda_name_captures_outer(opt, lambda, c,
              ast_name(ast_child(c)), false))
              return true;
          } else if(lambda_expr_captures_outer(opt, lambda, val)) {
            return true;
          }
        }
      }

      return lambda_expr_captures_outer(opt, lambda, ast_childidx(ast, 7));
    }

    case TK_OBJECT:
    {
      for(ast_t* m = ast_child(ast_childidx(ast, 2)); m != NULL;
        m = ast_sibling(m))
      {
        switch(ast_id(m))
        {
          case TK_FVAR:
          case TK_FLET:
          case TK_EMBED:
            if(lambda_expr_captures_outer(opt, lambda, ast_childidx(m, 2)))
              return true;

            break;

          case TK_FUN:
          case TK_BE:
            if((ast_id(ast_child(m)) != TK_AT) &&
              lambda_expr_captures_outer(opt, lambda, ast_childidx(m, 7)))
              return true;

            break;

          default: {}
        }
      }

      return false;
    }

    case TK_IFDEF:
      for(ast_t* p = ast_childidx(ast, 1); p != NULL; p = ast_sibling(p))
      {
        if(lambda_expr_captures_outer(opt, lambda, p))
          return true;
      }

      return false;

    default:
      for(ast_t* p = ast_child(ast); p != NULL; p = ast_sibling(p))
      {
        if(lambda_expr_captures_outer(opt, lambda, p))
          return true;
      }

      return false;
  }
}

static bool lambda_has_captures(pass_opt_t* opt, ast_t* lambda)
{
  ast_t* captures = ast_childidx(lambda, 4);

  if(ast_id(captures) == TK_LAMBDACAPTURES)
  {
    for(ast_t* c = ast_child(captures); c != NULL; c = ast_sibling(c))
    {
      if(!is_name_dontcare(ast_name(ast_child(c))))
        return true;
    }
  }

  return lambda_expr_captures_outer(opt, lambda, ast_childidx(lambda, 7));
}

static token_id lambda_effective_cap(pass_opt_t* opt, ast_t* lambda)
{
  ast_t* obj_cap = ast_childidx(lambda, 8);
  token_id cap_id = ast_id(obj_cap);

  if((cap_id != TK_NONE) && (cap_id != TK_VAL) &&
    literal_becomes_primitive(false, false, cap_id) &&
    !lambda_has_captures(opt, lambda))
    return TK_VAL;

  return cap_id;
}

static bool names_enclosing_this(ast_t* ast)
{
  if((ast_id(ast) == TK_THISTYPE) &&
    ast_checkflag(ast, AST_FLAG_ENCLOSING_THIS))
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(names_enclosing_this(child))
      return true;
  }

  return false;
}


void name_enclosing_this(pass_opt_t* opt, ast_t* ast, ast_t* param)
{
  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    if((ast_id(child) == TK_THISTYPE) &&
      ast_checkflag(child, AST_FLAG_ENCLOSING_THIS))
    {
      ast_t* id = ast_child(param);

      REPLACE(&child,
        NODE(TK_TYPEPARAMREF,
          NICE_ID(ast_name(id), ast_nice_name(id))
          NONE
          NONE));
      ast_setdata(child, param);
      typeparam_set_cap(child);
    } else {
      name_enclosing_this(opt, child, param);
    }

    child = ast_sibling(child);
  }
}


void unname_enclosing_this(ast_t* ast, ast_t* param)
{
  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    if((ast_id(child) == TK_TYPEPARAMREF) && (ast_data(child) == param))
    {
      REPLACE(&child, NODE(TK_THISTYPE));
      ast_setflag(child, AST_FLAG_ENCLOSING_THIS);
    } else {
      unname_enclosing_this(child, param);
    }

    child = ast_sibling(child);
  }
}


bool can_be_ref_method(ast_t* fn)
{
  return (ast_id(fn) == TK_FUN) && (ast_id(ast_child(fn)) == TK_BOX) &&
    (strcmp(ast_name(ast_childidx(fn, 1)), "_final") != 0) &&
    !ast_checkflag(fn, AST_FLAG_WRITES_THIS_VIEW);
}


ast_t* make_enclosing_this_param(pass_opt_t* opt, ast_t* from,
  const char* name, const char* nice_name)
{
  // A viewpoint through this parameter needs a class in its constraint, and any
  // class works. #read is every capability that the receiver of a fun box can
  // have. No capability stands for only val and box, so a primitive's gets a
  // flag.
  BUILD(param, from,
    NODE(TK_TYPEPARAM,
      NICE_ID(name, nice_name)
      TREE(type_builtin(opt, from, "String"))
      NONE));

  ast_setid(ast_childidx(ast_childidx(param, 1), 3), TK_CAP_READ);

  if(!viewpoint_this_can_be_ref(opt))
    ast_setflag(param, AST_FLAG_THIS_NEVER_REF);

  // find_ref_change tells the programmer to make this method ref. That doesn't
  // help a literal in a recover, which can't read a ref field.
  ast_t* method = opt->check.frame->method;

  if((method != NULL) && can_be_ref_method(method) &&
    (opt->check.frame->recover == NULL))
    ast_set_enclosing_cap(param, ast_child(method));

  ast_setdata(param, param);
  return param;
}


static ast_t* find_enclosing_this(ast_t* type)
{
  if(ast_is_enclosing_this(type))
    return (ast_t*)ast_data(type);

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* param = find_enclosing_this(child);

    if(param != NULL)
      return param;
  }

  return NULL;
}


// `type` with ref for the `this` of the method that `expr` is in. NULL if that
// method can't be ref or the type doesn't depend on its `this`. Sets `cap` to
// the receiver capability of the method.
static ast_t* own_this_as_ref(pass_opt_t* opt, ast_t* expr, ast_t* type,
  ast_t** cap)
{
  ast_t* fn = ast_nearest(expr, TK_FUN);

  if((fn == NULL) || !can_be_ref_method(fn) || !type_contains_thistype(type) ||
    !viewpoint_this_can_be_ref(opt))
    return NULL;

  *cap = ast_child(fn);
  ast_t* this_ref = ast_from(type, TK_REF);
  ast_t* result = viewpoint_replacethis(type, this_ref, true, opt);
  ast_free_unattached(this_ref);
  return result;
}


// Like own_this_as_ref, for the `this` of the method around the literal that
// captured the value.
static ast_t* captured_this_as_ref(pass_opt_t* opt, ast_t* type, ast_t** cap)
{
  ast_t* param = find_enclosing_this(type);

  if((param == NULL) || ast_checkflag(param, AST_FLAG_THIS_NEVER_REF))
    return NULL;

  ast_t* enclosing_cap = ast_enclosing_cap(param);

  if(enclosing_cap == NULL)
    return NULL;

  *cap = enclosing_cap;
  ast_t* copy = ast_dup(type);
  unname_enclosing_this(copy, param);
  ast_t* this_ref = ast_from(type, TK_REF);
  ast_t* result = viewpoint_replacethis_binding(copy, this_ref, true, true,
    opt);
  ast_free_unattached(this_ref);
  ast_free_unattached(copy);
  return result;
}


bool find_ref_change(pass_opt_t* opt, ast_t* expr, ast_t* type,
  ref_change_test_fn works, void* data, ref_change_t* change)
{
  ast_t* own_cap = NULL;
  ast_t* captured_cap = NULL;
  change->own = NULL;
  change->captured = NULL;

  ast_t* own = own_this_as_ref(opt, expr, type, &own_cap);
  bool own_works = (own != NULL) && works(opt, own, data);

  if(own_works)
  {
    change->own = own_cap;
    ast_free_unattached(own);
    return true;
  }

  ast_t* captured = captured_this_as_ref(opt, type, &captured_cap);

  if(captured != NULL)
  {
    if(works(opt, captured, data))
    {
      change->captured = captured_cap;
    } else if(own != NULL) {
      ast_t* both = own_this_as_ref(opt, expr, captured, &own_cap);

      if((both != NULL) && works(opt, both, data))
      {
        change->own = own_cap;
        change->captured = captured_cap;
      }

      ast_free_unattached(both);
    }
  }

  ast_free_unattached(own);
  ast_free_unattached(captured);
  return change->captured != NULL;
}


static bool value_fits(pass_opt_t* opt, ast_t* type, void* target)
{
  return is_subtype(type, (ast_t*)target, NULL, opt);
}


void value_ref_change_note(pass_opt_t* opt, errorframe_t* frame, ast_t* expr,
  ast_t* type, ast_t* target)
{
  ref_change_t change;

  if(!find_ref_change(opt, expr, type, value_fits, target, &change))
    return;

  if(change.captured == NULL)
  {
    ast_error_frame(frame, change.own,
      "the value is read in a box function; it would fit if the function were "
      "ref");
    return;
  }

  if(change.own == NULL)
  {
    ast_error_frame(frame, change.captured,
      "the value was captured in a box function; it would fit if that function "
      "were ref");
    return;
  }

  ast_error_frame(frame, change.captured,
    "the value was captured in a box function; it would fit if that function "
    "and the one that reads the value were both ref");
  ast_error_frame(frame, change.own,
    "this receiver capability would also have to be ref");
}


// The literal's type parameters can have constraints with the `this` of the
// method around it, and so can types that the compiler put into its text. In
// the literal's type, `this` is the literal. Give the type a parameter that
// stands for the enclosing `this`, as a lambda type has (sugar_lambdatype), and
// pass that `this` to it in `call`, which makes the literal.
//
// Returns the parameter, or NULL if the type doesn't need one. `param` is what
// an earlier call returned.
static ast_t* bind_enclosing_this(pass_opt_t* opt, ast_t* def, ast_t* t_params,
  ast_t* call, bool is_partial_app, ast_t* param)
{
  mark_enclosing_this(t_params);
  ast_t* members = ast_childidx(def, 4);

  if(!names_enclosing_this(t_params) && !names_enclosing_this(members))
    return param;

  if(param != NULL)
  {
    name_enclosing_this(opt, members, param);
    return param;
  }

  // A literal that the program wrote can have a `this` of its own.
  const char* nice_name = is_partial_app ? "this" : "outer this";

  // A nested literal also takes the parameters of the literals around it, so
  // the name has the type's. See create_name in expr_object for why it isn't a
  // hygienic id.
  const char* type_name = ast_name(ast_child(def));
  size_t len = strlen(type_name) + sizeof("$this");
  char* buf = (char*)ponyint_pool_alloc_size(len);
  snprintf(buf, len, "%s$this", type_name);
  const char* name = stringtab(opt->strtab, buf);
  ponyint_pool_free_size(len, buf);

  param = make_enclosing_this_param(opt, def, name, nice_name);
  name_enclosing_this(opt, t_params, param);
  name_enclosing_this(opt, members, param);
  ast_append(t_params, param);
  ast_setid(t_params, TK_TYPEPARAMS);

  BUILD(arg, call,
    NODE(TK_ARROW,
      NODE(TK_THISTYPE)
      NODE(TK_NOMINAL,
        NONE
        ID("String")
        NONE
        NODE(TK_REF)
        NONE)));

  ast_t* dot = ast_child(call);
  ast_t* type_ref = ast_child(dot);

  if(ast_id(type_ref) == TK_QUALIFY)
  {
    ast_append(ast_childidx(type_ref, 1), arg);
    return param;
  }

  BUILD(qualify, type_ref,
    NODE(TK_QUALIFY, TREE(ast_dup(type_ref)) NODE(TK_TYPEARGS, TREE(arg))));
  ast_replace(&type_ref, qualify);
  return param;
}


bool has_generated_names(ast_t* type, pass_opt_t* opt)
{
  return (type != NULL) &&
    (ast_has_annotation(type, PARTIAL_APP_ANNOTATION, opt->strtab) ||
    ast_has_annotation(type, LOCATION_ANNOTATION, opt->strtab));
}

// Append to `isect` a copy of each bound in `type` that isn't there yet and
// that doesn't lead to `typeparam`.
static void add_bounds_outside_cycle(ast_t* typeparam, ast_t* type,
  ast_t* isect)
{
  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
      add_bounds_outside_cycle(typeparam, child, isect);

    return;
  }

  if(flatten_leads_to_typeparam(typeparam, type))
  {
    // An alias can be an intersection with other bounds in it.
    if(ast_id(type) == TK_TYPEALIASREF)
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
      {
        add_bounds_outside_cycle(typeparam, unfolded, isect);
        ast_free_unattached(unfolded);
      }
    }

    return;
  }

  for(ast_t* child = ast_child(isect); child != NULL;
    child = ast_sibling(child))
  {
    if(type_same_tree(child, type))
      return;
  }

  ast_append(isect, ast_dup(type));
}

bool expr_object(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;
  bool ok = true;
  bool consumes_ok = true;

  // A literal written in a trait's methods makes a class marked with
  // ANON_TRAIT_ANNOTATION.
  const char* kind = literal_kind(ast, opt);

  AST_GET_CHILDREN(ast, cap, provides, members);

  ast_clearflag(cap, AST_FLAG_PRESERVE);
  ast_clearflag(provides, AST_FLAG_PRESERVE);
  ast_clearflag(members, AST_FLAG_PRESERVE);

  bool is_partial_app =
    ast_has_annotation(ast, PARTIAL_APP_ANNOTATION, opt->strtab);
  bool is_actor = object_literal_is_actor(ast);
  bool is_location = ast_has_annotation(ast, LOCATION_ANNOTATION, opt->strtab);
  bool is_bare = ast_has_annotation(ast, "ponyint_bare", opt->strtab);
  bool not_user_written = is_partial_app || is_location || is_bare;
  ast_t* annotation = ast_consumeannotation(ast);
  strip_internal_annotation(&annotation, PARTIAL_APP_ANNOTATION, opt->strtab);
  strip_internal_annotation(&annotation, LOCATION_ANNOTATION, opt->strtab);

  // The anonymous type goes in the file where the literal is written, so the
  // names in its text resolve there, and takes its name from that module.
  ast_t* written_file = ast_nearest(ast, TK_FILE);
  const char* c_id = module_hygienic_id_in(
    ast_nearest(written_file, TK_MODULE), opt);

  ast_t* t_params;
  ast_t* t_args;
  collect_type_params(ast, &t_params, &t_args, opt);

  // Each type argument refers to the parameter it passes on rather than
  // naming it, so a name the literal's text declares can't capture it.
  {
    ast_t* p = ast_child(t_params);
    ast_t* arg = ast_child(t_args);

    while((p != NULL) && (arg != NULL))
    {
      ast_t* next = ast_sibling(arg);
      ast_t* orig = (ast_t*)ast_data(p);
      BUILD(ref, arg,
        NODE(TK_TYPEPARAMREF,
          NICE_ID(ast_name(ast_child(orig)), ast_nice_name(ast_child(orig)))
          NONE
          NONE));
      ast_setdata(ref, orig);
      ast_replace(&arg, ref);
      arg = next;
      p = ast_sibling(p);
    }
  }

  if(opt->check.frame->iftype_body != NULL)
  {
    // Inside an iftype, a type argument names the narrowing of its parameter
    // that is in scope here.
    for(ast_t* arg = ast_child(t_args); arg != NULL; arg = ast_sibling(arg))
      ast_setdata(arg, typeparam_resolve(arg, ast, opt->strtab));

    for(ast_t* tp = ast_child(t_params); tp != NULL; tp = ast_sibling(tp))
    {
      const char* tp_name = ast_name(ast_child(tp));
      ast_t* current_def = ast_get(ast, tp_name);

      // The class is defined outside every iftype, so an iftype's narrowing
      // doesn't describe its type parameter. A method guard holds for the
      // whole method, so a guard's narrowing does.
      while((current_def != NULL) && (typeparam_origin(current_def) != NULL) &&
        (ast_id(typeparam_origin(current_def)) == TK_IFTYPE))
        current_def = typeparam_parent(current_def);

      if((current_def != NULL) && (ast_id(current_def) == TK_TYPEPARAM) &&
        (ast_data(current_def) != NULL) &&
        ((ast_t*)ast_data(current_def) != current_def))
      {
        ast_t* narrowed = sanitise_type(ast_childidx(current_def, 1), opt);
        remap_collected_typeparams(narrowed, t_params);
        ast_t* declared = ast_childidx(tp, 1);

        if(flatten_leads_to_typeparam(tp, narrowed))
        {
          // With B: A, the guard A <: B bounds each by the other. A class with
          // [A: (Any val & B), B: A] is an error, so leave out that bound.
          ast_t* isect = ast_from(declared, TK_ISECTTYPE);
          add_bounds_outside_cycle(tp, declared, isect);
          add_bounds_outside_cycle(tp, narrowed, isect);

          if(ast_childcount(isect) > 1)
          {
            ast_setflag(isect, AST_FLAG_SYNTHESIZED);
            ast_replace(&declared, isect);
          } else {
            if(ast_child(isect) != NULL)
              ast_replace(&declared, ast_pop(isect));

            ast_free(isect);
          }

          ast_free(narrowed);
        } else {
          ast_replace(&declared, narrowed);
        }

        typeparam_record_written(tp,
          typeparam_written_constraint(current_def));
      }
    }
  }

  const char* nice_id = (const char*)ast_data(ast);

  if(nice_id == NULL)
    nice_id = "object literal";

  // Create a new anonymous type.
  BUILD(def, ast,
    NODE(TK_CLASS, AST_SCOPE
      ANNOTATE(annotation)
      NICE_ID(c_id, nice_id)
      TREE(t_params)
      NONE
      TREE(provides)
      NODE(TK_MEMBERS)
      NONE
      NONE));

  if(kind != NULL)
    ast_add_internal_annotation(def, kind, opt->strtab);

  if(not_user_written)
    ast_add_internal_annotation(def, NO_COMPARABLE_ANNOTATION, opt->strtab);

  // The class is outside every ifdef that the literal is in.
  data_models_mark(def, data_models_at(ast, opt), opt);

  if(is_partial_app)
    ast_add_internal_annotation(def, PARTIAL_APP_ANNOTATION, opt->strtab);

  if(is_location)
    ast_add_internal_annotation(def, LOCATION_ANNOTATION, opt->strtab);

  ast_setflag(def, AST_FLAG_OBJECT_LITERAL);

  // The literal's methods are checked with their own guards and iftypes, which
  // don't include the ones around the literal.
  if(in_unsatisfiable_specialization(opt, ast))
    ast_setflag(def, AST_FLAG_LITERAL_NEVER_RUNS);

  // A bare lambda, `__loc` and a partial application have no `create`. Their
  // constructor has a name that a program can't write, so it can't clash with a
  // name in the file. A hygienic id would shift the numbers in the names of the
  // literals after this one, which a program can see through `__loc`.
  const char* create_name = not_user_written ? "$create" : "create";

  // We will have a constructor in the type.
  BUILD(create, members,
    NODE(TK_NEW, AST_SCOPE
      NONE
      ID(create_name)
      NONE
      NODE(TK_PARAMS)
      NONE
      NONE
      NONE
      NODE(TK_SEQ,
        NODE(TK_TRUE))
      NONE));

  // The anonymous type can be in another module or package than the
  // expression that creates it, so the reference names its definition
  // instead of being looked up by name.
  BUILD(type_ref, ast, NODE(TK_REFERENCE, ID(c_id)));
  ast_setdata(type_ref, def);

  if(ast_id(t_args) != TK_NONE)
  {
    // Need to add type args to our type reference
    BUILD(t, ast, NODE(TK_QUALIFY, TREE(type_ref) TREE(t_args)));
    type_ref = t;
  }

  ast_free_unattached(t_args);

  // We will replace object..end with a call to the constructor.
  BUILD(call, ast,
    NODE(TK_CALL,
      NODE(TK_DOT,
        TREE(type_ref)
        ID(create_name))
      NODE(TK_POSITIONALARGS)
      NONE
      NONE));

  ast_t* create_params = ast_childidx(create, 3);
  ast_t* create_body = ast_childidx(create, 7);
  ast_t* call_args = ast_childidx(call, 1);
  ast_t* class_members = ast_childidx(def, 4);
  ast_t* member = ast_child(members);

  if(opt->mutate)
    ast_setflag(call, AST_FLAG_OBJECT_LITERAL);

  size_t field_cap = 0;

  if(!is_partial_app && !is_actor)
  {
    for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
    {
      token_id mid = ast_id(m);
      if((mid == TK_FVAR) || (mid == TK_FLET) || (mid == TK_EMBED))
        field_cap++;
    }
  }

  lowered_field_t* fields = NULL;
  size_t field_count = 0;

  if(field_cap > 0)
    fields = (lowered_field_t*)ponyint_pool_alloc_size(
      field_cap * sizeof(lowered_field_t));

  bool has_fields = false;
  uint16_t exclusions = opt->mutate ? ast_mutation_exclusions(ast) : 0;

  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
      {
        if(is_partial_app)
        {
          if(ast_has_annotation(member, INFERRED_CAPTURE_ANNOTATION,
            opt->strtab))
            mark_enclosing_this(ast_childidx(member, 1));

          add_field_to_object(opt, member, class_members, create_params,
            create_body, call_args);
          has_fields = true;
          break;
        }

        if(ast_has_annotation(member, CONSUMING_CAPTURE_ANNOTATION,
          opt->strtab))
        {
          if(!add_consuming_capture(opt, ast, member, create_params,
            call_args))
            consumes_ok = false;

          break;
        }

        if(is_actor)
        {
          // The field keeps its initialiser, which the sugar pass moves into
          // the actor's constructors, as for a named actor.
          ast_t* copied = ast_dup_closed(member);

          if(ast_has_annotation(copied, INFERRED_CAPTURE_ANNOTATION,
            opt->strtab))
            mark_enclosing_this(ast_childidx(copied, 1));

          ast_append(class_members, copied);
          has_fields = true;
          break;
        }

        AST_GET_CHILDREN(member, id, type, init);
        const char* fname = ast_name(id);
        bool is_dontcare = is_name_dontcare(fname);

        ast_take(init);

        if(ast_has_annotation(init, FIELD_INIT_ANNOTATION, opt->strtab) &&
          (symtab_size(ast_get_symtab(init)) == 0))
        {
          ast_t* inner = ast_take(ast_child(init));
          ast_free_unattached(init);
          init = inner;
        }

        if(ast_id(init) != TK_SEQ)
        {
          BUILD(seq, init, NODE(TK_SEQ, TREE(init)));
          init = seq;
        }

        lowered_field_t* lf = &fields[field_count++];
        lf->field = member;
        lf->class_field = NULL;
        lf->init = init;
        lf->src_type = (ast_id(type) != TK_NONE) ? ast_dup(type) : NULL;

        // The type is written for the literal's class, outside every iftype
        // around the literal. The initialiser is checked inside them.
        if(ast_has_annotation(member, INFERRED_CAPTURE_ANNOTATION,
          opt->strtab))
        {
          ast_t* current = typeparam_current(opt, lf->src_type, ast);

          if(current != lf->src_type)
          {
            ast_free_unattached(lf->src_type);
            lf->src_type = current;
          }
        }

        lf->local_decl = NULL;
        lf->name = fname;
        lf->kind = ast_id(member);
        lf->is_dontcare = is_dontcare;

        if(!is_dontcare)
        {
          if(ast_has_annotation(member, INFERRED_CAPTURE_ANNOTATION,
            opt->strtab))
            mark_enclosing_this(ast_childidx(member, 1));

          BUILD(arg, member,
            NODE(TK_SEQ,
              NODE(TK_CONSUME,
                NODE(TK_NONE)
                NODE(TK_REFERENCE, ID(fname)))));
          ast_add_internal_annotation(arg, LITERAL_FIELD_BINDING_ANNOTATION,
            opt->strtab);

          add_field_param_to_object(opt, member, init, arg, class_members,
            create_params, create_body, call_args, &lf->class_field);
          has_fields = true;
        }

        break;
      }

      default:
      {
        // The scope pass would put a create constructor that has a guard in a
        // group with the generated one.
        if(!not_user_written && (ast_name(ast_childidx(member, 1)) ==
          stringtab(opt->strtab, "create")))
        {
          ast_error(opt->check.errors, member, "can't reuse name 'create'");
          ast_error_continue(opt->check.errors, ast,
            "the compiler adds a 'create' constructor to an object literal");
          ok = false;
          break;
        }

        // The literal is freed when it is replaced below. A closed copy keeps
        // the method's references to its own nodes, such as to a narrowing
        // that an iftype in its body declares, pointing into the copy.
        ast_t* method = ast_append(class_members, ast_dup_closed(member));

        if(opt->mutate)
        {
          ast_setflag(method, AST_FLAG_OBJECT_LITERAL);
          if(ast_id(method) == TK_METHODGROUP)
          {
            for(ast_t* m = ast_child(method); m != NULL; m = ast_sibling(m))
              ast_setflag(m, AST_FLAG_OBJECT_LITERAL);
          }
        }

        // The generated type is outside the literal's enclosing scope.
        ast_exclude_mutations(method, exclusions);

        break;
      }
    }

    member = ast_sibling(member);
  }

  ast_t* replacement = (field_count > 0) ?
    lower_literal_fields(opt, ast, fields, field_count, call) : call;

  // create is a member of the literal, like the methods: an actor literal's
  // field initialisers run in it.
  if(opt->mutate)
  {
    ast_setflag(create, AST_FLAG_OBJECT_LITERAL);
    ast_exclude_mutations(create, exclusions);
  }

  // Add the constructor at the end.
  ast_append(class_members, create);

  // Before any pass runs on the type, because the sugar pass makes types from
  // the lambda types in it.
  ast_t* this_param = bind_enclosing_this(opt, def, t_params, call,
    is_partial_app, NULL);

  // Add new type to the written file and bring it up to date with passes.
  ast_append(written_file, def);
  program_record_anon(def, ast);

  ast_t* enclosing_cond = ifdef_enclosing_cond(&opt->check, opt);

  if(enclosing_cond != NULL)
  {
    program_set_literal_ifdef(def, enclosing_cond,
      ifdef_literal_value_cond(&opt->check));
  }

  // Turn any free variables into fields.
  ast_t* captures = ast_from(ast, TK_MEMBERS);
  ast_t* last_capture = NULL;
  ast_t* inits_root = (field_count > 0) ? replacement : call_args;

  // On Windows this file compiles as C++, where a goto can't jump past a
  // declaration that has an initializer.
  token_id cap_id;
  ast_t* result;
  bool defer;
  bool may_synthesize_comparable;
  bool captured;

  may_synthesize_comparable = !not_user_written &&
    literal_becomes_primitive(has_fields, is_actor, ast_id(cap));

  // A literal written in this one's methods can't look up a bare eq or ne
  // here, so record whether it names a variable a literal here could
  // capture.
  {
    const char* names[] = {stringtab(opt->strtab, "eq"),
      stringtab(opt->strtab, "ne")};

    for(size_t i = 0; i < 2; i++)
    {
      if(is_comparable_variable(opt, *astp, ast_get(*astp, names[i]),
        names[i]))
        ast_add_internal_annotation(def,
          site_variable_annotation(opt, names[i]), opt->strtab);
    }
  }

  captured = capture_from_type(opt, *astp, inits_root, &def, create_params,
    may_synthesize_comparable, captures, &last_capture);

  if(!captured || !consumes_ok)
  {
    ast_free_unattached(captures);
    ast_free_unattached(replacement);
    ok = false;
    goto cleanup;
  }

  {
    // An actor literal's field initialisers can read its captures, so create
    // assigns the captures first. add_field_to_object appends each capture's
    // assignment to create's body, after the initialisers.
    ast_t* front = NULL;

    for(ast_t* p = ast_child(captures); p != NULL; p = ast_sibling(p))
    {
      ast_t* arg = add_field_to_object(opt, p, class_members, create_params,
        create_body, call_args);
      ast_add_internal_annotation(arg, NAMED_CAPTURE_ANNOTATION, opt->strtab);
      has_fields = true;

      if(is_actor)
      {
        ast_t* assign = ast_childlast(create_body);
        ast_t* moved = ast_dup(assign);
        ast_remove(assign);
        front = (front == NULL) ? ast_add(create_body, moved) :
          ast_add_sibling(front, moved);
      }
    }
  }

  ast_free_unattached(captures);
  bind_enclosing_this(opt, def, t_params, call, is_partial_app, this_param);

  // The anonymous type's text, including the fields that hold its captures,
  // refers to the type parameters it takes from its enclosing type and method
  // by identity. Point it at the anonymous type's own parameters.
  if(ast_id(t_params) == TK_TYPEPARAMS)
  {
    remap_literal_typeparams(ast_childidx(def, 3), def, t_params);
    remap_literal_typeparams(ast_childidx(def, 4), def, t_params);

    for(ast_t* p = ast_child(t_params); p != NULL; p = ast_sibling(p))
      remap_literal_typeparams(ast_childidx(p, 1), def, t_params);

    // A literal takes only the type parameters it mentions, and those a type
    // parameter declared in it shadows.
    drop_unused_typeparams(opt, def, t_params, call);
  }

  if(ast_id(t_params) == TK_TYPEPARAMS)
    own_collected_typeparams(t_params);

  ast_resetpass(def, PASS_SUGAR);

  // Handle capability and whether the anonymous type is a class, primitive or
  // actor.
  cap_id = ast_id(cap);

  if(is_actor)
  {
    // Change the type to an actor.
    ast_setid(def, TK_ACTOR);

    if(cap_id != TK_NONE && cap_id != TK_TAG)
    {
      ast_error(opt->check.errors, cap, "object literals with behaviours are "
        "actors and so must have tag capability");
      ok = false;
    }

    cap_id = TK_TAG;
  }
  else if(literal_becomes_primitive(has_fields, is_actor, cap_id))
  {
    // Change the type from a class to a primitive.
    ast_setid(def, TK_PRIMITIVE);
    cap_id = TK_VAL;
  }

  if(ast_id(def) != TK_PRIMITIVE)
    pony_assert(!ast_has_annotation(def, "ponyint_bare", opt->strtab));

  // The sugar pass ran while the type was a class, so the type and its
  // constructors have a class's defaults. A primitive or an actor takes the
  // defaults a named one has. In a class, only create takes the literal's
  // capability.
  if(ast_id(def) != TK_CLASS)
    ast_setid(ast_childidx(def, 2), cap_id);

  for(ast_t* m = ast_child(class_members); m != NULL; m = ast_sibling(m))
  {
    // Constructors that share a name are in a method group.
    bool grouped = ast_id(m) == TK_METHODGROUP;

    for(ast_t* n = grouped ? ast_child(m) : m; n != NULL;
      n = grouped ? ast_sibling(n) : NULL)
    {
      if((ast_id(n) != TK_NEW) || ((n != create) && (ast_id(def) == TK_CLASS)))
        continue;

      ast_setid(ast_child(n), cap_id);

      // `Literals.code` in tools/pony-lsp/literals.pony takes the position of
      // the capability after a lambda from `create`. If `create` doesn't have
      // that position, the range of the lambda ends before the capability. An
      // object literal has its capability before the members, where the
      // position would make pony-lsp find `create` at the cursor.
      if((n == create) && (ast_id(cap) != TK_NONE) &&
        ast_has_annotation(def, LAMBDA_OBJECT_ANNOTATION, opt->strtab))
      {
        ast_setpos(ast_child(n), ast_source(cap), ast_line(cap),
          ast_pos(cap));
      }

      result = ast_childidx(n, 4);
      ast_replace(&result,
        type_for_class(opt, def, result, cap_id, TK_EPHEMERAL, false));
    }
  }

  // Catch up provides before catching up the entire type.
  if(!catch_up_provides(opt, provides))
  {
    ast_free_unattached(replacement);
    ok = false;
    goto cleanup;
  }

  // A class made while a default argument is checked is checked when that
  // check has finished.
  defer = program_any_default_check(ast);
  if(defer)
    program_defer_class(def);

  // def's check requires replacement past PASS_REFER; replacement's PASS_EXPR
  // waits until def is checked.
  ast_replace(astp, replacement);

  if((ast_visit(astp, pass_syntax, NULL, opt, PASS_SYNTAX) != AST_OK) ||
    !ast_passes_subtree(astp, opt, PASS_REFER) ||
    !ast_passes_type(&def, opt, defer ? PASS_REFER : PASS_EXPR) ||
    (defer && !ast_check_signatures(def, opt)))
  {
    ok = false;
    goto cleanup;
  }

  // Check initialiser locals against def's full member table, now that
  // capture_from_type and PASS_TRAITS have populated implicit captures,
  // inherited methods, and primitive eq/ne.
  if(!is_partial_app)
  {
    for(size_t k = 0; k < field_count; k++)
    {
      if(!check_entity_shadowing(fields[k].init, def, opt))
        ok = false;
    }
  }

  // Finish processing the replacement through the expression pass, now
  // that the anonymous type is type-checked, or brought to the refer pass
  // when its check waits for a default argument's.
  if(!ast_passes_subtree(astp, opt, PASS_EXPR))
    ok = false;

cleanup:
  if(fields != NULL)
    ponyint_pool_free_size(field_cap * sizeof(lowered_field_t), fields);

  return ok;
}
