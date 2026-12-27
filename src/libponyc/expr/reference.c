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
#include "../type/typeparam.h"
#include "../type/typealias.h"
#include "../type/guard.h"
#include "../type/type_assume.h"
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
    else if(!is_subtype(init_type, type, &err, opt) &&
      !control_or_newref_fits(opt, init, type, &err))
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

ast_t* final_field_read_type(pass_opt_t* opt, ast_t* pos, const char* name,
  ast_t* f_type, ast_t* adapted)
{
  ast_t* underlying = final_underlying_type(f_type);
  bool primitive = false;
  bool pointer = false;

  if((underlying != NULL) && (ast_id(underlying) == TK_NOMINAL))
  {
    ast_t* def = (ast_t*)ast_data(underlying);
    primitive = (def != NULL) && (ast_id(def) == TK_PRIMITIVE) &&
      !is_bare(underlying, opt);
    pointer = is_pointer(underlying);
  }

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
            "a union, intersection, tuple or type parameter is never allowed "
            "here, even when it is made of or constrained to primitive "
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

  f_type = typeparam_current(opt, f_type, ast);
  ast_t* folded = fold_as_value(f_type, opt);

  if(folded != f_type)
  {
    ast_free_unattached(f_type);
    f_type = folded;
  }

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

void set_local_type(pass_opt_t* opt, ast_t* local, ast_t* type)
{
  ast_t* folded = fold_as_value(type, opt);
  ast_settype(ast_child(local), folded);
  ast_settype(local, folded);

  if(folded != type)
    ast_free_unattached(folded);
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
    set_local_type(opt, ast, type);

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
  ast_free_unattached(type);

  if(type_report_deferred_bare_leaves(opt, pos, tag_type))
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

// The capabilities that `this` can have in a this-> viewpoint. A this-> binds
// to the receiver of a box method, which ranges over ref, val and box; a call
// on an iso or trn receiver dispatches it as one of those. A primitive's this
// is val or box, and val stands for both here because both adapt every
// capability to one that keeps its capability when aliased.
static token_id this_caps(pass_opt_t* opt)
{
  if(!viewpoint_this_can_be_ref(opt))
    return TK_VAL;

  return TK_CAP_READ;
}

// Whether `type` loses capability when aliased: one of its possible
// capabilities, after resolving any `!`, is iso or trn, or, for a type whose
// capabilities can't be listed, its alias differs from it. A tuple, union or
// intersection loses capability when one of its members does. `this_cap` is
// the capability or capability set of `this` in a this-> viewpoint. `keeps` has
// the aliases found so far for which the answer is false.
static bool loses_cap_with_this(pass_opt_t* opt, ast_t* type,
  token_id this_cap, alias_memo_t** keeps)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      const void* found;

      if(alias_memo_get(*keeps, type, &found))
        return false;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        break;

      bool loses = loses_cap_with_this(opt, unfolded, this_cap, keeps);
      ast_free_unattached(unfolded);

      if(!loses)
        alias_memo_add(keeps, type, NULL);

      return loses;
    }

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(loses_cap_with_this(opt, child, this_cap, keeps))
          return true;
      }

      return false;

    default: {}
  }

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(viewpoint_possible_caps_this(type, this_cap, caps, ephs, &count, opt) &&
    (count > 0))
  {
    for(int i = 0; i < count; i++)
    {
      token_id cap = caps[i];
      token_id eph = ephs[i];
      cap_aliasing(&cap, &eph);

      if((cap == TK_ISO) || (cap == TK_TRN))
        return true;
    }

    return false;
  }

  ast_t* aliased = alias(type, opt);
  bool loses = (aliased == NULL) || !is_eqtype(aliased, type, NULL, opt);

  if(aliased != type)
    ast_free_unattached(aliased);

  return loses;
}

bool loses_cap_when_aliased(pass_opt_t* opt, ast_t* type)
{
  alias_memo_t* keeps = NULL;
  bool loses = loses_cap_with_this(opt, type, this_caps(opt), &keeps);
  alias_memo_free(keeps);
  return loses;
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
  ast_t* method = opt->check.frame->method;
  return (method != NULL) &&
    guard_unsatisfiable_at(opt, ast, ast_childidx(method, 5));
}

// Sets the type of a reference to a local or parameter. When the reference is
// a result of the method, it gets its consumed type. In a function, it also
// gets AST_FLAG_AUTO_CONSUMED when its type loses capability when aliased,
// unless no types can satisfy the method's specialization guard and the
// enclosing iftypes. `declared` is the type of the local or parameter as
// written, and `type` is the type at this reference, after any iftype
// narrowing or recover adjustment. Takes `type` when nothing owns it.
static bool set_reference_type(pass_opt_t* opt, ast_t* ast, ast_t* declared,
  ast_t* type)
{
  bool result = is_method_result(&opt->check, ast);
  bool auto_consume = false;

  if(result && (ast_id(opt->check.frame->method) == TK_FUN))
  {
    if(loses_cap_when_aliased(opt, type))
      auto_consume = !in_unsatisfiable_specialization(opt, ast);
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

  type = typeparam_current(opt, type, ast);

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

  type = typeparam_current(opt, type, ast);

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

// `typeargs` is NULL when the method reference has none.
typedef struct addressof_check_t
{
  pass_opt_t* opt;
  ast_t* ast;
  ast_t* expr;
  const char* name;
  ast_t* typeargs;
} addressof_check_t;

// A copy of `method`, which is the method that `def` found or another one in
// its group, with the type arguments of `def` and of the `addressof` filled in.
// NULL if `method` doesn't take that many type arguments.
static ast_t* addressof_method(addressof_check_t* c,
  deferred_reification_t* def, ast_t* method)
{
  ast_t* typeparams = ast_childidx(method, 2);
  size_t count = (c->typeargs == NULL) ? 0 : ast_childcount(c->typeargs);

  if(ast_childcount(typeparams) != count)
    return NULL;

  deferred_reification_t* m = deferred_reify_dup_for(def, typeparams,
    c->typeargs, c->opt);
  ast_t* r_method = deferred_reify_method_def(m, method, c->opt);
  deferred_reify_free(m);
  return r_method;
}

// Whether the result of `r_spec` is the same type as `result` wherever its
// guard holds. `r_spec` is the specialization `spec` with the type arguments
// filled in, and its result and `result` name the same type parameters.
static bool same_result_under_guard(addressof_check_t* c, ast_t* r_spec,
  ast_t* spec, ast_t* result)
{
  pass_opt_t* opt = c->opt;
  ast_t* spec_result = ast_childidx(r_spec, 4);

  if(is_eqtype(spec_result, result, NULL, opt))
    return true;

  iftype_eval_t eval;
  ast_t* guard = guard_simplify_copy(ast_childidx(r_spec, 5), spec, NULL, NULL,
    &eval, opt);

  if(eval != IFTYPE_UNDECIDED)
  {
    ast_free_unattached(guard);
    return eval == IFTYPE_FALSE;
  }

  bool ok = true;

  for(size_t i = 0; ok && (i < guard_alt_count(guard)); i++)
  {
    ast_t* alt = guard_alt(guard, i);
    guard_conj_t* conj = guard_conj_make(alt, NULL, NULL, NULL, NULL, opt);

    if((guard_conj_unsatisfiable(conj, opt) != GUARD_REL_YES) &&
      !guard_unsatisfiable_at(opt, c->ast, alt))
    {
      guard_bounds_t* bounds = guard_conj_bounds(conj, opt);
      ast_t* a = ast_dup(spec_result);
      ast_t* b = ast_dup(result);
      guard_bounds_apply(bounds, a);
      guard_bounds_apply(bounds, b);
      subtype_temp_typeparam_enter();
      ok = is_eqtype(a, b, NULL, opt);
      subtype_temp_typeparam_leave();
      ast_free_unattached(a);
      ast_free_unattached(b);
      guard_bounds_free(bounds);
    }

    guard_conj_free(conj);
  }

  ast_free_unattached(guard);
  return ok;
}

// Report an error if a specialization that can run in place of `def`'s method
// has another result. Its parameters need no check: where its guard holds, they
// have the types of the default method's parameters.
static bool check_addressof_specializations(addressof_check_t* c,
  deferred_reification_t* def)
{
  pass_opt_t* opt = c->opt;
  astlist_t* methods = lookup_reachable_methods(opt, def, c->typeargs);
  ast_t* r_def = addressof_method(c, def, def->ast);
  bool ok = true;

  for(astlist_t* p = methods; ok && (p != NULL) && (r_def != NULL);
    p = astlist_next(p))
  {
    ast_t* method = astlist_data(p);

    if(method == def->ast)
      continue;

    ast_t* r_method = addressof_method(c, def, method);
    pony_assert(r_method != NULL);
    ast_t* result = ast_childidx(r_def, 4);

    if(!same_result_under_guard(c, r_method, method, result))
    {
      ast_error(opt->check.errors, c->ast,
        "can't take the address of '%s': the type arguments can select a "
        "specialization that returns a different type", c->name);
      ast_error_continue(opt->check.errors, ast_childidx(method, 4),
        "this specialization returns %s",
        ast_print_type(ast_childidx(r_method, 4), opt->strtab));
      ast_error_continue(opt->check.errors, ast_childidx(def->ast, 4),
        "the function pointer returns %s",
        ast_print_type(result, opt->strtab));
      ast_error_continue(opt->check.errors, c->ast,
        "give each specialization the same result type, or take the address of "
        "a function that calls '%s'", c->name);
      ok = false;
    }

    ast_free_unattached(r_method);
  }

  ast_free_unattached(r_def);
  astlist_free(methods);
  return ok;
}

// A type parameter whose constraint declared_types is in, and the one before
// it.
typedef struct through_typeparam_t
{
  ast_t* root;
  struct through_typeparam_t* outer;
} through_typeparam_t;

static void free_types(astlist_t** list, astlist_t* until)
{
  while(*list != until)
  {
    ast_t* type;
    *list = astlist_pop(*list, &type);
    ast_free_unattached(type);
  }
}

// Free the types in `list`, up to `until`, whose definition isn't the
// definition of any type in `other`.
static void keep_types_in(astlist_t** list, astlist_t* until, astlist_t* other)
{
  astlist_t* kept = until;

  while(*list != until)
  {
    ast_t* type;
    *list = astlist_pop(*list, &type);
    bool found = false;

    for(astlist_t* p = other; !found && (p != NULL); p = astlist_next(p))
      found = ast_data(astlist_data(p)) == ast_data(type);

    if(found)
      kept = astlist_push(kept, type);
    else
      ast_free_unattached(type);
  }

  *list = kept;
}

// Add to `list` copies of the types that a type argument for the constraint
// `type` consists of. False, with nothing added, if another type can satisfy
// the constraint: one that isn't concrete, or one that the constraint doesn't
// name. The list can have types that the whole constraint excludes.
static bool declared_types(ast_t* type, through_typeparam_t* through,
  astlist_t** list, pass_opt_t* opt)
{
  astlist_t* before = *list;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(!is_concrete(type))
        return false;

      // A type argument has one of the capabilities in a set. Only #send* and
      // #any* have ephemeral ones.
      token_id cap = cap_single(type);
      cap_member_t members[CAP_MEMBERS_MAX];
      int count = cap_members(TK_CAP_ANY_STAR, TK_NONE, members);

      for(int i = 0; i < count; i++)
      {
        if(is_cap_sub_cap_constraint(members[i].cap, members[i].eph, cap,
          TK_NONE))
        {
          ast_t* one = ast_dup(type);
          ast_setid(ast_childidx(one, 3), members[i].cap);

          if(members[i].eph != TK_NONE)
            type_set_eph(one, members[i].eph);

          *list = astlist_push(*list, one);
        }
      }

      return true;
    }

    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!declared_types(m, through, list, opt))
        {
          free_types(list, before);
          return false;
        }
      }
      return true;

    case TK_ISECTTYPE:
    {
      // A type argument satisfies every member. So one member that names all
      // the types is enough, and each other member that does leaves only the
      // types that are in both.
      bool named = false;

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!named)
        {
          named = declared_types(m, through, list, opt);
          continue;
        }

        astlist_t* other = NULL;

        if(declared_types(m, through, &other, opt))
          keep_types_in(list, before, other);

        free_types(&other, NULL);
      }

      return named;
    }

    case TK_ARROW:
      return declared_types(ast_childidx(type, 1), through, list, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = declared_types(unfolded, through, list, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TYPEPARAMREF:
    {
      // The reference's definition has the constraint as an enclosing iftype
      // narrows it.
      ast_t* def = (ast_t*)ast_data(type);
      through_typeparam_t here = {typeparam_root(def), through};

      for(through_typeparam_t* t = through; t != NULL; t = t->outer)
      {
        if(t->root == here.root)
          return false;
      }

      return declared_types(ast_childidx(def, 1), &here, list, opt);
    }

    default:
      return false;
  }
}

static void addressof_mismatch(addressof_check_t* c, ast_t* param,
  ast_t* typearg)
{
  strtable_t* strtab = c->opt->strtab;
  ast_error(c->opt->check.errors, c->ast,
    "can't take the address of '%s' on %s: the method of %s has a "
    "different signature from the function pointer", c->name,
    ast_print_type(param, strtab), ast_print_type(typearg, strtab));
}

// `type` with `typearg` in place of the type parameter that `param` refers to.
static ast_t* with_typearg(ast_t* type, ast_t* param, ast_t* typearg,
  pass_opt_t* opt)
{
  ast_t* root = typeparam_root((ast_t*)ast_data(param));
  ast_t* typeparam = ast_dup(root);
  ast_setdata(typeparam, root);
  ast_t* typeparams = ast_from(root, TK_TYPEPARAMS);
  ast_add(typeparams, typeparam);
  ast_t* typeargs = ast_from(typearg, TK_TYPEARGS);
  ast_add(typeargs, ast_dup(typearg));
  ast_t* result = reify(type, typeparams, typeargs, opt, true);
  ast_free_unattached(typeparams);
  ast_free_unattached(typeargs);
  return result;
}

// False if `whole`, a type argument for `param`, can't have `member` in it
// where the constraint and each enclosing iftype hold. This ignores
// capabilities, so the result is true for a type that only its capability
// excludes.
static bool can_be_in_typearg(ast_t* member, ast_t* whole, ast_t* param,
  pass_opt_t* opt)
{
  ast_t* constraint = with_typearg(ast_childidx((ast_t*)ast_data(param), 1),
    param, whole, opt);

  // With another type parameter in one of them, a check that fails here can
  // still pass for some type argument.
  bool can_be = true;

  if(!type_mentions_typeparam(member) && !type_mentions_typeparam(constraint))
  {
    bool stopped = false;
    can_be = !subtype_never_related(member, constraint,
      is_subtype_ignore_cap_noting_guard, &stopped, opt);
  }

  ast_free_unattached(constraint);
  return can_be;
}

// The type of the parameter `index` in `params`, or `result` if `index` is the
// number of parameters.
static ast_t* signature_part(ast_t* params, ast_t* result, size_t index)
{
  ast_t* p = ast_childidx(params, index);
  return (p == NULL) ? result : ast_childidx(p, 1);
}

// Check that a method of `typearg` has the parameter types and the result of
// the function pointer, with `typearg` in place of `param` in both. `method` is
// the definition, and `r_method` is a copy with the type arguments filled in.
static bool check_same_signature(addressof_check_t* c, ast_t* method,
  ast_t* r_method, ast_t* param, ast_t* typearg)
{
  pass_opt_t* opt = c->opt;
  AST_GET_CHILDREN(ast_type(c->expr), cap, typeparams, fun_params, fun_result);
  ast_t* params = ast_childidx(r_method, 3);
  size_t count = ast_childcount(params);

  // The constraint has a method with the parameters of the function pointer. A
  // type with another number of them can satisfy the constraint only if
  // method_arity_compatible accepts its method.
  size_t fun_count = ast_childcount(fun_params);

  if(count != fun_count)
  {
    if((count < fun_count) || (ast_id(ast_child(method)) == TK_AT))
      return true;

    ast_t* extra = ast_childidx(ast_childidx(method, 3), fun_count);

    for(ast_t* p = extra; p != NULL; p = ast_sibling(p))
    {
      if(param_default_kind(p) != DEFAULT_CALLEE)
        return true;
    }

    addressof_mismatch(c, param, typearg);
    ast_error_continue(opt->check.errors, extra,
      "the function pointer has no parameter for this one");
    return false;
  }

  // Index `count` is the result.
  for(size_t i = 0; i <= count; i++)
  {
    bool is_result = i == count;
    ast_t* type = signature_part(params, ast_childidx(r_method, 4), i);
    ast_t* fun_part = signature_part(fun_params, fun_result, i);

    ast_t* a = with_typearg(type, param, typearg, opt);
    ast_t* b = with_typearg(fun_part, param, typearg, opt);
    bool same = is_eqtype(a, b, NULL, opt);

    if(!same)
    {
      const char* what = is_result ? "result" : "parameter";
      ast_t* at = is_result ? ast_childidx(method, 4) :
        ast_childidx(ast_childidx(method, 3), i);

      addressof_mismatch(c, param, typearg);
      ast_error_continue(opt->check.errors, at, "this %s has the type %s",
        what, ast_print_type(a, opt->strtab));
      ast_error_continue(opt->check.errors, c->expr,
        "in the function pointer, the %s has the type %s", what,
        ast_print_type(b, opt->strtab));
    }

    ast_free_unattached(a);
    ast_free_unattached(b);

    if(!same)
      return false;
  }

  return true;
}

// Say how to take the address when the receiver's type is a type parameter.
static void suggest_addressof_receiver(addressof_check_t* c, ast_t* param)
{
  if(ast_id(ast_child(method_ref_unqualified(c->expr))) == TK_TYPEREF)
    ast_error_continue(c->opt->check.errors, c->expr,
      "use a partial application of '%s~%s' instead of the 'addressof'",
      ast_name(ast_child((ast_t*)ast_data(param))), c->name);
  else
    ast_error_continue(c->opt->check.errors, c->expr,
      "assign the receiver to a variable first, with a type that has the "
      "method and isn't a type parameter, such as a trait");
}

static bool check_addressof_signature(addressof_check_t* c, ast_t* type);

// Check the method that C gets when `typearg` is the type argument for `param`.
// `type` is `param` or a viewpoint with it on the right.
static bool check_typearg_method(addressof_check_t* c, ast_t* type,
  ast_t* param, ast_t* typearg)
{
  pass_opt_t* opt = c->opt;
  ast_t* receiver = with_typearg(type, param, typearg, opt);
  deferred_reification_t* def = lookup_try(opt, c->expr, receiver, c->name,
    true);
  bool ok = true;

  if(def != NULL)
  {
    ast_t* r_method = addressof_method(c, def, def->ast);

    // With another number of type parameters, a type can't satisfy the
    // constraint either.
    if(r_method != NULL)
      ok = check_same_signature(c, def->ast, r_method, param, typearg);

    ast_free_unattached(r_method);
    deferred_reify_free(def);
  } else if(lookup_has_method(typearg, c->name)) {
    // No method in the union has a signature that covers the others.
    addressof_mismatch(c, param, typearg);
    ok = false;
  }

  // If `typearg` or a member of it has no such method, only another member of
  // the constraint has it. Then no value of the type parameter's type is a
  // `typearg`.
  if(!ok)
    suggest_addressof_receiver(c, param);
  else
    ok = check_addressof_signature(c, receiver);

  ast_free_unattached(receiver);
  return ok;
}

// Whether `type` refers to `typeparam` only outside of the type arguments of
// other types.
static bool names_only_outside_typeargs(ast_t* type, ast_t* typeparam)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!names_only_outside_typeargs(c, typeparam))
          return false;
      }
      return true;

    default:
      return !type_mentions_one_typeparam(type, typeparam);
  }
}

// Whether the methods in `members`, and their specializations, refer to
// `typeparam` only as a parameter or the result, or in a part of one that isn't
// a type argument.
static bool methods_name_only_outside_typeargs(ast_t* members, ast_t* typeparam)
{
  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == TK_METHODGROUP)
    {
      if(!methods_name_only_outside_typeargs(m, typeparam))
        return false;

      continue;
    }

    if((ast_id(m) != TK_FUN) && (ast_id(m) != TK_BE) && (ast_id(m) != TK_NEW))
      continue;

    AST_GET_CHILDREN(m, cap, id, typeparams, params, result, guard);

    if(type_mentions_one_typeparam(typeparams, typeparam) ||
      type_mentions_one_typeparam(guard, typeparam) ||
      !names_only_outside_typeargs(result, typeparam))
      return false;

    for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
    {
      if(!names_only_outside_typeargs(ast_childidx(p, 1), typeparam))
        return false;
    }
  }

  return true;
}

// Whether `type` shows which type argument `typeparam` has, except that a union
// can absorb some of the types in it. `(Box[A] | K)` doesn't: each type whose
// `Box` is in `K` gives the same type, and a union of those types can give
// another one. `((A, U8) | K)` doesn't either. `(A | K)` does, because it has
// each type in `A` that isn't in `K`.
static bool fixes_typeparam(ast_t* type, ast_t* typeparam)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      // Two instances of an interface can be the same type.
      if((ast_id((ast_t*)ast_data(type)) == TK_INTERFACE) &&
        type_mentions_one_typeparam(type, typeparam))
        return false;

      type = ast_childidx(type, 2);
      break;

    case TK_TUPLETYPE:
      break;

    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if((ast_id(c) != TK_TYPEPARAMREF) &&
          type_mentions_one_typeparam(c, typeparam))
          return false;
      }
      return true;

    default:
      return (ast_id(type) == TK_TYPEPARAMREF) ||
        !type_mentions_one_typeparam(type, typeparam);
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(!fixes_typeparam(c, typeparam))
      return false;
  }

  return true;
}

// Whether `def` provides the trait `trait` more than once.
static bool provides_twice(ast_t* def, ast_t* trait, bool* once)
{
  ast_t* provides = ast_childidx(def, 3);

  for(ast_t* p = ast_child(provides); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) != TK_NOMINAL)
      return true;

    ast_t* p_def = (ast_t*)ast_data(p);

    if(p_def != trait)
    {
      if(provides_twice(p_def, trait, once))
        return true;
    } else {
      if(*once)
        return true;

      *once = true;
    }
  }

  return false;
}

// Whether `constraint` excludes each union with two types in it that it allows
// alone but not as a pair. `types` are the types that can be in the union.
static bool pairs_decide_unions(ast_t* constraint, ast_t* typeparam,
  astlist_t* types)
{
  if(!type_mentions_one_typeparam(constraint, typeparam))
    return true;

  if(ast_id(constraint) == TK_ISECTTYPE)
  {
    for(ast_t* c = ast_child(constraint); c != NULL; c = ast_sibling(c))
    {
      if(!pairs_decide_unions(c, typeparam, types))
        return false;
    }

    return true;
  }

  if(ast_id(constraint) != TK_NOMINAL)
    return false;

  ast_t* def = (ast_t*)ast_data(constraint);

  // A type that provides a trait once satisfies the constraint for only one
  // type argument of the trait.
  if(ast_id(def) == TK_TRAIT)
  {
    if(!fixes_typeparam(constraint, typeparam))
      return false;

    for(astlist_t* p = types; p != NULL; p = astlist_next(p))
    {
      bool once = false;

      if(provides_twice((ast_t*)ast_data(astlist_data(p)), def, &once))
        return false;
    }

    return true;
  }

  if(ast_id(def) != TK_INTERFACE)
    return false;

  // If a method returns `A`, a type that satisfies the interface alone does so
  // in each union too. If a method takes an `A`, it has to accept each type in
  // the union. With `Box[A]`, a larger union can be allowed again.
  ast_t* def_typeparam = ast_child(ast_childidx(def, 1));

  for(ast_t* arg = ast_child(ast_childidx(constraint, 2)); arg != NULL;
    arg = ast_sibling(arg), def_typeparam = ast_sibling(def_typeparam))
  {
    if(type_mentions_one_typeparam(arg, typeparam) &&
      ((ast_id(arg) != TK_TYPEPARAMREF) ||
      !methods_name_only_outside_typeargs(ast_childidx(def, 4),
        def_typeparam)))
      return false;
  }

  return true;
}

// Whether `members` has `type`. With `any_cap`, it can have another capability
// there.
static bool has_type(astlist_t* members, ast_t* type, bool any_cap)
{
  for(; members != NULL; members = astlist_next(members))
  {
    ast_t* member = astlist_data(members);

    if((ast_data(member) == ast_data(type)) &&
      (any_cap || (cap_single(member) == cap_single(type))) &&
      type_assume_same(ast_childidx(member, 2), ast_childidx(type, 2), true))
      return true;
  }

  return false;
}

// The types in `types` without duplicates. With `any_cap`, a type with another
// capability is a duplicate. The list shares the types.
static astlist_t* distinct_types(astlist_t* types, bool any_cap)
{
  astlist_t* distinct = NULL;

  for(astlist_t* p = types; p != NULL; p = astlist_next(p))
  {
    if(!has_type(distinct, astlist_data(p), any_cap))
      distinct = astlist_append(distinct, astlist_data(p));
  }

  return distinct;
}

// Check the union of the types in `members` as the type argument for `param`.
// If the constraint excludes the union, it needs no check. `assume_allowed`
// checks it without looking at the constraint.
static bool check_addressof_union(addressof_check_t* c, ast_t* type,
  ast_t* param, astlist_t* members, bool assume_allowed)
{
  ast_t* whole = ast_from(astlist_data(members), TK_UNIONTYPE);
  bool allowed = true;

  for(astlist_t* p = members; p != NULL; p = astlist_next(p))
    ast_append(whole, ast_dup(astlist_data(p)));

  if(!typearg_concrete_if_required(typeparam_root((ast_t*)ast_data(param)),
    whole, c->opt))
  {
    ast_free_unattached(whole);
    return true;
  }

  for(astlist_t* p = members; !assume_allowed && allowed && (p != NULL);
    p = astlist_next(p))
    allowed = can_be_in_typearg(astlist_data(p), whole, param, c->opt);

  bool ok = !allowed || check_typearg_method(c, type, param, whole);
  ast_free_unattached(whole);
  return ok;
}

// Check each union of all types in `chosen` and any types in `rest`.
static bool check_addressof_subsets(addressof_check_t* c, ast_t* type,
  ast_t* param, astlist_t* chosen, astlist_t* rest)
{
  if(rest == NULL)
    return (chosen == NULL) || (astlist_next(chosen) == NULL) ||
      check_addressof_union(c, type, param, chosen, false);

  if(!check_addressof_subsets(c, type, param, chosen, astlist_next(rest)))
    return false;

  ast_t* member;
  astlist_t* with = astlist_push(chosen, astlist_data(rest));
  bool ok = check_addressof_subsets(c, type, param, with, astlist_next(rest));
  astlist_pop(with, &member);
  return ok;
}

// The number of types up to which compare_addressof_unions looks at each union.
// The time doubles with each type. Three classes with a capability set such as
// #read are 9 types, and two with #any are 12.
#define MAX_UNION_TYPES 12

// Whether the method of each union of the types in `types` has the signature of
// the function pointer if the method of each pair in it does. See
// fixes_typeparam for a type that can be the same for each pair and another one
// for a larger union.
static bool pairs_decide_signature(addressof_check_t* c, ast_t* typeparam,
  astlist_t* types)
{
  AST_GET_CHILDREN(ast_type(c->expr), cap, typeparams, params, result);

  if(!fixes_typeparam(result, typeparam) ||
    type_mentions_one_typeparam(c->typeargs, typeparam))
    return false;

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    if(!fixes_typeparam(ast_childidx(p, 1), typeparam))
      return false;
  }

  for(astlist_t* p = types; p != NULL; p = astlist_next(p))
  {
    if(type_mentions_one_typeparam(astlist_data(p), typeparam))
      return false;
  }

  return true;
}

// Check the unions of the types in `types` that can be a type argument for
// `param`.
static bool compare_addressof_unions(addressof_check_t* c, ast_t* type,
  ast_t* param, astlist_t* types)
{
  ast_t* typeparam = (ast_t*)ast_data(param);
  ast_t* constraint = ast_childidx(typeparam, 1);

  if(astlist_length(types) <= MAX_UNION_TYPES)
    return check_addressof_subsets(c, type, param, NULL, types);

  if(!pairs_decide_signature(c, typeparam, types))
  {
    ast_error(c->opt->check.errors, c->ast,
      "can't take the address of '%s' on %s: a union as the type argument can "
      "have a different signature from the function pointer",
      c->name, ast_print_type(param, c->opt->strtab));
    ast_error_continue(c->opt->check.errors, typeparam,
      "the constraint allows more than %d types, which is too many to check "
      "each union of them", MAX_UNION_TYPES);

    // Naming one capability helps if there are few enough types without them.
    astlist_t* distinct = distinct_types(types, true);

    if(astlist_length(distinct) <= MAX_UNION_TYPES)
      ast_error_continue(c->opt->check.errors, typeparam,
        "a type counts once for each capability it's listed with, so list each "
        "type with one capability");

    astlist_free(distinct);
    suggest_addressof_receiver(c, param);
    return false;
  }

  // Look at each pair. If the constraint can allow a union without its pairs,
  // check all pairs.
  bool assume_allowed = !pairs_decide_unions(constraint, typeparam, types);
  bool in_constraint = type_mentions_one_typeparam(constraint, typeparam);

  for(astlist_t* p = types; in_constraint && !assume_allowed && (p != NULL);
    p = astlist_next(p))
    assume_allowed = !can_be_in_typearg(astlist_data(p), astlist_data(p), param,
      c->opt);

  for(astlist_t* p = types; p != NULL; p = astlist_next(p))
  {
    for(astlist_t* q = astlist_next(p); q != NULL; q = astlist_next(q))
    {
      ast_t* member;
      astlist_t* pair = astlist_push(NULL, astlist_data(p));
      pair = astlist_push(pair, astlist_data(q));
      bool ok = check_addressof_union(c, type, param, pair, assume_allowed);
      astlist_pop(astlist_pop(pair, &member), &member);

      if(!ok)
        return false;
    }
  }

  return true;
}

// Whether `method`, which is the method that `def` found or another one in its
// group, has the signature of the function pointer.
static bool has_pointer_signature(addressof_check_t* c,
  deferred_reification_t* def, ast_t* method)
{
  AST_GET_CHILDREN(ast_type(c->expr), cap, typeparams, fun_params, fun_result);
  size_t count = ast_childcount(fun_params);
  ast_t* r_method = addressof_method(c, def, method);

  if(r_method == NULL)
    return false;

  AST_GET_CHILDREN(r_method, m_cap, m_id, m_typeparams, params, result);
  bool same = ast_childcount(params) == count;

  for(size_t i = 0; same && (i <= count); i++)
    same = is_eqtype(signature_part(params, result, i),
      signature_part(fun_params, fun_result, i), NULL, c->opt);

  ast_free_unattached(r_method);
  return same;
}

// What check_addressof_unions needs to know about the methods of the types.
typedef struct addressof_methods_t
{
  // Each one, with its specializations, has the signature of the function
  // pointer while the type parameter has no type argument yet.
  bool same_signature;
  // One of them has specializations.
  bool specialized;
} addressof_methods_t;

static addressof_methods_t addressof_methods(addressof_check_t* c, ast_t* type,
  ast_t* param, astlist_t* types)
{
  addressof_methods_t m = {true, false};

  for(astlist_t* p = types; p != NULL; p = astlist_next(p))
  {
    ast_t* receiver = with_typearg(type, param, astlist_data(p), c->opt);
    deferred_reification_t* def = lookup_try(c->opt, c->expr, receiver, c->name,
      true);

    if(def == NULL)
    {
      m.same_signature = false;
    } else {
      ast_t* group = ast_parent(def->ast);

      if(ast_id(group) == TK_METHODGROUP)
      {
        m.specialized = true;

        for(ast_t* method = ast_child(group); m.same_signature &&
          (method != NULL); method = ast_sibling(method))
          m.same_signature = has_pointer_signature(c, def, method);
      } else if(m.same_signature) {
        m.same_signature = has_pointer_signature(c, def, def->ast);
      }

      deferred_reify_free(def);
    }

    ast_free_unattached(receiver);
  }

  return m;
}

// Check the unions of the types in `types` that can be a type argument for
// `param`. The caller has checked the types that can be one alone.
static bool check_addressof_unions(addressof_check_t* c, ast_t* type,
  ast_t* param, astlist_t* types)
{
  ast_t* typeparam = (ast_t*)ast_data(param);
  addressof_methods_t methods = addressof_methods(c, type, param, types);

  // The method of a union is a method of a type in it, or one of its
  // specializations. So it has the signature of the function pointer too,
  // whatever the type argument is.
  if(methods.same_signature)
    return true;

  // If neither the constraint, the function pointer nor the method's type
  // arguments name the type parameter, the constraint allows a union only if it
  // allows each type in it. The caller has compared the methods of those types,
  // and a union uses one of them. With specializations, a union can use the
  // default method of a type that uses a specialization alone.
  if(!methods.specialized &&
    !type_mentions_one_typeparam(ast_childidx(typeparam, 1), typeparam) &&
    !type_mentions_one_typeparam(ast_type(c->expr), typeparam) &&
    !type_mentions_one_typeparam(c->typeargs, typeparam))
    return true;

  // Two type aliases in the constraint can name the same type.
  astlist_t* distinct = distinct_types(types, false);
  bool ok = compare_addressof_unions(c, type, param, distinct);
  astlist_free(distinct);
  return ok;
}

// Check an `addressof` whose receiver has the type `param`, a type parameter,
// alone or as the right side of the viewpoint `type`. The method of each
// possible type argument needs the signature that the function pointer has.
static bool check_addressof_typeparam(addressof_check_t* c, ast_t* type,
  ast_t* param)
{
  pass_opt_t* opt = c->opt;
  astlist_t* types = NULL;

  if(!declared_types(param, NULL, &types, opt))
  {
    ast_error(opt->check.errors, c->ast,
      "can't take the address of '%s' on %s: a type argument's own '%s' can "
      "have a different signature from the function pointer",
      c->name, ast_print_type(param, opt->strtab), c->name);
    ast_error_continue(opt->check.errors, (ast_t*)ast_data(param),
      "the constraint must name each concrete type that the type argument can "
      "be");
    suggest_addressof_receiver(c, param);
    return false;
  }

  bool ok = true;

  for(astlist_t* p = types; ok && (p != NULL); p = astlist_next(p))
  {
    ast_t* typearg = astlist_data(p);

    if(can_be_in_typearg(typearg, typearg, param, opt))
      ok = check_typearg_method(c, type, param, typearg);
  }

  ok = ok && check_addressof_unions(c, type, param, types);
  free_types(&types, NULL);
  return ok;
}

// Whether the method has as many parameters in each member of a union or an
// intersection as in the function pointer. C passes an argument for each of
// those. For a type parameter, check_addressof_signature looks at that. A
// member of an intersection counts only if the receiver can call its method.
static bool same_arity_in_members(addressof_check_t* c, ast_t* type,
  bool in_isect)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!same_arity_in_members(c, m,
          in_isect || (ast_id(type) == TK_ISECTTYPE)))
          return false;
      }
      return true;

    case TK_ARROW:
      return same_arity_in_members(c, ast_childidx(type, 1), in_isect);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool ok = (unfolded == NULL) ||
        same_arity_in_members(c, unfolded, in_isect);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_NOMINAL:
    {
      deferred_reification_t* def = lookup_has_method(type, c->name) ?
        lookup_try(c->opt, c->expr, type, c->name, true) : NULL;

      if(def == NULL)
        return true;

      ast_t* fun_params = ast_childidx(ast_type(c->expr), 2);
      token_id cap = ast_id(ast_child(def->ast));
      bool counts = !in_isect || (cap == TK_AT) ||
        is_cap_sub_cap(type_cap(type), TK_NONE, cap, TK_NONE);
      bool ok = !counts || (ast_childcount(ast_childidx(def->ast, 3)) ==
        ast_childcount(fun_params));
      deferred_reify_free(def);
      return ok;
    }

    default:
      return true;
  }
}

static bool check_addressof_arity(addressof_check_t* c, ast_t* type)
{
  if(same_arity_in_members(c, type, false))
    return true;

  ast_error(c->opt->check.errors, c->expr, "can't take the address of '%s': "
    "it has more parameters in some members of the receiver's type than in "
    "others", c->name);
  return false;
}

// Check that the method has the signature of the function pointer, whatever the
// type arguments are. `type` is the receiver's type or a part of it. This
// doesn't look inside an intersection.
static bool check_addressof_signature(addressof_check_t* c, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!check_addressof_signature(c, m))
          return false;
      }
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool ok = check_addressof_signature(c, unfolded);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      ast_t* right = ast_childidx(type, 1);

      while(ast_id(right) == TK_ARROW)
        right = ast_childidx(right, 1);

      if(ast_id(right) == TK_TYPEPARAMREF)
        return check_addressof_typeparam(c, type, right);

      return check_addressof_signature(c, right);
    }

    case TK_TYPEPARAMREF:
      return check_addressof_typeparam(c, type, type);

    case TK_NOMINAL:
    {
      deferred_reification_t* def = lookup_try(c->opt, c->expr, type, c->name,
        true);

      if(def == NULL)
        return true;

      bool ok = check_addressof_specializations(c, def);
      deferred_reify_free(def);
      return ok;
    }

    default:
      return true;
  }
}

// A copy of `type`, a type in the signature of an `addressof`, for the sugar
// pass to lower.
static ast_t* addressof_part_type(ast_t* type, pass_opt_t* opt)
{
  // A primitive's `this` is val or box. In the lowered type, `this` ranges over
  // ref, val and box, and with ref the type can be illegal.
  if(!type_contains_thistype(type) || viewpoint_this_can_be_ref(opt))
    return sanitise_type(type, opt);

  ast_t* viewed = viewpoint_this_as_receiver(type, opt);
  ast_t* part = sanitise_type(viewed, opt);
  ast_free_unattached(viewed);
  return part;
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
      if(!method_check_type_params(opt, &expr))
        return false;

      AST_GET_CHILDREN(expr, receiver, method);
      if(ast_id(receiver) == ast_id(expr))
        AST_GET_CHILDREN_NO_DECL(receiver, receiver, method);

      deferred_reification_t* def = lookup_call(opt, expr, ast_type(receiver),
        ast_name(method), method_ref_typeargs(expr), true, false);
      pony_assert((ast_id(def->ast) == TK_FUN) || (ast_id(def->ast) == TK_BE));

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

      addressof_check_t check = {opt, ast, expr, ast_name(method),
        method_ref_typeargs(expr)};

      if(!check_addressof_arity(&check, ast_type(receiver)) ||
        !check_addressof_signature(&check, ast_type(receiver)))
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
          ast_append(lambdatype_params, addressof_part_type(param_type, opt));
          param = ast_sibling(param);
        }
      }

      if(!bare)
      {
        ast_setid(lambdatype_params, TK_PARAMS);
        ast_add(lambdatype_params,
          addressof_part_type(ast_type(receiver), opt));
      }

      BUILD_NO_DECL(type, ast_type(expr),
        NODE(TK_BARELAMBDATYPE,
          NONE // receiver cap
          NONE // id
          NONE // type parameters
          TREE(lambdatype_params)
          TREE(addressof_part_type(result, opt))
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

  // A literal gets its type from the type its position expects, and digestof
  // expects no type.
  if(is_type_literal(ast_type(expr)))
  {
    ast_error(opt->check.errors, expr,
      "can't infer the type of a literal in the operand of digestof");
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

bool assume_complete_this(pass_opt_t* opt, ast_t* value)
{
  ast_t* this_node = value;

  while(ast_id(this_node) == TK_SEQ)
    this_node = ast_childlast(this_node);

  if((ast_id(this_node) != TK_THIS) || (ast_type(this_node) == NULL) ||
    !ast_checkflag(ast_type(this_node), AST_FLAG_INCOMPLETE) ||
    !flow_this_may_be_complete(opt, this_node))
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
      // flatten pass ran before this reference existed, so check its viewpoints
      // here.
      return check_alias_viewpoints(opt, ast) && check_isect_types(opt, ast);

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

  bool ok = true;

  errorframe_t info = NULL;
  if(!is_subtype(body_type, type, &info, opt))
  {
    ast_t* last = ast_childlast(body);
    ok = control_or_newref_fits(opt, body, type, &info);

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
