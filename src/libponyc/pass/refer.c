#include "refer.h"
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
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <inttypes.h>
#include <stdio.h>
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

static bool is_field_def(ast_t* def)
{
  if(def == NULL)
    return false;

  token_id id = ast_id(def);
  return (id == TK_FVAR) || (id == TK_FLET) || (id == TK_EMBED);
}

static bool is_enclosing_this_field(ast_t* def)
{
  return is_field_def(def) && !is_literal_field_def(def);
}

// Status-only symtab keys in PASS_REFER occupy five disjoint namespaces:
//   1. "<name>"                  — bare local/param/field/enclosing-this status
//   2. "this.<field>[.<path>]"   — enclosing `this` field (or path rooted at
//                                  one) inside a field init
//   3. "<root>.<path>"           — multi-dot path outside a field init, or
//                                  rooted at an enclosing local/param
//   4. "@<hexptr>.<name>"        — disambiguated bare variable (in snapshots,
//                                  `then_consume_t`, or shadowing sibling
//                                  scopes inside a field init)
//   5. "@<hexptr>.<root>.<path>" — disambiguated multi-dot path (rooted at a
//                                  literal field/capture or field-init local,
//                                  or carried across a shadowing sibling scope)
// `@<hexptr>` keys are only consulted within a single PASS_REFER traversal
// before any `ast_dup_closed` re-run. Branch consolidation relies on
// pre-seeding `"this.<field>"` and multi-dot keys on ancestor scopes.
#define THIS_FIELD_STATUS_PREFIX "this."
#define THIS_FIELD_STATUS_PREFIX_LEN 5

typedef enum
{
  REFER_KEY_BARE,
  REFER_KEY_THIS_FIELD,
  REFER_KEY_SCOPED_BARE,
  REFER_KEY_SCOPED_MULTI_DOT,
  REFER_KEY_MULTI_DOT
} refer_key_kind_t;

static bool is_this_field_key(const char* name)
{
  return strncmp(name, THIS_FIELD_STATUS_PREFIX,
    THIS_FIELD_STATUS_PREFIX_LEN) == 0;
}

static bool is_scoped_key(const char* name)
{
  return (name[0] == '@') && (strchr(name, '.') != NULL);
}

static refer_key_kind_t classify_status_key(const char* name)
{
  if(is_this_field_key(name))
    return REFER_KEY_THIS_FIELD;

  if(name[0] == '@')
  {
    const char* dot = strchr(name, '.');

    if(dot != NULL)
      return (strchr(dot + 1, '.') != NULL) ?
        REFER_KEY_SCOPED_MULTI_DOT : REFER_KEY_SCOPED_BARE;
  }

  if(strchr(name, '.') != NULL)
    return REFER_KEY_MULTI_DOT;

  return REFER_KEY_BARE;
}

static const char* this_field_name(strtable_t* strtab, const char* key)
{
  pony_assert(is_this_field_key(key));
  return stringtab(strtab, key + THIS_FIELD_STATUS_PREFIX_LEN);
}

static const char* this_field_status_key(pass_opt_t* opt, const char* name)
{
  size_t len = strlen(name);
  size_t buf_size = len + THIS_FIELD_STATUS_PREFIX_LEN + 1;
  char* buf = (char*)ponyint_pool_alloc_size(buf_size);
  memcpy(buf, THIS_FIELD_STATUS_PREFIX, THIS_FIELD_STATUS_PREFIX_LEN);
  memcpy(buf + THIS_FIELD_STATUS_PREFIX_LEN, name, len + 1);
  return stringtab_consume(opt->strtab, buf, buf_size);
}

static const char* multi_dot_root_name(pass_opt_t* opt,
  const char* dotted_name)
{
  const char* dot = strchr(dotted_name, '.');

  if(dot == NULL)
    return stringtab(opt->strtab, dotted_name);

  return stringtab_len(opt->strtab, dotted_name,
    (size_t)(dot - dotted_name));
}

static const char* scoped_multi_dot_path(const char* key)
{
  pony_assert(is_scoped_key(key));
  return strchr(key, '.') + 1;
}

static bool is_scoped_multi_dot_root(pass_opt_t* opt, ast_t* root_def)
{
  if(root_def == NULL)
    return false;

  if(is_literal_field_def(root_def))
    return true;

  for(ast_t* p = root_def; p != NULL; p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_NEW:
      case TK_FUN:
      case TK_BE:
        return false;

      case TK_SEQ:
        if(ast_has_annotation(p, FIELD_INIT_ANNOTATION, opt->strtab))
          return true;
        break;

      default: {}
    }
  }

  return false;
}

static const char* multi_dot_scoped_key(pass_opt_t* opt, const char* name,
  ast_t* root_def)
{
  char prefix[32];
  int plen = snprintf(prefix, sizeof(prefix), "@%" PRIxPTR ".",
    (uintptr_t)root_def);
  pony_assert((plen > 0) && ((size_t)plen < sizeof(prefix)));
  size_t nlen = strlen(name);
  size_t buf_size = (size_t)plen + nlen + 1;
  char* buf = (char*)ponyint_pool_alloc_size(buf_size);
  memcpy(buf, prefix, (size_t)plen);
  memcpy(buf + plen, name, nlen + 1);
  return stringtab_consume(opt->strtab, buf, buf_size);
}

static ast_t* find_scoped_root_def(pass_opt_t* opt, ast_t* scope,
  const char* scoped_key)
{
  const char* path = scoped_multi_dot_path(scoped_key);
  const char* root = multi_dot_root_name(opt, path);

  for(ast_t* s = scope; s != NULL; s = ast_parent(s))
  {
    if(ast_has_scope(s))
    {
      ast_t* def = symtab_find(ast_get_symtab(s), root, NULL);

      if((def != NULL) && (multi_dot_scoped_key(opt, path, def) == scoped_key))
        return def;
    }

    switch(ast_id(s))
    {
      case TK_NEW:
      case TK_FUN:
      case TK_BE:
        return NULL;

      default: {}
    }
  }

  return NULL;
}

static bool is_scoped_multi_dot_visible(pass_opt_t* opt, ast_t* scope,
  const char* scoped_key)
{
  return find_scoped_root_def(opt, scope, scoped_key) != NULL;
}

static bool is_def_in_ancestor_scope(ast_t* scope, const char* root,
  ast_t* root_def)
{
  if(root_def == NULL)
    return false;

  for(ast_t* s = scope; s != NULL; s = ast_parent(s))
  {
    if(ast_has_scope(s) && (symtab_find(ast_get_symtab(s), root, NULL) ==
      root_def))
      return true;

    switch(ast_id(s))
    {
      case TK_NEW:
      case TK_FUN:
      case TK_BE:
        return false;

      default: {}
    }
  }

  return false;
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

static ast_t* outer_enclosing_literal_parent(pass_opt_t* opt, ast_t* ast)
{
  ast_t* outermost = NULL;

  for(ast_t* p = ast; p != NULL; p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_NEW:
      case TK_FUN:
      case TK_BE:
        return (outermost != NULL) ? ast_parent(outermost) : ast;

      case TK_OBJECT:
      case TK_LAMBDA:
      case TK_BARELAMBDA:
        outermost = p;
        break;

      case TK_SEQ:
        if(ast_has_annotation(p, FIELD_INIT_ANNOTATION, opt->strtab) ||
          ast_has_annotation(p, LITERAL_FIELDS_ANNOTATION, opt->strtab))
          outermost = p;
        break;

      default: {}
    }
  }

  return (outermost != NULL) ? ast_parent(outermost) : ast;
}

static sym_status_t outer_this_field_status(pass_opt_t* opt, ast_t* ast,
  const char* this_key)
{
  sym_status_t status = SYM_NONE;
  ast_get(ast, this_key, &status);

  if(status != SYM_NONE)
    return status;

  ast_t* outer = outer_enclosing_literal_parent(opt, ast);

  if(outer != NULL)
    ast_get(outer, this_field_name(opt->strtab, this_key), &status);

  return status;
}

static sym_status_t get_this_field_status(pass_opt_t* opt, ast_t* ast,
  const char* name)
{
  sym_status_t status = SYM_NONE;

  if(!in_field_init(opt, ast))
  {
    ast_get(ast, name, &status);
    return status;
  }

  const char* key = this_field_status_key(opt, name);
  return outer_this_field_status(opt, ast, key);
}

static void seed_field_init_ancestors(pass_opt_t* opt, ast_t* ast,
  const char* key, const char* name)
{
  if(ast == NULL)
    return;

  switch(ast_id(ast))
  {
    case TK_NEW:
    case TK_FUN:
    case TK_BE:
      return;

    default:
      break;
  }

  // Seed outer FIELD_INIT_ANNOTATION scopes before inner ones so each scope's
  // pre-branch status is populated for ast_consolidate_branches.
  seed_field_init_ancestors(opt, ast_parent(ast), key, name);

  if((ast_id(ast) == TK_SEQ) &&
    ast_has_annotation(ast, FIELD_INIT_ANNOTATION, opt->strtab))
  {
    sym_status_t existing = SYM_NONE;
    symtab_find(ast_get_symtab(ast), key, &existing);

    if(existing == SYM_NONE)
    {
      sym_status_t before =
        get_this_field_status(opt, ast_parent(ast), name);

      if((before == SYM_NONE) && (strchr(name, '.') != NULL))
        before = SYM_DEFINED;

      if(before != SYM_NONE)
        symtab_set_status(ast_get_symtab(ast), key, before);
    }
  }
}

static void seed_multi_dot_root_scope(ast_t* root_def, const char* key)
{
  if(root_def == NULL)
    return;

  for(ast_t* s = ast_parent(root_def); s != NULL; s = ast_parent(s))
  {
    if(ast_has_scope(s))
    {
      sym_status_t existing = SYM_NONE;
      symtab_find(ast_get_symtab(s), key, &existing);

      if(existing == SYM_NONE)
        symtab_set_status(ast_get_symtab(s), key, SYM_DEFINED);

      return;
    }
  }
}

static void seed_and_set_this_field_status(pass_opt_t* opt, ast_t* ast,
  const char* name, sym_status_t status)
{
  if(!in_field_init(opt, ast))
  {
    if((strchr(name, '.') != NULL) && (opt->check.frame->method != NULL) &&
      ast_has_scope(opt->check.frame->method))
    {
      sym_status_t existing = SYM_NONE;
      symtab_find(ast_get_symtab(opt->check.frame->method), name, &existing);

      if(existing == SYM_NONE)
        symtab_set_status(ast_get_symtab(opt->check.frame->method), name,
          SYM_DEFINED);
    }

    ast_setstatus(ast, name, status);
    return;
  }

  const char* key = this_field_status_key(opt, name);
  seed_field_init_ancestors(opt, ast, key, name);
  ast_setstatus(ast, key, status);
}

static sym_status_t get_multi_dot_status(pass_opt_t* opt, ast_t* ast,
  const char* name, ast_t* root_def)
{
  if(is_enclosing_this_field(root_def))
    return get_this_field_status(opt, ast, name);

  sym_status_t status = SYM_NONE;

  if(is_scoped_multi_dot_root(opt, root_def))
  {
    ast_get(ast, multi_dot_scoped_key(opt, name, root_def), &status);
    return status;
  }

  ast_get(ast, name, &status);
  return status;
}

static void set_multi_dot_status(pass_opt_t* opt, ast_t* ast,
  const char* name, ast_t* root_def, sym_status_t status)
{
  if(is_enclosing_this_field(root_def))
  {
    seed_and_set_this_field_status(opt, ast, name, status);
  }
  else if(is_scoped_multi_dot_root(opt, root_def))
  {
    const char* key = multi_dot_scoped_key(opt, name, root_def);
    seed_multi_dot_root_scope(root_def, key);
    ast_setstatus(ast, key, status);
  }
  else
  {
    seed_multi_dot_root_scope(root_def, name);
    ast_setstatus(ast, name, status);
  }
}

static bool is_this_incomplete(pass_opt_t* opt, ast_t* ast)
{
  // If we're in a default field initialiser, we're incomplete by definition.
  if(opt->check.frame->method == NULL)
    return true;

  // If we're not in a constructor, we're complete by definition.
  if(ast_id(opt->check.frame->method) != TK_NEW)
    return false;

  // Check if all fields have been marked as defined.
  ast_t* members = ast_childidx(opt->check.frame->type, 4);
  ast_t* member = ast_child(members);

  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_FLET:
      case TK_FVAR:
      case TK_EMBED:
      {
        ast_t* id = ast_child(member);
        sym_status_t status = get_this_field_status(opt, ast, ast_name(id));

        if(status != SYM_DEFINED)
          return true;

        break;
      }

      default: {}
    }

    member = ast_sibling(member);
  }

  return false;
}


// This function generates the fully qualified string (without the `this`) for a
// reference (i.e. `a.b.c.d.e`) and ensures it is part of the compiler
// `stringtab`. It is used to generate this fully qualified string for the field
// being consumed for tracking its `consume`d status via the ast `symtab`. It is
// also used to generate the fully qualified string to ensure that same field is
// being assigned to as part of the same expression as the consume. Lastly, it
// is used to get the definition for the type based on the `ast_data` to ensure
// at some point the field is tied to a real type even if we haven't quite fully
// determined the type of each field/subfield reference yet.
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

bool refer_def_names_constructor(ast_t* def, ast_t* method)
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
          typedefn = ast_get(def, ast_name(id), NULL);
        }
        else
        {
          ast_t* mod = ast_get(def, ast_name(pkg), NULL);

          if((mod != NULL) && (ast_id(mod) == TK_MODULE))
            typedefn = ast_get(mod, ast_name(id), NULL);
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

      if(typedefn == NULL)
      {
        if(unfolded != NULL)
          ast_free_unattached(unfolded);
        return false;
      }

      // For type aliases, unfold to get the concrete type definition.
      if(ast_id(typeref) == TK_TYPEALIASREF)
      {
        unfolded = typealias_unfold(typeref);

        if((unfolded == NULL) || (ast_id(unfolded) != TK_NOMINAL) ||
          (ast_data(unfolded) == NULL))
        {
          if(unfolded != NULL)
            ast_free_unattached(unfolded);

          return false;
        }

        typedefn = (ast_t*)ast_data(unfolded);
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

      ast_t* find = ast_get(typedefn, ast_name(method), NULL);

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
static bool is_constructed_from(ast_t* ast)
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

  return refer_def_names_constructor(def, right);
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

static bool check_not_assigning_in_own_initialiser(pass_opt_t* opt, ast_t* ast,
  ast_t* def)
{
  ast_t* init_rhs = local_initialiser_rhs(def);

  if((init_rhs != NULL) && ast_is_within(ast, init_rhs))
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

    if(ast_get(ast, try_name, NULL) != NULL)
      return try_name;
  }
  else
  {
    // Try with a leading underscore
    char* buf = (char*)ponyint_pool_alloc_size(name_len + 2);
    buf[0] = '_';
    memcpy(buf + 1, name, name_len + 1);
    const char* try_name = stringtab_consume(opt->strtab, buf, name_len + 2);

    if(ast_get(ast, try_name, NULL) != NULL)
      return try_name;
  }

  // Try with a different case (without crossing type/value boundary)
  ast_t* case_ast = ast_get_case(ast, name, NULL, opt->strtab);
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

      if(ast_get(ast, try_name, NULL) != NULL)
        return try_name;
    }
  }

  // Give up
  return NULL;
}

static bool refer_this(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_THIS);

  // The flag only changes the wording of a hint that expr adds to a type
  // error. The variable-state walker in verify/shortcircuit.c reports a use of
  // a consumed `this`.
  sym_status_t status;
  ast_get(ast, stringtab(opt->strtab, "this"), &status);

  if(sym_status_is_consumed(status))
    ast_setflag(ast, AST_FLAG_MAYBE_CONSUMED);

  // Mark the this reference as incomplete if not all fields are defined yet.
  if(is_this_incomplete(opt, ast))
    ast_setflag(ast, AST_FLAG_INCOMPLETE);

  return true;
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

  // A name in a trait's text that means a type, a package or a type parameter
  // was bound where the trait was written; a copy of that text keeps it.
  sym_status_t status = SYM_DEFINED;
  ast_t* def = (ast_t*)ast_data(ast);
  if(def == NULL)
    def = ast_get(ast, name, &status);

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
      return refer_this(opt, self) && refer_dot(opt, ast);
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

      // The flag only changes the wording of a hint that expr adds to a type
      // error. The variable-state walker in verify/shortcircuit.c reports a
      // read of a consumed parameter.
      if(sym_status_is_consumed(status))
        ast_setflag(ast, AST_FLAG_MAYBE_CONSUMED);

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
        is_constructed_from(ast))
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

      // The flag only changes the wording of a hint that expr adds to a type
      // error. The variable-state walker in verify/shortcircuit.c reports a
      // read of a consumed local or match capture.
      if(sym_status_is_consumed(status))
        ast_setflag(ast, AST_FLAG_MAYBE_CONSUMED);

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
  ast_t* module = (ast_t*)ast_data(left);
  if(module == NULL)
    module = ast_get(left, module_name, NULL);

  if(module == NULL)
  {
    ast_error(opt->check.errors, right, "can't access module '%s'",
      module_name);
    return false;
  }

  pony_assert(ast_id(module) == TK_MODULE);
  const char* type_name = ast_name(right);
  ast_t* def = ast_get(module, type_name, NULL);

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
    def = ast_get(opt->check.frame->type, name, NULL);
  else
    def = ast_get(ast, name, NULL);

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

static bool is_status_uncertain(pass_opt_t* opt, const char* name);

static lvalue_t assign_multi_dot(pass_opt_t* opt, ast_t* assign_ast,
  ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_DOT);

  // get fully qualified string identifier without `this`
  ast_t* root_def = NULL;
  const char* name = generate_multi_dot_name(opt, ast, &root_def, false, NULL);

  if(name == NULL)
    return LVALUE;

  sym_status_t status = get_multi_dot_status(opt, ast, name, root_def);

  if((status != SYM_DEFINED) && (status != SYM_NONE) &&
    !is_status_uncertain(opt, name))
    ast_setflag(assign_ast, AST_FLAG_NO_PREVIOUS_VALUE);

  switch(status)
  {
    case SYM_UNDEFINED:
      set_multi_dot_status(opt, ast, name, root_def, SYM_DEFINED);
      return LVALUE;

    case SYM_DEFINED:
      return LVALUE;

    // The variable-state walker in verify/shortcircuit.c reports a consumed
    // target whose value is used.
    case SYM_CONSUMED:
    case SYM_CONSUMED_SAME_EXPR:
    case SYM_UNDEFINED_CONSUMED:
    case SYM_UNDEFINED_CONSUMED_SAME_EXPR:
      set_multi_dot_status(opt, ast, name, root_def, SYM_DEFINED);
      return LVALUE;

    case SYM_NONE:
      pony_assert(ast_id(ast) == TK_DOT);
      return LVALUE;

    default: {}
  }

  pony_assert(0);
  return NOT_LVALUE;
}

static lvalue_t assign_id(pass_opt_t* opt, ast_t* assign_ast, ast_t* ast,
  bool is_this_field)
{
  pony_assert(ast_id(ast) == TK_ID);
  const char* name = ast_name(ast);
  sym_status_t status;

  if(is_this_field)
    status = get_this_field_status(opt, ast, name);
  else
    ast_get(ast, name, &status);

  if((status != SYM_DEFINED) && !is_status_uncertain(opt, name))
    ast_setflag(assign_ast, AST_FLAG_NO_PREVIOUS_VALUE);

  switch(status)
  {
    case SYM_UNDEFINED:
      if(is_this_field)
        seed_and_set_this_field_status(opt, ast, name, SYM_DEFINED);
      else
        ast_setstatus(ast, name, SYM_DEFINED);
      return LVALUE;

    case SYM_DEFINED:
      return LVALUE;

    // The variable-state walker in verify/shortcircuit.c reports a consumed
    // target whose value is used.
    case SYM_CONSUMED:
    case SYM_CONSUMED_SAME_EXPR:
    case SYM_UNDEFINED_CONSUMED:
    case SYM_UNDEFINED_CONSUMED_SAME_EXPR:
      if(is_this_field)
        seed_and_set_this_field_status(opt, ast, name, SYM_DEFINED);
      else
        ast_setstatus(ast, name, SYM_DEFINED);

      return LVALUE;

    default: {}
  }

  pony_assert(0);
  return NOT_LVALUE;
}

static bool refer_seq(pass_opt_t* opt, ast_t* ast);

static ast_t* unwrap_single_seq(ast_t* ast)
{
  while((ast_id(ast) == TK_SEQ) && (ast_childcount(ast) == 1))
    ast = ast_child(ast);

  return ast;
}

static lvalue_t is_lvalue(pass_opt_t* opt, ast_t* assign_ast, ast_t* ast,
  bool need_value)
{
  switch(ast_id(ast))
  {
    case TK_DONTCARE:
    case TK_DONTCAREREF:
      ast_setflag(assign_ast, AST_FLAG_NO_PREVIOUS_VALUE);

      // Can only assign to it if we don't need the value.
      return need_value ? NOT_LVALUE : LVALUE;

    case TK_VAR:
    case TK_LET:
      ast_setflag(assign_ast, AST_FLAG_NO_PREVIOUS_VALUE);
      return assign_id(opt, assign_ast, ast_child(ast), false);

    case TK_VARREF:
    {
      ast_t* def = (ast_t*)ast_data(ast);

      if(!check_not_assigning_in_own_initialiser(opt, ast, def))
        return ERR_LVALUE;

      ast_t* id = ast_child(ast);
      return assign_id(opt, assign_ast, id, false);
    }

    case TK_LETREF:
    {
      ast_t* def = (ast_t*)ast_data(ast);

      if(!check_not_assigning_in_own_initialiser(opt, ast, def))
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
      AST_GET_CHILDREN(ast, left, right);

      switch(ast_id(left))
      {
        case TK_THIS:
        {
          ast_t* def = (ast_t*)ast_data(ast);

          if(def == NULL)
            return NOT_LVALUE;

          switch(ast_id(def))
          {
            case TK_FVAR:
            case TK_FLET:
            case TK_EMBED:
              return assign_id(opt, assign_ast, right, true) ?
                LVALUE : NOT_LVALUE;
            default:
              return NOT_LVALUE;
          }
        }
        case TK_VARREF:
        case TK_LETREF:
        case TK_PARAMREF:
        case TK_DOT:
        {
          return assign_multi_dot(opt, assign_ast, ast);
        }
        default: {}
      }

      return LVALUE;
    }

    case TK_SEQ:
    {
      // A sequence is an lvalue if it has a single child that is an lvalue.
      // This is used because the components of a tuple are sequences.
      ast_t* child = ast_child(ast);

      if(ast_sibling(child) != NULL)
        return NOT_LVALUE;

      return is_lvalue(opt, assign_ast, child, need_value);
    }

    default: {}
  }

  return NOT_LVALUE;
}

static bool refer_pre_call(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CALL);
  AST_GET_CHILDREN(ast, lhs, positional, named, question);
  pony_assert(ast_id(named) != TK_ARGORDER);

  // Call evaluation order must match verify/shortcircuit.c (sc_walk_call) and
  // codegen/gencall.c (gen_call_maybe_narrow and special_case_operator):
  // infix binary operators evaluate the receiver before the right operand;
  // all other calls evaluate arguments before the receiver. If these disagree,
  // codegen can read a variable before it is assigned or after it is consumed.
  if(ast_has_annotation(ast, INFIX_BINOP_ANNOTATION, opt->strtab))
  {
    pony_assert(ast_id(named) == TK_NONE);

    if(!ast_passes_subtree(&lhs, opt, PASS_REFER) ||
      !ast_passes_subtree(&positional, opt, PASS_REFER))
      return false;

    return true;
  }

  // Run the args before the receiver, so that symbol status tracking
  // will see things like consumes in the args first.
  if(!ast_passes_subtree(&positional, opt, PASS_REFER) ||
    !ast_passes_subtree(&named, opt, PASS_REFER))
    return false;

  return true;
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

    if(!refer_seq(opt, *nodep))
      ok = false;

    ast_pass_record(*nodep, PASS_REFER);
    return ok;
  }

  bool ok = ast_passes_subtree(nodep, opt, PASS_REFER);
  ast_t* node = *nodep;

  switch(is_lvalue(opt, assign_ast, node, need_value))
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
          ast_t* def = ast_get(receiver, ast_name(ast_child(receiver)), NULL);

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

  // Check the right side before left-hand targets, and targets left to right,
  // matching verify/shortcircuit.c (sc_walk, TK_ASSIGN) and
  // codegen/genoperator.c (assign_tuple); diverging breaks consume and
  // definite-assignment tracking.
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
      return ast_get(opt->check.frame->type,
        ast_name(ast_sibling(base)), NULL);

    case TK_REFERENCE:
      return ast_get(base, ast_name(ast_child(base)), NULL);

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

      ast_t* lhs_def = ast_get(ast, lhs_name, NULL);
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

        return ast_get(opt->check.frame->type, name, NULL) == term_def;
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

static bool refer_consume(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CONSUME);
  AST_GET_CHILDREN(ast, cap, term);

  const char* name = NULL;
  bool use_this_field_key = false;
  ast_t* multi_dot_def = NULL;

  switch(ast_id(term))
  {
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
    {
      ast_t* id = ast_child(term);
      ast_t* def = (ast_t*)ast_data(term);
      name = ast_name(id);

      if(is_literal_field_def(def))
      {
        if((ast_id(def) == TK_FLET) || (ast_id(def) == TK_EMBED))
        {
          ast_error(opt->check.errors, ast,
            "can't consume a let or embed field");
          return false;
        }

        if(!pair_field_consume(opt, ast, term, def, name))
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

      name = stringtab(opt->strtab, "this");
      break;
    }

    case TK_DOT:
    {
      AST_GET_CHILDREN(term, left, right);

      ast_t* def = NULL;
      bool has_consume_error = false;

      if(ast_id(left) == TK_THIS)
      {
        def = (ast_t*)ast_data(term);
        if(def == NULL)
          return false;

        name = ast_name(right);
        use_this_field_key = true;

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
        name = generate_multi_dot_name(opt, term, &def, true, &has_consume_error);
        multi_dot_def = def;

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

  if(multi_dot_def != NULL)
    set_multi_dot_status(opt, ast, name, multi_dot_def, SYM_CONSUMED);
  else if(use_this_field_key)
    seed_and_set_this_field_status(opt, ast, name, SYM_CONSUMED);
  else
    ast_setstatus(ast, name, SYM_CONSUMED);

  return true;
}

static bool refer_pre_new(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  pony_assert(ast_id(ast) == TK_NEW);

  // Set all fields to undefined at the start of this scope.
  ast_t* members = ast_parent(ast);

  if(ast_id(members) == TK_METHODGROUP)
    members = ast_parent(members);

  ast_t* member = ast_child(members);
  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
      {
        // Mark this field as SYM_UNDEFINED.
        AST_GET_CHILDREN(member, id, type, expr);
        ast_setstatus(ast, ast_name(id), SYM_UNDEFINED);
        break;
      }

      default: {}
    }

    member = ast_sibling(member);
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

// Merge statuses from two paths: undefined if either is, with the higher
// consume level. SYM_NONE means a path records no status for a name.
static sym_status_t status_worse(sym_status_t a, sym_status_t b)
{
  if(a == SYM_NONE)
    return b;

  if(b == SYM_NONE)
    return a;

  bool undefined = sym_status_is_undefined(a) || sym_status_is_undefined(b);
  sym_consume_level_t cons_a = sym_status_consume_level(a);
  sym_consume_level_t cons_b = sym_status_consume_level(b);
  return sym_status_make(undefined, (cons_a > cons_b) ? cons_a : cons_b);
}

// Status after a `then` clause runs on a path with status `before`. A
// non-consuming `then` overrides `before` only on unconditional assignment
// (`SYM_DEFINED`). A consuming `then` returns `then_end`, clearing the
// undefined state of a consumed `then_end` when `before` is already assigned.
static sym_status_t status_after_then(sym_status_t then_end,
  sym_status_t before, bool consumed_in_then)
{
  if(!consumed_in_then)
    return (then_end == SYM_DEFINED) ? SYM_DEFINED : before;

  if(before == SYM_NONE)
    return then_end;

  if(sym_status_is_consumed(then_end))
    return sym_status_make(
      sym_status_is_undefined(before) && sym_status_is_undefined(then_end),
      sym_status_consume_level(then_end));

  return then_end;
}

typedef enum
{
  POINT_ERROR,
  POINT_JUMP
} point_kind_t;

// The canonical key of a variable or field that a `then` clause consumes.
typedef struct then_consume_t
{
  const char* name;
  struct then_consume_t* next;
} then_consume_t;

// An error point, or a break whose loop takes its statuses (refer_break), with
// the statuses on its path. The snapshot holds canonical keys (as documented at
// `canonical_key_for_sym`) from the point out to the method, paired with each
// key's root definition. A `then` clause that the path runs changes the
// snapshot when the refer pass leaves that `try`.
typedef struct refer_point_t
{
  ast_t* point;
  point_kind_t kind;
  symtab_t* snapshot;

  struct refer_point_t* next;
} refer_point_t;

// The records for one method. The method's post-visit frees them.
struct refer_points_t
{
  refer_point_t* head;
  // Statically unreached TK_REPEAT and TK_TRY/TK_TRY_NO_CHECK else clauses.
  astlist_t* unreached_clauses;

  // Variables and fields that can have a worse status here than they have in
  // the variable-state walker in verify/shortcircuit.c.
  strlist_t* uncertain;

  // Whether any of them can.
  bool all_uncertain;
};

// Where a record enters a `try`: its `else` clause or its `then` clause.
typedef enum
{
  ENTER_ELSE,
  ENTER_THEN
} enter_kind_t;

// A list of records on a `try` or a loop, kept in ast_data. The list holds
// pointers to records that the method owns.
typedef struct point_list_t
{
  refer_point_t* rec;
  enter_kind_t kind;
  struct point_list_t* next;
} point_list_t;

static void list_push(ast_t* node, refer_point_t* rec, enter_kind_t kind)
{
  point_list_t* entry = POOL_ALLOC(point_list_t);
  entry->rec = rec;
  entry->kind = kind;
  entry->next = (point_list_t*)ast_data(node);
  ast_setdata(node, entry);
}

// The list on `node`, in the order the records were added.
static point_list_t* list_take(ast_t* node)
{
  point_list_t* list = (point_list_t*)ast_data(node);
  point_list_t* reversed = NULL;
  ast_setdata(node, NULL);

  while(list != NULL)
  {
    point_list_t* next = list->next;
    list->next = reversed;
    reversed = list;
    list = next;
  }

  return reversed;
}

static void list_free(point_list_t* list)
{
  while(list != NULL)
  {
    point_list_t* next = list->next;
    POOL_FREE(point_list_t, list);
    list = next;
  }
}

static refer_points_t* points_new()
{
  refer_points_t* points = POOL_ALLOC(refer_points_t);
  points->head = NULL;
  points->unreached_clauses = NULL;
  points->uncertain = NULL;
  points->all_uncertain = false;
  return points;
}

static void points_free(refer_points_t* points)
{
  refer_point_t* rec = points->head;

  while(rec != NULL)
  {
    refer_point_t* next = rec->next;
    symtab_free(rec->snapshot);
    POOL_FREE(refer_point_t, rec);
    rec = next;
  }

  astlist_free(points->unreached_clauses);
  strlist_free(points->uncertain);
  POOL_FREE(refer_points_t, points);
}

// The name in a status key, without what says where the name belongs.
static const char* status_key_name(pass_opt_t* opt, const char* key)
{
  if(is_this_field_key(key))
    return this_field_name(opt->strtab, key);

  if(is_scoped_key(key))
    return stringtab(opt->strtab, scoped_multi_dot_path(key));

  return key;
}

// Records that the statuses set in `scope` may not be right after it.
static void add_uncertain_statuses(pass_opt_t* opt, ast_t* scope)
{
  refer_points_t* points = opt->check.frame->refer_points;

  if((points == NULL) || !ast_has_scope(scope))
    return;

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(ast_get_symtab(scope), &i)) != NULL)
  {
    if((sym->def != NULL) || (sym->status == SYM_NONE))
      continue;

    const char* name = status_key_name(opt, sym->name);

    if(strlist_find(points->uncertain, name) == NULL)
      points->uncertain = strlist_push(points->uncertain, name);
  }
}

static bool is_status_uncertain(pass_opt_t* opt, const char* name)
{
  refer_points_t* points = opt->check.frame->refer_points;
  return (points == NULL) || points->all_uncertain ||
    (strlist_find(points->uncertain, name) != NULL);
}

// Canonical key used inside `refer_point_t.snapshot` and `then_consume_t`:
//   - Enclosing `this` fields (and paths rooted at them):
//     "this.<field>[.<path>]" with root_def = enclosing class field AST.
//   - Literal fields/captures, field-init locals, and paths rooted at them:
//     "@<hexptr>.<name>[.<path>]" with root_def = variable AST.
//   - Other multi-dot paths: "<root>.<path>" with root_def = root AST.
//   - Other bare names and "this": "<name>" with root_def = AST (or NULL).
static const char* canonical_key_for_def(pass_opt_t* opt, const char* name,
  ast_t* root_def)
{
  if(is_enclosing_this_field(root_def))
    return this_field_status_key(opt, name);

  if(is_scoped_multi_dot_root(opt, root_def))
    return multi_dot_scoped_key(opt, name, root_def);

  return name;
}

static const char* canonical_key_for_sym(pass_opt_t* opt, ast_t* scope,
  const char* sym_name, ast_t** out_root_def)
{
  switch(classify_status_key(sym_name))
  {
    case REFER_KEY_THIS_FIELD:
    {
      const char* fname = this_field_name(opt->strtab, sym_name);
      const char* root = multi_dot_root_name(opt, fname);
      *out_root_def = (opt->check.frame->type != NULL) ?
        ast_get(opt->check.frame->type, root, NULL) : NULL;
      return sym_name;
    }

    case REFER_KEY_SCOPED_BARE:
    case REFER_KEY_SCOPED_MULTI_DOT:
    {
      ast_t* def = find_scoped_root_def(opt, scope, sym_name);
      *out_root_def = def;

      if(def != NULL)
        return canonical_key_for_def(opt,
          stringtab(opt->strtab, scoped_multi_dot_path(sym_name)), def);

      return sym_name;
    }

    case REFER_KEY_MULTI_DOT:
    case REFER_KEY_BARE:
    {
      const char* root = multi_dot_root_name(opt, sym_name);
      ast_t* def = ast_get(scope, root, NULL);
      *out_root_def = def;
      return canonical_key_for_def(opt, sym_name, def);
    }
  }

  pony_assert(0);
  *out_root_def = NULL;
  return sym_name;
}

static const char* scope_key_for_canonical(pass_opt_t* opt, ast_t* scope,
  const char* key, ast_t* root_def)
{
  switch(classify_status_key(key))
  {
    case REFER_KEY_THIS_FIELD:
      return in_field_init(opt, scope) ? key :
        this_field_name(opt->strtab, key);

    case REFER_KEY_SCOPED_MULTI_DOT:
      return key;

    case REFER_KEY_SCOPED_BARE:
    {
      const char* bare = stringtab(opt->strtab, scoped_multi_dot_path(key));

      if((root_def != NULL) && (ast_get(scope, bare, NULL) != root_def))
        return key;

      return bare;
    }

    case REFER_KEY_MULTI_DOT:
    {
      const char* root = multi_dot_root_name(opt, key);

      if((root_def != NULL) && (ast_get(scope, root, NULL) != root_def))
        return multi_dot_scoped_key(opt, key, root_def);

      return key;
    }

    case REFER_KEY_BARE:
      if(key == stringtab(opt->strtab, "this"))
        return key;

      if((root_def != NULL) && (ast_get(scope, key, NULL) != root_def))
        return multi_dot_scoped_key(opt, key, root_def);

      return key;
  }

  pony_assert(0);
  return key;
}

static bool canonical_applies_at(pass_opt_t* opt, ast_t* scope,
  const char* key, ast_t* snap_def)
{
  switch(classify_status_key(key))
  {
    case REFER_KEY_THIS_FIELD:
    {
      if(opt->check.frame->type == NULL)
        return false;

      const char* fname = this_field_name(opt->strtab, key);
      const char* root = multi_dot_root_name(opt, fname);
      return ast_get(opt->check.frame->type, root, NULL) == snap_def;
    }

    case REFER_KEY_SCOPED_BARE:
    case REFER_KEY_SCOPED_MULTI_DOT:
      return (snap_def != NULL) ?
        is_def_in_ancestor_scope(scope,
          multi_dot_root_name(opt, scoped_multi_dot_path(key)), snap_def) :
        is_scoped_multi_dot_visible(opt, scope, key);

    case REFER_KEY_MULTI_DOT:
      return is_def_in_ancestor_scope(scope, multi_dot_root_name(opt, key),
        snap_def);

    case REFER_KEY_BARE:
      if(key == stringtab(opt->strtab, "this"))
        return true;

      return is_def_in_ancestor_scope(scope, key, snap_def);
  }

  pony_assert(0);
  return false;
}

static sym_status_t status_at_scope(pass_opt_t* opt, ast_t* scope,
  const char* key, ast_t* root_def)
{
  refer_key_kind_t kind = classify_status_key(key);

  if(kind == REFER_KEY_THIS_FIELD)
    return get_this_field_status(opt, scope, this_field_name(opt->strtab, key));

  if((kind == REFER_KEY_BARE) && (key == stringtab(opt->strtab, "this")))
  {
    sym_status_t status = SYM_NONE;
    ast_get(scope, key, &status);
    return status;
  }

  const char* path = ((kind == REFER_KEY_SCOPED_BARE) ||
    (kind == REFER_KEY_SCOPED_MULTI_DOT)) ? scoped_multi_dot_path(key) : key;
  const char* root = multi_dot_root_name(opt, path);
  const char* scoped_key = (root_def != NULL) ?
    multi_dot_scoped_key(opt, path, root_def) :
    (((kind == REFER_KEY_SCOPED_BARE) || (kind == REFER_KEY_SCOPED_MULTI_DOT)) ?
      key : NULL);
  const char* unscoped_key = (kind == REFER_KEY_SCOPED_MULTI_DOT) ?
    key : ((kind == REFER_KEY_SCOPED_BARE) ? root : key);

  for(ast_t* s = scope; s != NULL; s = ast_parent(s))
  {
    if(ast_has_scope(s))
    {
      if(ast_get(s, root, NULL) == root_def)
      {
        sym_status_t status = SYM_NONE;
        ast_get(s, unscoped_key, &status);
        return status;
      }

      if(scoped_key != NULL)
      {
        sym_status_t status = SYM_NONE;
        symtab_find(ast_get_symtab(s), scoped_key, &status);

        if(status != SYM_NONE)
          return status;
      }
    }

    switch(ast_id(s))
    {
      case TK_NEW:
      case TK_FUN:
      case TK_BE:
        return SYM_NONE;

      default: {}
    }
  }

  return SYM_NONE;
}

static void set_status_at_scope(pass_opt_t* opt, ast_t* scope,
  const char* key, ast_t* root_def, sym_status_t status)
{
  if(classify_status_key(key) == REFER_KEY_THIS_FIELD)
  {
    seed_and_set_this_field_status(opt, scope,
      this_field_name(opt->strtab, key), status);
    return;
  }

  ast_setstatus(scope, scope_key_for_canonical(opt, scope, key, root_def),
    status);
}

// Shadowing-aware wrappers around ast_inheritstatus / ast_inheritbranch /
// ast_consolidate_branches so field-init scopes carrying `@<hexptr>.<name>`
// outer-variable statuses never overwrite shadowing sibling locals and unwrap
// cleanly when leaving the shadowing scope.
static void refer_inherit_status(pass_opt_t* opt, ast_t* dst, ast_t* src)
{
  if(!in_field_init(opt, dst) && !in_field_init(opt, src))
  {
    ast_inheritstatus(dst, src);
    return;
  }

  while((dst != NULL) && !ast_has_scope(dst))
    dst = ast_parent(dst);

  if((dst == NULL) || !ast_has_scope(src))
    return;

  symtab_t* src_tab = ast_get_symtab(src);
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(src_tab, &i)) != NULL)
  {
    if((sym->def != NULL) || (sym->status == SYM_NONE))
      continue;

    ast_t* rdef = NULL;
    const char* key = canonical_key_for_sym(opt, src, sym->name, &rdef);

    if(!canonical_applies_at(opt, dst, key, rdef))
      continue;

    set_status_at_scope(opt, dst, key, rdef, sym->status);
  }
}

static void refer_inherit_branch(pass_opt_t* opt, ast_t* dst, ast_t* src)
{
  if(!in_field_init(opt, dst) && !in_field_init(opt, src))
  {
    ast_inheritbranch(dst, src);
    return;
  }

  pony_assert(ast_has_scope(dst));
  pony_assert(ast_has_scope(src));

  symtab_t* dst_tab = ast_get_symtab(dst);
  symtab_t* src_tab = ast_get_symtab(src);
  bool dst_in_init = in_field_init(opt, dst);
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(src_tab, &i)) != NULL)
  {
    if((sym->def != NULL) || (sym->status == SYM_NONE))
      continue;

    ast_t* rdef = NULL;
    const char* key = canonical_key_for_sym(opt, src, sym->name, &rdef);

    if(!canonical_applies_at(opt, dst, key, rdef))
      continue;

    const char* dst_key = scope_key_for_canonical(opt, dst, key, rdef);

    if(dst_in_init && (classify_status_key(key) == REFER_KEY_THIS_FIELD))
      seed_field_init_ancestors(opt, dst, dst_key,
        this_field_name(opt->strtab, key));

    symtab_merge_branch_status(dst_tab, dst_key, sym->status);
  }
}

static void refer_consolidate_branches(pass_opt_t* opt, ast_t* ast,
  size_t count)
{
  if(!in_field_init(opt, ast))
  {
    ast_consolidate_branches(ast, count);
    return;
  }

  pony_assert(ast_has_scope(ast));
  symtab_t* tab = ast_get_symtab(ast);
  ast_t* parent = ast_parent(ast);
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(tab, &i)) != NULL)
  {
    if(!sym_status_is_undefined(sym->status))
      continue;

    sym_status_t status = SYM_NONE;

    if(sym->def == NULL)
    {
      ast_t* rdef = NULL;
      const char* key = canonical_key_for_sym(opt, ast, sym->name, &rdef);
      status = status_at_scope(opt, parent, key, rdef);
    }

    symtab_consolidate_branch(sym, count, status);
  }
}

// The status of canonical `key` at `target` on the path of `rec`. The
// snapshot's status applies when `target` sees the same variable: a name
// declared between the point and `target` isn't visible there, and a later
// declaration can reuse it. Otherwise the status is the one at `target`.
static sym_status_t status_on_path(pass_opt_t* opt, refer_point_t* rec,
  ast_t* target, const char* key, ast_t* root_def, bool* applies)
{
  sym_status_t status = SYM_NONE;
  ast_t* def = symtab_find(rec->snapshot, key, &status);

  if((status != SYM_NONE) && canonical_applies_at(opt, target, key, def))
  {
    if(applies != NULL)
      *applies = true;

    return status;
  }

  return status_at_scope(opt, target, key, root_def);
}

// The statuses at `point`, by canonical key. The caller owns the result.
static symtab_t* path_statuses(pass_opt_t* opt, ast_t* point)
{
  symtab_t* snapshot = symtab_new();
  bool done = false;

  for(ast_t* node = point; (node != NULL) && !done; node = ast_parent(node))
  {
    symtab_t* symtab = ast_get_symtab(node);

    if(symtab != NULL)
    {
      size_t i = HASHMAP_BEGIN;
      symbol_t* sym;

      while((sym = symtab_next(symtab, &i)) != NULL)
      {
        if(sym->status == SYM_NONE)
          continue;

        ast_t* root_def = NULL;
        const char* key = canonical_key_for_sym(opt, node, sym->name,
          &root_def);

        sym_status_t existing = SYM_NONE;
        symtab_find(snapshot, key, &existing);

        if(existing != SYM_NONE)
          continue;

        sym_status_t status = status_at_scope(opt, node, key, root_def);

        if(status == SYM_NONE)
          continue;

        symtab_set_status_def(snapshot, key, root_def, status);
      }
    }

    switch(ast_id(node))
    {
      case TK_NEW:
      case TK_BE:
      case TK_FUN:
        done = true;
        break;

      default: {}
    }
  }

  return snapshot;
}

// Record the statuses at `point`. Returns NULL when nothing records points:
// the expr pass runs the refer pass again on subtrees it builds, and the main
// refer pass has already recorded the points in them.
static refer_point_t* record_point(pass_opt_t* opt, ast_t* point,
  point_kind_t kind)
{
  refer_points_t* points = opt->check.frame->refer_points;

  if(points == NULL)
    return NULL;

  refer_point_t* rec = POOL_ALLOC(refer_point_t);
  rec->point = point;
  rec->kind = kind;
  rec->snapshot = path_statuses(opt, point);
  rec->next = points->head;
  points->head = rec;
  return rec;
}

static bool visible_after_loop(pass_opt_t* opt, ast_t* loop,
  const char* key, ast_t* rdef)
{
  return canonical_applies_at(opt, ast_parent(loop), key, rdef);
}

// Raise each status in `target` to the worst on the paths of the loop's
// recorded breaks: those without a value run the else clause, those with one
// leave the loop.
static void apply_break_statuses(pass_opt_t* opt, ast_t* loop, ast_t* target,
  bool with_value)
{
  // When updating post-loop statuses on `loop` itself, skip locals declared in
  // `loop`: they end with `loop`.
  for(point_list_t* p = (point_list_t*)ast_data(loop); p != NULL;
    p = p->next)
  {
    refer_point_t* rec = p->rec;

    if((ast_id(ast_child(rec->point)) != TK_NONE) != with_value)
      continue;

    size_t i = HASHMAP_BEGIN;
    symbol_t* sym;

    while((sym = symtab_next(rec->snapshot, &i)) != NULL)
    {
      if((target == loop) &&
        !visible_after_loop(opt, loop, sym->name, sym->def))
        continue;

      bool applies = false;
      sym_status_t at_break = status_on_path(opt, rec, target, sym->name,
        sym->def, &applies);

      if(!applies)
        continue;

      sym_status_t current = status_at_scope(opt, target, sym->name, sym->def);
      sym_status_t merged = status_worse(current, at_break);

      if(merged != current)
        set_status_at_scope(opt, target, sym->name, sym->def, merged);
    }
  }
}

// Set each status in `target` to the worst on the paths of the loop's
// recorded breaks: those without a value run the else clause, those with one
// leave the loop. This is for a `target` that only those breaks reach.
static void set_break_statuses(pass_opt_t* opt, ast_t* loop, ast_t* target,
  bool with_value)
{
  symtab_t* names = symtab_new();

  for(point_list_t* p = (point_list_t*)ast_data(loop); p != NULL;
    p = p->next)
  {
    if((ast_id(ast_child(p->rec->point)) != TK_NONE) != with_value)
      continue;

    size_t i = HASHMAP_BEGIN;
    symbol_t* sym;

    while((sym = symtab_next(p->rec->snapshot, &i)) != NULL)
      symtab_set_status_def(names, sym->name, sym->def, SYM_DEFINED);
  }

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(names, &i)) != NULL)
  {
    if((target == loop) &&
      !visible_after_loop(opt, loop, sym->name, sym->def))
      continue;

    bool applies = false;
    sym_status_t worst = SYM_NONE;

    for(point_list_t* p = (point_list_t*)ast_data(loop); p != NULL;
      p = p->next)
    {
      if((ast_id(ast_child(p->rec->point)) != TK_NONE) != with_value)
        continue;

      worst = status_worse(worst,
        status_on_path(opt, p->rec, target, sym->name, sym->def, &applies));
    }

    if(applies && (worst != SYM_NONE))
      set_status_at_scope(opt, target, sym->name, sym->def, worst);
  }

  symtab_free(names);
}

// A break with a value in the condition or the body leaves the loop directly,
// with the statuses at the break. When `only_exits` says that no other path
// leaves the loop, the statuses after it are the worst at those breaks.
// Otherwise the breaks only raise the merged statuses.
static void value_break_statuses(pass_opt_t* opt, ast_t* loop, ast_t* cond,
  ast_t* body, bool only_exits)
{
  if(!ast_checkflag(cond, AST_FLAG_MAY_BREAK_VALUE) &&
    !ast_checkflag(body, AST_FLAG_MAY_BREAK_VALUE))
    return;

  if(only_exits)
    set_break_statuses(opt, loop, loop, true);
  else
    apply_break_statuses(opt, loop, loop, true);
}

// Whether a break without a value is recorded on `loop`.
static bool loop_breaks_without_value(ast_t* loop)
{
  for(point_list_t* p = (point_list_t*)ast_data(loop); p != NULL;
    p = p->next)
  {
    if(ast_id(ast_child(p->rec->point)) == TK_NONE)
      return true;
  }

  return false;
}

static void free_loop_break_statuses(ast_t* loop)
{
  list_free((point_list_t*)ast_data(loop));
  ast_setdata(loop, NULL);
}

// The `try` that an error raised in `from` reaches next, or NULL if it leaves
// the method. An error in a body enters the `else` clause. An error in an
// `else` clause enters the `then` clause. An error in a `then` clause leaves
// that `try`.
static ast_t* error_target(ast_t* from, enter_kind_t* kind)
{
  ast_t* last = from;

  for(ast_t* parent = ast_parent(from); parent != NULL;
    parent = ast_parent(parent))
  {
    switch(ast_id(parent))
    {
      case TK_TRY:
      case TK_TRY_NO_CHECK:
      {
        AST_GET_CHILDREN(parent, body, else_clause);

        if(last == body)
        {
          *kind = ENTER_ELSE;
          return parent;
        }

        if(last == else_clause)
        {
          *kind = ENTER_THEN;
          return parent;
        }

        break;
      }

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
        return NULL;

      default: {}
    }

    last = parent;
  }

  return NULL;
}

static void record_error_point(pass_opt_t* opt, ast_t* ast)
{
  enter_kind_t kind;
  ast_t* target = error_target(ast, &kind);

  if(target == NULL)
    return;

  refer_point_t* rec = record_point(opt, ast, POINT_ERROR);

  if(rec != NULL)
    list_push(target, rec, kind);
}

static void add_scope_canonical_names(pass_opt_t* opt, symtab_t* names,
  ast_t* scope)
{
  symtab_t* from = ast_get_symtab(scope);
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(from, &i)) != NULL)
  {
    if((sym->status != SYM_NONE) && (sym->def == NULL))
    {
      ast_t* rdef = NULL;
      const char* key = canonical_key_for_sym(opt, scope, sym->name, &rdef);
      symtab_set_status_def(names, key, rdef, SYM_DEFINED);
    }
  }
}

static void add_snapshot_names(symtab_t* names, symtab_t* from)
{
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(from, &i)) != NULL)
  {
    if(sym->status != SYM_NONE)
      symtab_set_status_def(names, sym->name, sym->def, SYM_DEFINED);
  }
}

// The paths that reach a point: the ends of the clauses that fall through to
// it, and the records of one kind in a list.
typedef struct paths_t
{
  ast_t* ends[2];
  size_t end_count;
  point_list_t* list;
  enter_kind_t kind;
} paths_t;

// Set in `dst` each status at `x` that the paths change: the worst status over
// the paths, for each name visible at `x`. When `dst` is `x`'s own symtab,
// keys are written in `x`'s scope namespace (using `@<root_def>.<name>` if `x`
// shadows `root_def`); otherwise canonical `(key, root_def)` entries are
// written directly into `dst`.
static void merge_paths(pass_opt_t* opt, ast_t* x, paths_t* paths,
  symtab_t* dst)
{
  symtab_t* names = symtab_new();

  for(size_t i = 0; i < paths->end_count; i++)
    add_scope_canonical_names(opt, names, paths->ends[i]);

  for(point_list_t* p = paths->list; p != NULL; p = p->next)
  {
    if(p->kind == paths->kind)
      add_snapshot_names(names, p->rec->snapshot);
  }

  bool x_in_field_init = in_field_init(opt, x);
  bool dst_is_x = ast_has_scope(x) && (dst == ast_get_symtab(x));
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(names, &i)) != NULL)
  {
    const char* key = sym->name;
    ast_t* rdef = sym->def;

    if(!canonical_applies_at(opt, x, key, rdef))
      continue;

    sym_status_t at_x = status_at_scope(opt, x, key, rdef);
    sym_status_t worst = SYM_NONE;
    refer_key_kind_t kind = classify_status_key(key);

    for(size_t j = 0; j < paths->end_count; j++)
    {
      ast_t* end = paths->ends[j];
      sym_status_t status = canonical_applies_at(opt, end, key, rdef) ?
        status_at_scope(opt, end, key, rdef) : at_x;
      worst = status_worse(worst, status);
    }

    for(point_list_t* p = paths->list; p != NULL; p = p->next)
    {
      if(p->kind == paths->kind)
        worst = status_worse(worst,
          status_on_path(opt, p->rec, x, key, rdef, NULL));
    }

    if((worst != SYM_NONE) && (worst != at_x))
    {
      if(dst_is_x)
      {
        const char* dst_key = scope_key_for_canonical(opt, x, key, rdef);

        if(x_in_field_init && (kind == REFER_KEY_THIS_FIELD))
          seed_field_init_ancestors(opt, x, dst_key,
            this_field_name(opt->strtab, key));

        symtab_set_status(dst, dst_key, worst);
      }
      else
      {
        symtab_set_status_def(dst, key, rdef, worst);
      }
    }
  }

  symtab_free(names);
}

// The `else` clause of `try_ast` starts with the worst status over the error
// points that reach it.
static void refer_pre_try_else(pass_opt_t* opt, ast_t* try_ast,
  ast_t* else_clause)
{
  paths_t paths = {{NULL, NULL}, 0, (point_list_t*)ast_data(try_ast),
    ENTER_ELSE};
  merge_paths(opt, else_clause, &paths, ast_get_symtab(else_clause));
}

// The paths that enter the `then` clause of `try_ast`: the ends of the body
// and the `else` clause that fall through, the errors from the `else` clause,
// and the recorded breaks (refer_break) that leave the body or the `else`
// clause.
static void refer_pre_try_then(pass_opt_t* opt, ast_t* try_ast,
  ast_t* then_clause)
{
  AST_GET_CHILDREN(try_ast, body, else_clause);
  paths_t paths = {{NULL, NULL}, 0, (point_list_t*)ast_data(try_ast),
    ENTER_THEN};

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
    paths.ends[paths.end_count++] = body;

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
    paths.ends[paths.end_count++] = else_clause;

  merge_paths(opt, then_clause, &paths, ast_get_symtab(then_clause));
}

// Whether any statement in `seq` jumps away. `AST_FLAG_JUMPS_AWAY` on `TK_SEQ`
// reflects only the last child, so it misses a jumping statement followed by a
// trailing `None` (which `fun_defaults` appends to `None`-returning methods).
static bool seq_jumps_away(ast_t* seq)
{
  if(seq == NULL)
    return false;

  if(ast_checkflag(seq, AST_FLAG_JUMPS_AWAY))
    return true;

  if(ast_id(seq) != TK_SEQ)
    return false;

  for(ast_t* child = ast_child(seq); child != NULL; child = ast_sibling(child))
  {
    if(ast_checkflag(child, AST_FLAG_JUMPS_AWAY))
      return true;
  }

  return false;
}

static bool is_unreached_clause(refer_points_t* points, ast_t* node)
{
  for(astlist_t* p = points->unreached_clauses; p != NULL;
    p = astlist_next(p))
  {
    if(astlist_data(p) == node)
      return true;
  }

  return false;
}

static bool jump_is_reachable_in_scope(refer_points_t* points, ast_t* jump,
  ast_t* scope)
{
  ast_t* child = jump;

  while((child != NULL) && (child != scope))
  {
    ast_t* parent = ast_parent(child);

    if(parent == NULL)
      return false;

    switch(ast_id(parent))
    {
      case TK_REPEAT:
      {
        AST_GET_CHILDREN(parent, body, cond, else_clause);
        (void)body;

        if((child == else_clause) && is_unreached_clause(points, else_clause))
          return false;

        if((child == cond) && !repeat_cond_reached(parent))
          return false;

        break;
      }

      case TK_TRY:
      case TK_TRY_NO_CHECK:
      {
        AST_GET_CHILDREN(parent, body, else_clause);
        (void)body;

        if((child == else_clause) && is_unreached_clause(points, else_clause))
          return false;

        break;
      }

      case TK_SEQ:
      {
        for(ast_t* sib = ast_child(parent); (sib != NULL) && (sib != child);
          sib = ast_sibling(sib))
        {
          if(ast_checkflag(sib, AST_FLAG_JUMPS_AWAY))
            return false;
        }
        break;
      }

      case TK_IF:
      case TK_WHILE:
      {
        ast_t* cond = ast_child(parent);

        if((child != cond) && seq_jumps_away(cond))
          return false;
        break;
      }

      default: {}
    }

    child = parent;
  }

  return child == scope;
}

// The rules that set AST_FLAG_JUMPS_AWAY here and in the functions that point
// here are repeated in control_flag_jumps_away (expr/control.c), which applies
// them again after expr_match flags exhaustive matches. Change both together:
// a rule that flags less there leaves an expression without a type, and one
// that flags more reports code that can run as unreachable. The rule for a try
// flags more there on purpose, when nothing reaches its implicit else: this
// pass doesn't look for that.
static bool refer_seq(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_SEQ);

  // If the last expression jumps away with no value, then we do too.
  if(ast_checkflag(ast_childlast(ast), AST_FLAG_JUMPS_AWAY))
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  // Propagate symbol status forward in some cases where control flow branches
  // always precede other branches of the same control flow structure.
  if(ast_has_scope(ast))
  {
    ast_t* parent = ast_parent(ast);

    switch(ast_id(parent))
    {
      case TK_DISPOSING_BLOCK:
      {
        AST_GET_CHILDREN(parent, body, dispose_clause);

        if(body == ast)
        {
          // Push our consumes, but not defines, to the dispose clause. Keep
          // this all-jumping `with` consumes-only propagation in sync with
          // verify/shortcircuit.c (sc_finish_cleanup_frame): diverging drops
          // direct top-level consumes or leaks definitions from `body`.
          refer_inherit_branch(opt, dispose_clause, body);
          refer_consolidate_branches(opt, dispose_clause, 2);
        }
      }
      break;

      case TK_REPEAT:
      {
        AST_GET_CHILDREN(parent, body, cond, else_clause);

        if(body == ast)
        {
          // Push our consumes and our defines to the cond clause.
          refer_inherit_status(opt, cond, body);
        } else if(cond == ast) {
          ast_t* loop = parent;

          if(!ast_checkflag(body, AST_FLAG_MAY_CONTINUE) &&
            !ast_checkflag(cond, AST_FLAG_MAY_CONTINUE) &&
            loop_breaks_without_value(loop))
          {
            // Only valueless breaks reach the else clause, so it starts with
            // the worst of their statuses for each outer name.
            set_break_statuses(opt, loop, else_clause, false);
          } else {
            // Push our consumes, but not defines, to the else clause. This
            // includes the consumes from the body.
            refer_inherit_branch(opt, else_clause, cond);
            refer_consolidate_branches(opt, else_clause, 2);
          }
        }
      }
      break;

      default:
        if(scope_ends_names_only(opt, ast))
          refer_inherit_status(opt, parent, ast);
        break;
    }
  }

  return true;
}

// The rule that sets AST_FLAG_JUMPS_AWAY here is repeated in
// control_flag_jumps_away (expr/control.c); see refer_seq.
static bool refer_if(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_IF) || (ast_id(ast) == TK_IFDEF));
  AST_GET_CHILDREN(ast, cond, left, right);

  size_t branch_count = 0;

  if(!ast_checkflag(left, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    refer_inherit_branch(opt, ast, left);
  }

  if(!ast_checkflag(right, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    refer_inherit_branch(opt, ast, right);
  }

  refer_consolidate_branches(opt, ast, branch_count);

  // If all branches jump away with no value, then we do too.
  if(branch_count == 0)
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  // Push our symbol status to our parent scope, unless this is an `elseif`
  // child of an enclosing `if`/`ifdef`, which merges us via
  // refer_inherit_branch.
  ast_t* parent = ast_parent(ast);

  if(((ast_id(parent) != TK_IF) && (ast_id(parent) != TK_IFDEF)) ||
    (ast_childidx(parent, 2) != ast))
    refer_inherit_status(opt, parent, ast);

  return true;
}

// The rule that sets AST_FLAG_JUMPS_AWAY here is repeated in
// control_flag_jumps_away (expr/control.c); see refer_seq.
static bool refer_iftype(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_IFTYPE_SET);

  AST_GET_CHILDREN(ast, left_clause, right);
  AST_GET_CHILDREN(left_clause, sub, super, left);

  size_t branch_count = 0;

  if(!ast_checkflag(left, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    refer_inherit_branch(opt, ast, left);
  }

  if(!ast_checkflag(right, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    refer_inherit_branch(opt, ast, right);
  }

  refer_consolidate_branches(opt, ast, branch_count);

  // If all branches jump away with no value, then we do too.
  if(branch_count == 0)
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  // Push our symbol status to our parent scope, unless this is an `elseif`
  // child of an enclosing `iftype`, which merges us via refer_inherit_branch.
  ast_t* parent = ast_parent(ast);

  if((ast_id(parent) != TK_IFTYPE_SET) || (ast_childidx(parent, 1) != ast))
    refer_inherit_status(opt, parent, ast);

  return true;
}

// The rule that sets AST_FLAG_JUMPS_AWAY here is repeated in
// control_flag_jumps_away (expr/control.c); see refer_seq.
static bool refer_while_statuses(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_WHILE);
  AST_GET_CHILDREN(ast, cond, body, else_clause);

  size_t branch_count = 0;
  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    refer_inherit_branch(opt, ast, body);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    refer_inherit_branch(opt, ast, else_clause);
  }

  refer_consolidate_branches(opt, ast, branch_count);

  // When the body reaches its end, the loop evaluates the condition and exits
  // directly past the loop on false without running the else clause. Only when
  // both the body and the else clause jump away is every path past the loop a
  // break with a value.
  value_break_statuses(opt, ast, cond, body, branch_count == 0);

  // A break without a value in the condition leaves the loop through the else
  // clause, which started from the break's statuses. Merging the else
  // clause's branch above keeps a defined status over an undefined one, so
  // apply the else clause's statuses that are worse.
  if(ast_checkflag(cond, AST_FLAG_MAY_BREAK) &&
    !ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
  {
    size_t i = HASHMAP_BEGIN;
    symbol_t* sym;

    while((sym = symtab_next(ast_get_symtab(else_clause), &i)) != NULL)
    {
      if((sym->def != NULL) || (sym->status == SYM_NONE))
        continue;

      ast_t* rdef = NULL;
      const char* key = canonical_key_for_sym(opt, else_clause, sym->name,
        &rdef);

      if(!visible_after_loop(opt, ast, key, rdef))
        continue;

      sym_status_t current = status_at_scope(opt, ast, key, rdef);
      sym_status_t merged = status_worse(current, sym->status);

      if(merged != current)
        set_status_at_scope(opt, ast, key, rdef, merged);
    }
  }

  // If all branches jump away with no value, then we do too -- unless the
  // condition or the body contains a break with a value, which gives the loop
  // a value and an exit to the code after it, so control can still resume past
  // the loop.
  if((branch_count == 0) && !ast_checkflag(body, AST_FLAG_MAY_BREAK_VALUE) &&
    !ast_checkflag(cond, AST_FLAG_MAY_BREAK_VALUE))
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  // Push our symbol status to our parent scope.
  refer_inherit_status(opt, ast_parent(ast), ast);

  return true;
}

static bool refer_while(pass_opt_t* opt, ast_t* ast)
{
  bool r = refer_while_statuses(opt, ast);
  free_loop_break_statuses(ast);
  return r;
}

// The rule that sets AST_FLAG_JUMPS_AWAY here is repeated in
// control_flag_jumps_away (expr/control.c); see refer_seq.
static bool refer_repeat_statuses(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_REPEAT);
  AST_GET_CHILDREN(ast, body, cond, else_clause);

  // The statuses that the condition sets aren't pushed to the parent scope.
  add_uncertain_statuses(opt, cond);

  size_t branch_count = 0;
  bool body_falls_through = !ast_checkflag(body, AST_FLAG_JUMPS_AWAY);

  if(body_falls_through)
  {
    branch_count++;
    refer_inherit_branch(opt, ast, body);
  }

  // Variable state follows static reachability. The expr pass rejects a written
  // else that isn't reached.
  bool else_reached = ast_checkflag(body, AST_FLAG_MAY_CONTINUE) ||
    ast_checkflag(cond, AST_FLAG_MAY_CONTINUE) ||
    loop_breaks_without_value(ast);

  if(!else_reached && (opt->check.frame->refer_points != NULL))
  {
    opt->check.frame->refer_points->unreached_clauses =
      astlist_push(opt->check.frame->refer_points->unreached_clauses,
        else_clause);
  }

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY) && else_reached)
  {
    branch_count++;
    refer_inherit_branch(opt, ast, else_clause);
  }

  refer_consolidate_branches(opt, ast, branch_count);

  // When branch_count == 0, only value breaks can exit past the loop.
  value_break_statuses(opt, ast, cond, body, branch_count == 0);

  if((branch_count == 0) && !ast_checkflag(body, AST_FLAG_MAY_BREAK_VALUE) &&
    !ast_checkflag(cond, AST_FLAG_MAY_BREAK_VALUE))
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  // Push our symbol status to our parent scope.
  refer_inherit_status(opt, ast_parent(ast), ast);

  return true;
}

static bool refer_repeat(pass_opt_t* opt, ast_t* ast)
{
  bool r = refer_repeat_statuses(opt, ast);
  free_loop_break_statuses(ast);
  return r;
}

// expr_match also flags an exhaustive match whose cases all jump away, which
// this can't: the refer pass runs before match exhaustiveness is known.
static bool refer_match(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_MATCH);
  AST_GET_CHILDREN(ast, expr, cases, else_clause);

  size_t branch_count = 0;

  if(!ast_checkflag(cases, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    refer_inherit_branch(opt, ast, cases);
  }

  if(ast_id(else_clause) == TK_NONE)
  {
    // The cases might match every value. That isn't known yet. If they do and
    // all of them jump away, nothing after the match is reached, so the
    // statuses here don't count where the paths join.
    branch_count++;
    add_uncertain_statuses(opt, cases);

    if(ast_checkflag(cases, AST_FLAG_JUMPS_AWAY) &&
      (opt->check.frame->refer_points != NULL))
      opt->check.frame->refer_points->all_uncertain = true;
  }
  else if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    refer_inherit_branch(opt, ast, else_clause);
  }

  // If all branches jump away with no value, then we do too.
  if(branch_count == 0)
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  refer_consolidate_branches(opt, ast, branch_count);

  // Push our symbol status to our parent scope.
  refer_inherit_status(opt, ast_parent(ast), ast);

  return true;
}

// The rule that sets AST_FLAG_JUMPS_AWAY here is repeated in
// control_flag_jumps_away (expr/control.c); see refer_seq.
static bool refer_cases(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CASES);
  ast_t* the_case = ast_child(ast);

  if(the_case == NULL)
  {
    ast_error(opt->check.errors, ast, "match must have at least one case");
    return false;
  }

  size_t branch_count = 0;

  while(the_case != NULL)
  {
    AST_GET_CHILDREN(the_case, pattern, guard, body);

    if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
    {
      branch_count++;
      refer_inherit_branch(opt, ast, the_case);
    }

    the_case = ast_sibling(the_case);
  }

  if(branch_count == 0)
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  refer_consolidate_branches(opt, ast, branch_count);

  return true;
}

// Whether a `then` clause is only `None`, such as the one that sugar adds to a
// `try` without one. Running it changes no status.
static bool is_synthetic_then(pass_opt_t* opt, ast_t* then_clause)
{
  ast_t* child = ast_child(then_clause);

  if((child == NULL) || (ast_sibling(child) != NULL))
    return false;

  const char* none = stringtab(opt->strtab, "None");

  switch(ast_id(child))
  {
    case TK_REFERENCE:
      return ast_name(ast_child(child)) == none;

    case TK_TYPEREF:
      return ast_name(ast_childidx(child, 1)) == none;

    default: {}
  }

  return false;
}

// The next `try`, from `from` out, whose `then` clause `jump` runs and can
// change a status.
static ast_t* next_crossed_try(pass_opt_t* opt, ast_t* jump, ast_t* from)
{
  for(ast_t* block = ast_jump_next_cleanup(jump, from); block != NULL;
    block = ast_jump_next_cleanup(jump, block))
  {
    if((ast_id(block) != TK_DISPOSING_BLOCK) &&
      !is_synthetic_then(opt, ast_childidx(block, 2)))
      return block;
  }

  return NULL;
}

// Record the statuses on the path of `jump`, a break, for `loop`, which takes
// them when the `then` clauses that the jump crosses have changed them.
static void record_jump(pass_opt_t* opt, ast_t* jump, ast_t* loop)
{
  refer_point_t* rec = record_point(opt, jump, POINT_JUMP);

  if(rec == NULL)
    return;

  list_push(loop, rec, ENTER_THEN);
  ast_t* first = next_crossed_try(opt, jump, jump);

  if(first != NULL)
    list_push(first, rec, ENTER_THEN);
}

// The canonical key that a consume gives a status, or NULL if it targets a
// variable declared within `then_clause`.
static const char* consume_name(pass_opt_t* opt, ast_t* consume,
  ast_t* then_clause)
{
  AST_GET_CHILDREN(consume, cap, term);

  switch(ast_id(term))
  {
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(term);
      if((def != NULL) && ast_is_within(def, then_clause))
        return NULL;

      return canonical_key_for_def(opt, ast_name(ast_child(term)), def);
    }

    case TK_THIS:
      return stringtab(opt->strtab, "this");

    case TK_DOT:
    {
      AST_GET_CHILDREN(term, left, right);

      if(ast_id(left) == TK_THIS)
        return this_field_status_key(opt, ast_name(right));

      ast_t* def = NULL;
      const char* name = generate_multi_dot_name(opt, term, &def, false, NULL);

      if((name == NULL) || ((def != NULL) && ast_is_within(def, then_clause)))
        return NULL;

      return canonical_key_for_def(opt, name, def);
    }

    default: {}
  }

  return NULL;
}

static void then_consumes_free(then_consume_t* list)
{
  while(list != NULL)
  {
    then_consume_t* next = list->next;
    POOL_FREE(then_consume_t, list);
    list = next;
  }
}

static then_consume_t* then_consume_push(then_consume_t* list,
  const char* name)
{
  then_consume_t* c = POOL_ALLOC(then_consume_t);
  c->name = name;
  c->next = list;
  return c;
}

// Collect the consumes that run when `ast` runs. An object literal's methods
// and a lambda's body run later; its field initialisers and capture values
// run in place, except an actor literal's field initialisers, which run in
// the actor. An actor literal's consuming captures run in place.
static void collect_consumes(pass_opt_t* opt, ast_t* ast, ast_t* then_clause,
  then_consume_t** list)
{
  switch(ast_id(ast))
  {
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      return;

    case TK_OBJECT:
      if(object_literal_is_actor(ast))
      {
        for(ast_t* m = ast_child(ast_childidx(ast, 2)); m != NULL;
          m = ast_sibling(m))
        {
          if(ast_has_annotation(m, CONSUMING_CAPTURE_ANNOTATION, opt->strtab))
            collect_consumes(opt, m, then_clause, list);
        }

        return;
      }

      break;

    case TK_CONSUME:
    {
      const char* name = consume_name(opt, ast, then_clause);

      if(name != NULL)
        *list = then_consume_push(*list, name);

      return;
    }

    default: {}
  }

  bool lambda = (ast_id(ast) == TK_LAMBDA) || (ast_id(ast) == TK_BARELAMBDA);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!lambda || !ast_checkflag(child, AST_FLAG_PRESERVE))
      collect_consumes(opt, child, then_clause, list);
  }
}

static bool then_consumes(then_consume_t* list, const char* name)
{
  for(; list != NULL; list = list->next)
  {
    if(list->name == name)
      return true;
  }

  return false;
}

// Whether a status at the end of `then_clause` is for a variable declared
// outside it.
static bool then_end_applies(pass_opt_t* opt, ast_t* then_clause,
  symbol_t* sym)
{
  if((sym->def != NULL) || (sym->status == SYM_NONE))
    return false;

  switch(classify_status_key(sym->name))
  {
    case REFER_KEY_THIS_FIELD:
      return true;

    case REFER_KEY_SCOPED_BARE:
    case REFER_KEY_SCOPED_MULTI_DOT:
      return is_scoped_multi_dot_visible(opt, ast_parent(then_clause),
        sym->name);

    case REFER_KEY_MULTI_DOT:
    case REFER_KEY_BARE:
    {
      ast_t* def = ast_get(then_clause,
        multi_dot_root_name(opt, sym->name), NULL);
      return (def == NULL) || !ast_is_within(def, then_clause);
    }
  }

  pony_assert(0);
  return false;
}

// Apply `try_ast`'s `then` clause to the path statuses in `rec`.
static void pass_through_then(pass_opt_t* opt, refer_point_t* rec,
  ast_t* try_ast, then_consume_t* consumes)
{
  ast_t* then_clause = ast_childidx(try_ast, 2);
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(ast_get_symtab(then_clause), &i)) != NULL)
  {
    if(!then_end_applies(opt, then_clause, sym))
      continue;

    ast_t* root_def = NULL;
    const char* key = canonical_key_for_sym(opt, then_clause, sym->name,
      &root_def);

    sym_status_t on_path = SYM_NONE;
    ast_t* def = symtab_find(rec->snapshot, key, &on_path);
    bool found = on_path != SYM_NONE;

    if(found && !canonical_applies_at(opt, then_clause, key, def))
      continue;

    sym_status_t at_end = sym->status;
    bool consumed = then_consumes(consumes, key);

    if(consumed)
    {
      sym_status_t after = status_after_then(at_end, on_path, true);

      if(found)
        symtab_set_status(rec->snapshot, key, after);
      else
        symtab_set_status_def(rec->snapshot, key, root_def, after);
    } else if(found) {
      symtab_set_status(rec->snapshot, key,
        status_after_then(at_end, on_path, false));
    }
  }
}

// Send each record that leaves `try_ast` through its `then` clause on to the
// next `try` it reaches.
static void forward_points(pass_opt_t* opt, ast_t* try_ast,
  then_consume_t* consumes)
{
  point_list_t* list = list_take(try_ast);

  for(point_list_t* p = list; p != NULL; p = p->next)
  {
    if(p->kind != ENTER_THEN)
      continue;

    refer_point_t* rec = p->rec;
    pass_through_then(opt, rec, try_ast, consumes);

    if(rec->kind == POINT_ERROR)
    {
      enter_kind_t kind;
      ast_t* target = error_target(try_ast, &kind);

      if(target != NULL)
        list_push(target, rec, kind);
    } else {
      ast_t* next = next_crossed_try(opt, rec->point, try_ast);

      if(next != NULL)
        list_push(next, rec, ENTER_THEN);
    }
  }

  list_free(list);
}

// After the `try`, a name has the status from the ends of the body and the
// `else` clause that fall through, passed through the `then` clause. When all
// branches jump away, jumping paths carry crossed `then` effects to their
// targets rather than into `parent`. Keep in sync with verify/shortcircuit.c
// (sc_finish_cleanup_frame): diverging leaks jump consumes or definitions past
// an all-jumping `try`.
// The rule that sets AST_FLAG_JUMPS_AWAY here is repeated in
// control_flag_jumps_away (expr/control.c); see refer_seq.
static bool refer_try_statuses(pass_opt_t* opt, ast_t* ast,
  then_consume_t* consumes)
{
  pony_assert((ast_id(ast) == TK_TRY) || (ast_id(ast) == TK_TRY_NO_CHECK));
  AST_GET_CHILDREN(ast, body, else_clause, then_clause);

  if(ast_checkflag(then_clause, AST_FLAG_JUMPS_AWAY))
  {
    ast_error(opt->check.errors, then_clause,
      "then clause always terminates the function");
    return false;
  }

  ast_t* parent = ast_parent(ast);
  paths_t paths = {{NULL, NULL}, 0, NULL, ENTER_THEN};

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
    paths.ends[paths.end_count++] = body;

  if(!ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY))
    paths.ends[paths.end_count++] = else_clause;

  // If all branches jump away with no value, then we do too.
  if(paths.end_count == 0)
  {
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);
    return true;
  }

  symtab_t* ends = symtab_new();
  merge_paths(opt, parent, &paths, ends);

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(ast_get_symtab(then_clause), &i)) != NULL)
  {
    if(!then_end_applies(opt, then_clause, sym))
      continue;

    ast_t* rdef = NULL;
    const char* key = canonical_key_for_sym(opt, then_clause, sym->name, &rdef);
    sym_status_t before = SYM_NONE;
    symtab_find(ends, key, &before);

    if(before == SYM_NONE)
      before = status_at_scope(opt, parent, key, rdef);
    else
      symtab_set_status(ends, key, SYM_NONE);

    sym_status_t after = status_after_then(sym->status, before,
      then_consumes(consumes, key));

    sym_status_t current = status_at_scope(opt, parent, key, rdef);

    if((after != SYM_NONE) && (after != current))
      set_status_at_scope(opt, parent, key, rdef, after);
  }

  i = HASHMAP_BEGIN;

  while((sym = symtab_next(ends, &i)) != NULL)
  {
    if(sym->status != SYM_NONE)
      set_status_at_scope(opt, parent, sym->name, sym->def, sym->status);
  }

  symtab_free(ends);
  return true;
}

static bool refer_try(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, body, else_clause, then_clause);
  refer_points_t* points = opt->check.frame->refer_points;

  if((points != NULL) && (ast_id(else_clause) != TK_NONE))
  {
    bool else_reached = false;

    for(point_list_t* p = (point_list_t*)ast_data(ast); p != NULL;
      p = p->next)
    {
      if((p->kind == ENTER_ELSE) &&
        jump_is_reachable_in_scope(points, p->rec->point, body))
      {
        else_reached = true;
        break;
      }
    }

    if(!else_reached)
      points->unreached_clauses =
        astlist_push(points->unreached_clauses, else_clause);
  }

  then_consume_t* consumes = NULL;
  collect_consumes(opt, then_clause, then_clause, &consumes);

  bool r = refer_try_statuses(opt, ast, consumes);

  forward_points(opt, ast, consumes);

  then_consumes_free(consumes);
  return r;
}

// Keep all-jumping consumes-only inheritance here in sync with
// verify/shortcircuit.c (sc_finish_cleanup_frame): diverging drops direct
// top-level consumes or leaks definitions from `body`.
// The rule that sets AST_FLAG_JUMPS_AWAY here is repeated in
// control_flag_jumps_away (expr/control.c); see refer_seq.
static bool refer_disposing_block(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_DISPOSING_BLOCK);
  AST_GET_CHILDREN(ast, body, dispose_clause);

  size_t branch_count = 0;

  if(!ast_checkflag(body, AST_FLAG_JUMPS_AWAY))
  {
    branch_count++;
    refer_inherit_branch(opt, dispose_clause, body);
  }

  refer_consolidate_branches(opt, dispose_clause, branch_count);

  // If body branch jumps away with no value, then we do too.
  if(branch_count == 0)
    ast_setflag(ast, AST_FLAG_JUMPS_AWAY);

  // Push the symbol status from the dispose clause to our parent scope.
  refer_inherit_status(opt, ast_parent(ast), dispose_clause);

  return true;
}

static bool refer_recover(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_RECOVER);
  AST_GET_CHILDREN(ast, cap, expr);

  // Push our symbol status to our parent scope.
  refer_inherit_status(opt, ast_parent(ast), expr);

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
  bool in_cond = loop_part == frame_loop_cond(loop);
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

  // A valueless break in a while body cannot define outer variables for the
  // else clause because the condition can fail on entry.
  bool record_on_loop = !cond_unreached &&
    (has_value || in_cond || (ast_id(loop) == TK_REPEAT));

  if(record_on_loop)
    record_jump(opt, ast, loop);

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

// Record on `scope` the status that `name` has where `scope` is written.
static void record_status(pass_opt_t* opt, ast_t* scope, const char* name)
{
  sym_status_t status;
  ast_t* parent = ast_parent(scope);
  ast_t* def = ast_get(parent, name, &status);

  if(def == NULL)
    return;

  bool enclosing_field = is_enclosing_this_field(def);

  if(enclosing_field)
    status = get_this_field_status(opt, parent, name);

  if(status != SYM_NONE)
  {
    symtab_set_status(ast_get_symtab(scope), name, status);

    if(enclosing_field)
      symtab_set_status(ast_get_symtab(scope),
        this_field_status_key(opt, name), status);
  }
}

// Record on `scope` the status of each name that `ast` refers to. A capture
// with no value in a nested lambda refers to the name it captures.
// refer_lambda_check_captures does not report a name that a local of the
// literal shadows, even outside the scope of the local. Without a status for
// that name, the expr pass accepts a capture of an unset field.
static void record_statuses(pass_opt_t* opt, ast_t* scope, ast_t* ast)
{
  if(ast_id(ast) == TK_REFERENCE)
    record_status(opt, scope, ast_name(ast_child(ast)));
  else if((ast_id(ast) == TK_LAMBDACAPTURE) &&
    (ast_id(ast_childidx(ast, 2)) == TK_NONE))
    record_status(opt, scope, ast_name(ast_child(ast)));

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    record_statuses(opt, scope, child);
}

// Record on `scope` the status of this. An unconsumed this has no status, so
// record it as defined: otherwise a lookup through `scope` finds the status at
// the end of the enclosing method.
static void record_this_status(pass_opt_t* opt, ast_t* scope)
{
  const char* name = stringtab(opt->strtab, "this");
  sym_status_t status;
  ast_get(ast_parent(scope), name, &status);
  symtab_set_status(ast_get_symtab(scope), name,
    (status == SYM_NONE) ? SYM_DEFINED : status);
}

void refer_copy_statuses(ast_t* dst, ast_t* src)
{
  pony_assert(ast_has_scope(src));
  pony_assert(!ast_has_scope(dst));
  ast_scope(dst);
  symtab_inherit_status(ast_get_symtab(dst), ast_get_symtab(src));
}

void refer_copy_capture_status(pass_opt_t* opt, ast_t* dst, ast_t* src,
  const char* name)
{
  pony_assert(ast_has_scope(src));
  pony_assert(!ast_has_scope(dst));
  ast_scope(dst);

  const char* this_key = this_field_status_key(opt, name);
  const char* names[] = {name, this_key, stringtab(opt->strtab, "this")};

  for(size_t i = 0; i < 3; i++)
  {
    sym_status_t status;
    symtab_find(ast_get_symtab(src), names[i], &status);

    if(status != SYM_NONE)
      symtab_set_status(ast_get_symtab(dst), names[i], status);
  }
}

typedef struct shadow_frame_t
{
  symtab_t* names;
  const struct shadow_frame_t* parent;
} shadow_frame_t;

static bool is_name_shadowed(const shadow_frame_t* frame, const char* name)
{
  for(; frame != NULL; frame = frame->parent)
  {
    sym_status_t status = SYM_NONE;

    if(frame->names != NULL)
      symtab_find(frame->names, name, &status);

    if(status != SYM_NONE)
      return true;
  }

  return false;
}

static void add_param_names_to_frame(symtab_t* names, ast_t* params)
{
  if(ast_id(params) != TK_PARAMS)
    return;

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_PARAM)
    {
      const char* name = ast_name(ast_child(p));
      if(!is_name_dontcare(name))
        symtab_set_status(names, name, SYM_DEFINED);
    }
  }
}

static bool check_enclosing_field_defined(pass_opt_t* opt, ast_t* lambda,
  ast_t* err_ast, const char* name, const shadow_frame_t* shadowed)
{
  if(is_name_dontcare(name) || is_name_shadowed(shadowed, name))
    return true;

  sym_status_t status;
  ast_t* def = ast_get(lambda, name, &status);

  if(def == NULL)
    return true;

  switch(ast_id(def))
  {
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
      if(!is_literal_field_def(def))
        status = get_this_field_status(opt, ast_parent(lambda), name);

      if(sym_status_is_undefined(status))
      {
        ast_error(opt->check.errors, err_ast,
          "can't use an undefined variable in an expression");
        return false;
      }
      break;

    default: {}
  }

  return true;
}

static void add_lambda_method_name_to_frame(pass_opt_t* opt, symtab_t* names,
  ast_t* lambda)
{
  ast_t* fn_name_node = ast_childidx(lambda, 1);
  const char* fn_name = (ast_id(fn_name_node) == TK_ID) ?
    ast_name(fn_name_node) : stringtab(opt->strtab, "apply");
  symtab_set_status(names, fn_name, SYM_DEFINED);
}

// Scan an AST subtree for references to undefined fields.
// The 'lambda' parameter is the lambda AST, used for scope lookups. Names in
// `shadowed` belong to the lambda's captures/method/params/locals or a nested
// literal's fields/methods/captures/params/locals rather than the enclosing
// scope.
static bool refer_lambda_check_captures(pass_opt_t* opt, ast_t* lambda,
  ast_t* ast, shadow_frame_t* shadowed)
{
  if(ast == NULL)
    return true;

  switch(ast_id(ast))
  {
    case TK_REFERENCE:
      return check_enclosing_field_defined(opt, lambda, ast,
        ast_name(ast_child(ast)), shadowed);

    case TK_LET:
    case TK_VAR:
    {
      // The scope pass has not run on the body, so the name stays in the
      // innermost frame, which can be wider than the local's scope. This scan
      // then does not report a read of an unset field outside that scope. The
      // expr pass must reject that read. It checks each capture against the
      // status that record_statuses records.
      const char* name = ast_name(ast_child(ast));

      if(!is_name_dontcare(name))
        symtab_set_status(shadowed->names, name, SYM_DEFINED);

      return true;
    }

    case TK_OBJECT:
    {
      ast_t* members = ast_childidx(ast, 2);
      symtab_t* obj_members = symtab_new();
      shadow_frame_t frame = { obj_members, shadowed };
      bool ok = true;

      // An actor literal's field initialisers run in the actor, where its
      // methods are visible.
      bool is_actor = object_literal_is_actor(ast);

      if(is_actor)
      {
        literal_add_method_names(obj_members, members);
        literal_add_provided_method_names(obj_members, ast_childidx(ast, 1));
      }

      for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
      {
        token_id mid = ast_id(m);

        if((mid == TK_FVAR) || (mid == TK_FLET) || (mid == TK_EMBED))
        {
          if(!refer_lambda_check_captures(opt, lambda, ast_childidx(m, 2),
            &frame))
          {
            ok = false;
            break;
          }

          const char* fname = ast_name(ast_child(m));
          if(!is_name_dontcare(fname))
            symtab_set_status(obj_members, fname, SYM_DEFINED);
        }
      }

      if(ok)
      {
        if(!is_actor)
        {
          literal_add_method_names(obj_members, members);
          literal_add_provided_method_names(obj_members,
            ast_childidx(ast, 1));
        }

        for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
        {
          token_id mid = ast_id(m);

          if((mid != TK_FVAR) && (mid != TK_FLET) && (mid != TK_EMBED))
          {
            if(!refer_lambda_check_captures(opt, lambda, m, &frame))
            {
              ok = false;
              break;
            }
          }
        }
      }

      symtab_free(obj_members);
      return ok;
    }

    case TK_LAMBDA:
    case TK_BARELAMBDA:
    {
      ast_t* params = ast_childidx(ast, 3);
      ast_t* captures = ast_childidx(ast, 4);
      ast_t* body = ast_childidx(ast, 7);
      symtab_t* cap_names = symtab_new();
      shadow_frame_t frame = { cap_names, shadowed };
      bool ok = true;

      if(ast_id(captures) == TK_LAMBDACAPTURES)
      {
        for(ast_t* cap = ast_child(captures); cap != NULL;
          cap = ast_sibling(cap))
        {
          AST_GET_CHILDREN(cap, id_node, type, value);
          const char* cname = ast_name(id_node);

          if(ast_id(value) == TK_NONE)
          {
            if(!check_enclosing_field_defined(opt, lambda, id_node, cname,
              &frame))
            {
              ok = false;
              break;
            }
          }
          else if(!refer_lambda_check_captures(opt, lambda, value, &frame))
          {
            ok = false;
            break;
          }

          if(!is_name_dontcare(cname))
            symtab_set_status(cap_names, cname, SYM_DEFINED);
        }
      }

      if(ok)
      {
        add_lambda_method_name_to_frame(opt, cap_names, ast);

        if(ast_id(params) == TK_PARAMS)
        {
          for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
          {
            if((ast_id(p) == TK_PARAM) &&
              !refer_lambda_check_captures(opt, lambda, ast_childidx(p, 2),
                &frame))
            {
              ok = false;
              break;
            }
          }
        }

        if(ok)
        {
          add_param_names_to_frame(cap_names, params);
          ok = refer_lambda_check_captures(opt, lambda, body, &frame);
        }
      }

      symtab_free(cap_names);
      return ok;
    }

    case TK_FUN:
    case TK_BE:
    case TK_NEW:
    {
      ast_t* params = ast_childidx(ast, 3);
      ast_t* body = ast_childidx(ast, 7);
      bool ok = true;

      if(ast_id(params) == TK_PARAMS)
      {
        for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
        {
          if((ast_id(p) == TK_PARAM) &&
            !refer_lambda_check_captures(opt, lambda, ast_childidx(p, 2),
              shadowed))
          {
            ok = false;
            break;
          }
        }
      }

      if(ok)
      {
        symtab_t* pnames = symtab_new();
        shadow_frame_t frame = { pnames, shadowed };
        add_param_names_to_frame(pnames, params);
        ok = refer_lambda_check_captures(opt, lambda, body, &frame);
        symtab_free(pnames);
      }

      return ok;
    }

    default:
      break;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!refer_lambda_check_captures(opt, lambda, child, shadowed))
      return false;
  }

  return true;
}

// Propagate status updates (def == NULL) from a field initialiser or capture
// value out to `container` (if the name is an earlier field/capture in the same
// literal) or `enclosing` (for outer variables and enclosing `this.<field>`).
static void inherit_field_init_status(pass_opt_t* opt, ast_t* enclosing,
  ast_t* container, ast_t* init)
{
  if(!ast_has_scope(init))
    return;

  symtab_t* src = ast_get_symtab(init);
  symtab_t* cont_tab = ((container != NULL) && ast_has_scope(container)) ?
    ast_get_symtab(container) : NULL;
  bool enclosing_in_init = in_field_init(opt, enclosing);

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(src, &i)) != NULL)
  {
    if((sym->def != NULL) || (sym->status == SYM_NONE))
      continue;

    switch(classify_status_key(sym->name))
    {
      case REFER_KEY_THIS_FIELD:
        if(enclosing_in_init)
        {
          seed_and_set_this_field_status(opt, enclosing,
            this_field_name(opt->strtab, sym->name), sym->status);
        }
        else
        {
          ast_setstatus(enclosing,
            this_field_name(opt->strtab, sym->name), sym->status);
        }
        break;

      case REFER_KEY_SCOPED_BARE:
      {
        ast_t* def = find_scoped_root_def(opt, init, sym->name);
        if(def == NULL)
          break;

        const char* bare = stringtab(opt->strtab,
          scoped_multi_dot_path(sym->name));

        if((cont_tab != NULL) && (symtab_find(cont_tab, bare, NULL) == def))
          symtab_set_status(cont_tab, bare, sym->status);
        else if(canonical_applies_at(opt, enclosing,
          canonical_key_for_def(opt, bare, def), def))
          set_status_at_scope(opt, enclosing,
            canonical_key_for_def(opt, bare, def), def, sym->status);
        break;
      }

      case REFER_KEY_SCOPED_MULTI_DOT:
      {
        const char* path = scoped_multi_dot_path(sym->name);
        const char* root = multi_dot_root_name(opt, path);
        ast_t* cont_def = (cont_tab != NULL) ?
          symtab_find(cont_tab, root, NULL) : NULL;

        if((cont_def != NULL) && is_scoped_multi_dot_root(opt, cont_def) &&
          (multi_dot_scoped_key(opt, path, cont_def) == sym->name))
        {
          symtab_set_status(cont_tab, sym->name, sym->status);
        }
        else
        {
          ast_t* def = find_scoped_root_def(opt, enclosing, sym->name);
          if(def != NULL)
            set_status_at_scope(opt, enclosing,
              canonical_key_for_def(opt, stringtab(opt->strtab, path), def),
              def, sym->status);
        }
        break;
      }

      case REFER_KEY_MULTI_DOT:
        // Unscoped multi-dot keys always belong to an enclosing-method local
        // or parameter; literal fields and field-init locals use scoped keys.
        ast_setstatus(enclosing, sym->name, sym->status);
        break;

      case REFER_KEY_BARE:
        if((cont_tab != NULL) &&
          (symtab_find(cont_tab, sym->name, NULL) != NULL))
          symtab_set_status(cont_tab, sym->name, sym->status);
        else
          ast_setstatus(enclosing, sym->name, sym->status);
        break;
    }
  }
}

static bool refer_lambda(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_LAMBDA || ast_id(ast) == TK_BARELAMBDA);

  // Lambda children: cap, name, typeparams, params, captures, ret_type,
  //                  raises, body, obj_cap
  ast_t* captures = ast_childidx(ast, 4);
  ast_t* body = ast_childidx(ast, 7);

  // Ensure transient progressive capture symtab is torn down even if an
  // earlier error path skipped post-order TK_LAMBDACAPTURES.
  ast_unscope(captures);

  // Check the lambda body for implicit captures of uninitialized fields.
  // The body is marked PRESERVE, so the regular refer pass won't descend into
  // it. We need to scan it here to catch field references.
  symtab_t* shadowed_names = symtab_new();
  shadow_frame_t root_frame = { shadowed_names, NULL };

  if(ast_id(captures) == TK_LAMBDACAPTURES)
  {
    for(ast_t* cap = ast_child(captures); cap != NULL; cap = ast_sibling(cap))
    {
      const char* cname = ast_name(ast_child(cap));
      if(!is_name_dontcare(cname))
        symtab_set_status(shadowed_names, cname, SYM_DEFINED);
    }
  }

  add_lambda_method_name_to_frame(opt, shadowed_names, ast);
  add_param_names_to_frame(shadowed_names, ast_childidx(ast, 3));
  bool captures_ok = refer_lambda_check_captures(opt, ast, body, &root_frame);
  symtab_free(shadowed_names);

  if(!captures_ok)
    return false;

  // Record the statuses where the lambda is written. The expr pass checks the
  // captures against them when it turns the lambda into an object literal,
  // except that a capture without a value has the status of 'this' at its own
  // place (refer_lambda_capture).
  pony_assert(!ast_has_scope(ast));
  ast_scope(ast);
  record_statuses(opt, ast, body);
  record_this_status(opt, ast);

  // refer_lambda_capture has checked each capture with no value. Record each
  // as defined, so that a later capture value that consumes or assigns the
  // name does not make the expr pass reject the capture.
  for(ast_t* cap = ast_child(captures); cap != NULL; cap = ast_sibling(cap))
  {
    AST_GET_CHILDREN(cap, id_node, type, value);
    const char* name = ast_name(id_node);

    if(ast_id(value) == TK_NONE)
    {
      ast_t* def = ast_get(ast_parent(ast), name, NULL);

      if(def != NULL)
      {
        symtab_set_status(ast_get_symtab(ast), name, SYM_DEFINED);

        if(is_enclosing_this_field(def))
          symtab_set_status(ast_get_symtab(ast),
            this_field_status_key(opt, name), SYM_DEFINED);
      }
    }
  }

  return true;
}

static bool refer_lambda_captures(pass_opt_t* opt, ast_t* ast)
{
  (void)opt;
  ast_unscope(ast);
  return true;
}

// A capture with no value reads the name at its place in the capture list:
// after the capture values before it and before those after it.
static bool refer_lambda_capture(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, id_node, type, value);
  const char* name = ast_name(id_node);
  ast_t* captures = ast_parent(ast);
  ast_t* lambda = ast_parent(captures);

  // A capture value can be its own scope (scope_field_init in pass/scope.c).
  // Copy its statuses for names from outside, such as a consume, to the
  // enclosing scope (or to `captures` for earlier captures) before the next
  // capture is checked. Copy the statuses even when the value has an error.
  if(ast_has_annotation(value, FIELD_INIT_ANNOTATION, opt->strtab))
    inherit_field_init_status(opt, ast_parent(lambda), captures, value);

  if((ast_id(value) == TK_NONE) && !is_name_dontcare(name))
  {
    // Bypass `captures` so a capture with no value reads from the enclosing
    // scope, never an earlier capture of the same lambda.
    ast_t* def = ast_get(ast_parent(lambda), name, NULL);

    // The expr pass reports a name declared after the capture, or not declared.
    if((def != NULL) && !declared_after(def, ast))
    {
      switch(ast_id(def))
      {
        case TK_VAR:
        case TK_LET:
        case TK_PARAM:
        case TK_MATCH_CAPTURE:
        case TK_LAMBDACAPTURE:
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
        {
          // The variable-state walker in verify/shortcircuit.c reports a
          // capture of a consumed variable or field. The expr pass checks this
          // capture's read of a field against the status of 'this' here;
          // refer_lambda records the name itself.
          pony_assert(!ast_has_scope(ast));
          ast_scope(ast);
          record_this_status(opt, ast);
          break;
        }

        default: {}
      }
    }
  }

  if(ast_has_scope(captures) && !is_name_dontcare(name))
  {
    symtab_t* tab = ast_get_symtab(captures);

    if(symtab_find(tab, name, NULL) == NULL)
      symtab_add(tab, name, ast, SYM_DEFINED, opt->strtab);
  }

  return true;
}

// The part of the field initialiser `init` that holds every place where the
// local `decl` is visible: the nearest node around `decl` that has a scope in
// the parser's tree, or a `for` or `with`. For a local in the body of a `match` case
// that an earlier case shares, the part is the cases of the `match`, because
// sugar_case (pass/sugar.c) copies the shared body into each earlier case that
// has none. This function sees an actor literal's field initialisers before
// sugar and the scope pass run on them. Those passes may make the local's scope
// smaller than this part, but sugar_for, sugar_with, sugar_match_capture,
// sugar_case (pass/sugar.c) and scope_subexpr (pass/scope.c) keep it inside.
// If a local were visible outside this part, a use of it there would become a
// capture of the outer variable of that name.
static ast_t* local_region(ast_t* init, ast_t* decl)
{
  for(ast_t* p = ast_parent(decl); p != init; p = ast_parent(p))
  {
    if(ast_id(p) == TK_CASE)
    {
      ast_t* prev = ast_previous(p);

      if((prev != NULL) && (ast_id(ast_childidx(prev, 2)) == TK_NONE) &&
        ast_is_within(decl, ast_childidx(p, 2)))
        return ast_parent(p);
    }

    if(ast_has_scope(p))
      return p;

    switch(ast_id(p))
    {
      case TK_FOR:
      case TK_WITH:
        return p;

      default: {}
    }
  }

  return init;
}

// Whether `ast`, in the field initialiser `init`, declares a local or a lambda
// capture called `name` that may be visible at `site`. A local may be
// visible anywhere in its local_region. A lambda capture is visible in the
// values of the lambda's later captures. Doesn't look in a nested object
// literal, or in a lambda apart from its captures.
static bool declares_local_at(ast_t* init, ast_t* ast, ast_t* site,
  const char* name)
{
  switch(ast_id(ast))
  {
    case TK_OBJECT:
      return false;

    case TK_LAMBDA:
    case TK_BARELAMBDA:
      return declares_local_at(init, ast_childidx(ast, 4), site, name);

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

        if(declares_local_at(init, ast_childidx(c, 2), site, name))
          return true;
      }

      return false;

    case TK_VAR:
    case TK_LET:
    case TK_MATCH_CAPTURE:
      if((ast_name(ast_child(ast)) == name) &&
        ast_is_within(site, local_region(init, ast)))
        return true;

      break;

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(declares_local_at(init, child, site, name))
      return true;
  }

  return false;
}

// Whether `name`, used at `site` in the initialiser of `field` of the object
// literal `literal`, may be something the literal declares: an earlier field, a
// local or lambda capture of the initialiser that may be visible at `site` or,
// in an actor literal, a method that the literal declares or inherits.
static bool literal_field_init_declares(ast_t* literal, ast_t* field,
  ast_t* site, const char* name)
{
  bool is_actor = object_literal_is_actor(literal);
  bool earlier = true;

  for(ast_t* m = ast_child(ast_childidx(literal, 2)); m != NULL;
    m = ast_sibling(m))
  {
    switch(ast_id(m))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        if(m == field)
          earlier = false;
        else if(earlier && (ast_name(ast_child(m)) == name))
          return true;

        break;

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
        if(is_actor && (ast_name(ast_childidx(m, 1)) == name))
          return true;

        break;

      default: {}
    }
  }

  ast_t* init = ast_childidx(field, 2);

  if(declares_local_at(init, init, site, name))
    return true;

  if(!is_actor)
    return false;

  // An inherited method is visible in the initialiser, as a declared one is.
  symtab_t* provided = symtab_new();
  literal_add_provided_method_names(provided, ast_childidx(literal, 1));
  sym_status_t inherited;
  symtab_find(provided, name, &inherited);
  symtab_free(provided);
  return inherited != SYM_NONE;
}

bool literal_declares_at(ast_t* site, ast_t* outermost, const char* name)
{
  for(ast_t* p = site; (p != NULL) && (p != outermost); p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
      {
        ast_t* literal = ast_parent(ast_parent(p));

        if((ast_id(literal) == TK_OBJECT) &&
          literal_field_init_declares(literal, p, site, name))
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
static bool is_outer_variable_in_field_init(ast_t* literal, ast_t* consume,
  const char* name)
{
  if(is_name_dontcare(name) || literal_declares_at(consume, literal, name))
    return false;

  ast_t* def = ast_get(literal, name, NULL);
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

      if(!is_outer_variable_in_field_init(literal, ast, ast_name(root)) ||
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

static bool refer_object(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_OBJECT);
  ast_t* members = ast_childidx(ast, 2);

  // A literal made from a lambda has the statuses recorded where the lambda
  // is written. Recording here would replace them with the statuses at the end
  // of the enclosing scopes.
  bool recorded = ast_has_scope(ast);
  bool from_lambda =
    ast_has_annotation(ast, LAMBDA_OBJECT_ANNOTATION, opt->strtab);
  pony_assert(!recorded || from_lambda);
  bool ok = true;

  // An actor literal's field initialisers run in the actor's constructors,
  // and the passes run on them there. The literal captures the outer
  // variables they name.
  bool is_actor = object_literal_is_actor(ast);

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
  // (scope_field_init in pass/scope.c): the names it declares stay in it, and
  // its statuses for names from outside, such as a consume, reach the
  // enclosing scope. An actor literal's consuming capture is checked the same
  // way.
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
          // A lambda's capture value was checked where the lambda is written.
          // A capture of the lambda without a value is checked here.
          if((pass_id)ast_checkflag(init, AST_FLAG_PASS_MASK) >= PASS_REFER)
          {
            pony_assert(recorded);
          }
          else
          {
            bool own_scope =
              ast_has_annotation(init, FIELD_INIT_ANNOTATION, opt->strtab);

            bool capture_status = ast_has_annotation(init,
              LAMBDA_CAPTURE_STATUS_ANNOTATION, opt->strtab);

            if(!ast_passes_subtree(&init, opt, PASS_REFER))
              ok = false;

            if(own_scope)
              inherit_field_init_status(opt, ast_parent(ast),
                (from_lambda || is_actor) ? NULL : members, init);

            // The sequence only carried the status for the check, so put the
            // checked reference in its place.
            if(capture_status)
            {
              pony_assert((ast_id(init) == TK_SEQ) &&
                (ast_childcount(init) == 1));
              ast_t* checked = ast_pop(init);
              ast_replace(&init, checked);
            }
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

  if(!ok)
    return false;

  // Record the statuses after the initialisers, where the literal is written.
  // The expr pass checks the captures against them when it turns the literal
  // into a class. The methods capture names, and so do an actor literal's
  // field initialisers.
  if(!recorded)
  {
    ast_scope(ast);

    for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
    {
      switch(ast_id(p))
      {
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
          if(is_actor &&
            !ast_has_annotation(p, CONSUMING_CAPTURE_ANNOTATION, opt->strtab))
            record_statuses(opt, ast, ast_childidx(p, 2));
          break;

        default:
          record_statuses(opt, ast, p);
      }
    }

    record_this_status(opt, ast);
  }

  return true;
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
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      // The post-visit frees the records, and it runs even when this
      // pre-visit fails.
      pony_assert(options->check.frame->method == ast);
      options->check.frame->refer_points = points_new();
      break;

    default: {}
  }

  switch(ast_id(ast))
  {
    case TK_NEW:    r = refer_pre_new(options, ast); break;
    case TK_CALL:
      move_this_parens(ast);
      r = refer_pre_call(options, ast);
      break;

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

    case TK_SEQ:
    {
      ast_t* parent = ast_parent(ast);

      if((ast_id(parent) == TK_TRY) || (ast_id(parent) == TK_TRY_NO_CHECK))
      {
        if(ast_childidx(parent, 1) == ast)
          refer_pre_try_else(options, parent, ast);
        else if(ast_childidx(parent, 2) == ast)
          refer_pre_try_then(options, parent, ast);
      }

      // A break without a value in a while loop's condition runs the else
      // clause with the statuses at the break, not those at the end of the
      // condition.

      if((ast_id(parent) == TK_WHILE) && (ast_childidx(parent, 2) == ast))
      {
        ast_t* cond = ast_child(parent);

        if(ast_checkflag(cond, AST_FLAG_MAY_BREAK))
          apply_break_statuses(options, parent, ast, false);
      }
      break;
    }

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
static bool receiver_names_constructor(ast_t* receiver, ast_t* method)
{
  switch(ast_id(receiver))
  {
    case TK_VARREF:
    case TK_LETREF:
    case TK_DOT:
      return refer_def_names_constructor((ast_t*)ast_data(receiver), method);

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
      return receiver_names_constructor(receiver, ast_childidx(ast, 1));

    case TK_CALL:
    case TK_QUALIFY:
    {
      // `(x)()` and `(x)[A]()` call `apply`.
      ast_t* apply = ast_from_string(ast, "apply", opt->strtab);
      bool shorthand = receiver_names_constructor(receiver, apply);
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
    receiver_names_constructor(ast_child(dot), ast_childidx(dot, 1)))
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

  if(is_error_point(ast))
    record_error_point(options, ast);

  switch(ast_id(ast))
  {
    case TK_REFERENCE: r = refer_reference(options, astp); break;
    case TK_DOT:       r = refer_dot(options, ast); break;
    case TK_QUALIFY:   r = refer_qualify(options, ast); break;

    case TK_CONSUME:   r = refer_consume(options, ast); break;

    case TK_THIS:      r = refer_this(options, ast); break;
    case TK_VAR:
    case TK_LET:       r = refer_local(options, ast); break;

    case TK_SEQ:       r = refer_seq(options, ast); break;
    case TK_IFDEF:
    case TK_IF:        r = refer_if(options, ast); break;
    case TK_IFTYPE_SET:
                       r = refer_iftype(options, ast); break;
    case TK_WHILE:     r = refer_while(options, ast); break;
    case TK_REPEAT:    r = refer_repeat(options, ast); break;
    case TK_MATCH:     r = refer_match(options, ast); break;
    case TK_CASES:     r = refer_cases(options, ast); break;
    case TK_TRY_NO_CHECK:
    case TK_TRY:       r = refer_try(options, ast); break;
    case TK_DISPOSING_BLOCK:
                       r = refer_disposing_block(options, ast); break;
    case TK_RECOVER:   r = refer_recover(options, ast); break;
    case TK_BREAK:     r = refer_break(options, ast); break;
    case TK_CONTINUE:  r = refer_continue(options, ast); break;
    case TK_RETURN:    r = refer_return(options, ast); break;
    case TK_ERROR:     r = refer_error(options, ast); break;
    case TK_COMPILE_ERROR:
                       r = refer_compile_error(options, ast); break;
    case TK_LAMBDA:
    case TK_BARELAMBDA:
                       r = refer_lambda(options, ast); break;
    case TK_LAMBDACAPTURES:
                       r = refer_lambda_captures(options, ast); break;
    case TK_LAMBDACAPTURE:
                       r = refer_lambda_capture(options, ast); break;
    case TK_OBJECT:    r = refer_object(options, ast); break;

    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      points_free(options->check.frame->refer_points);
      options->check.frame->refer_points = NULL;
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
