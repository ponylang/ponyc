#include "reference.h"
#include "lambda.h"
#include "../pass/traits.h"
#include "literal.h"
#include "control.h"
#include "operator.h"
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
#include "../type/sanitise.h"
#include "../type/lookup.h"
#include "../type/overlap.h"
#include "../type/typeparam.h"
#include "../type/union_fold.h"
#include "../type/typealias.h"
#include "../type/guard.h"
#include "../type/isect.h"
#include "../verify/shortcircuit.h"
#include "../ast/astbuild.h"
#include "../ast/lexer.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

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

// Whether a bare `_` or a local declaration, neither of which has a value,
// may stand where a value is needed: as an assignment target (directly, in
// parentheses, or in a destructuring tuple) or, for `_` only, as a case
// pattern. sc_declared_after_jump (verify/shortcircuit.c) compares source
// positions, which is correct only because a local declared without a value
// can be no other operand: allowing another position here makes that
// comparison wrong.
static bool is_legal_no_value_use(ast_t* ast)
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
  bool ok = check_provides(opt, type, provides, &err);
  ast_free_unattached(type);

  if(!ok)
  {
    errorframe_t err2 = NULL;
    ast_error_frame(&err2, ast, "type does not implement its provides list");
    errorframe_append(&err2, &err);
    errorframe_report(&err2, opt->check.errors);
    return false;
  }

  return true;
}

// Gives the default argument `init` of a partial application's lambda, which
// is_passed_on_default accepts, the type of a value for a parameter of type
// `type`. The method that runs evaluates its own default argument, for its own
// parameter, so there is nothing to compare. If `type` can't have a value, the
// lambda's body consumes the parameter and gets the error.
static void type_passed_on_default(pass_opt_t* opt, ast_t* type, ast_t* init)
{
  ast_t* value_type = consume_type(type, TK_NONE, false, NULL, opt);
  ast_settype(init, (value_type != NULL) ? value_type :
    ast_from(init, TK_ERRORTYPE));
}

bool expr_param(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, id, type, init);
  ast_settype(ast, type);
  bool ok = true;

  if(ast_id(init) != TK_NONE)
  {
    if(is_passed_on_default(init))
    {
      type_passed_on_default(opt, type, init);
      return true;
    }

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
    else
    {
      control_value_fit_t fit_res = control_or_newref_fits(opt, init,
        &init_type, type, NULL, false, &err);

      if(fit_res == CONTROL_VALUE_FIT_ERROR)
      {
        ok = false;
      }
      else if(fit_res == CONTROL_VALUE_FIT_NO)
      {
        ast_error_frame(&err2, init,
          "default argument is not a subtype of the parameter type");
        suggest_consume(opt, init, type, &err);
        errorframe_append(&err2, &err);
        errorframe_report(&err2, opt->check.errors);
        ok = false;
      }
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

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if((ast_id(type) == TK_ARROW) &&
    viewpoint_possible_caps(type, caps, ephs, &count, opt) && (count > 0))
  {
    for(int i = 0; i < count; i++)
    {
      cap_aliasing(&caps[i], &ephs[i]);

      if(caps[i] == TK_TAG)
        can_be_tag = true;
    }
  } else if(ast_id(type) == TK_ARROW) {
    ast_t* upper = viewpoint_full_upper(type, opt);

    // A union or intersection upper bound counts as readable: field lookup
    // rejects a union, and an intersection type has no class, so no fields.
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

bool final_restricts_this(pass_opt_t* opt)
{
  ast_t* method = opt->check.frame->method;
  ast_t* type = opt->check.frame->type;

  // A `_final` with another signature is an error that the verify pass
  // reports.
  if((method == NULL) || (type == NULL) || (ast_id(method) != TK_FUN) ||
    (ast_id(ast_child(method)) != TK_BOX))
    return false;

  if(strcmp(ast_name(ast_childidx(method, 1)), "_final") != 0)
    return false;

  return (ast_id(type) == TK_CLASS) || (ast_id(type) == TK_TRAIT);
}

// Whether `recv` is the receiver of a TK_DOT that names a field. `def` is the
// definition of `recv`'s type. It can be NULL if `recv` is a bare `this`.
static bool is_field_receiver(ast_t* recv, ast_t* def)
{
  ast_t* dot = ast_parent(recv);

  if((ast_id(dot) != TK_DOT) || (ast_child(dot) != recv))
    return false;

  ast_t* field = (ast_t*)ast_data(dot);
  ast_t* right = ast_childidx(dot, 1);

  // The refer pass records the field only when the receiver is a bare `this`.
  if((field == NULL) && (def != NULL) && (ast_id(right) == TK_ID))
    field = lookup_member_def(def, ast_name(right));

  if(field == NULL)
    return false;

  switch(ast_id(field))
  {
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      return true;

    default:
      return false;
  }
}

// Whether `recv` is the receiver of a TK_DOT that names no member of `def`,
// the definition of `recv`'s type. The member lookup reports that error.
static bool reads_unknown_member_of(ast_t* recv, ast_t* def)
{
  ast_t* dot = ast_parent(recv);

  if((def == NULL) || (ast_id(dot) != TK_DOT) || (ast_child(dot) != recv))
    return false;

  ast_t* right = ast_childidx(dot, 1);
  return (ast_id(right) == TK_ID) &&
    (lookup_member_def(def, ast_name(right)) == NULL);
}

// Whether a reference from outside a recover expression keeps its type
// inside it, because it is a receiver: the method call, field read and tuple
// element checks restrict it instead.
static bool is_recover_receiver(ast_t* ast)
{
  token_id parent = ast_id(ast_parent(ast));
  return (parent == TK_DOT) || (parent == TK_CHAIN);
}

// Whether `ast`, alone or inside parentheses or a tuple, is the left side of
// an assignment.
static bool assigned_to(ast_t* ast)
{
  ast_t* parent = ast_parent(ast);

  while(parent != NULL)
  {
    switch(ast_id(parent))
    {
      case TK_ASSIGN:
        return ast_child(parent) == ast;

      case TK_SEQ:
        if(!ast_checkflag(parent, AST_FLAG_IN_PARENS) &&
          (ast_id(ast_parent(parent)) != TK_TUPLE))
          return false;

        if(ast_childcount(parent) != 1)
          return false;
        break;

      case TK_TUPLE:
        break;

      default:
        return false;
    }

    ast = parent;
    parent = ast_parent(ast);
  }

  return false;
}

// Whether `left`, a field read's receiver, is `this` or a chain of `embed`
// fields that starts at `this`.
static bool receiver_is_this(ast_t* left)
{
  while(ast_id(left) == TK_EMBEDREF)
    left = ast_child(left);

  return ast_id(left) == TK_THIS;
}

// The type a field's type stands for, without type aliases or viewpoints.
// Returns NULL, or a type the caller must free.
static ast_t* final_underlying_type(ast_t* type)
{
  type = ast_dup(type);

  while(type != NULL)
  {
    switch(ast_id(type))
    {
      case TK_ARROW:
      {
        ast_t* right = ast_dup(ast_childidx(type, 1));
        ast_free_unattached(type);
        type = right;
        break;
      }

      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(type);
        ast_free_unattached(type);
        type = unfolded;
        break;
      }

      default:
        return type;
    }
  }

  return NULL;
}

// The type of a read, at `ast`, of a field, a parameter or a local that has the
// type `type`.
static ast_t* held_type(pass_opt_t* opt, ast_t* type, ast_t* ast)
{
  ast_t* current = typeparam_current(opt, type, ast);

  if(viewpoint_may_simplify_in_scope(opt) || (current != type))
  {
    ast_t* simplified = viewpoint_simplify_in_type(current, opt);

    if(simplified != current)
    {
      if(current != type)
        ast_free_unattached(current);

      current = simplified;
    }
  }

  ast_t* held = fold_as_held(current, NULL, opt);

  if((held != current) && (current != type))
    ast_free_unattached(current);

  return held;
}

ast_t* final_field_read_type(pass_opt_t* opt, ast_t* pos, const char* name,
  ast_t* f_type, ast_t* adapted)
{
  ast_t* folded = fold_as_value(f_type, NULL, opt);
  ast_t* underlying = final_underlying_type(folded);

  if(folded != f_type)
    ast_free_unattached(folded);

  ast_t* one = (underlying != NULL) ? one_primitive(underlying, opt) : NULL;
  bool primitive = (one != NULL) && !is_bare(one, opt);
  bool pointer = (underlying != NULL) && is_pointer(underlying);
  ast_free_unattached(one);

  if(!primitive && !pointer)
  {
    errorframe_t frame = NULL;
    ast_error_frame(&frame, pos,
      "can't read the field '%s' in a class's _final", name);
    ast_error_frame(&frame, pos,
      "a class's _final can only read primitive and Pointer fields: the "
      "objects other fields refer to may already be freed, or in use by "
      "another actor");
    ast_error_frame(&frame, pos, "the field's type is %s",
      ast_print_type(f_type, opt->strtab));

    if(underlying != NULL)
    {
      switch(ast_id(underlying))
      {
        case TK_UNIONTYPE:
        case TK_ISECTTYPE:
        case TK_TUPLETYPE:
        case TK_TYPEPARAMREF:
          ast_error_frame(&frame, pos,
            "a union is only allowed here if its members are all the same "
            "primitive; an intersection, a tuple or a type parameter is never "
            "allowed, even when it is made of or constrained to primitive "
            "types");
          break;

        default: {}
      }

      ast_free_unattached(underlying);
    }

    errorframe_report(&frame, opt->check.errors);
    ast_free_unattached(adapted);
    return NULL;
  }

  if(primitive)
  {
    ast_free_unattached(underlying);
    return adapted;
  }

  // The pointer may point into memory that has already been freed.
  ast_t* tag_type = set_start_cap_and_ephemeral(underlying, TK_TAG, TK_NONE);
  ast_free_unattached(underlying);
  ast_free_unattached(adapted);
  return tag_type;
}

void final_tag_note(pass_opt_t* opt, errorframe_t* frame, ast_t* expr)
{
  if((expr == NULL) || !final_restricts_this(opt))
    return;

  ast_t* inner = unwrap_single_seq_expr(expr);

  switch(ast_id(inner))
  {
    case TK_THIS:
      ast_error_frame(frame, expr,
        "in a class's or trait's _final, 'this' is a tag except as the "
        "receiver of a read of a primitive or Pointer field, directly or "
        "through embed fields; do other work in a method your code calls, "
        "such as dispose");
      break;

    case TK_FVARREF:
    case TK_FLETREF:
      if(receiver_is_this(ast_child(inner)) && is_pointer(ast_type(inner)))
        ast_error_frame(frame, expr,
          "in a class's _final, a Pointer[A] field of 'this' reads as "
          "Pointer[A] tag");
      break;

    default: {}
  }
}

// Whether a value of `type`, or of one of its members, could need a consume,
// the case that EPHEMERAL_CAP_HINT is for: the type isn't ephemeral yet, and
// cap_aliasing (type/cap.c) keeps the ephemeral mark on its capability.
static bool could_need_consume(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* t = ast_child(type); t != NULL; t = ast_sibling(t))
      {
        if(could_need_consume(t))
          return true;
      }
      return false;

    case TK_ARROW:
      return could_need_consume(ast_childidx(type, 1));

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      if(type_eph(type) == TK_EPHEMERAL)
        return false;

      token_id cap = type_cap(type);
      token_id eph = TK_EPHEMERAL;
      cap_aliasing(&cap, &eph);
      return eph == TK_EPHEMERAL;
    }

    default:
      return false;
  }
}

// Adds to `notes` a note at each local, parameter, match capture and `this` in
// `expr` that may already be consumed (flow_maybe_consumed) and that could need
// a consume (could_need_consume). Sets `others` if another value in `expr`
// could need a consume.
static void maybe_consumed_notes(pass_opt_t* opt, errorframe_t* notes,
  bool* others, ast_t* expr)
{
  if(expr == NULL)
    return;

  switch(ast_id(expr))
  {
    // A parenthesized expression and an argument are both a TK_SEQ.
    case TK_SEQ:
      maybe_consumed_notes(opt, notes, others, ast_childlast(expr));
      return;

    case TK_TUPLE:
      for(ast_t* elem = ast_child(expr); elem != NULL; elem = ast_sibling(elem))
        maybe_consumed_notes(opt, notes, others, elem);
      return;

    case TK_RECOVER:
      maybe_consumed_notes(opt, notes, others, ast_childidx(expr, 1));
      return;

    default: {}
  }

  if(!could_need_consume(ast_type(expr)))
    return;

  switch(ast_id(expr))
  {
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
    case TK_THIS:
      if(flow_maybe_consumed(opt, expr))
      {
        const char* name = (ast_id(expr) == TK_THIS) ? "this" :
          ast_nice_name(ast_child(expr));
        ast_error_frame(notes, expr,
          "'%s' may already have been consumed; if it isn't, perhaps you "
          "meant to consume it", name);
        return;
      }
      break;

    default: {}
  }

  *others = true;
}

void add_maybe_consumed_notes(pass_opt_t* opt, errorframe_t* frame,
  errorframe_t* info, ast_t* expr)
{
  if(!errorframe_contains(info, EPHEMERAL_CAP_HINT))
    return;

  errorframe_t notes = NULL;
  bool others = false;
  maybe_consumed_notes(opt, &notes, &others, expr);

  if(notes == NULL)
    return;

  if(!others)
    errorframe_remove(info, EPHEMERAL_CAP_HINT);

  errorframe_append(frame, &notes);
}

// The definition of the type parameter that `type`, the type of a receiver,
// stands for, if it isn't constructable. Otherwise NULL.
static ast_t* open_receiver_param(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return is_constructable(def) ? NULL : def;
    }

    case TK_ARROW:
      return open_receiver_param(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* def = open_receiver_param(unfolded);
      ast_free_unattached(unfolded);
      return def;
    }

    default: {}
  }

  return NULL;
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

  // The receiver's type is the viewpoint that the field is read through.
  ast_t* open = open_receiver_param(l_type);

  if(open != NULL)
  {
    ast_error(opt->check.errors, ast,
      "can't read a field through type parameter '%s', because it isn't always "
      "one concrete type", ast_name(ast_child(open)));
    explain_not_constructable(open, opt);
    return false;
  }

  AST_GET_CHILDREN(find, id, f_type, init);

  f_type = held_type(opt, f_type, ast);

  // Viewpoint adapted type of the field.
  ast_t* type = viewpoint_type(l_type, f_type, opt);

  // For a write, the assignment checks have a better error if the type isn't a
  // single viewpoint.
  if(!viewpoint_can_be_read(type, opt) &&
    ((ast_id(type) == TK_ARROW) || !assigned_to(ast)))
  {
    ast_error(opt->check.errors, ast, "can't read a field through %s",
      ast_print_type(l_type, opt->strtab));
    ast_free_unattached(type);
    ast_free_unattached(f_type);
    return false;
  }

  // Writes are left to the assignment checks.
  if(final_restricts_this(opt) && receiver_is_this(left) && !assigned_to(ast))
  {
    if(tid == TK_EMBEDREF)
    {
      ast_t* e_def = typealias_nominal_def(f_type);

      if(!is_field_receiver(ast, e_def) && !reads_unknown_member_of(ast, e_def))
      {
        ast_error(opt->check.errors, ast,
          "in a class's _final, the embed field '%s' can only be used to "
          "read one of its own fields", ast_name(right));
        ast_free_unattached(type);
        ast_free_unattached(f_type);
        return false;
      }
    } else {
      type = final_field_read_type(opt, ast, ast_name(right), f_type, type);

      if(type == NULL)
      {
        ast_free_unattached(f_type);
        return false;
      }
    }
  }

  // In a recover expression, a field of a non-sendable object from outside can
  // only be read, and only if the field is sendable.
  if(is_outer_reference(opt, left) && !sendable(l_type, opt))
  {
    const char* error = NULL;

    if(!sendable(type, opt))
      error = "can't access non-sendable field of non-sendable object inside "
        "of a recover expression";
    else if(assigned_to(ast))
      error = "can't assign to field of non-sendable object inside of a "
        "recover expression";

    if(error != NULL)
    {
      ast_error(opt->check.errors, ast, "%s", error);
      ast_free_unattached(type);
      ast_free_unattached(f_type);
      return false;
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

    // The reference already names its definition. For a name the compiler
    // wrote, as in a partial application, that definition may not be in scope
    // here under that name, so don't look it up again.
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

  // A union has no one type to look up a constructor or a function in. The
  // other checks of the receiver report that. But if one member makes the
  // others redundant, or the type arguments of the alias make them the same
  // type, those checks only see that one type, so report it here.
  ast_t* written_union = (ast_id(type) == TK_TYPEALIASREF) ?
    receiver_written_union(type) : NULL;

  if(written_union != NULL)
  {
    ast_t* value = fold_as_value(type, NULL, opt);
    ast_t* unfolded = (ast_id(value) == TK_TYPEALIASREF) ?
      typealias_unfold(value) : NULL;
    bool stays_union = ast_id((unfolded != NULL) ? unfolded : value) ==
      TK_UNIONTYPE;
    ast_free_unattached(unfolded);

    if(value != type)
      ast_free_unattached(value);

    if(!stays_union)
    {
      ast_error(opt->check.errors, ast,
        "can't use %s as the receiver of a constructor or a function: it "
        "stands for a union type", ast_print_type(type, opt->strtab));
      ast_error_continue(opt->check.errors, written_union,
        "the union type is here");
      ast_settype(ast, ast_from(type, TK_ERRORTYPE));
      return false;
    }
  }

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

      if(!expr_implicit_create(opt, astp))
      {
        ast_settype(ast, ast_from(type, TK_ERRORTYPE));
        return false;
      }

      ast_t* ast = *astp;

      // If the default constructor has no parameters, transform to an apply
      // call.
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

      if(!expr_implicit_create(opt, &dot))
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

  if(!is_legal_no_value_use(ast))
  {
    ast_error(opt->check.errors, ast, "can't read from '_'");
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return false;
  }

  if(ast_id(ast) == TK_DONTCAREREF)
    ast_settype(ast, ast_from(ast, TK_DONTCARETYPE));

  return true;
}

void set_local_type(ast_t* local, ast_t* type)
{
  ast_settype(ast_child(local), type);
  ast_settype(local, type);
}

bool expr_local(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_type(ast) != NULL);

  if(is_result_needed(ast, opt) && !is_legal_no_value_use(ast))
  {
    ast_error(opt->check.errors, ast,
      "can't use a local declaration without an initialiser as a value");
    return false;
  }

  // The traits pass copied the written type, and the unions in it have been
  // folded since then (fold_union in expr.c).
  ast_t* type = ast_childidx(ast, 1);

  if(ast_id(type) != TK_NONE)
    set_local_type(ast, type);

  return true;
}

bool reads_outer_non_sendable(pass_opt_t* opt, ast_t* def, ast_t* type)
{
  ast_t* recover = opt->check.frame->recover;

  return (recover != NULL) && (ast_nearest(def, TK_RECOVER) != recover) &&
    !sendable(type, opt);
}

bool is_outer_reference(pass_opt_t* opt, ast_t* ast)
{
  ast_t* recover = opt->check.frame->recover;

  if(recover == NULL)
    return false;

  while(true)
  {
    switch(ast_id(ast))
    {
      case TK_FLETREF:
      case TK_FVARREF:
      case TK_EMBEDREF:
      case TK_TUPLEELEMREF:
        ast = ast_child(ast);
        break;

      case TK_CALL:
      {
        ast_t* receiver = chain_receiver(ast);

        if(receiver == NULL)
          return false;

        ast = receiver;
        break;
      }

      case TK_THIS:
        return true;

      case TK_LETREF:
      case TK_VARREF:
      case TK_PARAMREF:
      {
        ast_t* def = (ast_t*)ast_data(ast);
        pony_assert(def != NULL);
        return ast_nearest(def, TK_RECOVER) != recover;
      }

      default:
        return false;
    }
  }
}

ast_t* recover_outer_tag(pass_opt_t* opt, ast_t* type, ast_t* pos)
{
  ast_t* tag_type = convert_cap_and_ephemeral(type, TK_TAG, TK_NONE,
    CAPENTRY_RECOVER_OUTER, pos);
  typeparam_canonicalize_leaves(tag_type, pos);
  merge_converted_unions(type, &tag_type, opt);
  ast_free_unattached(type);

  if(type_report_refused_cap(opt, pos, tag_type))
  {
    ast_free_unattached(tag_type);
    return NULL;
  }

  return tag_type;
}

ast_t* recover_outer_value(pass_opt_t* opt, ast_t* ast, ast_t* type)
{
  if(!is_outer_reference(opt, ast))
    return type;

  if(sendable(type, opt) || is_recover_receiver(ast))
    return type;

  ast_t* tag_type = recover_outer_tag(opt, type, ast);

  if(tag_type == NULL)
    return ast_from(ast, TK_ERRORTYPE);

  return tag_type;
}

// A value_test_t: whether an alias of a value of `type` has the capability of
// the value. That isn't so if one of the capabilities that the type can have,
// after resolving any `!`, is iso or trn, or, for a type whose capabilities
// can't be listed, if its alias differs from it.
static guard_rel_t keeps_cap_when_aliased(ast_t* type, void* env,
  pass_opt_t* opt)
{
  (void)env;
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(viewpoint_possible_caps(type, caps, ephs, &count, opt) && (count > 0))
  {
    for(int i = 0; i < count; i++)
    {
      token_id cap = caps[i];
      token_id eph = ephs[i];
      cap_aliasing(&cap, &eph);

      if((cap == TK_ISO) || (cap == TK_TRN))
        return GUARD_REL_NO;
    }

    return GUARD_REL_YES;
  }

  ast_t* aliased = alias(type, opt);
  bool keeps = (aliased != NULL) && is_eqtype(aliased, type, NULL, opt);

  if(aliased != type)
    ast_free_unattached(aliased);

  return keeps ? GUARD_REL_YES : GUARD_REL_NO;
}

guard_rel_t loses_cap_when_aliased(pass_opt_t* opt, ast_t* type)
{
  return guard_rel_not(value_all_hold(type, keeps_cap_when_aliased, NULL, opt));
}

// Whether no types can satisfy both `guard` and the iftypes around `ast`, which
// is in the current method or field initializer.
static bool guard_unsatisfiable_at(pass_opt_t* opt, ast_t* ast, ast_t* guard)
{
  ast_t** iftypes = NULL;
  size_t count = control_enclosing_iftypes(ast,
    opt->check.frame->method_body, &iftypes);
  ast_t** subs = NULL;
  ast_t** sups = NULL;
  size_t size = count * sizeof(ast_t*);

  if(count > 0)
  {
    subs = (ast_t**)ponyint_pool_alloc_size(size);
    sups = (ast_t**)ponyint_pool_alloc_size(size);

    for(size_t i = 0; i < count; i++)
    {
      AST_GET_CHILDREN(iftypes[i], sub, super);
      subs[i] = sub;
      sups[i] = super;
    }
  }

  bool unsat = guard_with_clauses_unsatisfiable(guard, subs, sups, count, opt);

  if(count > 0)
  {
    ponyint_pool_free_size(size, subs);
    ponyint_pool_free_size(size, sups);
  }

  control_free_iftypes(iftypes, count);
  return unsat;
}

bool in_unsatisfiable_specialization(pass_opt_t* opt, ast_t* ast)
{
  ast_t* type = opt->check.frame->type;

  if((type != NULL) && ast_checkflag(type, AST_FLAG_OBJECT_LITERAL) &&
    ast_checkflag(type, AST_FLAG_LITERAL_NEVER_RUNS))
    return true;

  ast_t* method = opt->check.frame->method;
  return (method != NULL) &&
    guard_unsatisfiable_at(opt, ast, ast_childidx(method, 5));
}

// Sets the type of a reference to a local or parameter. When the reference is
// a result of the method, it gets its consumed type. In a function, it also
// gets AST_FLAG_AUTO_CONSUMED when its type loses capability when aliased,
// unless in_unsatisfiable_specialization is true for the reference. `declared`
// is the type of the local or parameter as written, and `type` is the type at
// this reference, after any iftype narrowing or recover adjustment. Takes
// `type` when nothing owns it.
static bool set_reference_type(pass_opt_t* opt, ast_t* ast, ast_t* declared,
  ast_t* type)
{
  bool result = is_method_result(opt->check.frame->method_body, ast);
  bool auto_consume = false;

  if(result && (ast_id(opt->check.frame->method) == TK_FUN))
  {
    guard_rel_t loses = loses_cap_when_aliased(opt, type);
    auto_consume = (loses != GUARD_REL_NO) &&
      !in_unsatisfiable_specialization(opt, ast);

    // If this didn't count as a consume, the method could return two aliases of
    // an iso.
    if(auto_consume && (loses == GUARD_REL_INDETERMINATE))
    {
      ast_error(opt->check.errors, ast,
        "can't return this value: ponyc can't tell whether an alias of a value "
        "of its type %s has the same capability",
        ast_print_type(type, opt->strtab));
      ast_free_unattached(type);
      return false;
    }
  }

  if(result)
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

    if(auto_consume)
    {
      ast_setflag(ast, AST_FLAG_AUTO_CONSUMED);
      ast_setflag((ast_t*)ast_data(ast), AST_FLAG_CONSUMED);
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
  {
    if(type != NULL)
      ast_settype(ast, ast_from(ast, TK_ERRORTYPE));

    return false;
  }

  type = held_type(opt, type, ast);

  if(opt->check.frame->recover != NULL)
  {
    ast_t* def_recover = ast_nearest(def, TK_RECOVER);

    if(opt->check.frame->recover != def_recover)
    {
      if(literal_field_for_decl(opt, def) != NULL)
      {
        // Earlier object-literal fields and lambda captures follow named-class
        // field rules inside recover: a sendable field can be read, a
        // non-sendable field can't be accessed at all, and no field can be
        // assigned to.
        if(!sendable(type, opt))
        {
          ast_error(opt->check.errors, ast, "can't access non-sendable field "
            "of non-sendable object inside of a recover expression");
          ast_free_unattached(type);
          return false;
        }

        if(assigned_to(ast))
        {
          ast_error(opt->check.errors, ast, "can't assign to field of "
            "non-sendable object inside of a recover expression");
          ast_free_unattached(type);
          return false;
        }
      }
      else if(!sendable(type, opt))
      {
        if((ast_id(ast) == TK_VARREF) && assigned_to(ast))
        {
          ast_error(opt->check.errors, ast, "can't access a non-sendable "
            "local defined outside of a recover expression from within "
            "that recover expression");
          ast_error_continue(opt->check.errors, ast, "this would be "
            "possible if the local wasn't assigned to");
          ast_free_unattached(type);
          return false;
        }

        if(!is_recover_receiver(ast))
        {
          type = recover_outer_tag(opt, type, ast);

          if(type == NULL)
            return false;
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

  type = held_type(opt, type, ast);

  if(reads_outer_non_sendable(opt, def, type) &&
    !is_recover_receiver(ast))
  {
    type = recover_outer_tag(opt, type, ast);

    if(type == NULL)
      return false;
  }

  // Get the type of the parameter and attach it to our reference.
  return set_reference_type(opt, ast, ast_type(def), type);
}

static bool check_addressof_method_receiver(pass_opt_t* opt, ast_t* ast,
  ast_t* expr, ast_t* receiver, ast_t* cap)
{
  // Automatic recovery never applies to fun iso or fun trn, so no receiver
  // works.
  if((ast_id(cap) == TK_ISO) || (ast_id(cap) == TK_TRN))
  {
    ast_error(opt->check.errors, ast,
      "can't take the address of a 'fun %s' method",
      lexer_print(ast_id(cap)));
    ast_error_continue(opt->check.errors, cap,
      "calling it requires an ephemeral receiver, and a bare function "
      "parameter can't be ephemeral");
    return false;
  }

  ast_t* receiver_type = ast_type(receiver);
  ast_t* checked = consume_binding_type(receiver_type, opt);

  if(checked == NULL)
  {
    ast_error(opt->check.errors, ast,
      "invalid receiver type for addressof: %s",
      ast_print_type(receiver_type, opt->strtab));

    if(is_binding_type_maybe_unique_only(receiver_type, opt))
    {
      ast_error_continue(opt->check.errors, receiver,
        "the receiver type, or an element of it, is iso^ or trn^ for some "
        "type arguments or enclosing receiver, and a bare function parameter "
        "can't have such a type");
    }
    else
    {
      ast_error_continue(opt->check.errors, receiver,
        "a bare function parameter can't have this type");
    }

    return false;
  }

  if(checked != receiver_type)
    ast_free_unattached(checked);

  return check_method_ref_receiver(opt, ast, expr);
}

typedef struct addressof_check_t
{
  pass_opt_t* opt;
  ast_t* expr;
  const char* name;

  // The number of arguments that C passes, without the receiver.
  size_t param_count;

  // Set if a bare lambda in the receiver's type has other types in its
  // signature than the function pointer.
  bool bare_differs;
} addressof_check_t;

static bool is_abstract_type(ast_t* nominal)
{
  token_id id = ast_id((ast_t*)ast_data(nominal));
  return (id == TK_TRAIT) || (id == TK_INTERFACE);
}

static size_t method_param_count(ast_t* method)
{
  return ast_childcount(ast_childidx(method, 3));
}

// Whether the function pointer has types from `def`, a method of a member of
// the type `receiver`.
static bool address_has_types_from(addressof_check_t* c, ast_t* receiver,
  deferred_reification_t* def)
{
  if(!method_checks_receiver(def->ast))
    return true;

  ast_t* fun = deferred_reify_own_def(def, NULL, c->opt);
  bool ok = addressof_may_use_method(c->opt, c->expr, receiver, fun,
    method_ref_typeargs(c->expr), NULL) == GUARD_REL_YES;
  ast_free_unattached(fun);
  return ok;
}

typedef bool (*signature_type_check_t)(ast_t* a, ast_t* b, pass_opt_t* opt);

// same_type and can_be_same_type have the rule of bare_methods_match in
// type/subtype.c.
static bool same_type(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return is_eqtype_exact(a, b, NULL, opt);
}

// False only if `a` and `b` are different types for all type arguments. If one
// of them has a type parameter in it, false only if no value has both types.
static bool can_be_same_type(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if(type_mentions_typeparam(a) || type_mentions_typeparam(b))
    return could_overlap(a, b, opt) != OVERLAP_NO;

  bool stopped = false;
  return is_eqtype_exact_noting_guard(a, b, &stopped, opt) || stopped;
}

// Whether the result types and the types of each parameter of `def`, a method,
// and of a signature with the parameters `params` and the result `result` pass
// `check`. Both have the same number of parameters.
static bool check_signature_types(deferred_reification_t* def, ast_t* params,
  ast_t* result, signature_type_check_t check, pass_opt_t* opt)
{
  AST_GET_CHILDREN(def->ast, cap, id, typeparams, def_params, def_result);
  ast_t* type = deferred_reify_for_check(def, def_result, opt);
  bool ok = check(type, result, opt);
  ast_free_unattached(type);

  ast_t* param = ast_child(params);

  for(ast_t* p = ast_child(def_params); ok && (p != NULL); p = ast_sibling(p))
  {
    type = deferred_reify_for_check(def, ast_childidx(p, 1), opt);
    ok = check(type, ast_childidx(param, 1), opt);
    ast_free_unattached(type);
    param = ast_sibling(param);
  }

  return ok;
}

// A Pointer to a tuple of the result type of `fun`, a method, and the types of
// its parameters, or to the result type if it has no parameters. NULL after an
// error.
static ast_t* pointer_to_signature_types(ast_t* fun, pass_opt_t* opt)
{
  AST_GET_CHILDREN(fun, cap, id, typeparams, params, result);

  if(ast_child(params) == NULL)
    return type_pointer_to(opt, result);

  ast_t* types = ast_from(result, TK_TUPLETYPE);
  ast_append(types, result);

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
    ast_append(types, ast_childidx(p, 1));

  return type_pointer_to(opt, types);
}

// False only if the bare lambda types `a` and `b` are different types for all
// type arguments. Types that differ only in a capability can count as the same
// if one of them has a type parameter in it.
static bool bare_types_can_be_same(addressof_check_t* c, ast_t* a, ast_t* b)
{
  if(!lookup_has_method(a, c->name) || !lookup_has_method(b, c->name))
    return false;

  deferred_reification_t* a_def = lookup_try(c->opt, c->expr, a, c->name, true);
  deferred_reification_t* b_def = lookup_try(c->opt, c->expr, b, c->name, true);
  bool can_be = true;

  if((a_def != NULL) && (b_def != NULL))
  {
    can_be = method_param_count(a_def->ast) == method_param_count(b_def->ast);

    if(can_be)
    {
      ast_t* b_fun = deferred_reify_method_def(b_def, b_def->ast, c->opt);
      can_be = check_signature_types(a_def, ast_childidx(b_fun, 3),
        ast_childidx(b_fun, 4), can_be_same_type, c->opt);

      if(can_be)
      {
        // Different types can share a value, as (A | None) and (B | None) do. A
        // Pointer to one is never a Pointer to the other. All the types are in
        // one check, because a type parameter is the same type in each of them.
        ast_t* a_fun = deferred_reify_method_def(a_def, a_def->ast, c->opt);
        ast_t* a_ptr = pointer_to_signature_types(a_fun, c->opt);
        ast_t* b_ptr = pointer_to_signature_types(b_fun, c->opt);
        can_be = (a_ptr == NULL) || (b_ptr == NULL) ||
          (could_overlap(a_ptr, b_ptr, c->opt) != OVERLAP_NO);
        ast_free_unattached(a_ptr);
        ast_free_unattached(b_ptr);
        ast_free_unattached(a_fun);
      }

      ast_free_unattached(b_fun);
    }
  }

  if(a_def != NULL)
    deferred_reify_free(a_def);

  if(b_def != NULL)
    deferred_reify_free(b_def);

  return can_be;
}

// False if no object with the type `member` can also have the type `type`.
// Both are nominal types. This ignores capabilities, so the result is true for
// types that only their capabilities exclude. If `member` is abstract and `type`
// is a class, the result is false if the function pointer has types from the
// class: then members_take_call checks the class instead of `member`.
// `receiver` is as in arity_pos_t.
static bool object_can_have_nominal(addressof_check_t* c, ast_t* member,
  ast_t* type, ast_t* receiver)
{
  // A bare lambda can have two bare lambda types only if they are equivalent.
  // It also has a capability set without a type, such as `#share`.
  if(is_bare_nominal(member))
  {
    if(type_mentions_typeparam(member) || type_mentions_typeparam(type))
      return is_bare_cap_set(type) ||
        (is_bare_nominal(type) && bare_types_can_be_same(c, member, type));

    bool stopped = false;
    return !subtype_never_related(member, type,
      is_subtype_ignore_cap_noting_guard, &stopped, c->opt);
  }

  // An object with both types is an instance of the concrete one.
  if(is_abstract_type(member))
  {
    if(is_abstract_type(type))
      return true;

    deferred_reification_t* def = lookup_has_method(type, c->name) ?
      lookup_try(c->opt, c->expr, type, c->name, true) : NULL;

    if(def == NULL)
      return false;

    bool has_types = address_has_types_from(c, receiver, def);
    deferred_reify_free(def);
    return !has_types;
  }

  return could_overlap(member, type, c->opt) != OVERLAP_NO;
}

// False if no object with the nominal type `member` can also have the type
// `type`. A type parameter's constraint has every type argument in it.
// `receiver` is as in arity_pos_t.
static bool object_can_have_type(addressof_check_t* c, ast_t* member,
  ast_t* type, ast_t* receiver)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(object_can_have_type(c, member, m, receiver))
          return true;
      }
      return false;

    case TK_ISECTTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!object_can_have_type(c, member, m, receiver))
          return false;
      }
      return true;

    case TK_ARROW:
      return object_can_have_type(c, member, ast_childidx(type, 1), receiver);

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);
      return (constraint == NULL) ||
        object_can_have_type(c, member, constraint, receiver);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool can_have = (unfolded == NULL) ||
        object_can_have_type(c, member, unfolded, receiver);
      ast_free_unattached(unfolded);
      return can_have;
    }

    case TK_NOMINAL:
      return object_can_have_nominal(c, member, type, receiver);

    default:
      return true;
  }
}

// Whether each object with the type `type` has the method with as many
// parameters as the function pointer, or with more that have defaults.
static bool objects_take_count(addressof_check_t* c, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!objects_take_count(c, m))
          return false;
      }
      return true;

    case TK_ISECTTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(objects_take_count(c, m))
          return true;
      }
      return false;

    case TK_ARROW:
      return objects_take_count(c, ast_childidx(type, 1));

    case TK_TYPEPARAMREF:
    {
      ast_t* constraint = typeparam_constraint(type);
      return (constraint != NULL) && objects_take_count(c, constraint);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool take = (unfolded != NULL) && objects_take_count(c, unfolded);
      ast_free_unattached(unfolded);
      return take;
    }

    case TK_NOMINAL:
    {
      deferred_reification_t* def = lookup_has_method(type, c->name) ?
        lookup_try(c->opt, c->expr, type, c->name, true) : NULL;

      if(def == NULL)
        return false;

      bool take = method_param_count(def->ast) == c->param_count;
      deferred_reify_free(def);
      return take;
    }

    default:
      return false;
  }
}

// A member of a union, and the member of a union around it that it is in, or
// NULL.
typedef struct union_member_pos_t
{
  ast_t* type;
  const struct union_member_pos_t* outer;
} union_member_pos_t;

// Where members_take_call is in the receiver's type.
typedef struct arity_pos_t
{
  // The type that has to be able to call the method: the receiver's type, or
  // the member of it that this is in, if that is a union.
  ast_t* receiver;

  // The type parameter in the receiver's type whose constraint this is in, or
  // NULL.
  ast_t* param;

  // There is a viewpoint, or another type parameter with a `!` or a `^`, around
  // this in the constraint of `param`. An object here can have another
  // capability than the one that this is written with.
  bool changes_cap;

  // The innermost member of a union that this is in, or NULL.
  const union_member_pos_t* member;

  // This is in an intersection with a member for which objects_take_count is
  // true.
  bool count_known;
} arity_pos_t;

// Whether a type argument can have an object with the nominal type `type`,
// which is at `pos` in a type parameter's constraint. An object with only the
// types of another member of a union isn't at `pos`.
static bool object_can_be_at(addressof_check_t* c, ast_t* type,
  const arity_pos_t* pos)
{
  // The subtype check for a bare lambda doesn't know the `Any` in `#share`.
  if(!pos->changes_cap && !is_bare_nominal(type) &&
    !typeparam_can_be((ast_t*)ast_data(pos->param), type, c->opt))
    return false;

  for(const union_member_pos_t* m = pos->member; m != NULL; m = m->outer)
  {
    if(!object_can_have_type(c, type, m->type, pos->receiver))
      return false;
  }

  return object_can_have_type(c, type, pos->param, pos->receiver);
}

// Whether the method has as many parameters in each member of a union or an
// intersection as in the function pointer. C passes an argument for each of
// those. For a type parameter, this looks at its constraint. There, a member
// that no type argument can have in it doesn't count. A member that the
// function pointer has no types from doesn't count either, if another member of
// the intersection shows that each object takes the arguments.
//
// The function pointer for a bare lambda is the lambda itself. Nothing converts
// the arguments and the result, so the types have to be the same as well.
static bool members_take_call(addressof_check_t* c, ast_t* type,
  arity_pos_t pos)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      pos.count_known = pos.count_known || objects_take_count(c, type);
      // fallthrough

    case TK_UNIONTYPE:
    {
      bool is_union = ast_id(type) == TK_UNIONTYPE;
      bool is_receiver = pos.receiver == type;
      union_member_pos_t member = {NULL, pos.member};

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(is_union)
        {
          member.type = m;
          pos.member = &member;

          if(is_receiver)
            pos.receiver = m;
        }

        if(!members_take_call(c, m, pos))
          return false;
      }
      return true;
    }

    case TK_ARROW:
      if(pos.param != NULL)
        pos.changes_cap = true;

      return members_take_call(c, ast_childidx(type, 1), pos);

    case TK_TYPEPARAMREF:
    {
      if(pos.param == NULL)
        pos.param = type;
      else if(!cap_series_empty(type) || (type_eph(type) != TK_NONE))
        pos.changes_cap = true;

      ast_t* constraint = typeparam_constraint(type);
      return (constraint == NULL) || members_take_call(c, constraint, pos);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if((unfolded != NULL) && (pos.receiver == type))
        pos.receiver = unfolded;

      bool ok = (unfolded == NULL) || members_take_call(c, unfolded, pos);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_NOMINAL:
    {
      deferred_reification_t* def = lookup_has_method(type, c->name) ?
        lookup_try(c->opt, c->expr, type, c->name, true) : NULL;

      if(def == NULL)
        return true;

      bool ok = method_param_count(def->ast) == c->param_count;

      if(!ok && pos.count_known)
        ok = !address_has_types_from(c, pos.receiver, def);

      ast_t* signature = ast_type(c->expr);
      bool bare_differs = ok && is_bare_nominal(type) &&
        !check_signature_types(def, ast_childidx(signature, 2),
          ast_childidx(signature, 3), same_type, c->opt);

      if((!ok || bare_differs) && (pos.param != NULL) &&
        !object_can_be_at(c, type, &pos))
      {
        ok = true;
        bare_differs = false;
      }

      deferred_reify_free(def);
      c->bare_differs = bare_differs;
      return ok && !bare_differs;
    }

    default:
      return true;
  }
}

static bool check_addressof_members(addressof_check_t* c, ast_t* type)
{
  arity_pos_t pos = {type, NULL, false, NULL, false};

  if(members_take_call(c, type, pos))
    return true;

  ast_error(c->opt->check.errors, c->expr, c->bare_differs ?
    "can't take the address of '%s': the receiver can be a bare lambda with "
    "other parameter types or another result type than the function pointer" :
    "can't take the address of '%s': it has more parameters in some members of "
    "the receiver's type than in others", c->name);
  return false;
}

// Reports an error if C would get a Pointer to an ephemeral type. `expr` is the
// local or the field that `ast`, an addressof, is for. The type of a field can
// be ephemeral because the field is read through an ephemeral object, or
// because the field's own declared type is ephemeral. Ephemeral declarations
// are rejected later in the verify pass, so they still reach this check during
// expr.
static bool check_address_not_ephemeral(pass_opt_t* opt, ast_t* ast,
  ast_t* expr)
{
  ast_t* object = NULL;
  ast_t* origin = NULL;

  if(ast_id(expr) == TK_FVARREF)
  {
    object = ast_child(expr);
    ast_t* root = object;

    // The type of the first object names each type parameter that the types of
    // the fields and of the tuple elements can name.
    while((ast_id(root) == TK_FVARREF) || (ast_id(root) == TK_FLETREF) ||
      (ast_id(root) == TK_EMBEDREF) || (ast_id(root) == TK_TUPLEELEMREF))
      root = ast_child(root);

    origin = ast_type(root);
  }

  ast_t* type = ast_type(expr);
  const char* caps = pointer_disallowed_caps(type, origin, ast, opt);

  if(caps == NULL)
    return true;

  ast_t* field = (object != NULL) ? ast_sibling(object) : NULL;
  ast_t* field_type = (field != NULL) ? ast_type(field) : NULL;
  const char* name = ast_name((field != NULL) ? field : ast_child(expr));
  const char* type_name = ast_print_type(type, opt->strtab);
  bool plain = ast_id(type) == TK_NOMINAL;
  const char* verb = plain ? "is" : "can be";
  const char* what = plain ? "ephemeral" : caps;
  bool by_object = (object != NULL) &&
    (pointer_disallowed_caps(ast_type(object), origin, ast, opt) != NULL) &&
    ((field_type == NULL) ||
      (pointer_disallowed_caps(field_type, origin, ast, opt) == NULL));

  if(by_object)
  {
    ast_error(opt->check.errors, ast,
      "can't take the address of field '%s' of an ephemeral object", name);
    ast_error_continue(opt->check.errors, object,
      "read through this object, the type of the field is %s, which %s %s",
      type_name, verb, what);
  } else {
    ast_error(opt->check.errors, ast,
      "can't take the address of '%s', because its type can be ephemeral",
      name);
    ast_error_continue(opt->check.errors, expr,
      "the type is %s, which %s %s", type_name, verb, what);
  }

  ast_error_continue(opt->check.errors, ast,
    "the constraint of Pointer's type parameter is #any, which doesn't allow "
    "an ephemeral type");

  if(by_object)
    ast_error_continue(opt->check.errors, object,
      "assign the object to a local first, and take the address of the local's "
      "field");

  return false;
}

bool expr_addressof(pass_opt_t* opt, ast_t* ast)
{
  // Check that this is the value of an FFI argument.
  ast_t* parent = ast_parent(ast);
  bool ok = false;

  if((ast_id(parent) == TK_SEQ) && (ast_sibling(ast) == NULL))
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
      "addressof can only be the last expression of an FFI argument, and can't "
      "be inside parentheses or another expression");
    return false;
  }

  ast_t* expr = ast_child(ast);

  switch(ast_id(expr))
  {
    case TK_FVARREF:
    case TK_FUNREF:
    case TK_BEREF:
      break;

    case TK_VARREF:
    {
      if(literal_field_for_decl(opt, (ast_t*)ast_data(expr)) != NULL)
      {
        ast_error(opt->check.errors, ast,
          "can't take the address of a field in an object literal initialiser"
          " or lambda capture");
        return false;
      }

      break;
    }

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
    {
      ast_t* field = literal_field_for_decl(opt, (ast_t*)ast_data(expr));

      if(field != NULL)
      {
        if(ast_id(field) == TK_EMBED)
          ast_error(opt->check.errors, ast,
            "can't take the address of an embed field");
        else
          ast_error(opt->check.errors, ast,
            "can't take the address of a let field");
      }
      else
      {
        ast_error(opt->check.errors, ast,
          "can't take the address of a let local");
      }

      return false;
    }

    case TK_PARAMREF:
      ast_error(opt->check.errors, ast,
        "can't take the address of a function parameter");
      return false;

    default:
      ast_error(opt->check.errors, ast,
        "can only take the address of a local, field or method");
      return false;
  }

  if(is_typecheck_error(ast_type(expr)))
    return false;

  ast_t* type = NULL;

  switch(ast_id(expr))
  {
    case TK_FUNREF:
    case TK_BEREF:
    {
      if(!check_members_decided(opt, ast, expr, NULL, false) ||
        !method_check_type_params(opt, &expr))
        return false;

      ast_t* typeargs = method_ref_typeargs(expr);

      if((typeargs != NULL) &&
        !check_members_decided(opt, ast, expr, typeargs, false))
        return false;

      settle_specialization(opt, NULL, expr);

      AST_GET_CHILDREN(expr, receiver, method);
      if(ast_id(receiver) == ast_id(expr))
        AST_GET_CHILDREN_NO_DECL(receiver, receiver, method);

      deferred_reification_t* def = lookup_call(opt, expr, ast_type(receiver),
        ast_name(method), method_ref_typeargs(expr), true, false);
      pony_assert((ast_id(def->ast) == TK_FUN) || (ast_id(def->ast) == TK_BE));

      if(!settle_address(opt, expr, ast_type(receiver), def))
      {
        deferred_reify_free(def);
        return false;
      }

      AST_GET_CHILDREN(def->ast, cap, id, typeparams, def_params, def_result);
      ast_t* can_error = deferred_reify_can_error(def);

      // The function pointer has the C calling convention, which can't carry
      // an error.
      if(ast_id(can_error) == TK_QUESTION)
      {
        ast_error(opt->check.errors, ast,
          "can't take the address of a partial method");
        ast_error_continue(opt->check.errors, can_error,
          "the method is partial here");
        deferred_reify_free(def);
        return false;
      }

      // Set the type to a bare lambda type equivalent to the function type.
      bool bare = ast_id(cap) == TK_AT;

      bool receiver_ok = bare ?
        ((ast_id(receiver) != TK_TYPEREF) ||
          check_bare_receiver(opt, ast, receiver, ast_type(receiver),
            "can't take the address of a bare method on an abstract type "
            "reference")) :
        check_addressof_method_receiver(opt, ast, expr, receiver, cap);

      if(!receiver_ok)
      {
        deferred_reify_free(def);
        return false;
      }

      addressof_check_t check = {opt, expr, ast_name(method),
        ast_childcount(ast_childidx(ast_type(expr), 2)), false};

      if(!check_addressof_members(&check, ast_type(receiver)))
      {
        deferred_reify_free(def);
        return false;
      }

      // The reference's type has the type arguments in place of the type
      // parameters of the receiver's type and of the method.
      ast_t* ref_type = ast_type(expr);
      pony_assert(ast_id(ref_type) == TK_FUNTYPE);
      ast_t* params = ast_childidx(ref_type, 2);
      ast_t* result = ast_childidx(ref_type, 3);

      ast_t* lambdatype_params = ast_from(params, TK_NONE);
      if(ast_id(params) != TK_NONE)
      {
        ast_setid(lambdatype_params, TK_PARAMS);
        ast_t* param = ast_child(params);
        while(param != NULL)
        {
          ast_t* param_type = ast_childidx(param, 1);
          ast_append(lambdatype_params, sanitise_type(param_type, opt));
          param = ast_sibling(param);
        }
      }

      if(!bare)
      {
        ast_setid(lambdatype_params, TK_PARAMS);
        ast_add(lambdatype_params,
          sanitise_type(ast_type(receiver), opt));
      }

      BUILD_NO_DECL(type, ast_type(expr),
        NODE(TK_BARELAMBDATYPE,
          NONE // receiver cap
          NONE // id
          NONE // type parameters
          TREE(lambdatype_params)
          TREE(sanitise_type(result, opt))
          NONE // partial
          NODE(TK_VAL) // object cap
          NONE)); // object cap mod

      deferred_reify_free(def);

      // The passes find the enclosing type parameters, their narrowings and
      // the enclosing `this->` from the type's place in the tree.
      ast_settype(ast, type);

      if(!ast_passes_subtree(&type, opt, PASS_EXPR))
      {
        ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
        return false;
      }

      drop_default_args(expr);
      return true;
    }

    default:
      if(!check_address_not_ephemeral(opt, ast, expr))
        return false;

      // Set the type to Pointer[ast_type(expr)].
      type = type_pointer_to(opt, ast_type(expr));
      break;
  }

  ast_settype(ast, type);
  return true;
}

bool expr_digestof(pass_opt_t* opt, ast_t* ast)
{
  ast_t* expr = ast_child(ast);

  if(jumps_away_no_value(opt, expr, "the operand of digestof"))
    return false;

  // digestof expects no type, so a literal can only get one from the other
  // values of a control expression around it.
  if(!coerce_literals_no_target(&expr, opt))
    return false;

  if(is_type_literal(ast_type(expr)))
  {
    literal_report_no_type(expr,
      "can't infer the type of a literal in the operand of digestof", opt);
    return false;
  }

  // Set the type to USize.
  ast_t* type = type_builtin(opt, expr, "USize");
  ast_settype(ast, type);
  return true;
}

// Give `ast`, a `this`, the type that it has if every field has a value, and
// return that type. NULL after an error.
static ast_t* complete_this_type(pass_opt_t* opt, ast_t* ast)
{
  token_id cap = cap_for_this(&opt->check);

  // In a class's or trait's `_final`, `this` is a tag except as the receiver
  // of a field read, which expr_fieldref checks.
  if(final_restricts_this(opt) &&
    !is_field_receiver(ast, opt->check.frame->type))
    cap = TK_TAG;

  if(!cap_sendable(cap) && (opt->check.frame->recover != NULL) &&
    !is_recover_receiver(ast))
    cap = TK_TAG;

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

  // Whether a type argument is valid can depend on where the `this` is.
  ast_settype(ast, type);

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
      ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
      return NULL;
    }

    typearg = ast_sibling(typearg);
  }

  // The class is the frame's type; looking its name up from here could find
  // a method type parameter with the same name.
  if((ast_data(nominal) == NULL) &&
    !names_nominal_def(opt, &nominal, opt->check.frame->type, true))
  {
    ast_error(opt->check.errors, ast, "couldn't create a type for 'this'");
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return NULL;
  }

  if(!expr_nominal(opt, &nominal))
  {
    ast_error(opt->check.errors, ast, "couldn't create a type for 'this'");
    ast_settype(ast, ast_from(ast, TK_ERRORTYPE));
    return NULL;
  }

  return arrow ? ast_parent(nominal) : nominal;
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

  ast_t* type = complete_this_type(opt, ast);

  if(type == NULL)
    return false;

  // In a constructor, `this` is a `tag` until every field has a value. On the
  // left side of a field access it keeps its capability, so that the
  // constructor can assign the field, and read it once it has a value.
  if(!is_field_receiver(ast, NULL) && flow_this_incomplete(opt, ast))
  {
    // `this` has an arrow type only in a box method.
    pony_assert(ast_id(type) == TK_NOMINAL);
    ast_t* tag_type = set_start_cap_and_ephemeral(type, TK_TAG, TK_NONE);
    ast_setflag(tag_type, AST_FLAG_INCOMPLETE);

    ast_settype(ast, tag_type);
  }

  return true;
}

typedef ast_t* (*in_place_expr_fn)(pass_opt_t* opt, ast_t* ast, void* data);

static ast_t* walk_in_place_expr(pass_opt_t* opt, ast_t* ast,
  bool unvisited_only, in_place_expr_fn fn, void* data)
{
  if((ast == NULL) || (unvisited_only && expr_visit_done(ast)))
    return NULL;

  ast_t* found = fn(opt, ast, data);

  if(found != NULL)
    return found;

  switch(ast_id(ast))
  {
    // Of a lambda, only the captures run where it is written.
    case TK_LAMBDA:
    case TK_BARELAMBDA:
      return walk_in_place_expr(opt, ast_childidx(ast, 4), unvisited_only, fn,
        data);

    // Of an object literal, only the values of its fields run where it is
    // written; an actor literal's field initialisers run in its constructor.
    case TK_OBJECT:
    {
      if(object_literal_is_actor(ast))
        return NULL;

      for(ast_t* m = ast_child(ast_childidx(ast, 2)); m != NULL;
        m = ast_sibling(m))
      {
        if((ast_id(m) == TK_FVAR) || (ast_id(m) == TK_FLET) ||
          (ast_id(m) == TK_EMBED))
        {
          found = walk_in_place_expr(opt, ast_childidx(m, 2), unvisited_only,
            fn, data);

          if(found != NULL)
            return found;
        }
      }

      return NULL;
    }

    // The methods of an object literal.
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      return NULL;

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    found = walk_in_place_expr(opt, child, unvisited_only, fn, data);

    if(found != NULL)
      return found;
  }

  return NULL;
}

static ast_t* match_this_may_become_complete(pass_opt_t* opt, ast_t* ast,
  void* data)
{
  ast_t* scope = (ast_t*)data;

  if((ast_id(ast) == TK_THIS) && !is_field_receiver(ast, NULL))
  {
    bool may_change = (scope != NULL) ?
      flow_this_completeness_may_change(opt, ast, scope) :
      (flow_this_incomplete(opt, ast) && flow_this_may_be_complete(opt, ast));

    if(may_change)
      return ast;
  }

  return NULL;
}

bool has_this_that_may_become_complete(pass_opt_t* opt, ast_t* ast)
{
  ast_t* method = opt->check.frame->method;

  if((method == NULL) || (ast_id(method) != TK_NEW))
    return false;

  return walk_in_place_expr(opt, ast, true,
    match_this_may_become_complete, NULL) != NULL;
}

bool has_this_completeness_may_change(pass_opt_t* opt, ast_t* ast)
{
  ast_t* method = opt->check.frame->method;

  if((method == NULL) || (ast_id(method) != TK_NEW))
    return false;

  return walk_in_place_expr(opt, ast, true,
    match_this_may_become_complete, ast) != NULL;
}

static ast_t* find_this_field_target(ast_t* target)
{
  target = unwrap_single_seq_expr(target);

  if(target == NULL)
    return NULL;

  switch(ast_id(target))
  {
    case TK_DOT:
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      ast_t* recv = unwrap_single_seq_expr(ast_child(target));

      if((recv != NULL) && (ast_id(recv) == TK_THIS))
        return target;

      return NULL;
    }

    case TK_TUPLE:
    {
      for(ast_t* child = ast_child(target); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* found = find_this_field_target(child);

        if(found != NULL)
          return found;
      }

      return NULL;
    }

    default:
      return NULL;
  }
}

static ast_t* match_this_field_assignment(pass_opt_t* opt, ast_t* ast,
  void* data)
{
  (void)opt;
  (void)data;

  if(ast_id(ast) == TK_ASSIGN)
    return find_this_field_target(ast_child(ast));

  return NULL;
}

static ast_t* match_assign_previous_value_may_change(pass_opt_t* opt,
  ast_t* ast, void* data)
{
  ast_t* scope = (ast_t*)data;

  if((ast_id(ast) == TK_ASSIGN) && !is_result_needed(ast, opt) &&
    flow_previous_value_may_change(opt, ast, scope))
    return ast;

  return NULL;
}

static ast_t* match_untyped_skippable(pass_opt_t* opt, ast_t* ast, void* data)
{
  (void)data;

  if(flow_is_untyped_skippable(opt, ast))
    return ast;

  return NULL;
}

ast_t* find_this_field_assignment(ast_t* ast)
{
  return walk_in_place_expr(NULL, ast, false, match_this_field_assignment,
    NULL);
}

bool has_assign_previous_value_may_change(pass_opt_t* opt, ast_t* ast)
{
  return walk_in_place_expr(opt, ast, true,
    match_assign_previous_value_may_change, ast) != NULL;
}

bool has_untyped_skippable(pass_opt_t* opt, ast_t* ast)
{
  return walk_in_place_expr(opt, ast, true, match_untyped_skippable,
    NULL) != NULL;
}

static ast_t* match_blocked_by_earlier(pass_opt_t* opt, ast_t* ast, void* data)
{
  ast_t* earlier = (ast_t*)data;

  if((ast_id(ast) == TK_THIS) && !is_field_receiver(ast, NULL) &&
    flow_untyped_skippable_affects_this(opt, earlier, ast))
    return ast;

  if((ast_id(ast) == TK_ASSIGN) && !is_result_needed(ast, opt) &&
    flow_untyped_skippable_affects_assign(opt, earlier, ast))
    return ast;

  return NULL;
}

bool untyped_skippable_blocks_expr(pass_opt_t* opt, ast_t* earlier,
  ast_t* target)
{
  if((earlier == NULL) || (target == NULL) || (ast_id(target) == TK_NONE))
    return false;

  return walk_in_place_expr(opt, target, true, match_blocked_by_earlier,
    earlier) != NULL;
}

bool this_may_become_complete(pass_opt_t* opt, ast_t* ast, ast_t* earlier)
{
  // Only a direct assignment to a field of `this` gives a field its value.
  // This check comes first because checking `this` takes longer.
  ast_t* method = opt->check.frame->method;
  return (method != NULL) && (ast_id(method) == TK_NEW) &&
    (find_this_field_assignment(earlier) != NULL) &&
    has_this_that_may_become_complete(opt, ast);
}

// The `this` in `value` that assume_complete_this can give another type, or
// NULL.
static ast_t* find_assumable_this(pass_opt_t* opt, ast_t* value)
{
  ast_t* this_node = value;

  while(ast_id(this_node) == TK_SEQ)
    this_node = ast_childlast(this_node);

  if((ast_id(this_node) != TK_THIS) || (ast_type(this_node) == NULL) ||
    !ast_checkflag(ast_type(this_node), AST_FLAG_INCOMPLETE) ||
    !flow_this_may_be_complete(opt, this_node))
    return NULL;

  return this_node;
}

bool can_assume_complete_this(pass_opt_t* opt, ast_t* value)
{
  return find_assumable_this(opt, value) != NULL;
}

bool assume_complete_this(pass_opt_t* opt, ast_t* value)
{
  ast_t* this_node = find_assumable_this(opt, value);

  if(this_node == NULL)
    return false;

  // expr_this gave this node a type, so the same checks can't fail here.
  ast_t* type = complete_this_type(opt, this_node);
  pony_assert(type != NULL);

  for(ast_t* v = value; v != this_node; v = ast_childlast(v))
    ast_settype(v, ast_dup(type));

  ast_setflag(this_node, AST_FLAG_ASSUMED_COMPLETE);
  return true;
}

// Assignment targets, match patterns, and synthetic `as`-cast result tuples
// do not evaluate user expressions left to right into a new tuple value.
static bool tuple_is_value_expr(pass_opt_t* opt, ast_t* ast)
{
  ast_t* child = ast;
  ast_t* p = ast_parent(child);

  while((p != NULL) && ((ast_id(p) == TK_TUPLE) ||
    ((ast_id(p) == TK_SEQ) && (ast_childcount(p) == 1))))
  {
    child = p;
    p = ast_parent(child);
  }

  if(p == NULL)
    return true;

  if((ast_id(p) == TK_ASSIGN) && (ast_child(p) == child))
    return false;

  if(ast_id(p) == TK_CASE)
  {
    if(ast_child(p) == child)
      return false;

    if(ast_childidx(p, 2) == child)
    {
      ast_t* cases = ast_parent(p);
      ast_t* match = (cases != NULL) ? ast_parent(cases) : NULL;

      if((match != NULL) && (ast_id(match) == TK_MATCH) &&
        ast_has_annotation(match, SYNTHETIC_AS_MATCH_ANNOTATION, opt->strtab))
        return false;
    }
  }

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
    // A tuple can't contain an expression that jumps away with no value. Check
    // every child up front: the literal short-circuit below returns before the
    // type-building loop visits later children, so an earlier literal element
    // would otherwise hide a later jumps-away element, or one with an error.
    for(ast_t* c = child; c != NULL; c = ast_sibling(c))
    {
      if(ast_checkflag(c, AST_FLAG_JUMPS_AWAY))
      {
        ast_error(opt->check.errors, c,
          "a tuple can't contain an expression that jumps away with no value");
        return false;
      }
    }

    for(ast_t* c = child; c != NULL; c = ast_sibling(c))
    {
      // Not is_typecheck_error, because that includes TK_INFERTYPE, the type of
      // a local that gets its type from the assignment: `(let a, let b) = ...`.
      ast_t* c_type = ast_type(c);

      if((c_type == NULL) || (ast_id(c_type) == TK_ERRORTYPE))
        return false;
    }

    bool alias_elems = tuple_is_value_expr(opt, ast);
    type = ast_from(ast, TK_TUPLETYPE);

    while(child != NULL)
    {
      ast_t* c_type = ast_type(child);

      if(is_type_literal(c_type))
      {
        // At least one tuple member is literal, so whole tuple is
        ast_free(type);
        make_literal_type(ast);
        return true;
      }

      ast_t* elem_type = (alias_elems && (ast_sibling(child) != NULL)) ?
        alias_keep_ephemeral(c_type, opt) : c_type;

      if(elem_type == NULL)
      {
        ast_free(type);
        return false;
      }

      ast_append(type, elem_type);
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
      // for nodes created during the names pass. Keep the alias in place. The
      // flatten and traits passes ran before this reference existed, so check
      // here what it stands for.
      return flatten_check_alias_use(opt, ast) && check_isect_types(opt, ast);

    case TK_NOMINAL:
      break;

    default:
      return true;
  }

  return check_nominal_constraints(opt, ast);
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

  errorframe_t info = NULL;
  control_value_fit_t fit_res = control_or_newref_fits(opt, body, &body_type,
    type, NULL, false, &info);

  if(fit_res == CONTROL_VALUE_FIT_OK)
    return true;

  if(fit_res == CONTROL_VALUE_FIT_ERROR)
    return false;

  ast_t* last = ast_childlast(body);
  errorframe_t frame = NULL;
  ast_error_frame(&frame, last, "function body isn't the result type");
  ast_error_frame(&frame, type, "function return type: %s",
    ast_print_type(type, opt->strtab));
  ast_error_frame(&frame, body_type, "function body type: %s",
    ast_print_type(body_type, opt->strtab));
  suggest_consume(opt, body, type, &info);
  errorframe_append(&frame, &info);
  value_ref_change_note(opt, &frame, last, body_type, type);
  errorframe_report(&frame, opt->check.errors);
  return false;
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
