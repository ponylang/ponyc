#include "scope.h"
#include "traits.h"
#include "../expr/lambda.h"
#include "../type/assemble.h"
#include "../type/typeparam.h"
#include "../pkg/package.h"
#include "../pkg/use.h"
#include "../ast/symtab.h"
#include "../ast/token.h"
#include "../ast/stringtab.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "ponyassert.h"
#include <string.h>

static bool check_not_this_case(pass_opt_t* opt, ast_t* name_node)
{
  const char* s = ast_name(name_node);

  if(symtab_name_without_case(s, opt->strtab) ==
    stringtab(opt->strtab, "this"))
  {
    ast_error(opt->check.errors, name_node,
      "can't use the name '%s', which differs from 'this' only by case", s);
    return false;
  }

  return true;
}

static const char* name_for_def(ast_t* def, ast_t* found_scope,
  const char* fallback, strtable_t* strtab)
{
  if((found_scope != NULL) && ast_has_scope(found_scope))
  {
    const char* folded = symtab_name_without_case(fallback, strtab);
    symtab_t* tab = ast_get_symtab(found_scope);
    size_t i = HASHMAP_BEGIN;
    symbol_t* sym;

    while((sym = symtab_next(tab, &i)) != NULL)
    {
      if((sym->def == def) &&
        (symtab_name_without_case(sym->name, strtab) == folded))
        return sym->name;
    }
  }

  ast_t* first = ast_child(def);

  if((first != NULL) && (ast_id(first) == TK_ID))
    return ast_name(first);

  return fallback;
}

// Whether `def` is a method. check_member_shadowing (traits.c) reports a
// clash between a method and a local after the type's member table is
// complete, so the scope pass reports none. Without that check, these clashes
// are accepted.
static bool is_method_def(ast_t* def)
{
  switch(ast_id(def))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
    case TK_METHODGROUP:
      return true;

    default: {}
  }

  return false;
}

static void reuse_error(pass_opt_t* opt, ast_t* name, const char* s,
  ast_t* prev, const char* shown, bool only_case)
{
  ast_error(opt->check.errors, name, "can't reuse name '%s'", s);
  ast_error_continue(opt->check.errors, prev, "previous use of '%s'%s",
    shown, only_case ? " differs only by case" : "");
}

// Declare a local of a field initialiser. The name is checked against the
// scopes from the local's scope out to the initialiser `field_init`, and then
// from `resume` outwards. The scopes between the two aren't checked: an
// initialiser isn't nested in the code that it runs in.
static bool set_scope_in_field_init(pass_opt_t* opt, ast_t* scope,
  ast_t* nearest, ast_t* field_init, ast_t* resume, ast_t* name,
  const char* s, ast_t* value, sym_status_t status)
{
  ast_t* prev = NULL;
  ast_t* prev_nocase = NULL;
  ast_t* prev_nocase_scope = NULL;

  for(ast_t* p = nearest; p != NULL; p = ast_scope_parent(p))
  {
    if(ast_has_scope(p))
    {
      symtab_t* tab = ast_get_symtab(p);

      if(prev == NULL)
        prev = (ast_t*)symtab_find(tab, s, NULL);

      if(prev_nocase == NULL)
      {
        prev_nocase = (ast_t*)symtab_find_case(tab, s, NULL, opt->strtab);

        if(prev_nocase != NULL)
          prev_nocase_scope = p;
      }
    }

    if(p == field_init)
      break;
  }

  if((prev == NULL) && (prev_nocase == NULL) && (resume != NULL))
  {
    prev = ast_get(resume, s);
    prev_nocase = ast_get_case(resume, s, opt->strtab);

    for(ast_t* p = resume; (prev_nocase != NULL) && (p != NULL);
      p = ast_scope_parent(p))
    {
      if(ast_has_scope(p) && (symtab_find_case(ast_get_symtab(p), s, NULL,
        opt->strtab) == prev_nocase))
      {
        prev_nocase_scope = p;
        break;
      }
    }
  }

  if((prev != NULL) && (prev != value) && is_method_def(prev))
  {
    prev = NULL;
    prev_nocase = NULL;
  }

  if((prev_nocase != NULL) && (prev_nocase != value))
  {
    const char* prev_name = (prev == NULL) ?
      name_for_def(prev_nocase, prev_nocase_scope, s, opt->strtab) : s;
    reuse_error(opt, name, s, prev_nocase, prev_name, prev == NULL);
    return false;
  }

  bool ok = ast_set(scope, s, value, status, true, opt->strtab);
  pony_assert(ok);
  (void)ok;
  return true;
}

/**
 * Insert a name->AST mapping into the specified scope.
 */
static bool set_scope(pass_opt_t* opt, ast_t* scope, ast_t* name, ast_t* value,
  bool allow_shadowing)
{
  pony_assert(ast_id(name) == TK_ID);
  const char* s = ast_name(name);

  if(is_name_dontcare(s))
    return true;

  if(!check_not_this_case(opt, name))
    return false;

  if(has_generated_names(opt->check.frame->type, opt))
    allow_shadowing = true;

  sym_status_t status = SYM_NONE;

  switch(ast_id(value))
  {
    case TK_TYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
    case TK_TYPEPARAM:
    case TK_MODULE:
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
    case TK_METHODGROUP:
      break;

    case TK_VAR:
    case TK_LET:
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
    case TK_PARAM:
    case TK_MATCH_CAPTURE:
      status = SYM_DEFINED;
      break;

    default:
      pony_assert(0);
      return false;
  }

  ast_t* nearest = scope;

  while((nearest != NULL) && !ast_has_scope(nearest))
    nearest = ast_scope_parent(nearest);

  // Lowered object-literal field bindings are pre-installed in their
  // LITERAL_FIELDS_ANNOTATION scope with allow_shadowing=true; accept them
  // directly without walking into outer FIELD_INIT_ANNOTATION scopes.
  if((nearest != NULL) &&
    ast_has_annotation(nearest, LITERAL_FIELDS_ANNOTATION, opt->strtab) &&
    (symtab_find(ast_get_symtab(nearest), s, NULL) == value))
    return true;

  if(!allow_shadowing && (nearest != NULL))
  {
    for(ast_t* p = nearest; (p != NULL) && (ast_id(p) != TK_FILE);
      p = ast_scope_parent(p))
    {
      // A literal's field initialiser or a capture value: the names of the
      // code around the literal aren't checked.
      if(ast_has_annotation(p, FIELD_INIT_ANNOTATION, opt->strtab))
        return set_scope_in_field_init(opt, scope, nearest, p,
          ast_nearest(p, TK_FILE), name, s, value, status);

      // A field initialiser of a named type or an actor literal: the names of
      // the constructor it was copied into aren't checked.
      if(ast_is_type_field_init(p))
      {
        ast_t* method = ast_nearest(p, TK_NEW);
        pony_assert(method != NULL);
        return set_scope_in_field_init(opt, scope, nearest, p,
          ast_scope_parent(method), name, s, value, status);
      }
    }
  }

  if(!ast_set(scope, s, value, status, allow_shadowing, opt->strtab))
  {
    ast_t* prev = ast_get(scope, s);

    if((prev != NULL) && is_method_def(prev))
    {
      ast_set(scope, s, value, status, true, opt->strtab);
      return true;
    }

    ast_t* prev_nocase = ast_get_case(scope, s, opt->strtab);

    reuse_error(opt, name, s, prev_nocase, s, prev == NULL);
    return false;
  }

  return true;
}

// Two package aliases in a file can't match or differ only by case. Two
// aliases of one package bind the same module, and ast_set accepts a second
// binding of a name to the value it already has, so set_scope can't detect
// the clash.
static bool check_alias_unused(pass_opt_t* opt, ast_t* use, ast_t* name)
{
  const char* s = ast_name(name);
  const char* no_case = symtab_name_without_case(s, opt->strtab);

  for(ast_t* p = ast_child(ast_parent(use)); p != use; p = ast_sibling(p))
  {
    if(ast_id(p) != TK_USE)
      continue;

    ast_t* prev = ast_child(p);

    if((ast_id(prev) != TK_ID) ||
      (symtab_name_without_case(ast_name(prev), opt->strtab) != no_case))
      continue;

    ast_error(opt->check.errors, name, "can't reuse name '%s'", s);
    ast_error_continue(opt->check.errors, prev, "previous use of '%s'%s", s,
      (ast_name(prev) == s) ? "" : " differs only by case");
    return false;
  }

  return true;
}

bool use_module(ast_t* ast, const char* path, ast_t* name,
  pass_opt_t* options)
{
  pony_assert(ast != NULL);
  pony_assert(path != NULL);

  ast_t* module = module_load(ast, path, options);

  if(module == NULL)
  {
    ast_error(options->check.errors, ast, "can't load module '%s'", path);
    return false;
  }

  // Store the module so we can import it later without having to look it up
  // again
  ast_setdata(ast, (void*)module);

  ast_t* curr_module = ast_nearest(ast, TK_MODULE);
  pony_assert(curr_module != NULL);
  module_add_dependency(curr_module, module);

  if(name != NULL && ast_id(name) == TK_ID) // We have an alias
    return check_alias_unused(options, ast, name) &&
      set_scope(options, ast, name, module, false);

  ast_setflag(ast, AST_FLAG_IMPORT);

  return true;
}

static bool has_guard(ast_t* method)
{
  return ast_id(ast_childidx(method, 5)) != TK_NONE;
}

// Move a method from the members list into its method group. The default goes
// first, and the specializations follow in declaration order.
static void add_to_method_group(ast_t* group, ast_t* method)
{
  ast_t* placeholder = ast_from(method, TK_NONE);
  ast_swap(method, placeholder);
  ast_remove(placeholder);

  if(has_guard(method))
    ast_append(group, method);
  else
    ast_add(group, method);
}

static bool scope_method(pass_opt_t* opt, ast_t* ast)
{
  ast_t* id = ast_childidx(ast, 1);

  if(!set_scope(opt, ast_parent(ast), id, ast, false))
    return false;

  return true;
}

static ast_result_t scope_entity(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, id, typeparams, cap, provides, members);

  if(!set_scope(opt, opt->check.frame->module, id, ast, false))
    return AST_ERROR;

  // Scope fields and methods immediately, so that the contents of method
  // signatures and bodies cannot shadow fields and methods.
  ast_t* member = ast_child(members);

  while(member != NULL)
  {
    ast_t* next = ast_sibling(member);

    switch(ast_id(member))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        if(!set_scope(opt, member, ast_child(member), member, false))
          return AST_ERROR;
        break;

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
      {
        const char* name = ast_name(ast_childidx(member, 1));
        ast_t* existing = has_generated_names(ast, opt) ?
          (ast_t*)symtab_find(ast_get_symtab(ast), name, NULL) :
          ast_get(ast, name);

        if(existing == NULL)
        {
          if(!scope_method(opt, member))
            return AST_ERROR;
        }
        else if(ast_id(existing) == TK_METHODGROUP)
        {
          if(ast_id(member) != ast_id(ast_child(existing)))
          {
            ast_error(opt->check.errors, member,
              "can't mix method kinds in overloaded '%s'", name);
            ast_error_continue(opt->check.errors, ast_child(existing),
              "first definition is here");
            return AST_ERROR;
          }

          ast_t* first = ast_child(existing);

          if(!has_guard(member) && !has_guard(first))
          {
            ast_error(opt->check.errors, member,
              "duplicate default for overloaded '%s'", name);
            ast_error_continue(opt->check.errors, first,
              "previous default is here");
            return AST_ERROR;
          }

          add_to_method_group(existing, member);
        }
        else
        {
          // existing can also be a field, or a name from the file scope such
          // as a package alias.
          bool existing_is_method = (ast_id(existing) == TK_NEW) ||
            (ast_id(existing) == TK_BE) || (ast_id(existing) == TK_FUN);

          if(!existing_is_method ||
            (!has_guard(existing) && !has_guard(member)))
          {
            ast_error(opt->check.errors, member,
              "can't reuse name '%s'", name);
            ast_error_continue(opt->check.errors, existing,
              "previous use of '%s'", name);
            return AST_ERROR;
          }

          if(ast_id(member) != ast_id(existing))
          {
            ast_error(opt->check.errors, member,
              "can't mix method kinds in overloaded '%s'", name);
            ast_error_continue(opt->check.errors, existing,
              "first definition is here");
            return AST_ERROR;
          }

          ast_t* group = ast_from(existing, TK_METHODGROUP);
          ast_swap(existing, group);
          ast_append(group, existing);
          add_to_method_group(group, member);

          symtab_t* symtab = ast_get_symtab(ast);
          symtab_replace(symtab, name, group, opt->strtab);
        }
        break;
      }

      case TK_METHODGROUP:
        // The first scope pass over an object literal made this group. The
        // literal's symbols are cleared before the pass runs again.
        if(!set_scope(opt, members, ast_childidx(ast_child(member), 1), member,
          false))
          return AST_ERROR;
        break;

      default:
        pony_assert(0);
        return AST_FATAL;
    }

    member = next;
  }

  // The default of an overloaded method can come after its specializations,
  // so a missing default is known only once every member is in its group.
  for(member = ast_child(members); member != NULL; member = ast_sibling(member))
  {
    if(ast_id(member) != TK_METHODGROUP)
      continue;

    ast_t* first = ast_child(member);

    if(has_guard(first))
    {
      ast_error(opt->check.errors, ast_sibling(first),
        "overloaded '%s' has no default method (without a guard)",
        ast_name(ast_childidx(first, 1)));
      ast_error_continue(opt->check.errors, first,
        "other definition is here");
      return AST_ERROR;
    }
  }

  return AST_OK;
}

// A type parameter whose constraint is the parameter itself has no constraint.
// Before name resolution that constraint is a nominal with no package; after
// it, a type parameter reference.
static bool constraint_is_self(ast_t* constraint, ast_t* def, const char* name)
{
  switch(ast_id(constraint))
  {
    case TK_NOMINAL:
    {
      AST_GET_CHILDREN(constraint, package, id);
      return (ast_id(package) == TK_NONE) && (ast_name(id) == name);
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* ref_def = (ast_t*)ast_data(constraint);
      return (ref_def != NULL) &&
        (typeparam_root(ref_def) == typeparam_root(def));
    }

    default: {}
  }

  return false;
}

// A package-qualified type is never a type parameter.
static bool names_package(ast_t* nominal)
{
  pony_assert(ast_id(nominal) == TK_NOMINAL);
  return ast_id(ast_child(nominal)) != TK_NONE;
}

// `what` is "condition" or "guard".
static void not_a_typeparam(pass_opt_t* opt, ast_t* subtype, const char* what)
{
  ast_error(opt->check.errors, subtype, "the subtype in an iftype %s must be a "
    "type parameter or a tuple of type parameters", what);
}

// Whether `sub`, a nominal subject, is an element of a tuple subject that
// names the same type in an earlier element. The earlier elements are all type
// parameters' names, as the tuple loops stop at the first element that isn't.
static bool repeats_earlier_subject(ast_t* sub, const char* name)
{
  ast_t* tuple = ast_parent(sub);

  if((tuple == NULL) || (ast_id(tuple) != TK_TUPLETYPE))
    return false;

  for(ast_t* prev = ast_child(tuple); prev != sub; prev = ast_sibling(prev))
  {
    if(ast_name(ast_childidx(prev, 1)) == name)
      return true;
  }

  return false;
}

// The type parameter that `sub`, a subject in an iftype condition or guard
// in `scope`, names, or NULL if it doesn't name one.
static ast_t* subject_typeparam(ast_t* scope, ast_t* sub)
{
  if((ast_id(sub) != TK_NOMINAL) || names_package(sub))
    return NULL;

  ast_t* def = ast_get(scope, ast_name(ast_childidx(sub, 1)));
  return ((def != NULL) && (ast_id(def) == TK_TYPEPARAM)) ? def : NULL;
}

// A copy of `supertype`, the right side of the condition or clause that has the
// subject `subtype`, for the constraint of the narrowing. Sets `modified` to
// true if the subject has a `!` or a `^`. The later passes check `supertype`
// and the copy, but report an error that is in both only once.
static ast_t* narrowing_right(ast_t* subtype, ast_t* supertype,
  bool* modified)
{
  ast_set_copy_kind(supertype, COPY_SAME);
  return typeparam_subject_right(supertype, subtype, modified);
}

static bool check_subject_no_cap(pass_opt_t* opt, ast_t* subtype,
  const char* what)
{
  if(ast_id(subtype) == TK_NOMINAL)
  {
    ast_t* cap = ast_childidx(subtype, 3);

    if(ast_id(cap) != TK_NONE)
    {
      const char* name = ast_name(ast_childidx(subtype, 1));
      ast_error(opt->check.errors, subtype,
        "the subtype in an iftype %s can't have a capability", what);
      ast_error_continue(opt->check.errors, cap,
        "write '%s', '%s!', or '%s^' and test the capability on the right side",
        name, name, name);
      return false;
    }
  }

  return true;
}

// `right` is from narrowing_right, or the union of those for an `or` guard.
// This takes ownership of `right`. `modified` is whether a subject has a `!` or
// a `^`.
static ast_t* make_narrowing(pass_opt_t* opt, ast_t* subtype, ast_t* right,
  ast_t* scope, bool modified, const char* what)
{
  ast_t* def = subject_typeparam(scope, subtype);
  if(def == NULL)
  {
    not_a_typeparam(opt, subtype, what);
    ast_free_unattached(right);
    return NULL;
  }

  if(!check_subject_no_cap(opt, subtype, what))
  {
    ast_free_unattached(right);
    return NULL;
  }

  const char* name = ast_name(ast_childidx(subtype, 1));

  if(repeats_earlier_subject(subtype, name))
  {
    ast_error(opt->check.errors, subtype, "the subtype in an iftype %s names "
      "the type parameter '%s' more than once", what, name);
    ast_free_unattached(right);
    return NULL;
  }

  ast_t* current_constraint = ast_childidx(def, 1);
  ast_set_copy_kind(current_constraint, COPY_SAME);

  ast_t* new_constraint = right;
  if(modified || !constraint_is_self(current_constraint, def, name))
  {
    // We can't use type_isect to build the new constraint because we don't have
    // full type information yet.
    new_constraint = typeparam_narrowed_constraint(
      ast_dup(current_constraint), right, modified);
  }

  ast_setflag_tree(new_constraint, AST_FLAG_SYNTHESIZED);

  BUILD(typeparam, def,
    NODE(TK_TYPEPARAM,
      ID(name)
      TREE(new_constraint)
      NONE));

  // keep data pointing to the original def
  ast_setdata(typeparam, ast_data(def));

  return typeparam;
}

static ast_t* make_iftype_typeparam(pass_opt_t* opt, ast_t* subtype,
  ast_t* supertype, ast_t* scope, const char* what)
{
  bool modified = false;
  ast_t* right = narrowing_right(subtype, supertype, &modified);
  return make_narrowing(opt, subtype, right, scope, modified, what);
}

// Free the narrowed type parameters an iftype condition made before it failed,
// first removing the names they were given in the iftype's scope, which would
// otherwise map to freed nodes.
static void free_iftype_typeparams(ast_t* iftype, ast_t* typeparams)
{
  symtab_t* symtab = ast_get_symtab(iftype);

  if(symtab != NULL)
  {
    for(ast_t* p = ast_child(typeparams); p != NULL; p = ast_sibling(p))
      symtab_remove_def(symtab, p);
  }

  ast_free_unattached(typeparams);
}

static ast_result_t scope_iftype(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_IFTYPE);

  AST_GET_CHILDREN(ast, subtype, supertype, body, typeparam_store);
  pony_assert(ast_id(typeparam_store) == TK_NONE);
  ast_t* typeparams = ast_from(ast, TK_TYPEPARAMS);

  switch(ast_id(subtype))
  {
    case TK_NOMINAL:
    {
      ast_t* typeparam = make_iftype_typeparam(opt, subtype, supertype, ast,
        "condition");
      if(typeparam == NULL)
      {
        ast_free_unattached(typeparams);
        return AST_ERROR;
      }

      if(!set_scope(opt, ast, ast_child(typeparam), typeparam, true))
      {
        ast_free_unattached(typeparam);
        ast_free_unattached(typeparams);
        return AST_ERROR;
      }

      ast_add(typeparams, typeparam);
      break;
    }

    case TK_TUPLETYPE:
    {
      if(ast_id(supertype) != TK_TUPLETYPE)
      {
        ast_error(opt->check.errors, subtype, "iftype subtype is a tuple but "
          "supertype isn't");
        ast_error_continue(opt->check.errors, supertype, "Supertype is %s",
          ast_print_type(supertype, opt->strtab));
        ast_free_unattached(typeparams);
        return AST_ERROR;
      }

      if(ast_childcount(subtype) != ast_childcount(supertype))
      {
        ast_error(opt->check.errors, subtype, "the subtype and the supertype "
          "in an iftype condition must have the same cardinality");
        ast_free_unattached(typeparams);
        return AST_ERROR;
      }

      ast_t* sub_child = ast_child(subtype);
      ast_t* super_child = ast_child(supertype);
      while(sub_child != NULL)
      {
        ast_t* typeparam = make_iftype_typeparam(opt, sub_child, super_child,
          ast, "condition");
        if(typeparam == NULL)
        {
          free_iftype_typeparams(ast, typeparams);
          return AST_ERROR;
        }

        if(!set_scope(opt, ast, ast_child(typeparam), typeparam, true))
        {
          ast_free_unattached(typeparam);
          free_iftype_typeparams(ast, typeparams);
          return AST_ERROR;
        }

        ast_add(typeparams, typeparam);
        sub_child = ast_sibling(sub_child);
        super_child = ast_sibling(super_child);
      }

      break;
    }

    default:
      not_a_typeparam(opt, subtype, "condition");
      ast_free_unattached(typeparams);
      return AST_ERROR;
  }

  ast_replace(&typeparam_store, typeparams);
  return AST_OK;
}

static bool scope_assign(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_ASSIGN);
  AST_GET_CHILDREN(ast, left, right);

  // Scope the right side before the left side so a local declared on the left
  // enters the enclosing scope after its initialiser is scoped. Nested scopes
  // inside the initialiser may reuse the local's name, while same-scope
  // declarations on the right still clash when the left is scoped.
  if(!ast_passes_subtree(&right, opt, PASS_SCOPE))
    return false;

  return true;
}

static bool set_scope_guard(pass_opt_t* opt, ast_t* method, ast_t* typeparam)
{
  ast_t* id = ast_child(typeparam);
  pony_assert(ast_id(id) == TK_ID);
  const char* name = ast_name(id);

  if(ast_set(method, name, typeparam, SYM_NONE, true, opt->strtab))
    return true;

  // The name already exists in the method's local scope. This happens when
  // an AND guard constrains the same type parameter twice, or when the guard
  // constrains a method-level type parameter. In both cases
  // make_iftype_typeparam already built the correct narrowed constraint from
  // the existing entry; replace it.
  symtab_t* symtab = ast_get_symtab(method);

  if((symtab != NULL) && symtab_replace(symtab, name, typeparam, opt->strtab))
    return true;

  ast_error(opt->check.errors, id, "can't reuse name '%s'", name);
  return false;
}

// The method's symbol table already maps each narrowed name to its node, so the
// guard keeps those nodes even when it fails; freeing them would leave the
// table pointing at freed nodes.
static void store_guard_typeparams(ast_t* typeparam_store, ast_t* typeparams)
{
  ast_swap(typeparam_store, typeparams);
  ast_free_unattached(typeparam_store);
}

static ast_result_t scope_iftype_guard(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_IFTYPEGUARD);

  AST_GET_CHILDREN(ast, subtype, supertype, typeparam_store);

  // Walk past compound guard nodes to find the method.
  ast_t* method = ast_parent(ast);
  if(ast_id(method) == TK_IFTYPEGUARD_AND)
    method = ast_parent(method);

  pony_assert(ast_id(typeparam_store) == TK_NONE);
  ast_t* typeparams = ast_from(ast, TK_TYPEPARAMS);

  switch(ast_id(subtype))
  {
    case TK_NOMINAL:
    {
      ast_t* typeparam = make_iftype_typeparam(opt, subtype, supertype,
        method, "guard");
      if(typeparam == NULL)
      {
        ast_free_unattached(typeparams);
        return AST_ERROR;
      }

      if(!set_scope_guard(opt, method, typeparam))
      {
        ast_free_unattached(typeparam);
        ast_free_unattached(typeparams);
        return AST_ERROR;
      }

      ast_add(typeparams, typeparam);
      break;
    }

    case TK_TUPLETYPE:
    {
      if(ast_id(supertype) != TK_TUPLETYPE)
      {
        ast_error(opt->check.errors, subtype, "the subtype in an iftype guard "
          "is a tuple but the supertype is not");
        ast_free_unattached(typeparams);
        return AST_ERROR;
      }

      if(ast_childcount(subtype) != ast_childcount(supertype))
      {
        ast_error(opt->check.errors, subtype, "the subtype and the supertype "
          "in an iftype guard must have the same cardinality");
        ast_free_unattached(typeparams);
        return AST_ERROR;
      }

      ast_t* sub_child = ast_child(subtype);
      ast_t* super_child = ast_child(supertype);
      while(sub_child != NULL)
      {
        ast_t* typeparam = make_iftype_typeparam(opt, sub_child, super_child,
          method, "guard");
        if(typeparam == NULL)
        {
          store_guard_typeparams(typeparam_store, typeparams);
          return AST_ERROR;
        }

        if(!set_scope_guard(opt, method, typeparam))
        {
          ast_free_unattached(typeparam);
          store_guard_typeparams(typeparam_store, typeparams);
          return AST_ERROR;
        }

        ast_add(typeparams, typeparam);
        sub_child = ast_sibling(sub_child);
        super_child = ast_sibling(super_child);
      }

      break;
    }

    default:
      not_a_typeparam(opt, subtype, "guard");
      ast_free_unattached(typeparams);
      return AST_ERROR;
  }

  store_guard_typeparams(typeparam_store, typeparams);
  return AST_OK;
}

// Whether `sub`, the subject of a branch of an `or` guard on `method`, is a
// single type parameter in scope, as every branch narrows the same one.
// Reports an error if it isn't.
static bool or_guard_subject_ok(pass_opt_t* opt, ast_t* method, ast_t* sub)
{
  if(subject_typeparam(method, sub) != NULL)
    return check_subject_no_cap(opt, sub, "guard");

  ast_error(opt->check.errors, sub,
    "the subtype in each branch of an iftype 'or' guard must be a single "
    "type parameter");
  return false;
}

static ast_result_t scope_iftype_guard_or(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_IFTYPEGUARD_OR);

  ast_t* method = ast_parent(ast);

  // Collect all unique type parameter names across branches, then build a
  // union constraint for each.

  // First child drives which parameters get narrowed. Each parameter's
  // supertype is unioned with matching supertypes from subsequent children.
  ast_t* first = ast_child(ast);
  pony_assert(ast_id(first) == TK_IFTYPEGUARD);

  AST_GET_CHILDREN(first, first_sub, first_super, first_store);

  pony_assert(ast_id(first_store) == TK_NONE);

  if(!or_guard_subject_ok(opt, method, first_sub))
    return AST_ERROR;

  const char* name = ast_name(ast_childidx(first_sub, 1));

  // Build union of supertypes from all branches. All branches must constrain
  // the same type parameter.
  bool modified = false;
  ast_t* union_super = narrowing_right(first_sub, first_super, &modified);

  ast_t* other = ast_sibling(first);
  while(other != NULL)
  {
    pony_assert(ast_id(other) == TK_IFTYPEGUARD);
    ast_t* o_sub = ast_child(other);
    ast_t* o_super = ast_childidx(other, 1);

    if(!or_guard_subject_ok(opt, method, o_sub))
    {
      ast_free_unattached(union_super);
      return AST_ERROR;
    }

    const char* o_name = ast_name(ast_childidx(o_sub, 1));
    if(o_name != name)
    {
      ast_error(opt->check.errors, o_sub,
        "all branches of an 'or' guard must constrain the same type "
        "parameter");
      ast_error_continue(opt->check.errors, first_sub,
        "first branch constrains '%s'", name);
      ast_free_unattached(union_super);
      return AST_ERROR;
    }

    ast_t* o_right = narrowing_right(o_sub, o_super, &modified);

    BUILD(u, union_super,
      NODE(TK_UNIONTYPE,
        TREE(union_super)
        TREE(o_right)));
    union_super = u;

    other = ast_sibling(other);
  }

  ast_t* typeparam = make_narrowing(opt, first_sub, union_super, method,
    modified, "guard");

  if(typeparam == NULL)
    return AST_ERROR;

  if(!set_scope_guard(opt, method, typeparam))
  {
    ast_free_unattached(typeparam);
    return AST_ERROR;
  }

  // Store the narrowed typeparam on the first child's typeparam_store.
  ast_t* typeparams = ast_from(first, TK_TYPEPARAMS);
  ast_add(typeparams, typeparam);
  ast_swap(first_store, typeparams);
  ast_free_unattached(first_store);

  return AST_OK;
}

// A field initialiser of a non-actor object literal is its own scope: a local
// it declares is visible only in it ("A local declared in a sub-expression is
// visible only in that sub-expression", design/PONY_LANGUAGE_DESIGN.md). A
// lambda's capture value is a field initialiser of the lambda's literal, so
// the same holds. It runs where the literal is written, so the scope is inside
// the enclosing scope. For an object literal, the scope and refer passes run
// on the initialiser when the refer pass reaches the literal (refer_object). A
// capture value goes through the passes with the rest of the lambda. An actor
// literal's field initialisers run in the actor's constructors instead, as a
// named actor's do.
//
// The scope is a seq marked with FIELD_INIT_ANNOTATION around the initialiser.
// Keep the seq even when empty so set_scope isolates nested-block locals and
// pass_scope/pass_refer find the FIELD_INIT_ANNOTATION boundary.
static bool scope_field_init(pass_opt_t* opt, ast_t* init, bool capture)
{
  if(ast_id(init) == TK_NONE)
    return true;

  pass_id pass = (pass_id)ast_checkflag(init, AST_FLAG_PASS_MASK);

  // A value the refer pass has checked was scoped where it is written: a
  // capture value in a literal made from a lambda, or a capture value of a
  // partial application.
  if(pass >= PASS_REFER)
    return true;

  // The scope pass runs again on a literal inside the class made from another
  // literal, after capture_from_type in expr/lambda.c empties the class's
  // symbol tables. Declare the initialiser's names again.
  if(pass == PASS_SCOPE)
    ast_resetpass(init, PASS_SUGAR);

  if(ast_has_annotation(init, FIELD_INIT_ANNOTATION, opt->strtab))
    return ast_passes_subtree(&init, opt, PASS_SCOPE);

  BUILD(seq, init, NODE(TK_SEQ, AST_SCOPE));
  ast_swap(init, seq);
  ast_add(seq, init);
  ast_add_internal_annotation(seq, FIELD_INIT_ANNOTATION, opt->strtab);

  if(capture)
    ast_add_internal_annotation(seq, CAPTURE_VALUE_ANNOTATION, opt->strtab);

  return ast_passes_subtree(&seq, opt, PASS_SCOPE);
}

static bool find_literal_declared_member(pass_opt_t* opt, ast_t* literal,
  const char* name, const char* folded, const char** out_name,
  ast_t** out_site)
{
  const char* create_name = stringtab(opt->strtab, "create");

  if(folded == create_name)
  {
    *out_name = create_name;
    *out_site = literal;
    return true;
  }

  if((ast_id(literal) == TK_LAMBDA) || (ast_id(literal) == TK_BARELAMBDA))
  {
    ast_t* fn_name_node = ast_childidx(literal, 1);
    const char* fn_name = (ast_id(fn_name_node) == TK_ID) ?
      ast_name(fn_name_node) : stringtab(opt->strtab, "apply");

    if(folded == symtab_name_without_case(fn_name, opt->strtab))
    {
      *out_name = fn_name;
      *out_site = (ast_id(fn_name_node) == TK_ID) ? fn_name_node : literal;
      return true;
    }

    ast_t* captures = ast_childidx(literal, 4);

    for(ast_t* p = ast_child(captures); p != NULL; p = ast_sibling(p))
    {
      ast_t* id = ast_child(p);
      const char* cap_name = ast_name(id);

      if(is_name_dontcare(cap_name))
        continue;

      if((cap_name == name) ||
        (symtab_name_without_case(cap_name, opt->strtab) == folded))
      {
        *out_name = cap_name;
        *out_site = p;
        return true;
      }
    }

    return false;
  }

  ast_t* members = ast_childidx(literal, 2);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    const char* mem_name = NULL;

    switch(ast_id(p))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        mem_name = ast_name(ast_child(p));
        break;

      case TK_FUN:
      case TK_BE:
      case TK_NEW:
        mem_name = ast_name(ast_childidx(p, 1));
        break;

      default:
        break;
    }

    if((mem_name == NULL) || is_name_dontcare(mem_name))
      continue;

    if((mem_name == name) ||
      (symtab_name_without_case(mem_name, opt->strtab) == folded))
    {
      *out_name = mem_name;
      *out_site = p;
      return true;
    }
  }

  return false;
}

static bool check_duplicate_literal_names(pass_opt_t* opt, ast_t* list)
{
  bool is_captures = (ast_id(list) == TK_LAMBDACAPTURES);
  symtab_t* seen = symtab_new();
  bool ok = true;

  for(ast_t* p = ast_child(list); p != NULL; p = ast_sibling(p))
  {
    if(!is_captures)
    {
      token_id id = ast_id(p);

      if((id != TK_FVAR) && (id != TK_FLET) && (id != TK_EMBED))
        continue;
    }

    ast_t* id_node = ast_child(p);
    const char* name = ast_name(id_node);

    if(is_name_dontcare(name))
      continue;

    if(!check_not_this_case(opt, id_node))
    {
      ok = false;
      continue;
    }

    if(!symtab_add(seen, name, p, SYM_DEFINED, opt->strtab))
    {
      ast_t* prev = symtab_find(seen, name, NULL);
      ast_t* prev_nocase = symtab_find_case(seen, name, NULL, opt->strtab);
      ast_error(opt->check.errors, id_node, "can't reuse name '%s'", name);
      ast_error_continue(opt->check.errors, prev_nocase,
        "previous use of '%s'%s",
        (prev == NULL) ? ast_name(ast_child(prev_nocase)) : name,
        (prev == NULL) ? " differs only by case" : "");
      ok = false;
    }
  }

  symtab_free(seen);
  return ok;
}

// Check initialiser locals against syntactically visible literal members
// before PASS_REFER visits the initialisers (during PASS_SCOPE for lambdas
// and at the start of refer_object for non-actor object literals) so clashes
// report before a self-reference fails. expr/lambda.c (expr_object) runs
// pass/traits.c (check_entity_shadowing) after the anonymous type completes
// PASS_TRAITS to check against inherited methods, implicit captures, and
// primitive eq/ne.
static bool check_init_declared_clashes_walk(pass_opt_t* opt, ast_t* ast,
  ast_t* literal, bool is_root)
{
  if((ast == NULL) || (!is_root && is_shadow_walk_boundary(ast, opt)))
    return true;

  bool ok = true;

  if(ast_has_scope(ast))
  {
    symtab_t* tab = ast_get_symtab(ast);
    size_t i = HASHMAP_BEGIN;
    symbol_t* sym;

    while((sym = symtab_next(tab, &i)) != NULL)
    {
      if(sym->def == NULL)
        continue;

      token_id def_id = ast_id(sym->def);

      if((def_id != TK_VAR) && (def_id != TK_LET) &&
        (def_id != TK_MATCH_CAPTURE))
        continue;

      const char* folded = symtab_name_without_case(sym->name, opt->strtab);
      const char* mem_name = NULL;
      ast_t* mem_site = NULL;

      if(find_literal_declared_member(opt, literal, sym->name, folded,
        &mem_name, &mem_site))
      {
        ast_error(opt->check.errors, sym->def,
          "can't reuse name '%s'", sym->name);

        if(mem_name == sym->name)
          ast_error_continue(opt->check.errors, mem_site,
            "previous use of '%s'", sym->name);
        else
          ast_error_continue(opt->check.errors, mem_site,
            "previous use of '%s' differs only by case", mem_name);

        ok = false;
      }
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!check_init_declared_clashes_walk(opt, child, literal, false))
      ok = false;
  }

  return ok;
}

static bool check_init_declared_clashes(pass_opt_t* opt, ast_t* init,
  ast_t* literal)
{
  return check_init_declared_clashes_walk(opt, init, literal, true);
}

static ast_result_t scope_lambda(pass_opt_t* opt, ast_t* ast)
{
  ast_t* captures = ast_childidx(ast, 4);
  ast_result_t r = AST_OK;

  for(ast_t* p = ast_child(captures); p != NULL; p = ast_sibling(p))
  {
    if(!scope_field_init(opt, ast_childidx(p, 2), true))
      r = AST_ERROR;
  }

  if(!ast_has_annotation(ast, PARTIAL_APP_ANNOTATION, opt->strtab))
  {
    if(!check_duplicate_literal_names(opt, captures))
      r = AST_ERROR;

    for(ast_t* p = ast_child(captures); p != NULL; p = ast_sibling(p))
    {
      ast_t* val = ast_childidx(p, 2);

      if(ast_has_annotation(val, FIELD_INIT_ANNOTATION, opt->strtab) &&
        !check_init_declared_clashes(opt, val, ast))
        r = AST_ERROR;
    }
  }

  return r;
}

bool scope_object_field_inits(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_OBJECT);
  ast_t* members = ast_childidx(ast, 2);
  bool ok = true;

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    switch(ast_id(p))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
      {
        if(!scope_field_init(opt, ast_childidx(p, 2), false))
          ok = false;

        break;
      }

      default: {}
    }
  }

  if(!ast_has_annotation(ast, PARTIAL_APP_ANNOTATION, opt->strtab) &&
    !ast_has_annotation(ast, LAMBDA_OBJECT_ANNOTATION, opt->strtab))
  {
    for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
    {
      switch(ast_id(p))
      {
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
        {
          ast_t* init = ast_childidx(p, 2);

          if(ast_has_annotation(init, FIELD_INIT_ANNOTATION, opt->strtab) &&
            !check_init_declared_clashes(opt, init, ast))
            ok = false;

          break;
        }

        default: {}
      }
    }
  }

  return ok;
}

static bool object_literal_declares_be(ast_t* literal)
{
  ast_t* members = ast_childidx(literal, 2);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == TK_BE)
      return true;
  }

  return false;
}

static ast_result_t scope_object(pass_opt_t* opt, ast_t* ast)
{
  ast_t* members = ast_childidx(ast, 2);
  ast_result_t r = AST_OK;

  if(!ast_has_annotation(ast, PARTIAL_APP_ANNOTATION, opt->strtab) &&
    !ast_has_annotation(ast, LAMBDA_OBJECT_ANNOTATION, opt->strtab))
  {
    if(!check_duplicate_literal_names(opt, members))
      r = AST_ERROR;
  }

  // Without a provides list, actor status is determined solely by direct
  // behaviours, so non-actor field initialisers can be scoped in PASS_SCOPE.
  // Otherwise defer to refer_object once inherited behaviours are resolved.
  if((ast_id(ast_childidx(ast, 1)) == TK_NONE) &&
    !object_literal_declares_be(ast))
  {
    if(!scope_object_field_inits(opt, ast))
      r = AST_ERROR;
  }

  return r;
}

// Whether `seq` is the left side of an assignment, or part of one through
// tuples and sequences.
static bool is_assign_left(ast_t* seq)
{
  ast_t* child = seq;
  ast_t* p = ast_parent(seq);

  while((p != NULL) && ((ast_id(p) == TK_TUPLE) || (ast_id(p) == TK_SEQ)))
  {
    child = p;
    p = ast_parent(p);
  }

  return (p != NULL) && (ast_id(p) == TK_ASSIGN) && (ast_child(p) == child);
}

// Whether `seq` is a sub-expression sequence: a local declared in `seq` ends
// where `seq` ends ("A local declared in a sub-expression is visible only in
// that sub-expression", design/PONY_LANGUAGE_DESIGN.md). A branch or a body is
// a block, and the parser gives it a scope. Unparenthesized `if`/`elseif`
// conditions, `while` conditions, and `match` guards bind in their construct's
// scope (`TK_IF`, `TK_WHILE`, `TK_CASE`) and end where that construct ends.
// Parenthesized ones are sub-expressions.
static bool is_subexpr_seq(pass_opt_t* opt, ast_t* seq)
{
  pony_assert(ast_id(seq) == TK_SEQ);
  ast_t* parent = ast_parent(seq);

  if(parent == NULL)
    return false;

  if(ast_has_annotation(seq, MOVED_SUBEXPR_ANNOTATION, opt->strtab))
    return true;

  switch(ast_id(parent))
  {
    case TK_POSITIONALARGS:
    case TK_NAMEDARG:
    case TK_UPDATEARG:
    case TK_TUPLE:
      return true;

    case TK_MATCH:
      // The operand.
      if(ast_child(parent) == seq)
        return true;
      break;

    default: {}
  }

  return ast_checkflag(seq, AST_FLAG_IN_PARENS) != 0;
}

bool scope_ends_locals(pass_opt_t* opt, ast_t* ast)
{
  return (ast_id(ast) == TK_SEQ) && is_subexpr_seq(opt, ast) &&
    !is_assign_left(ast);
}

// Give the sub-expression that declares the local `decl` its own scope, if it
// has none. Most sub-expressions declare nothing and need no scope.
//
// local_region (pass/refer.c) relies on this scope being the nearest one of
// scope_ends_locals, the parser's scopes, and the code that replaces the
// local's `for` or `with`. A wider scope could make an actor literal consume an
// outer variable that a field initialiser never consumes.
static void scope_subexpr(pass_opt_t* opt, ast_t* decl)
{
  for(ast_t* p = ast_parent(decl); (p != NULL) && !ast_has_scope(p);
    p = ast_parent(p))
  {
    if(ast_id(p) != TK_SEQ)
      continue;

    if(ast_is_type_field_init(p))
    {
      ast_scope(p);
      return;
    }

    if(!scope_ends_locals(opt, p))
      continue;

    // A field initialiser's own sequence needs no scope: the sequence around
    // it is the scope.
    ast_t* parent = ast_parent(p);

    if(ast_has_annotation(parent, FIELD_INIT_ANNOTATION, opt->strtab) ||
      ast_is_type_field_init(parent))
      continue;

    ast_scope(p);
    ast_add_internal_annotation(p, SUBEXPR_SCOPE_ANNOTATION, opt->strtab);
    return;
  }
}

bool scope_is_subexpr_scope(pass_opt_t* opt, ast_t* ast)
{
  return ast_has_scope(ast) &&
    (ast_has_annotation(ast, SUBEXPR_SCOPE_ANNOTATION, opt->strtab) ||
      ast_has_annotation(ast, FIELD_INIT_ANNOTATION, opt->strtab) ||
      ast_is_type_field_init(ast));
}

// Bind each reference to a type parameter in `ast`, the narrowings of an iftype
// condition or a guard or a right side that was expanded, to the type
// parameter's narrowing in `scope`. The names in both can be resolved before
// the narrowings exist. With `A: T[A]`, the narrowing of A is a T of the
// narrowing.
static void rebind_typeparamrefs(ast_t* ast, ast_t* scope)
{
  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = ast_get(scope, ast_name(ast_child(ast)));

    if((def != NULL) && (ast_id(def) == TK_TYPEPARAM) &&
      (typeparam_root(def) == typeparam_root((ast_t*)ast_data(ast))))
      ast_setdata(ast, def);
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    rebind_typeparamrefs(child, scope);
}

// A written subject in the guard keeps its references, as the narrowings don't
// apply to it.
static void rebind_guard(ast_t* guard, ast_t* method)
{
  if(ast_id(guard) == TK_IFTYPEGUARD)
  {
    rebind_typeparamrefs(ast_childidx(guard, 2), method);

    if(iftype_written_right(guard) != NULL)
      rebind_typeparamrefs(ast_childidx(guard, 1), method);

    return;
  }

  for(ast_t* clause = ast_child(guard); clause != NULL;
    clause = ast_sibling(clause))
    rebind_guard(clause, method);
}

static ast_result_t narrow_guard(pass_opt_t* opt, ast_t* guard)
{
  switch(ast_id(guard))
  {
    case TK_IFTYPEGUARD:
      return scope_iftype_guard(opt, guard);

    case TK_IFTYPEGUARD_OR:
      return scope_iftype_guard_or(opt, guard);

    case TK_IFTYPEGUARD_AND:
      for(ast_t* p = ast_child(guard); p != NULL; p = ast_sibling(p))
      {
        ast_result_t r = scope_iftype_guard(opt, p);

        if(r != AST_OK)
          return r;
      }
      return AST_OK;

    default:
      return AST_OK;
  }
}

// Whether `type`, the constraint of a type parameter in scope at `scope`, names
// one that `owner`, an iftype or a guard, narrows. Names in it can be resolved
// or not.
static bool names_narrowed(ast_t* type, ast_t* scope, ast_t* owner)
{
  ast_t* name = NULL;

  if(ast_id(type) == TK_TYPEPARAMREF)
    name = ast_child(type);
  else if((ast_id(type) == TK_NOMINAL) && !names_package(type))
    name = ast_childidx(type, 1);

  if(name != NULL)
  {
    ast_t* def = ast_get(scope, ast_name(name));

    if((def != NULL) && typeparam_narrowed_by(def, owner) &&
      ((ast_id(type) == TK_NOMINAL) || (typeparam_root(def) ==
      typeparam_root((ast_t*)ast_data(type)))))
      return true;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(names_narrowed(child, scope, owner))
      return true;
  }

  return false;
}

// Adds to `store`, which `owner` has, a narrowing for each of `typeparams` that
// `owner` doesn't narrow and whose constraint names one that it does. Returns
// whether it added any.
static bool narrow_dependents_in(pass_opt_t* opt, ast_t* scope, ast_t* owner,
  ast_t* store, ast_t* typeparams)
{
  bool added = false;

  for(ast_t* p = ast_child(typeparams); p != NULL; p = ast_sibling(p))
  {
    const char* name = ast_name(ast_child(p));
    ast_t* def = ast_get(scope, name);

    if((def == NULL) || (ast_id(def) != TK_TYPEPARAM) ||
      (typeparam_root(def) != typeparam_root(p)) ||
      typeparam_narrowed_by(def, owner))
      continue;

    ast_t* constraint = ast_childidx(def, 1);

    if(!names_narrowed(constraint, scope, owner))
      continue;

    ast_set_copy_kind(constraint, COPY_SAME);
    ast_t* copy = ast_dup(constraint);
    ast_setflag_tree(copy, AST_FLAG_SYNTHESIZED);

    BUILD(typeparam, def,
      NODE(TK_TYPEPARAM,
        ID(name)
        TREE(copy)
        NONE));

    ast_setdata(typeparam, ast_data(def));
    ast_setflag(typeparam, AST_FLAG_DEPENDENT_NARROWING);
    ast_append(store, typeparam);

    bool ok = (scope == owner) ?
      set_scope(opt, scope, ast_child(typeparam), typeparam, true) :
      set_scope_guard(opt, scope, typeparam);
    pony_assert(ok);
    (void)ok;
    added = true;
  }

  return added;
}

// Narrows each type parameter in scope whose constraint names one that `owner`,
// an iftype or a guard, narrows. With `A <: Foo`, a `B: Bar[A]` is a Bar of the
// narrowed A where the condition holds. `scope` is the iftype or the guarded
// method.
static void narrow_dependents(pass_opt_t* opt, ast_t* scope, ast_t* owner)
{
  ast_t* clause = owner;

  switch(ast_id(owner))
  {
    case TK_IFTYPE:
    case TK_IFTYPEGUARD:
      break;

    case TK_IFTYPEGUARD_AND:
      // The new narrowings can depend on those of every clause.
      clause = ast_childlast(owner);
      break;

    case TK_IFTYPEGUARD_OR:
      // An `or` guard has one store.
      clause = ast_child(owner);
      break;

    default:
      return;
  }

  ast_t* store = typeparam_narrowing_store(clause);
  bool added;

  do
  {
    added = false;

    for(ast_t* p = scope; p != NULL; p = ast_parent(p))
    {
      ast_t* typeparams = NULL;

      switch(ast_id(p))
      {
        case TK_FUN:
        case TK_BE:
        case TK_NEW:
          typeparams = ast_childidx(p, 2);
          break;

        case TK_TYPE:
        case TK_INTERFACE:
        case TK_TRAIT:
        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_CLASS:
        case TK_ACTOR:
          typeparams = ast_childidx(p, 1);
          break;

        default: {}
      }

      if((typeparams != NULL) && narrow_dependents_in(opt, scope, owner, store,
        typeparams))
        added = true;
    }
  } while(added);
}

ast_result_t scope_narrowings(pass_opt_t* opt, ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_IFTYPE:
      if(scope_iftype(opt, ast) != AST_OK)
        return AST_FATAL;

      narrow_dependents(opt, ast, ast);
      rebind_typeparamrefs(ast_childidx(ast, 3), ast);

      if(iftype_written_right(ast) != NULL)
        rebind_typeparamrefs(ast_childidx(ast, 1), ast);

      return AST_OK;

    case TK_FUN:
    case TK_BE:
    case TK_NEW:
    {
      ast_t* guard = ast_childidx(ast, 5);

      if(narrow_guard(opt, guard) != AST_OK)
        return AST_FATAL;

      narrow_dependents(opt, ast, guard);
      rebind_guard(guard, ast);
      return AST_OK;
    }

    default:
      return AST_OK;
  }
}

ast_result_t pass_scope(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;

  switch(ast_id(ast))
  {
    case TK_USE:
      return use_command(ast, options);

    case TK_TYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return scope_entity(options, ast);

    case TK_VAR:
    case TK_LET:
      scope_subexpr(options, ast);
      // fallthrough

    case TK_PARAM:
    case TK_MATCH_CAPTURE:
      if(!set_scope(options, ast, ast_child(ast), ast, false))
        return AST_ERROR;
      break;

    case TK_TYPEPARAM:
      if(!set_scope(options, ast, ast_child(ast), ast, false))
        return AST_ERROR;

      // Store the original definition of the typeparam in the data field here.
      // It will be retained later if the typeparam def is copied via ast_dup.
      if(ast_data(ast) == NULL)
        ast_setdata(ast, ast);
      break;

    case TK_OBJECT:
      return scope_object(options, ast);

    case TK_LAMBDA:
      return scope_lambda(options, ast);

    case TK_ASSIGN:
      if(!scope_assign(options, ast))
        return AST_ERROR;
      break;

    default: {}
  }

  return AST_OK;
}
