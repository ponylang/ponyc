#include "refer.h"
#include "flatten.h"
#include "sugar.h"
#include "traits.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../pass/expr.h"
#include "../expr/control.h"
#include "../expr/lambda.h"
#include "../pass/scope.h"
#include "../pkg/package.h"
#include "../type/typealias.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

enum lvalue_t {
  NOT_LVALUE, // when the left value is something that cannot be assigned to
  LVALUE, // when the left value is something that can be assigned to
  ERR_LVALUE // when an error is already reported for the left value
};
typedef enum lvalue_t lvalue_t;

static bool declared_after(ast_t* def, ast_t* use)
{
  return (ast_line(def) > ast_line(use)) ||
    ((ast_line(def) == ast_line(use)) && (ast_pos(def) > ast_pos(use)));
}

/**
 * Make sure the definition of something occurs before its use. This is for
 * both fields and local variable.
 */
bool def_before_use(pass_opt_t* opt, ast_t* def, ast_t* use, const char* name)
{
  // The parameter for an actor literal's consuming capture has the source
  // position of the consume, but it is in scope in all of create.
  if(ast_has_annotation(def, CONSUMING_CAPTURE_ANNOTATION, opt->strtab))
    return true;

  if(declared_after(def, use))
  {
    ast_error(opt->check.errors, use,
      "declaration of '%s' appears after use", name);
    ast_error_continue(opt->check.errors, def,
      "declaration of '%s' appears here", name);
    return false;
  }

  return true;
}

static bool in_field_init(pass_opt_t* opt, ast_t* ast)
{
  for(ast_t* p = ast; p != NULL; p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_NEW:
      case TK_FUN:
      case TK_BE:
        return false;

      case TK_LAMBDACAPTURES:
        return true;

      case TK_MEMBERS:
        if((ast_parent(p) != NULL) && (ast_id(ast_parent(p)) == TK_OBJECT))
          return true;
        break;

      case TK_SEQ:
        if(ast_has_annotation(p, FIELD_INIT_ANNOTATION, opt->strtab) ||
          ast_has_annotation(p, LITERAL_FIELDS_ANNOTATION, opt->strtab))
          return true;
        break;

      default: {}
    }
  }

  return false;
}

// This function generates the fully qualified string (without the `this`) for a
// reference (i.e. `a.b.c.d.e`) and ensures it is part of the compiler
// `stringtab`. It is used to ensure that a consumed field is assigned to as
// part of the same expression as the consume. It is also used to get the
// definition for the type based on the `ast_data` to ensure at some point the
// field is tied to a real type even if we haven't quite fully determined the
// type of each field/subfield reference yet.
//
// Returns NULL when the dot chain starts at anything other than a local,
// parameter, `this`, or unresolved `TK_REFERENCE`, or when `def_found` is
// non-NULL and no root definition was found.
static const char* generate_multi_dot_name(pass_opt_t *opt, ast_t* ast, ast_t** def_found, bool in_consume_ctx, bool *has_consume_error) {
  pony_assert(ast_id(ast) == TK_DOT);
  pony_assert(!in_consume_ctx || (has_consume_error != NULL));

  if(def_found != NULL)
    *def_found = NULL;

  if(has_consume_error != NULL)
    *has_consume_error = false;

  ast_t* def = NULL;
  size_t len = 0;
  ast_t* temp_ast = ast;

  do {
    if(ast_id(temp_ast) != TK_DOT)
      break;

    AST_GET_CHILDREN(temp_ast, left, right);
    def = (ast_t*) ast_data(left);
    temp_ast = left;

    // the `+ 1` is for the '.' needed in the string
    len += strlen(ast_name(right)) + 1;
  } while(def == NULL);

  switch(ast_id(temp_ast))
  {
    case TK_DOT:
    {
      AST_GET_CHILDREN(temp_ast, left, right);
      if(ast_id(left) == TK_THIS)
      {
        temp_ast = right;
        len += strlen(ast_name(temp_ast));
      }
      else
        pony_assert(0);
      break;
    }

    case TK_LETREF:
    case TK_VARREF:
    case TK_REFERENCE:
    case TK_PARAMREF:
    {
      temp_ast = ast_child(temp_ast);
      len += strlen(ast_name(temp_ast));
      break;
    }

    case TK_THIS:
    {
      temp_ast = ast_sibling(temp_ast);
      // string len already added by loop above
      // subtract 1 because we don't have to add '.'
      // since we're ignoring the `this`
      len -= 1;
      break;
    }

    default:
    {
      // `def` may hold non-ast_t* data (such as `"__loc"` on TK_OBJECT); only
      // test it for non-NULL and never dereference it or expose it via
      // `def_found`.
      if(in_consume_ctx && (def != NULL))
      {
        *has_consume_error = true;

        ast_error(opt->check.errors, temp_ast,
          "You can't consume an expression that isn't local. More"
          " specifically, you can only consume a local variable (a"
          " single lowercase identifier, with no dots) or a field"
          " of this (this followed by a dot and a single lowercase"
          " identifier).");
      }

      return NULL;
    }
  }

  if(def_found != NULL)
  {
    *def_found = def;
    if(def == NULL)
      return NULL;
  }

  // for the \0 at the end
  len = len + 1;

  char* buf = (char*)ponyint_pool_alloc_size(len);
  size_t offset = 0;
  const char* name = ast_name(temp_ast);
  size_t slen = strlen(name);
  memcpy(buf + offset, name, slen);
  offset += slen;
  temp_ast = ast_parent(temp_ast);

  while(temp_ast != ast)
  {
    buf[offset] = '.';
    offset += 1;
    temp_ast = ast_sibling(temp_ast);
    name = ast_name(temp_ast);
    slen = strlen(name);
    memcpy(buf + offset, name, slen);
    offset += slen;
    temp_ast = ast_parent(temp_ast);
  }

  pony_assert((offset + 1) == len);
  buf[offset] = '\0';

  return stringtab_consume(opt->strtab, buf, len);
}

static bool is_matching_assign_lhs(pass_opt_t *opt, ast_t* a, ast_t* b)
{
  // Has to be the left hand side of an assignment (the first child).
  if(a == b)
    return true;

  // or two subfield references that match
  if((ast_id(a) == TK_DOT) && (ast_id(b) == TK_DOT))
  {
    // get fully qualified string identifier without `this`
    ast_t* a_def = NULL;
    ast_t* b_def = NULL;
    const char* a_name = generate_multi_dot_name(opt, a, &a_def, false, NULL);
    const char* b_name = generate_multi_dot_name(opt, b, &b_def, false, NULL);

    if((a_name != NULL) && (a_name == b_name) && (a_def == b_def))
      return true;
  }

  return false;
}

static bool is_assigned_to(pass_opt_t *opt, ast_t* ast, bool check_result_needed)
{
  while(true)
  {
    ast_t* parent = ast_parent(ast);

    switch(ast_id(parent))
    {
      case TK_ASSIGN:
      {
        if(!is_matching_assign_lhs(opt, ast_child(parent), ast))
          return false;

        if(!check_result_needed)
          return true;

        // The result of that assignment can't be used.
        return !is_result_needed(parent, opt);
      }

      case TK_SEQ:
      {
        // Might be in a tuple on the left hand side.
        if(ast_childcount(parent) > 1)
          return false;

        break;
      }

      case TK_TUPLE:
        break;

      default:
        return false;
    }

    ast = parent;
  }
}

bool refer_def_names_constructor(ast_t* def, ast_t* method, pass_opt_t* opt)
{
  if(def == NULL)
    return false;

  // TK_LET and TK_VAR have their symtable point to the TK_ID child,
  // so if we encounter that here, we move up to the parent node.
  if(ast_id(def) == TK_ID)
    def = ast_parent(def);

  switch(ast_id(def))
  {
    case TK_VAR:
    case TK_LET:
      if(ast_checkflag(def, AST_FLAG_INFERRED_TYPE))
        return false;
      // fallthrough
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
    case TK_LAMBDACAPTURE:
    {
      ast_t* typeref = ast_childidx(def, 1);
      if(typeref == NULL)
        return false;

      ast_t* typedefn = (ast_t*)ast_data(typeref);
      ast_t* unfolded = NULL;

      // For preserved literal fields, PASS_NAME_RESOLUTION has not populated
      // ast_data(typeref) yet; resolve a plain TK_NOMINAL in def's scope.
      if((typedefn == NULL) && is_literal_field_def(def) &&
        (ast_id(typeref) == TK_NOMINAL))
      {
        AST_GET_CHILDREN(typeref, pkg, id);

        if(ast_id(pkg) == TK_NONE)
        {
          typedefn = ast_get(def, ast_name(id));
        }
        else
        {
          ast_t* mod = ast_get(def, ast_name(pkg));

          if((mod != NULL) && (ast_id(mod) == TK_MODULE))
            typedefn = ast_get(mod, ast_name(id));
        }

        if((typedefn != NULL) && (ast_id(typedefn) == TK_TYPE))
        {
          ast_t* alias_body = typealias_body_under_viewpoint(typedefn);

          if((alias_body != NULL) && (ast_id(alias_body) == TK_TYPEALIASREF))
          {
            unfolded = typealias_unfold(alias_body);
            typedefn = ((unfolded != NULL) &&
              (ast_id(unfolded) == TK_NOMINAL)) ?
              (ast_t*)ast_data(unfolded) : NULL;
          }
          else
          {
            typedefn = ((alias_body != NULL) &&
              (ast_id(alias_body) == TK_NOMINAL)) ?
              (ast_t*)ast_data(alias_body) : NULL;
          }
        }
      }

      ast_t* arrow = NULL;
      bool need_unfold = (ast_id(typeref) == TK_TYPEALIASREF) ||
        ((ast_id(typeref) == TK_ARROW) && (opt != NULL) &&
          viewpoint_arrow_origin_deferred_in_flatten(typeref));

      if(need_unfold)
        unfold_scope_begin();

      // For type aliases, unfold to get the concrete type definition.
      if(ast_id(typeref) == TK_TYPEALIASREF)
      {
        unfolded = typealias_unfold(typeref);

        if(unfolded == NULL)
        {
          unfold_scope_end();
          return false;
        }

        if(ast_id(unfolded) == TK_NOMINAL)
          typedefn = (ast_t*)ast_data(unfolded);
        else if(ast_id(unfolded) == TK_ARROW)
          arrow = unfolded;
        else
          typedefn = NULL;
      }
      else if(ast_id(typeref) == TK_ARROW)
      {
        arrow = typeref;
      }

      if(arrow != NULL)
      {
        bool deferred = (arrow == typeref) ? need_unfold :
          ((opt != NULL) && viewpoint_arrow_origin_deferred_in_flatten(arrow));

        if(deferred)
        {
          ast_t* tmp = flatten_re_reduce_deferred_copy(opt, typeref);
          typedefn = (tmp != NULL) ? typealias_nominal_def(tmp) : NULL;
          ast_free_unattached(tmp);
        }
        else
        {
          typedefn = NULL;
        }
      }

      if(need_unfold)
        unfold_scope_end();

      if(typedefn == NULL)
      {
        if(unfolded != NULL)
          ast_free_unattached(unfolded);
        return false;
      }

      switch(ast_id(typedefn))
      {
        case TK_CLASS:
        case TK_ACTOR:
        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_TRAIT:
        case TK_INTERFACE:
          break;

        default:
          if(unfolded != NULL)
            ast_free_unattached(unfolded);
          return false;
      }

      ast_t* find = ast_get(typedefn, ast_name(method));

      if((find != NULL) && (ast_id(find) == TK_METHODGROUP))
        find = ast_child(find);

      bool result = (find != NULL) && (ast_id(find) == TK_NEW);

      if(unfolded != NULL)
        ast_free_unattached(unfolded);

      return result;
    }

    default: {}
  }

  return false;
}

/**
 * Whether ast is the receiver in `ast.method` and refer_def_names_constructor
 * accepts ast's definition and that method, such as the right-side `a` in
 * `let a: Array[U8] = a.create()`.
 */
static bool is_constructed_from(ast_t* ast, pass_opt_t* opt)
{
  ast_t* parent = ast_parent(ast);

  if(ast_id(parent) != TK_DOT)
    return false;

  AST_GET_CHILDREN(parent, left, right);
  if(left != ast)
    return false;

  ast_t* def = (ast_t*)ast_data(ast);

  // no definition found because it's a TK_DOT
  if(def == NULL)
  {
    pony_assert(ast_id(ast) == TK_DOT);
    return false;
  }

  return refer_def_names_constructor(def, right, opt);
}

static ast_t* local_initialiser_rhs(ast_t* def)
{
  if((def == NULL) || ((ast_id(def) != TK_VAR) && (ast_id(def) != TK_LET)))
    return NULL;

  ast_t* left = def;
  ast_t* parent = ast_parent(def);

  while(parent != NULL)
  {
    switch(ast_id(parent))
    {
      case TK_ASSIGN:
        return (ast_child(parent) == left) ? ast_childidx(parent, 1) : NULL;

      case TK_SEQ:
        if(ast_childcount(parent) != 1)
          return NULL;
        break;

      case TK_TUPLE:
        break;

      default:
        return NULL;
    }

    left = parent;
    parent = ast_parent(parent);
  }

  return NULL;
}

bool refer_in_own_initialiser(ast_t* ref)
{
  ast_t* init_rhs = local_initialiser_rhs((ast_t*)ast_data(ref));
  return (init_rhs != NULL) && ast_is_within(ref, init_rhs);
}

static ast_t* find_redecl_in_initialiser(pass_opt_t* opt, ast_t* ast,
  const char* name, ast_t* def)
{
  if(ast == NULL)
    return NULL;

  switch(ast_id(ast))
  {
    case TK_OBJECT:
    case TK_LAMBDA:
    case TK_BARELAMBDA:
      return NULL;

    default: {}
  }

  if(ast_has_scope(ast))
  {
    ast_t* inner = symtab_find_case(ast_get_symtab(ast), name, NULL,
      opt->strtab);

    if((inner != NULL) && (inner != def))
      return inner;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    ast_t* found = find_redecl_in_initialiser(opt, child, name, def);

    if(found != NULL)
      return found;
  }

  return NULL;
}

static bool check_not_assigning_in_own_initialiser(pass_opt_t* opt, ast_t* ast)
{
  if(refer_in_own_initialiser(ast))
  {
    ast_error(opt->check.errors, ast,
      "can't assign to a local variable inside its own initialiser");
    return false;
  }

  return true;
}

static const char* suggest_alt_name(ast_t* ast, const char* name,
  pass_opt_t* opt)
{
  pony_assert(ast != NULL);
  pony_assert(name != NULL);

  size_t name_len = strlen(name);

  if(is_name_private(name))
  {
    // Try without leading underscore
    const char* try_name = stringtab(opt->strtab, name + 1);

    if(ast_get(ast, try_name) != NULL)
      return try_name;
  }
  else
  {
    // Try with a leading underscore
    char* buf = (char*)ponyint_pool_alloc_size(name_len + 2);
    buf[0] = '_';
    memcpy(buf + 1, name, name_len + 1);
    const char* try_name = stringtab_consume(opt->strtab, buf, name_len + 2);

    if(ast_get(ast, try_name) != NULL)
      return try_name;
  }

  // Try with a different case (without crossing type/value boundary)
  ast_t* case_ast = ast_get_case(ast, name, opt->strtab);
  if(case_ast != NULL)
  {
    ast_t* id = case_ast;

    int tk = ast_id(id);
    if(tk != TK_ID)
    {
      AST_GET_CHILDREN(case_ast, first, second);

      if((tk = ast_id(first)) == TK_ID)
      {
        // First is a TK_ID give it as a suggestion
        id = first;
      } else if((tk = ast_id(second)) == TK_ID) {
        // Second is a TK_ID give it as a suggestion
        id = second;
      } else {
        // Giving up on different case as tk != TK_ID
      }
    }

    if(tk == TK_ID)
    {
      const char* try_name = ast_name(id);

      if(ast_get(ast, try_name) != NULL)
        return try_name;
    }
  }

  // Give up
  return NULL;
}

// Find a scope in ast for which scope_is_subexpr_scope is true and that
// declares name. Look only through expressions that have no scope of their
// own, through such scopes, and through LITERAL_FIELDS_ANNOTATION scopes:
// enter an object literal only through its field initialisers, and a lambda
// only through its capture values. An actor literal's field initialisers run
// in the actor, so don't enter it. Of more than one, return the one written
// last.
static ast_t* find_ended_local(pass_opt_t* opt, ast_t* ast, const char* name)
{
  switch(ast_id(ast))
  {
    case TK_OBJECT:
    {
      ast_t* found = NULL;

      if(object_literal_is_actor(ast))
        return NULL;

      for(ast_t* p = ast_child(ast_childidx(ast, 2)); p != NULL;
        p = ast_sibling(p))
      {
        switch(ast_id(p))
        {
          case TK_FVAR:
          case TK_FLET:
          case TK_EMBED:
          {
            ast_t* seq = find_ended_local(opt, ast_childidx(p, 2), name);

            if(seq != NULL)
              found = seq;

            break;
          }

          default: {}
        }
      }

      return found;
    }

    case TK_LAMBDA:
    {
      ast_t* found = NULL;

      for(ast_t* c = ast_child(ast_childidx(ast, 4)); c != NULL;
        c = ast_sibling(c))
      {
        ast_t* seq = find_ended_local(opt, ast_childidx(c, 2), name);

        if(seq != NULL)
          found = seq;
      }

      return found;
    }

    default: {}
  }

  bool matches = scope_is_subexpr_scope(opt, ast);

  if(!matches && ast_has_scope(ast) &&
    !ast_has_annotation(ast, LITERAL_FIELDS_ANNOTATION, opt->strtab))
    return NULL;

  // A scope declares a name after every scope nested in it that declares the
  // same name: a nested scope can't shadow it.
  if(matches && (symtab_find(ast_get_symtab(ast), name, NULL) != NULL))
    return ast;

  ast_t* found = NULL;

  for(ast_t* child = ast_child(ast); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* seq = find_ended_local(opt, child, name);

    if(seq != NULL)
      found = seq;
  }

  return found;
}

// The scope that find_ended_local returns for the code written before `from`
// in the same method, at the innermost level that has one, or NULL.
static ast_t* find_ended_local_before(pass_opt_t* opt, ast_t* from,
  const char* name)
{
  for(ast_t* child = from; ast_parent(child) != NULL;
    child = ast_parent(child))
  {
    ast_t* parent = ast_parent(child);
    ast_t* found = NULL;

    for(ast_t* p = ast_child(parent); p != child; p = ast_sibling(p))
    {
      ast_t* seq = find_ended_local(opt, p, name);

      if(seq != NULL)
        found = seq;
    }

    if(found != NULL)
      return found;

    switch(ast_id(parent))
    {
      case TK_NEW:
      case TK_BE:
      case TK_FUN:
        return NULL;

      default: {}
    }
  }

  return NULL;
}

bool refer_ended_local_info(pass_opt_t* opt, ast_t* inits, ast_t* from,
  const char* name)
{
  ast_t* seq = NULL;

  if(inits != NULL)
    seq = find_ended_local(opt, inits, name);

  if(seq == NULL)
    seq = find_ended_local_before(opt, from, name);

  if(seq == NULL)
    return false;

  const char* where = "sub-expression";

  if(ast_has_annotation(seq, CAPTURE_VALUE_ANNOTATION, opt->strtab))
    where = "capture value";
  else if(ast_has_annotation(seq, FIELD_INIT_ANNOTATION, opt->strtab) ||
    ast_is_type_field_init(seq))
    where = "field initialiser";

  ast_error_continue(opt->check.errors,
    (ast_t*)symtab_find(ast_get_symtab(seq), name, NULL),
    "'%s' is declared here, and it is visible only in this %s", name, where);
  return true;
}

// The definition of the name in `ref`, a reference or a module reference.
static ast_t* find_reference_def(ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);
  return (def != NULL) ? def : ast_get(ref, ast_name(ast_child(ref)));
}

ast_t* refer_find_alias(ast_t* ast)
{
  ast_t* def = NULL;

  switch(ast_id(ast))
  {
    case TK_REFERENCE:
      if((ast_data(ast) == NULL) && is_name_type(ast_name(ast_child(ast))))
        def = find_reference_def(ast);
      break;

    case TK_DOT:
    {
      AST_GET_CHILDREN(ast, left, right);

      if((ast_id(left) != TK_REFERENCE) || (ast_id(right) != TK_ID) ||
        !is_name_type(ast_name(right)) || is_name_private(ast_name(right)))
        return NULL;

      ast_t* module = find_reference_def(left);

      if((module != NULL) && (ast_id(module) == TK_MODULE))
        def = ast_get(module, ast_name(right));

      break;
    }

    default: {}
  }

  return ((def != NULL) && (ast_id(def) == TK_TYPE)) ? def : NULL;
}

bool refer_reference(pass_opt_t* opt, ast_t** astp)
{
  ast_t* ast = *astp;

  const char* name = ast_name(ast_child(ast));

  // Handle the special case of the "don't care" reference (`_`)
  if(is_name_dontcare(name))
  {
    ast_setid(ast, TK_DONTCAREREF);

    return true;
  }

  // A name the compiler wrote, as in a partial application, can be bound
  // already. Its definition may not be in scope here under that name.
  ast_t* def = find_reference_def(ast);

  // If nothing was found, we fail, but also try to suggest an alternate name.
  if(def == NULL)
  {
    const char* alt_name = suggest_alt_name(ast, name, opt);

    // A reference to an actor literal's consuming capture has a generated
    // name. A constructor written in the literal doesn't have the capture.
    const char* shown = ast_nice_name(ast_child(ast));

    if(alt_name == NULL)
      ast_error(opt->check.errors, ast, "can't find declaration of '%s'",
        shown);
    else
      ast_error(opt->check.errors, ast,
        "can't find declaration of '%s', did you mean '%s'?", shown, alt_name);

    refer_ended_local_info(opt, NULL, ast, name);
    return false;
  }

  // Save the found definition in the AST, so we don't need to look it up again.
  ast_setdata(ast, (void*)def);

  switch(ast_id(def))
  {
    case TK_MODULE:
    {
      // Only allowed if in a TK_DOT with a type.
      if(ast_id(ast_parent(ast)) != TK_DOT)
      {
        ast_error(opt->check.errors, ast,
          "a module can only appear as a prefix to a type");
        return false;
      }

      ast_setid(ast, TK_MODULEREF);
      return true;
    }

    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_TYPE:
    case TK_TYPEPARAM:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
    {
      ast_setid(ast, TK_TYPEREF);

      ast_add(ast, ast_from(ast, TK_NONE));    // 1st child: module reference
      ast_append(ast, ast_from(ast, TK_NONE)); // 3rd child: type args

      return true;
    }

    case TK_LAMBDACAPTURE:
      ast_setid(ast, TK_VARREF);
      return true;

    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      if(is_literal_field_def(def))
      {
        ast_setid(ast, (ast_id(def) == TK_FVAR) ? TK_VARREF : TK_LETREF);
        return true;
      }
      // fallthrough
    case TK_METHODGROUP:
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
    {
      // Transform to "this.f".
      ast_t* dot = ast_from(ast, TK_DOT);
      ast_add(dot, ast_child(ast));

      ast_t* self = ast_from(ast, TK_THIS);
      ast_add(dot, self);

      ast_replace(astp, dot);
      ast = *astp;
      return refer_dot(opt, ast);
    }

    case TK_PARAM:
    {
      if(opt->check.frame->def_arg != NULL)
      {
        ast_error(opt->check.errors, ast,
          "can't reference a parameter in a default argument");
        return false;
      }

      // After trait body adoption, the parameter definition and the body
      // reference can originate from different traits, so their line numbers
      // are not comparable.
      if((opt->check.frame->method != NULL) &&
        (ast_data(opt->check.frame->method) == opt->check.frame->type))
      {
        if(!def_before_use(opt, def, ast, name))
          return false;
      }

      ast_setid(ast, TK_PARAMREF);
      return true;
    }

    case TK_VAR:
    case TK_LET:
    case TK_MATCH_CAPTURE:
    {
      if(!def_before_use(opt, def, ast, name))
        return false;

      ast_t* init_rhs = local_initialiser_rhs(def);

      if((init_rhs != NULL) && ast_is_within(ast, init_rhs) &&
        is_constructed_from(ast, opt))
      {
        ast_t* redecl = find_redecl_in_initialiser(opt, init_rhs, name, def);

        if(redecl != NULL)
        {
          const char* redecl_name = ast_name(ast_child(redecl));
          ast_error(opt->check.errors, ast,
            "can't use '%s' to call a constructor in its own initialiser "
            "when a nested scope redeclares it", name);
          ast_error_continue(opt->check.errors, redecl,
            "nested declaration of '%s'%s", redecl_name,
            (redecl_name != name) ? " differs only by case" : "");
          return false;
        }
      }

      if(ast_id(def) == TK_VAR)
        ast_setid(ast, TK_VARREF);
      else
        ast_setid(ast, TK_LETREF);

      return true;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool refer_moduleref_dot(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_DOT);
  AST_GET_CHILDREN(ast, left, right);
  pony_assert(ast_id(left) == TK_MODULEREF);
  pony_assert(ast_id(right) == TK_ID);

  // Must be a type in a module.
  const char* module_name = ast_name(ast_child(left));
  ast_t* module = find_reference_def(left);

  if(module == NULL)
  {
    ast_error(opt->check.errors, right, "can't access module '%s'",
      module_name);
    return false;
  }

  pony_assert(ast_id(module) == TK_MODULE);
  const char* type_name = ast_name(right);
  ast_t* def = ast_get(module, type_name);

  if(def == NULL)
  {
    ast_error(opt->check.errors, right, "can't find type '%s' in module '%s'",
      type_name, module_name);
    explain_builtin_path(module, right, opt);
    return false;
  }

  ast_setdata(ast, (void*)def);
  ast_setid(ast, TK_TYPEREF);

  ast_append(ast, ast_from(ast, TK_NONE)); // 3rd child: type args

  return true;
}

static bool refer_this_dot(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_DOT);
  AST_GET_CHILDREN(ast, left, right);
  pony_assert(ast_id(left) == TK_THIS);
  pony_assert(ast_id(right) == TK_ID);

  const char* name = ast_name(right);
  ast_t* def = NULL;

  if(in_field_init(opt, ast) && (opt->check.frame->type != NULL))
    def = ast_get(opt->check.frame->type, name);
  else
    def = ast_get(ast, name);

  ast_setdata(ast, (void*)def);

  // If nothing was found, we fail, but also try to suggest an alternate name.
  if(def == NULL)
  {
    ast_t* suggest_scope =
      (in_field_init(opt, ast) && (opt->check.frame->type != NULL)) ?
        opt->check.frame->type : ast;
    const char* alt_name = suggest_alt_name(suggest_scope, name, opt);

    if(alt_name == NULL)
      ast_error(opt->check.errors, ast, "can't find declaration of '%s'", name);
    else
      ast_error(opt->check.errors, ast,
        "can't find declaration of '%s', did you mean '%s'?", name, alt_name);

    return false;
  }

  return true;
}

bool refer_dot(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_DOT);
  AST_GET_CHILDREN(ast, left, right);

  switch(ast_id(left))
  {
    case TK_MODULEREF: return refer_moduleref_dot(opt, ast);
    case TK_THIS:       return refer_this_dot(opt, ast);
    default: {}
  }

  return true;
}

static bool qualify_typeref(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  ast_t* typeref = ast_child(ast);

  // If the typeref already has type args, it can't get any more, so we'll
  // leave as TK_QUALIFY, so expr pass will sugar as qualified call to apply.
  if(ast_id(ast_childidx(typeref, 2)) == TK_TYPEARGS)
    return true;

  ast_t* def = (ast_t*)ast_data(typeref);
  pony_assert(def != NULL);

  // A type parameter can't get type args either. Its second child is its
  // constraint.
  if(ast_id(def) == TK_TYPEPARAM)
    return true;

  // If the type isn't polymorphic it can't get type args at all, so we'll
  // leave as TK_QUALIFY, so expr pass will sugar as qualified call to apply.
  ast_t* typeparams = ast_childidx(def, 1);
  if(ast_id(typeparams) == TK_NONE)
    return true;

  // Now, we want to get rid of the inner typeref, take its children, and
  // convert this TK_QUALIFY node into a TK_TYPEREF node with type args.
  ast_setdata(ast, (void*)def);
  ast_setid(ast, TK_TYPEREF);

  ast_t* first_child = ast_pop(ast);
  (void)first_child;
  pony_assert(typeref == first_child);
  ast_t* mod_id    = ast_pop(typeref);
  ast_t* type_name = ast_pop(typeref);
  ast_free(typeref);

  ast_add(ast, type_name);
  ast_add(ast, mod_id);

  return true;
}

bool refer_qualify(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_QUALIFY);

  if(ast_id(ast_child(ast)) == TK_TYPEREF)
    return qualify_typeref(opt, ast);

  return true;
}

static ast_t* unwrap_single_seq(ast_t* ast)
{
  while((ast_id(ast) == TK_SEQ) && (ast_childcount(ast) == 1))
    ast = ast_child(ast);

  return ast;
}

static lvalue_t is_lvalue(pass_opt_t* opt, ast_t* ast, bool need_value)
{
  switch(ast_id(ast))
  {
    case TK_DONTCARE:
    case TK_DONTCAREREF:
      // Can only assign to it if we don't need the value.
      return need_value ? NOT_LVALUE : LVALUE;

    case TK_VAR:
    case TK_LET:
      return LVALUE;

    case TK_VARREF:
    {
      if(!check_not_assigning_in_own_initialiser(opt, ast))
        return ERR_LVALUE;

      return LVALUE;
    }

    case TK_LETREF:
    {
      ast_t* def = (ast_t*)ast_data(ast);

      if(!check_not_assigning_in_own_initialiser(opt, ast))
        return ERR_LVALUE;

      if((def != NULL) &&
        ((ast_id(def) == TK_FLET) || (ast_id(def) == TK_EMBED)))
      {
        const char* name = ast_name(ast_child(ast));
        errorframe_t frame = NULL;
        ast_error_frame(&frame, ast,
          "can't assign to %s field '%s' more than once",
          (ast_id(def) == TK_EMBED) ? "embed" : "let", name);
        ast_error_frame(&frame, ast_child(def),
          "'%s' may already be assigned here", name);
        errorframe_report(&frame, opt->check.errors);
      }
      else
        ast_error(opt->check.errors, ast, "can't reassign to a let local");

      return NOT_LVALUE;
    }

    case TK_DOT:
    case TK_FVARREF:
    {
      if(ast_id(ast_child(ast)) != TK_THIS)
        return LVALUE;

      ast_t* def = (ast_t*)ast_data(ast);

      if(def == NULL)
        return NOT_LVALUE;

      switch(ast_id(def))
      {
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
          return LVALUE;

        default:
          return NOT_LVALUE;
      }
    }

    case TK_SEQ:
    {
      // A sequence is an lvalue if it has a single child that is an lvalue.
      // This is used because the components of a tuple are sequences.
      ast_t* child = ast_child(ast);

      if(ast_sibling(child) != NULL)
        return NOT_LVALUE;

      return is_lvalue(opt, child, need_value);
    }

    default: {}
  }

  return NOT_LVALUE;
}

static bool refer_assign_lhs(pass_opt_t* opt, ast_t* assign_ast, ast_t** nodep,
  bool need_value, bool* reported_not_lvalue)
{
  if(ast_id(*nodep) == TK_TUPLE)
  {
    bool ok = true;
    ast_t* child = ast_child(*nodep);

    while(child != NULL)
    {
      ast_t* next = ast_sibling(child);

      if(!refer_assign_lhs(opt, assign_ast, &child, need_value,
        reported_not_lvalue))
        ok = false;

      child = next;
    }

    ast_pass_record(*nodep, PASS_REFER);
    return ok;
  }

  if((ast_id(*nodep) == TK_SEQ) && (ast_childcount(*nodep) == 1) &&
    (ast_id(unwrap_single_seq(*nodep)) == TK_TUPLE))
  {
    ast_t* child = ast_child(*nodep);
    bool ok = refer_assign_lhs(opt, assign_ast, &child, need_value,
      reported_not_lvalue);

    control_flag_jumps_away(*nodep);
    ast_pass_record(*nodep, PASS_REFER);
    return ok;
  }

  bool ok = ast_passes_subtree(nodep, opt, PASS_REFER);
  ast_t* node = *nodep;

  switch(is_lvalue(opt, node, need_value))
  {
    case LVALUE:
      break;

    case ERR_LVALUE:
      ok = false;
      break;

    case NOT_LVALUE:
    {
      ast_t* inner = unwrap_single_seq(node);

      if((ast_id(inner) == TK_DONTCARE) || (ast_id(inner) == TK_DONTCAREREF))
      {
        ast_error(opt->check.errors, inner, "can't read from '_'");
      }
      else if(!*reported_not_lvalue)
      {
        *reported_not_lvalue = true;
        ast_error(opt->check.errors, assign_ast,
          "left side must be something that can be assigned to");
      }

      ok = false;
      break;
    }
  }

  return ok;
}

// The expression that parentheses around `ast` enclose, or `ast` if there are
// none. Parentheses with a scope of their own count as part of the expression,
// because they end the scope of a local declared in them.
static ast_t* inside_parens(ast_t* ast)
{
  while((ast_id(ast) == TK_SEQ) && ast_checkflag(ast, AST_FLAG_IN_PARENS) &&
    (ast_childcount(ast) == 1) && !ast_has_scope(ast))
    ast = ast_child(ast);

  return ast;
}

void refer_remove_path_parens(ast_t* path)
{
  switch(ast_id(path))
  {
    case TK_DOT:
    {
      ast_t* parens = ast_child(path);
      ast_t* receiver = inside_parens(parens);

      switch(ast_id(receiver))
      {
        case TK_REFERENCE:
        {
          // A package name can't be in parentheses.
          ast_t* def = ast_get(receiver, ast_name(ast_child(receiver)));

          if((def != NULL) && (ast_id(def) == TK_MODULE))
            break;
        }
        // fallthrough

        case TK_THIS:
        case TK_DOT:
          if(receiver != parens)
          {
            ast_take(receiver);
            ast_replace(&parens, receiver);
          }

          refer_remove_path_parens(receiver);
          break;

        default: {}
      }
      break;
    }

    case TK_SEQ:
    case TK_TUPLE:
      for(ast_t* child = ast_child(path); child != NULL;
        child = ast_sibling(child))
        refer_remove_path_parens(child);
      break;

    default: {}
  }
}

static void add_parens(ast_t* ast)
{
  ast_t* parens = ast_from(ast, TK_SEQ);
  ast_setflag(parens, AST_FLAG_IN_PARENS);
  ast_swap(ast, parens);
  ast_add(parens, ast);
}

// Change `(this).f.m` to `(this.f).m`, `(this).f()` to `(this.f)()`, and
// `(this).f[A]` to `(this.f)[A]`. Constructor shorthand doesn't apply to
// any of them, and later checks then find `this` as the receiver of `f`.
static void move_this_parens(ast_t* ast)
{
  ast_t* field = ast_child(ast);

  if(ast_id(field) != TK_DOT)
    return;

  ast_t* parens = ast_child(field);
  ast_t* receiver = inside_parens(parens);

  if((receiver == parens) || (ast_id(receiver) != TK_THIS))
    return;

  ast_take(receiver);
  ast_replace(&parens, receiver);

  add_parens(field);
}

static bool refer_pre_assign(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_ASSIGN);
  AST_GET_CHILDREN(ast, left, right);

  // This comes before the right side, because a field consume there looks for
  // the target that reassigns the field.
  refer_remove_path_parens(left);

  bool ok = ast_passes_subtree(&right, opt, PASS_REFER);
  bool reported_not_lvalue = false;

  if(!refer_assign_lhs(opt, ast, &left, is_result_needed(ast, opt),
    &reported_not_lvalue))
    ok = false;

  return ok;
}

static bool is_this_dot(ast_t* ast)
{
  return (ast_id(ast) == TK_DOT) && (ast_id(ast_child(ast)) == TK_THIS);
}

static bool is_multi_dot(ast_t* ast)
{
  return (ast_id(ast) == TK_DOT) && (ast_id(ast_child(ast)) != TK_THIS);
}

// Compute the root definition of an un-referred (or already-referred) multi-dot
// LHS chain without relying on ast_data being populated on un-referred nodes.
static ast_t* multi_dot_root_def(pass_opt_t* opt, ast_t* dot)
{
  ast_t* base = dot;

  while(ast_id(base) == TK_DOT)
    base = ast_child(base);

  switch(ast_id(base))
  {
    case TK_THIS:
      if(opt->check.frame->type == NULL)
        return NULL;
      return ast_get(opt->check.frame->type, ast_name(ast_sibling(base)));

    case TK_REFERENCE:
      return ast_get(base, ast_name(ast_child(base)));

    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      return (ast_t*)ast_data(base);

    default:
      return NULL;
  }
}

static bool ast_get_child(pass_opt_t* opt, ast_t* ast, ast_t* term,
  ast_t* term_def, const char* name)
{
  pony_assert(name != NULL);
  ast = unwrap_single_seq(ast);

  switch(ast_id(ast))
  {
    case TK_LET:
    case TK_VAR:
      // A declaration LHS introduces a new variable, never reassigning a
      // consumed one.
      return false;

    case TK_REFERENCE:
    {
      if(is_multi_dot(term))
        return false;

      const char* lhs_name = ast_name(ast_child(ast));

      if(lhs_name != name)
        return false;

      ast_t* lhs_def = ast_get(ast, lhs_name);
      return (lhs_def != NULL) && (lhs_def == term_def);
    }

    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
    {
      if(is_multi_dot(term) || is_this_dot(term))
        return false;

      return (ast_name(ast_child(ast)) == name) &&
        ((ast_t*)ast_data(ast) == term_def);
    }

    case TK_DOT:
    case TK_FVARREF:
    {
      AST_GET_CHILDREN(ast, left, right);

      if(ast_id(left) == TK_THIS)
      {
        if(!is_this_dot(term))
          return false;

        if((ast_name(right) != name) || (opt->check.frame->type == NULL))
          return false;

        return ast_get(opt->check.frame->type, name) == term_def;
      }

      if(!is_multi_dot(term))
        return false;

      const char* assign_name =
        generate_multi_dot_name(opt, ast, NULL, false, NULL);

      if((assign_name == NULL) || (assign_name != name))
        return false;

      ast_t* lhs_root = multi_dot_root_def(opt, ast);
      return (lhs_root != NULL) && (lhs_root == term_def);
    }

    case TK_TUPLE:
    {
      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(ast_get_child(opt, child, term, term_def, name))
          return true;
      }

      return false;
    }

    default:
      return false;
  }
}

// Descend from `lhs` rather than walking up from `term`, so value tuples
// inside LHS receivers are never treated as reassignment targets.
static bool assign_lhs_reassigned_after(pass_opt_t* opt, ast_t* lhs,
  ast_t* term, ast_t* term_def, const char* name)
{
  ast_t* cur = unwrap_single_seq(lhs);

  while(ast_id(cur) == TK_TUPLE)
  {
    ast_t* containing = NULL;

    for(ast_t* child = ast_child(cur); child != NULL;
      child = ast_sibling(child))
    {
      if(ast_is_within(term, child))
      {
        containing = child;
        break;
      }
    }

    if(containing == NULL)
      return false;

    for(ast_t* sib = ast_sibling(containing); sib != NULL;
      sib = ast_sibling(sib))
    {
      if(ast_get_child(opt, sib, term, term_def, name))
        return true;
    }

    cur = unwrap_single_seq(containing);
  }

  return false;
}

// Whether `ast` is an assignment that the sugar pass made to evaluate a `for`
// loop's iterator or a `with` block's initialiser.
static bool is_moved_subexpr_assign(pass_opt_t* opt, ast_t* ast)
{
  return (ast_id(ast) == TK_ASSIGN) &&
    ast_has_annotation(ast_childidx(ast, 1), MOVED_SUBEXPR_ANNOTATION,
      opt->strtab);
}

bool refer_can_pair_field_consume(pass_opt_t* opt, ast_t* ast)
{
  if((ast_id(ast) != TK_ASSIGN) || is_moved_subexpr_assign(opt, ast))
    return false;

  ast_t* parent = ast_parent(ast);
  return (parent == NULL) ||
    !ast_has_annotation(parent, LITERAL_FIELDS_ANNOTATION, opt->strtab);
}

// Pairs `consume`, a consume of the field `term`, with its nearest enclosing
// assignment that can pair with one (refer_can_pair_field_consume). Reports an
// error if there is none, if it doesn't write the field after the consume, or
// if the consume is on its left side.
static bool pair_field_consume(pass_opt_t* opt, ast_t* consume, ast_t* term,
  ast_t* term_def, const char* name)
{
  ast_t* stop_boundary = NULL;

  if((ast_id(term) != TK_DOT) && is_literal_field_def(term_def))
  {
    ast_t* container = ast_parent(term_def);
    stop_boundary = (container != NULL) ? ast_parent(container) : NULL;
  }

  ast_t* assign_ast = term;
  ast_t* assign_branch = NULL;

  while((assign_ast != NULL) &&
    !refer_can_pair_field_consume(opt, assign_ast))
  {
    if((stop_boundary != NULL) && (assign_ast == stop_boundary))
    {
      assign_ast = NULL;
      break;
    }

    assign_branch = assign_ast;
    assign_ast = ast_parent(assign_ast);
  }

  bool on_left = false;
  bool paired = false;

  if(assign_ast != NULL)
  {
    ast_t* assign_left = ast_child(assign_ast);
    on_left = assign_branch == assign_left;
    paired = on_left ?
      assign_lhs_reassigned_after(opt, assign_left, term, term_def, name) :
      ast_get_child(opt, assign_left, term, term_def, name);
  }

  if(!paired)
  {
    ast_error(opt->check.errors, consume,
      "consuming a field is only allowed if it is reassigned in the same"
      " expression");
    return false;
  }

  if(on_left)
  {
    ast_error(opt->check.errors, consume,
      "Cannot consume a field on the left-hand side of an assignment.");
    return false;
  }

  return true;
}

// Set AST_FLAG_CONSUMED for a consume of `term`.
static void flag_consumed(pass_opt_t* opt, ast_t* term)
{
  while(ast_id(term) == TK_DOT)
    term = ast_child(term);

  switch(ast_id(term))
  {
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      ast_setflag((ast_t*)ast_data(term), AST_FLAG_CONSUMED);
      break;

    case TK_THIS:
      ast_setflag(opt->check.frame->method, AST_FLAG_CONSUMED);
      break;

    default: {}
  }
}

static bool refer_consume(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CONSUME);
  AST_GET_CHILDREN(ast, cap, term);
  flag_consumed(opt, term);

  switch(ast_id(term))
  {
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(term);

      if(is_literal_field_def(def))
      {
        if((ast_id(def) == TK_FLET) || (ast_id(def) == TK_EMBED))
        {
          ast_error(opt->check.errors, ast,
            "can't consume a let or embed field");
          return false;
        }

        if(!pair_field_consume(opt, ast, term, def, ast_name(ast_child(term))))
          return false;
      }

      break;
    }

    case TK_THIS:
    {
      // A constructor returns `this`, and it's never iso or trn there.
      if(ast_id(opt->check.frame->method) == TK_NEW)
      {
        ast_error(opt->check.errors, ast,
          "can't consume 'this' in a constructor");
        return false;
      }

      break;
    }

    case TK_DOT:
    {
      AST_GET_CHILDREN(term, left, right);

      ast_t* def = NULL;
      const char* name = NULL;
      bool has_consume_error = false;

      if(ast_id(left) == TK_THIS)
      {
        def = (ast_t*)ast_data(term);
        if(def == NULL)
          return false;

        name = ast_name(right);

        // check it's not a let or embed if it's a this variable
        if((ast_id(def) == TK_FLET) || (ast_id(def) == TK_EMBED))
        {
          ast_error(opt->check.errors, ast,
            "can't consume a let or embed field");
          return false;
        }
      }
      else
      {
        // get fully qualified string identifier without `this`
        // and def of the root object
        name = generate_multi_dot_name(opt, term, &def, true,
          &has_consume_error);

        // defer checking it's not a let or embed if it's not a `this` variable
        // because we don't have the type info available. The expr pass will
        // catch it in the `expr_consume` function.
      }

      if(has_consume_error)
        return false;

      if(def == NULL)
      {
        ast_error(opt->check.errors, ast,
          "cannot consume an unknown field type");
        return false;
      }

      pony_assert(name != NULL);

      if(!pair_field_consume(opt, ast, term, def, name))
        return false;

      break;
    }

    default:
      ast_error(opt->check.errors, ast,
        "consume must take 'this', a local, or a parameter");
      return false;
  }

  return true;
}

static bool refer_local(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast != NULL);
  pony_assert(ast_type(ast) != NULL);

  AST_GET_CHILDREN(ast, id, type);
  pony_assert(type != NULL);

  if(is_name_dontcare(ast_name(id)))
  {
    // Nothing can assign to it or read it later.
    if(!is_assigned_to(opt, ast, false))
    {
      ast_error(opt->check.errors, ast, "can't declare '_' without assigning "
        "to it");
      return false;
    }

    ast_setid(ast, TK_DONTCARE);
    return true;
  }

  if(ast_id(type) == TK_NONE)
  {
    // No type specified, infer it later
    if(!is_assigned_to(opt, ast, false))
    {
      ast_error(opt->check.errors, ast,
        "locals must specify a type or be assigned a value");
      return false;
    }
  }
  else if(ast_id(ast) == TK_LET)
  {
    // Let, check we have a value assigned
    if(!is_assigned_to(opt, ast, false))
    {
      ast_error(opt->check.errors, ast,
        "can't declare a let local without assigning to it");
      return false;
    }
  }

  return true;
}

// expr_match also flags an exhaustive match whose cases all jump away, which
// this can't: the refer pass runs before match exhaustiveness is known.
static bool refer_match(ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_MATCH);
  AST_GET_CHILDREN(ast, expr, cases, else_clause);

  // If all branches jump away with no value, then we do too.
  if(ast_checkflag(cases, AST_FLAG_JUMPS_AWAY) &&
    ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  return true;
}

static bool refer_cases(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CASES);

  if(ast_child(ast) == NULL)
  {
    ast_error(opt->check.errors, ast, "match must have at least one case");
    return false;
  }

  control_flag_jumps_away(ast);
  return true;
}

static bool refer_try(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_TRY) || (ast_id(ast) == TK_TRY_NO_CHECK));
  ast_t* then_clause = ast_childidx(ast, 2);

  if(ast_checkflag(then_clause, AST_FLAG_JUMPS_AWAY))
  {
    ast_error(opt->check.errors, then_clause,
      "then clause always terminates the function");
    return false;
  }

  control_flag_jumps_away(ast);
  return true;
}

static bool refer_break(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_BREAK);

  ast_t* loop_part = frame_loop_part(&opt->check);

  if(loop_part == NULL)
  {
    ast_error(opt->check.errors, ast, "must be in a loop");
    return false;
  }

  ast_t* loop = opt->check.frame->loop;
  bool has_value = ast_id(ast_child(ast)) != TK_NONE;
  bool cond_unreached = repeat_in_unreached_cond(loop, loop_part);

  // A break without a value goes through the else clause instead of giving the
  // loop a value.
  if(!cond_unreached)
    ast_setflag(loop_part,
      has_value ? AST_FLAG_MAY_BREAK_VALUE : AST_FLAG_MAY_BREAK);

  // break is always the last expression in a sequence
  pony_assert(ast_sibling(ast) == NULL);

  ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  return true;
}

static bool refer_continue(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CONTINUE);

  ast_t* loop_part = frame_loop_part(&opt->check);

  if(loop_part == NULL)
  {
    ast_error(opt->check.errors, ast, "must be in a loop");
    return false;
  }

  ast_t* loop = opt->check.frame->loop;
  bool cond_unreached = repeat_in_unreached_cond(loop, loop_part);

  if(!cond_unreached)
    ast_setflag(loop_part, AST_FLAG_MAY_CONTINUE);

  // continue is always the last expression in a sequence
  pony_assert(ast_sibling(ast) == NULL);

  ast_setflag(ast, AST_FLAG_JUMPS_AWAY);
  return true;
}

static bool refer_return(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  pony_assert(ast_id(ast) == TK_RETURN);

  // return is always the last expression in a sequence
  pony_assert(ast_sibling(ast) == NULL);

  ast_setflag(ast, AST_FLAG_JUMPS_AWAY);
  return true;
}

static bool refer_error(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  // error is always the last expression in a sequence
  pony_assert(ast_sibling(ast) == NULL);

  ast_setflag(ast, AST_FLAG_JUMPS_AWAY);
  return true;
}

static bool refer_compile_error(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  // compile_error is always the last expression in a sequence
  pony_assert(ast_sibling(ast) == NULL);

  ast_setflag(ast, AST_FLAG_JUMPS_AWAY);
  return true;
}

static bool refer_lambda_captures(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  ast_unscope(ast);
  return true;
}

static bool refer_lambda_capture(pass_opt_t* opt, ast_t* ast)
{
  const char* name = ast_name(ast_child(ast));
  ast_t* captures = ast_parent(ast);

  if(ast_has_scope(captures) && !is_name_dontcare(name))
  {
    symtab_t* tab = ast_get_symtab(captures);

    if(symtab_find(tab, name, NULL) == NULL)
      symtab_add(tab, name, ast, SYM_DEFINED, opt->strtab);
  }

  return true;
}

// The names of a `for`, a `with` or a `match` case that `decl` is one of, or
// `decl` itself if it's none of those. Their tuples aren't sub-expressions.
static ast_t* bound_names(ast_t* decl)
{
  ast_t* names = decl;
  ast_t* p = ast_parent(decl);

  while((ast_id(p) == TK_TUPLE) ||
    ((ast_id(p) == TK_SEQ) && (ast_childcount(p) == 1)))
  {
    names = p;
    p = ast_parent(p);
  }

  if(ast_child(p) != names)
    return decl;

  switch(ast_id(p))
  {
    case TK_FOR:
    case TK_CASE:
      return names;

    case TK_SEQ:
      // Each binding of a `with` is a sequence of the names and the value.
      p = ast_parent(p);
      return ((ast_id(p) == TK_SEQ) && (ast_id(ast_parent(p)) == TK_WITH) &&
        (ast_child(ast_parent(p)) == p)) ? names : decl;

    default:
      return decl;
  }
}

// The part of a `with` where the local `decl`, declared in its `names` (the
// bindings with their initialisers), is visible. sugar_with (pass/sugar.c)
// evaluates every initialiser before it declares any of the bindings.
static ast_t* with_names_region(ast_t* names, ast_t* decl)
{
  for(ast_t* p = ast_child(names); p != NULL; p = ast_sibling(p))
  {
    ast_t* init = ast_childidx(p, 1);

    if(ast_is_within(decl, init))
      return init;
  }

  return ast_sibling(names);
}

// The part of `init`, a field initialiser or the body of a method or a lambda,
// where the local `decl` is visible. That's the nearest node around `decl` that
// has a scope in the parser's tree or that ends its locals (scope_ends_locals,
// pass/scope.c). A binding of a `for` or a `with` is visible in the body. This
// function sees some of the code before sugar and the scope pass run on it, so
// it has to match what pass/sugar.c does. If a local were visible outside this
// part, a use of it there would become a capture of the outer variable of that
// name. If the part were too large, a valid use of the outer variable would be
// an error. The copies that sugar_case makes of a `match` case's body aren't in
// this part. local_visible_at has the rule for them.
static ast_t* local_region(pass_opt_t* opt, ast_t* init, ast_t* decl)
{
  ast_t* child = bound_names(decl);

  while(child != init)
  {
    ast_t* p = ast_parent(child);

    if(ast_has_scope(p) || scope_ends_locals(opt, p))
      return p;

    switch(ast_id(p))
    {
      case TK_FOR:
        return (child == ast_child(p)) ? ast_childidx(p, 2) : child;

      case TK_WITH:
        return (child == ast_child(p)) ? with_names_region(child, decl) : child;

      case TK_ASSIGN:
        // sugar_update makes an argument of the value in `x(i) = value`.
        if((ast_id(ast_child(p)) == TK_CALL) && (child == ast_childidx(p, 1)))
          return child;

        break;

      default: {}
    }

    child = p;
  }

  return init;
}

// The case before `the_case` in its `match`, if it has no body and so shares
// the body that `the_case` has or gets. NULL otherwise.
static ast_t* previous_sharing_case(ast_t* the_case)
{
  ast_t* prev = ast_previous(the_case);
  return ((prev != NULL) && (ast_id(ast_childidx(prev, 2)) == TK_NONE)) ?
    prev : NULL;
}

// The body that `the_case` has or gets from a later case.
static ast_t* shared_case_body(ast_t* the_case)
{
  ast_t* body = ast_childidx(the_case, 2);

  while((ast_id(body) == TK_NONE) && (ast_sibling(the_case) != NULL))
  {
    the_case = ast_sibling(the_case);
    body = ast_childidx(the_case, 2);
  }

  return body;
}

static bool declares_local_at(pass_opt_t* opt, ast_t* init, ast_t* ast,
  ast_t* site, const char* name, shared_body_t shared);

// Whether the local `decl`, called `name`, is visible at `site`. That's
// anywhere in its local_region, unless the region is a `match` case that shares
// its body with other cases. sugar_case (pass/sugar.c) copies the body into
// each of them. A local of the body is then visible in all of these cases. For
// a local of a pattern or a guard, `shared` says when it counts in the body.
static bool local_visible_at(pass_opt_t* opt, ast_t* init, ast_t* decl,
  ast_t* site, const char* name, shared_body_t shared)
{
  ast_t* region = local_region(opt, init, decl);

  if(ast_id(region) != TK_CASE)
    return ast_is_within(site, region);

  ast_t* body = ast_childidx(region, 2);

  if(ast_is_within(decl, body))
  {
    for(ast_t* c = region; c != NULL; c = previous_sharing_case(c))
    {
      if(ast_is_within(site, c))
        return true;
    }

    return false;
  }

  if(!ast_is_within(site, shared_case_body(region)))
    return ast_is_within(site, region);

  if(shared == SHARED_BODY_ANY_CASE)
    return true;

  // The body is that of a later case. A local of that case with this name
  // decides whether the name counts.
  if(!ast_is_within(site, body))
    return false;

  for(ast_t* c = previous_sharing_case(region); c != NULL;
    c = previous_sharing_case(c))
  {
    if(!declares_local_at(opt, init, c, c, name, shared))
      return false;
  }

  return true;
}

// Whether `ast`, in the field initialiser or the body `init`, declares a local
// or a lambda capture called `name` that may be visible at `site`
// (local_visible_at). A lambda capture is visible in the values of the lambda's
// later captures. Doesn't look in a nested object literal, or in a lambda apart
// from its captures.
static bool declares_local_at(pass_opt_t* opt, ast_t* init, ast_t* ast,
  ast_t* site, const char* name, shared_body_t shared)
{
  switch(ast_id(ast))
  {
    case TK_OBJECT:
      return false;

    case TK_LAMBDA:
    case TK_BARELAMBDA:
      return declares_local_at(opt, init, ast_childidx(ast, 4), site, name,
        shared);

    case TK_LAMBDACAPTURES:
      for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
      {
        if(ast_name(ast_child(c)) == name)
        {
          for(ast_t* later = ast_sibling(c); later != NULL;
            later = ast_sibling(later))
          {
            if(ast_is_within(site, later))
              return true;
          }
        }

        if(declares_local_at(opt, init, ast_childidx(c, 2), site, name,
          shared))
          return true;
      }

      return false;

    case TK_VAR:
    case TK_LET:
    case TK_MATCH_CAPTURE:
      if((ast_name(ast_child(ast)) == name) &&
        local_visible_at(opt, init, ast, site, name, shared))
        return true;

      break;

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(declares_local_at(opt, init, child, site, name, shared))
      return true;
  }

  return false;
}

// Whether the object literal `literal` has a member called `name`: a field
// written before the field `end`, or any field if `end` is NULL, or a method if
// `methods` is true.
static bool literal_member_declares(ast_t* literal, ast_t* end, bool methods,
  const char* name)
{
  bool earlier = true;

  for(ast_t* m = ast_child(ast_childidx(literal, 2)); m != NULL;
    m = ast_sibling(m))
  {
    switch(ast_id(m))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        if(m == end)
          earlier = false;
        else if(earlier && (ast_name(ast_child(m)) == name))
          return true;

        break;

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
        if(methods && (ast_name(ast_childidx(m, 1)) == name))
          return true;

        break;

      default: {}
    }
  }

  return false;
}

static bool literal_inherits_method(ast_t* literal, const char* name)
{
  symtab_t* provided = symtab_new();
  literal_add_provided_method_names(provided, ast_childidx(literal, 1));
  sym_status_t inherited;
  symtab_find(provided, name, &inherited);
  symtab_free(provided);
  return inherited != SYM_NONE;
}

// Whether `name`, used at `site` in the initialiser of `field` of the object
// literal `literal`, may be something the literal declares: an earlier field, a
// local or lambda capture of the initialiser that may be visible at `site` or,
// in an actor literal, a method that the literal declares or inherits.
static bool literal_field_init_declares(pass_opt_t* opt, ast_t* literal,
  ast_t* field, ast_t* site, const char* name, shared_body_t shared)
{
  bool is_actor = object_literal_is_actor(literal);

  if(literal_member_declares(literal, field, is_actor, name))
    return true;

  ast_t* init = ast_childidx(field, 2);

  if(declares_local_at(opt, init, init, site, name, shared))
    return true;

  // An inherited method is visible in the initialiser, as a declared one is.
  return is_actor && literal_inherits_method(literal, name);
}

static bool params_declare(ast_t* params, const char* name)
{
  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    if((ast_id(p) == TK_PARAM) && (ast_name(ast_child(p)) == name))
      return true;
  }

  return false;
}

// Whether `name`, used at `site` in the body of `method` of the object literal
// `literal`, may be something the literal declares: a field, a method that it
// declares or inherits, a parameter, or a local that may be visible at `site`.
static bool literal_method_declares(pass_opt_t* opt, ast_t* literal,
  ast_t* method, ast_t* site, const char* name, shared_body_t shared)
{
  ast_t* body = ast_childidx(method, 7);
  return params_declare(ast_childidx(method, 3), name) ||
    literal_member_declares(literal, NULL, true, name) ||
    declares_local_at(opt, body, body, site, name, shared) ||
    literal_inherits_method(literal, name);
}

// Whether `name`, used at `site` in the body of `lambda`, may be something the
// lambda declares: its method, a parameter, a capture, or a local that may be
// visible at `site`.
static bool lambda_body_declares(pass_opt_t* opt, ast_t* lambda, ast_t* site,
  const char* name, shared_body_t shared)
{
  AST_GET_CHILDREN(lambda, cap, method_id, t_params, params, captures, ret,
    raises, body);

  const char* method_name =
    (ast_id(method_id) == TK_ID) ? ast_name(method_id) : "apply";

  if((strcmp(method_name, name) == 0) || params_declare(params, name))
    return true;

  for(ast_t* c = ast_child(captures); c != NULL; c = ast_sibling(c))
  {
    if(ast_name(ast_child(c)) == name)
      return true;
  }

  return declares_local_at(opt, body, body, site, name, shared);
}

bool literal_declares_at(pass_opt_t* opt, ast_t* site, ast_t* outermost,
  const char* name, shared_body_t shared)
{
  ast_t* child = NULL;

  for(ast_t* p = site; (p != NULL) && (p != outermost);
    child = p, p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_FUN:
      case TK_BE:
      {
        // The literal is still a TK_OBJECT. ast_get finds what the method of
        // one that the expr pass has turned into a class declares.
        ast_t* literal = ast_parent(ast_parent(p));

        if((ast_id(literal) == TK_OBJECT) && (child == ast_childidx(p, 7)) &&
          literal_method_declares(opt, literal, p, site, name, shared))
          return true;

        break;
      }

      case TK_LAMBDA:
        if((child == ast_childidx(p, 7)) &&
          lambda_body_declares(opt, p, site, name, shared))
          return true;

        break;

      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
      {
        ast_t* literal = ast_parent(ast_parent(p));

        if((ast_id(literal) == TK_OBJECT) &&
          literal_field_init_declares(opt, literal, p, site, name, shared))
          return true;

        break;
      }

      default: {}
    }
  }

  return false;
}

// Whether `name`, consumed by `consume` in a field initialiser of the actor
// literal `literal` or of a literal nested in one, is a variable from outside
// `literal`: a local, a parameter, a match capture, a capture of an enclosing
// lambda or a field of the enclosing object.
static bool is_outer_variable_in_field_init(pass_opt_t* opt, ast_t* literal,
  ast_t* consume, const char* name)
{
  if(is_name_dontcare(name) ||
    literal_declares_at(opt, consume, literal, name,
      SHARED_BODY_EVERY_CASE))
    return false;

  ast_t* def = ast_get(literal, name);
  return (def != NULL) && is_capturable_def(def);
}

// Returns the consuming capture of the variable or field path `name` in
// `members`, or NULL.
static ast_t* find_consuming_capture(pass_opt_t* opt, ast_t* members,
  const char* name)
{
  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_has_annotation(m, CONSUMING_CAPTURE_ANNOTATION, opt->strtab) &&
      (ast_nice_name(ast_child(m)) == name))
      return m;
  }

  return NULL;
}

// Add a consuming capture to `literal` for each outer variable, or field path
// from one such as `h.b`, that `ast`, in one of its field initialisers,
// consumes. `last` is the capture added last, so the captures stay in the order
// the consumes are written.
static void add_consuming_captures_in(pass_opt_t* opt, ast_t* literal,
  ast_t* ast, ast_t** last)
{
  switch(ast_id(ast))
  {
    case TK_OBJECT:
      // A nested literal that isn't an actor has its field initialisers run
      // where it is written. One that is an actor has only its consuming
      // captures run there.
      for(ast_t* m = ast_child(ast_childidx(ast, 2)); m != NULL;
        m = ast_sibling(m))
      {
        switch(ast_id(m))
        {
          case TK_FVAR:
          case TK_FLET:
          case TK_EMBED:
            add_consuming_captures_in(opt, literal, ast_childidx(m, 2), last);
            break;

          default: {}
        }
      }

      return;

    case TK_LAMBDA:
    case TK_BARELAMBDA:
      // Only a lambda's capture values run where the lambda is written.
      add_consuming_captures_in(opt, literal, ast_childidx(ast, 4), last);
      return;

    case TK_CONSUME:
    {
      ast_t* term = ast_childidx(ast, 1);
      ast_t* members = ast_childidx(literal, 2);
      ast_t* root;
      const char* path = literal_consume_path(opt, term, &root);

      if(path == NULL)
        break;

      if(!is_outer_variable_in_field_init(opt, literal, ast, ast_name(root)) ||
        (find_consuming_capture(opt, members, path) != NULL))
        return;

      // The capture has a name that the program can't write, so it can't
      // clash with a member of the literal. The consume here has no
      // capability: the one in the initialiser applies its own.
      BUILD(capture, ast,
        NODE(TK_FLET,
          NICE_ID(module_hygienic_id(&opt->check, opt), path)
          NONE
          NODE(TK_SEQ, AST_SCOPE
            NODE(TK_CONSUME,
              NONE
              TREE(ast_dup(term))))
          NONE));

      ast_add_internal_annotation(capture, CONSUMING_CAPTURE_ANNOTATION,
        opt->strtab);
      ast_add_internal_annotation(ast_childidx(capture, 2),
        FIELD_INIT_ANNOTATION, opt->strtab);

      // Fields come before methods, so the captures go first.
      *last = (*last == NULL) ? ast_add(members, capture) :
        ast_add_sibling(*last, capture);

      return;
    }

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    add_consuming_captures_in(opt, literal, child, last);
}

// A field initialiser of an actor literal runs in the actor, but a consume in
// it of an outer variable runs where the literal is written, like the consume
// in an argument to a named actor's constructor. Add a member to the literal
// for each thing consumed (CONSUMING_CAPTURE_ANNOTATION). When the literal
// consumes a variable itself, a field path from it is a path from the parameter
// that holds the variable, so it gets no member.
static void add_consuming_captures(pass_opt_t* opt, ast_t* literal)
{
  ast_t* last = NULL;

  for(ast_t* p = ast_child(ast_childidx(literal, 2)); p != NULL;
    p = ast_sibling(p))
  {
    switch(ast_id(p))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        if(!ast_has_annotation(p, CONSUMING_CAPTURE_ANNOTATION, opt->strtab))
          add_consuming_captures_in(opt, literal, ast_childidx(p, 2), &last);

        break;

      default: {}
    }
  }

  ast_t* members = ast_childidx(literal, 2);
  ast_t* next;

  for(ast_t* m = ast_child(members); m != NULL; m = next)
  {
    next = ast_sibling(m);

    if(!ast_has_annotation(m, CONSUMING_CAPTURE_ANNOTATION, opt->strtab))
      continue;

    ast_t* term = ast_childidx(ast_child(ast_childidx(m, 2)), 1);
    ast_t* root;
    literal_consume_path(opt, term, &root);

    if((ast_id(term) == TK_DOT) &&
      (find_consuming_capture(opt, members, ast_nice_name(root)) != NULL))
      ast_remove(m);
  }
}

static bool check_object_field_init_returns(pass_opt_t* opt, ast_t* ast,
  bool is_actor);

static bool check_object_init_returns_walk(pass_opt_t* opt, ast_t* ast,
  bool is_actor)
{
  if(ast == NULL)
    return true;

  switch(ast_id(ast))
  {
    case TK_RETURN:
      if(is_actor)
      {
        ast_error(opt->check.errors, ast,
          "return must occur in a method body");
        ast_error_continue(opt->check.errors, ast,
          "a field initialiser of an object literal that is an actor runs in "
          "the new actor's constructor");
        return false;
      }

      // Deferred from syntax_return in pass/syntax.c.
      if(ast_childcount(ast_child(ast)) > 0)
      {
        ast_t* method = opt->check.frame->method;

        if((method != NULL) &&
          ((ast_id(method) == TK_BE) || (ast_id(method) == TK_NEW)))
        {
          ast_error(opt->check.errors, ast,
            "A return in a constructor or a behaviour can't return a value");
          return false;
        }
      }

      return true;

    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      return true;

    case TK_LAMBDA:
    case TK_BARELAMBDA:
      return check_object_init_returns_walk(opt, ast_childidx(ast, 4),
        is_actor);

    case TK_OBJECT:
      // refer_object checks nested non-actor literals when it visits them.
      // It skips PASS_REFER on an actor literal's initialisers, so walk
      // nested non-actor field initialisers here.
      if(!is_actor || object_literal_is_actor(ast))
        return true;

      return check_object_field_init_returns(opt, ast, true);

    default:
    {
      bool ok = true;

      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(!check_object_init_returns_walk(opt, child, is_actor))
          ok = false;
      }

      return ok;
    }
  }
}

static bool check_object_field_init_returns(pass_opt_t* opt, ast_t* ast,
  bool is_actor)
{
  bool ok = true;
  ast_t* members = ast_childidx(ast, 2);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    switch(ast_id(m))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        if(!check_object_init_returns_walk(opt, ast_childidx(m, 2), is_actor))
          ok = false;
        break;

      default: {}
    }
  }

  return ok;
}

static bool refer_object(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_OBJECT);
  ast_t* members = ast_childidx(ast, 2);

  bool from_lambda =
    ast_has_annotation(ast, LAMBDA_OBJECT_ANNOTATION, opt->strtab);
  bool ok = true;

  // An actor literal's field initialisers run in the actor's constructors,
  // and the passes run on them there. The literal captures the outer
  // variables they name.
  bool is_actor = object_literal_is_actor(ast);
  bool has_provides = ast_id(ast_childidx(ast, 1)) != TK_NONE;

  if((!is_actor || has_provides) &&
    !check_object_field_init_returns(opt, ast, is_actor))
  {
    if(!is_actor)
      return false;

    ok = false;
  }

  if(!is_actor && has_provides && !scope_object_field_inits(opt, ast))
    return false;

  // Populate `members` progressively for user-written object literals so each
  // field initialiser resolves earlier fields in declaration order. Lambda-made
  // objects already ran PASS_REFER on capture values in TK_LAMBDACAPTURES, and
  // their captures without a value must resolve in the enclosing scope.
  if(!from_lambda && !is_actor)
    ast_scope(members);

  if(is_actor)
    add_consuming_captures(opt, ast);

  // A non-actor literal's field initialiser runs where the literal is written,
  // in the order the fields are written. It has its own scope
  // (scope_field_init in pass/scope.c): the names it declares stay in it. An
  // actor literal's consuming capture is checked the same way.
  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    switch(ast_id(p))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
      {
        // Of an actor literal's members, only a consuming capture runs where
        // the literal is written.
        if(is_actor &&
          !ast_has_annotation(p, CONSUMING_CAPTURE_ANNOTATION, opt->strtab))
          break;

        ast_t* init = ast_childidx(p, 2);

        if(ast_id(init) != TK_NONE)
        {
          // A lambda's capture value went through this pass where the lambda is
          // written. The reference for a capture without a value goes through
          // it here.
          if((pass_id)ast_checkflag(init, AST_FLAG_PASS_MASK) >= PASS_REFER)
          {
            pony_assert(from_lambda);
          }
          else if(!ast_passes_subtree(&init, opt, PASS_REFER))
          {
            ok = false;
          }
        }

        if(!from_lambda && !is_actor)
        {
          const char* fname = ast_name(ast_child(p));

          if(!is_name_dontcare(fname))
          {
            symtab_t* tab = ast_get_symtab(members);

            if(symtab_find(tab, fname, NULL) == NULL)
              symtab_add(tab, fname, p, SYM_DEFINED, opt->strtab);
          }
        }

        break;
      }

      default: {}
    }
  }

  if(!from_lambda && !is_actor)
    ast_unscope(members);

  return ok;
}

ast_result_t pass_pre_refer(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;

  // A provided method is checked where it is written.
  if(is_provided_method(ast, options))
    return AST_IGNORE;

  bool r = true;

  switch(ast_id(ast))
  {
    case TK_CALL:
    case TK_DOT:
    case TK_QUALIFY:
      move_this_parens(ast);
      break;

    case TK_ASSIGN: r = refer_pre_assign(options, ast); break;

    case TK_LAMBDACAPTURES:
      if(!ast_has_annotation(ast_parent(ast), PARTIAL_APP_ANNOTATION,
        options->strtab))
        ast_scope(ast);
      break;

    default: {}
  }

  if(!r)
  {
    pony_assert(errors_get_count(options->check.errors) > 0);
    return AST_ERROR;
  }

  return AST_OK;
}

// Whether `receiver` is a local with a written type or a field of `this`, and
// `method` names a constructor of that type.
static bool receiver_names_constructor(ast_t* receiver, ast_t* method,
  pass_opt_t* opt)
{
  switch(ast_id(receiver))
  {
    case TK_VARREF:
    case TK_LETREF:
    case TK_DOT:
      return refer_def_names_constructor((ast_t*)ast_data(receiver), method,
        opt);

    default:
      return false;
  }
}

// Whether `(receiver)` without its parentheses would be constructor shorthand
// when `receiver` has no value. This doesn't check whether it has one. `ast` is
// the member access, call or type arguments that `(receiver)` is the left side
// of.
static bool parens_prevent_shorthand(pass_opt_t* opt, ast_t* ast,
  ast_t* receiver)
{
  switch(ast_id(ast))
  {
    case TK_DOT:
      return receiver_names_constructor(receiver, ast_childidx(ast, 1), opt);

    case TK_CALL:
    case TK_QUALIFY:
    {
      // `(x)()` and `(x)[A]()` call `apply`.
      ast_t* apply = ast_from_string(ast, "apply", opt->strtab);
      bool shorthand = receiver_names_constructor(receiver, apply, opt);
      ast_free(apply);
      return shorthand;
    }

    default:
      return false;
  }
}

// Remove parentheses that enclose only the receiver of a member access, or
// only what a call or type arguments apply to, so that later checks find it as
// the direct child.
//
// Constructor shorthand doesn't apply through parentheses. So when `x` is a
// local with a written type or a field of `this`, `(x).create()` keeps them,
// and `(x.create)()` becomes `(x).create()`.
//
// Parentheses stay around every kind of expression that the switch doesn't
// list. For two kinds, removing them would change what the program means:
// - A number: `-(128)` is out of range for an I8, and `-128` isn't.
// - A partial application: `(x~m)(1)` looks like a call of `m`, but `x~m(1)`
//   only makes a lambda.
static void remove_receiver_parens(pass_opt_t* opt, ast_t* ast)
{
  ast_t* parens = ast_child(ast);
  ast_t* receiver = inside_parens(parens);

  if(receiver == parens)
    return;

  switch(ast_id(receiver))
  {
    case TK_TYPEREF:
    case TK_THIS:
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
    case TK_DOT:
    case TK_CHAIN:
    case TK_CALL:
    case TK_ARRAY:
      break;

    case TK_QUALIFY:
      if(ast_id(ast_child(receiver)) == TK_TILDE)
        return;
      break;

    default:
      return;
  }

  if(parens_prevent_shorthand(opt, ast, receiver))
    return;

  ast_take(receiver);
  ast_replace(&parens, receiver);

  // `(x.create)()` and `(x.create[A])()`
  ast_t* dot = (ast_id(receiver) == TK_QUALIFY) ?
    ast_child(receiver) : receiver;

  if((ast_id(dot) == TK_DOT) &&
    receiver_names_constructor(ast_child(dot), ast_childidx(dot, 1), opt))
    add_parens(ast_child(dot));
}

ast_result_t pass_refer(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;
  bool r = true;

  switch(ast_id(ast))
  {
    case TK_DOT:
    case TK_CHAIN:
    case TK_TILDE:
    case TK_QUALIFY:
    case TK_CALL:
      remove_receiver_parens(options, ast);
      break;

    default: {}
  }

  switch(ast_id(ast))
  {
    case TK_REFERENCE: r = refer_reference(options, astp); break;
    case TK_DOT:       r = refer_dot(options, ast); break;
    case TK_QUALIFY:   r = refer_qualify(options, ast); break;

    case TK_CONSUME:   r = refer_consume(options, ast); break;

    case TK_VAR:
    case TK_LET:       r = refer_local(options, ast); break;

    case TK_SEQ:
    case TK_IFDEF:
    case TK_IF:
    case TK_IFTYPE_SET:
    case TK_WHILE:
    case TK_REPEAT:
    case TK_DISPOSING_BLOCK:
                       control_flag_jumps_away(ast); break;
    case TK_MATCH:     r = refer_match(ast); break;
    case TK_CASES:     r = refer_cases(options, ast); break;
    case TK_TRY_NO_CHECK:
    case TK_TRY:       r = refer_try(options, ast); break;
    case TK_BREAK:     r = refer_break(options, ast); break;
    case TK_CONTINUE:  r = refer_continue(options, ast); break;
    case TK_RETURN:    r = refer_return(options, ast); break;
    case TK_ERROR:     r = refer_error(options, ast); break;
    case TK_COMPILE_ERROR:
                       r = refer_compile_error(options, ast); break;
    case TK_LAMBDACAPTURES:
                       r = refer_lambda_captures(options, ast); break;
    case TK_LAMBDACAPTURE:
                       r = refer_lambda_capture(options, ast); break;
    case TK_OBJECT:    r = refer_object(options, ast); break;

    default: {}
  }

  if(!r)
  {
    pony_assert(errors_get_count(options->check.errors) > 0);
    return AST_ERROR;
  }

  return AST_OK;
}
