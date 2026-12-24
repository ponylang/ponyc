#include "genexport.h"
#include "genname.h"
#include "genopt.h"
#include "../ast/ast.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/printbuf.h"
#include "../ast/stringtab.h"
#include "../pkg/package.h"
#include "../reach/reach.h"
#include "../type/assemble.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "paths.h"
#include "ponyassert.h"
#include "../../common/create_file.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

# define PATH_SLASH '/'

// Replace characters that aren't valid in a C identifier with underscores, in
// place.
static void sanitize_c_name(char* name)
{
  for(char* p = name; *p != '\0'; p++)
  {
    if(!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
      (*p >= '0' && *p <= '9') || *p == '_'))
      *p = '_';
  }
}

// The name of a header for an imported package, or of a C function in one.
typedef struct c_name_t
{
  // What the name is compared by. The names of headers are in lower case here,
  // because a file system can ignore the case.
  const char* key;
  const char* name;

  // The package that the header or the function is for, and the `use` that the
  // name comes from.
  ast_t* package;
  ast_t* use;

  // The exported method, or NULL for a header.
  const char* type_name;
  const char* method_name;
} c_name_t;

static size_t c_name_hash(c_name_t* n)
{
  return ponyint_hash_ptr(n->key);
}

static bool c_name_cmp(c_name_t* a, c_name_t* b)
{
  return a->key == b->key;
}

static void c_name_free(c_name_t* n)
{
  POOL_FREE(c_name_t, n);
}

DECLARE_HASHMAP(c_names, c_names_t, c_name_t);
DEFINE_HASHMAP(c_names, c_names_t, c_name_t, c_name_hash, c_name_cmp,
  c_name_free);

// Add `name` and return NULL, or return the name that's already there with the
// same key.
static c_name_t* add_c_name(c_names_t* names, const c_name_t* name)
{
  c_name_t key = *name;
  size_t index = HASHMAP_UNKNOWN;
  c_name_t* other = c_names_get(names, &key, &index);

  if(other != NULL)
    return other;

  c_name_t* n = POOL_ALLOC(c_name_t);
  *n = *name;
  c_names_put(names, n);
  return NULL;
}

static const char* c_type_for_pony_name(const char* name)
{
  if(strcmp(name, "Bool") == 0) return "bool";
  if(strcmp(name, "I8") == 0) return "int8_t";
  if(strcmp(name, "I16") == 0) return "int16_t";
  if(strcmp(name, "I32") == 0) return "int32_t";
  if(strcmp(name, "I64") == 0) return "int64_t";
  if(strcmp(name, "I128") == 0) return "__int128_t";
  if(strcmp(name, "ILong") == 0) return "long";
  if(strcmp(name, "ISize") == 0) return "intptr_t";
  if(strcmp(name, "U8") == 0) return "uint8_t";
  if(strcmp(name, "U16") == 0) return "uint16_t";
  if(strcmp(name, "U32") == 0) return "uint32_t";
  if(strcmp(name, "U64") == 0) return "uint64_t";
  if(strcmp(name, "U128") == 0) return "__uint128_t";
  if(strcmp(name, "ULong") == 0) return "unsigned long";
  if(strcmp(name, "USize") == 0) return "size_t";
  if(strcmp(name, "F32") == 0) return "float";
  if(strcmp(name, "F64") == 0) return "double";
  return NULL;
}

// Add each member of `type`, a union, to `members`. A member that's an alias is
// what the alias is for, and a member that's a union gives its own members.
// `owned` gets the unfolded aliases, which the caller frees.
static void add_union_members(ast_t* type, astlist_t** members,
  astlist_t** owned)
{
  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    ast_t* member = child;

    if(ast_id(member) == TK_TYPEALIASREF)
    {
      member = typealias_unfold(member);
      pony_assert(member != NULL);
      *owned = astlist_push(*owned, member);
    }

    if(ast_id(member) == TK_UNIONTYPE)
      add_union_members(member, members, owned);
    else
      *members = astlist_push(*members, member);
  }
}

typedef enum
{
  COVERS_NO,
  COVERS_YES,
  COVERS_UNDECIDED
} covers_t;

static covers_t covers_type(ast_t* super, ast_t* sub, bool equivalent,
  pass_opt_t* opt);

// Whether each child of `super` covers the same child of `sub`.
static covers_t covers_children(ast_t* super, ast_t* sub, bool equivalent,
  pass_opt_t* opt)
{
  if(ast_childcount(super) != ast_childcount(sub))
    return COVERS_NO;

  covers_t result = COVERS_YES;
  ast_t* sub_child = ast_child(sub);

  for(ast_t* child = ast_child(super); child != NULL;
    child = ast_sibling(child))
  {
    covers_t r = covers_type(child, sub_child, equivalent, opt);

    if(r == COVERS_NO)
      return COVERS_NO;

    if(r == COVERS_UNDECIDED)
      result = COVERS_UNDECIDED;

    sub_child = ast_sibling(sub_child);
  }

  return result;
}

static covers_t covers_by_subtype(ast_t* super, ast_t* sub, pass_opt_t* opt)
{
  bool expansive = false;
  bool non_monotone = false;

  if(is_subtype_constraint_exact_eph_noting_stops(sub, super, &expansive,
    &non_monotone, opt))
    return COVERS_YES;

  return (expansive || non_monotone) ? COVERS_UNDECIDED : COVERS_NO;
}

static bool covers_cap(ast_t* super, ast_t* sub)
{
  AST_GET_CHILDREN(super, super_pkg, super_id, super_args, super_cap,
    super_eph);
  AST_GET_CHILDREN(sub, sub_pkg, sub_id, sub_args, sub_cap, sub_eph);
  return is_cap_sub_cap_constraint_exact_eph(ast_id(sub_cap), ast_id(sub_eph),
    ast_id(super_cap), ast_id(super_eph));
}

static bool is_concrete_nominal(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) && is_concrete(type);
}

// Whether `sub` is a subtype of `super` with the same capability and
// ephemerality. If `equivalent` is true, `super` also has to be a subtype of
// `sub`. The subtype check stops at a generic type that's nested in itself more
// than four deep (#7553), so this goes through tuples and concrete types
// itself, and only uses the subtype check for what's in them.
static covers_t covers_type(ast_t* super, ast_t* sub, bool equivalent,
  pass_opt_t* opt)
{
  if((ast_id(super) == TK_TYPEALIASREF) || (ast_id(sub) == TK_TYPEALIASREF))
  {
    ast_t* u_super = (ast_id(super) == TK_TYPEALIASREF) ?
      typealias_unfold(super) : super;
    ast_t* u_sub = (ast_id(sub) == TK_TYPEALIASREF) ?
      typealias_unfold(sub) : sub;
    pony_assert((u_super != NULL) && (u_sub != NULL));
    covers_t result = covers_type(u_super, u_sub, equivalent, opt);

    if(u_super != super)
      ast_free_unattached(u_super);

    if(u_sub != sub)
      ast_free_unattached(u_sub);

    return result;
  }

  bool super_tuple = ast_id(super) == TK_TUPLETYPE;
  bool sub_tuple = ast_id(sub) == TK_TUPLETYPE;

  if(super_tuple && sub_tuple)
    return covers_children(super, sub, equivalent, opt);

  bool super_concrete = is_concrete_nominal(super);
  bool sub_concrete = is_concrete_nominal(sub);

  if((super_tuple && sub_concrete) || (super_concrete && sub_tuple))
    return COVERS_NO;

  if(super_concrete && sub_concrete)
  {
    if((ast_data(super) != ast_data(sub)) || !covers_cap(super, sub))
      return COVERS_NO;

    return covers_children(ast_childidx(super, 2), ast_childidx(sub, 2), true,
      opt);
  }

  covers_t result = covers_by_subtype(super, sub, opt);

  if(!equivalent || (result == COVERS_NO))
    return result;

  covers_t reverse = covers_by_subtype(sub, super, opt);
  return (reverse == COVERS_YES) ? result : reverse;
}

// Return the member of `members` that covers every member. Return NULL if
// there's none, or if a member is neither a tuple nor a concrete type. Sets
// `undecided` if there's none only because a subtype check stopped.
static ast_t* covering_member(astlist_t* members, bool* undecided,
  pass_opt_t* opt)
{
  *undecided = false;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    if((ast_id(astlist_data(m)) != TK_TUPLETYPE) &&
      !is_concrete_nominal(astlist_data(m)))
      return NULL;
  }

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    covers_t covers = COVERS_YES;

    for(astlist_t* other = members; (other != NULL) && (covers != COVERS_NO);
      other = astlist_next(other))
    {
      covers_t r = (other == m) ? COVERS_YES :
        covers_type(astlist_data(m), astlist_data(other), false, opt);

      if(r != COVERS_YES)
        covers = r;
    }

    if(covers == COVERS_YES)
    {
      *undecided = false;
      return astlist_data(m);
    }

    if(covers == COVERS_UNDECIDED)
      *undecided = true;
  }

  return NULL;
}

// `type`, from the signature of `fun`, with the type arguments of the exported
// type in place. If that gives an alias, returns what the alias is for. The
// caller frees the result with ast_free_unattached.
static ast_t* reify_signature_type(deferred_reification_t* fun, ast_t* type,
  pass_opt_t* opt)
{
  ast_t* r_type = deferred_reify(fun, type, opt);

  if(ast_id(r_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(r_type);
    pony_assert(unfolded != NULL);
    ast_free_unattached(r_type);
    r_type = unfolded;
  }

  return r_type;
}

// Like reify_signature_type, but if one member of a union covers the others,
// returns that member. Sets `undecided` if the compiler can't tell whether one
// does. `undecided` can be NULL if should_export_method accepts `fun`.
static ast_t* export_signature_type(deferred_reification_t* fun, ast_t* type,
  bool* undecided, pass_opt_t* opt)
{
  ast_t* r_type = reify_signature_type(fun, type, opt);
  bool cant_decide = false;

  if(undecided != NULL)
    *undecided = false;

  if(ast_id(r_type) != TK_UNIONTYPE)
    return r_type;

  astlist_t* members = NULL;
  astlist_t* owned = NULL;
  add_union_members(r_type, &members, &owned);
  ast_t* one = covering_member(members, &cant_decide, opt);

  if(undecided != NULL)
    *undecided = cant_decide;

  if(one != NULL)
  {
    // Reification turns a union of one number type into that type. A union that
    // stays a union is a pointer in the compiled function.
    pony_assert(!is_machine_word(one));
    one = ast_dup(one);
    ast_free_unattached(r_type);
    r_type = one;
  }

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(members);
  astlist_free(owned);
  return r_type;
}

static bool returns_none(deferred_reification_t* fun, pass_opt_t* opt)
{
  ast_t* result = export_signature_type(fun, ast_childidx(fun->ast, 4), NULL,
    opt);
  bool none = is_none(result);
  ast_free_unattached(result);
  return none;
}

static void print_c_type(printbuf_t* buf, deferred_reification_t* fun,
  ast_t* type, pass_opt_t* opt)
{
  ast_t* r_type = export_signature_type(fun, type, NULL, opt);
  pony_assert((ast_id(r_type) != TK_ARROW) &&
    (ast_id(r_type) != TK_TYPEPARAMREF));
  const char* c_name = NULL;

  if(ast_id(r_type) == TK_NOMINAL)
    c_name = c_type_for_pony_name(ast_name(ast_childidx(r_type, 1)));

  printbuf(buf, "%s", (c_name != NULL) ? c_name : "void*");
  ast_free_unattached(r_type);
}

// Whether `node` is a declaration that's marked with \c_api\.
static bool is_exported(ast_t* node, pass_opt_t* opt)
{
  switch(ast_id(node))
  {
    case TK_CLASS:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_ACTOR:
    case TK_TYPE:
      return ast_has_annotation(node, "c_api", opt->strtab);

    default:
      return false;
  }
}

static bool module_has_exports(ast_t* module, pass_opt_t* opt)
{
  for(ast_t* file = ast_child(module); file != NULL; file = ast_sibling(file))
  {
    for(ast_t* node = ast_child(file); node != NULL; node = ast_sibling(node))
    {
      if(is_exported(node, opt))
        return true;
    }
  }

  return false;
}

// Return the type that a \c_api\ class, primitive, struct, actor or type alias
// names, looking through aliases and viewpoints. Return NULL if an alias isn't
// for a single named type. An alias can name a type that can't be exported,
// such as a trait. The caller frees the result with ast_free_unattached.
static ast_t* export_type(ast_t* node, pass_opt_t* opt)
{
  ast_t* def = node;
  ast_t* typeargs = NULL;
  ast_t* unfolded = NULL;

  if(ast_id(node) == TK_TYPE)
  {
    ast_t* id = ast_child(node);
    BUILD(ref, id, NODE(TK_TYPEALIASREF, TREE(id) NONE NONE NONE));
    ast_setdata(ref, node);
    unfolded = typealias_unfold(ref);
    ast_free_unattached(ref);

    if((unfolded == NULL) || (ast_id(unfolded) != TK_NOMINAL))
    {
      ast_free_unattached(unfolded);
      return NULL;
    }

    def = (ast_t*)ast_data(unfolded);
    typeargs = ast_childidx(unfolded, 2);
  }

  ast_t* nominal = type_builtin_args(opt, def, ast_name(ast_child(def)),
    typeargs);
  ast_free_unattached(unfolded);
  return nominal;
}

// Whether `type`, from the signature of `fun`, has a C type. A tuple doesn't,
// and neither does a viewpoint that gives no type, such as `tag->Foo`. A bare
// lambda is a C function pointer, and ISO C doesn't guarantee that a `void*`
// can hold one. A union that check_unions reports has no C type either.
// I128 and U128 count as having one for every target: check_int128 reports them
// where not every C compiler has a type that matches.
static bool has_c_type(deferred_reification_t* fun, ast_t* type,
  pass_opt_t* opt)
{
  bool undecided;
  ast_t* r_type = export_signature_type(fun, type, &undecided, opt);
  token_id id = ast_id(r_type);
  bool bare = (id == TK_NOMINAL) && is_bare(r_type, opt);
  ast_free_unattached(r_type);
  return !undecided && (id != TK_TUPLETYPE) && (id != TK_ARROW) && !bare;
}

// Whether a method with the capability `cap` can have a receiver of the type
// that `def` defines. Without the FFI, a reference to a primitive is never iso,
// trn or ref, and a reference to an actor is never iso, trn or val.
static bool can_have_receiver(ast_t* def, token_id cap)
{
  switch(ast_id(def))
  {
    case TK_PRIMITIVE:
      return (cap == TK_VAL) || (cap == TK_BOX) || (cap == TK_TAG);

    case TK_ACTOR:
      return (cap == TK_REF) || (cap == TK_BOX) || (cap == TK_TAG);

    default:
      return true;
  }
}

// Whether C could call `fun`, the selected specialization of a method, if each
// type in its signature has a C type. C can't call a partial method, and a
// compile_intrinsic method has no function to call.
static bool is_callable(ast_t* fun)
{
  AST_GET_CHILDREN(fun, cap, id, typeparams, params, result, guard, can_error,
    body);

  // A method that returns None has a None after the compile_intrinsic.
  ast_t* first = ast_child(body);
  return (ast_id(can_error) != TK_QUESTION) &&
    ((first == NULL) || (ast_id(first) != TK_COMPILE_INTRINSIC));
}

// Whether C can call `fun`, and each type in its signature has a C type.
static bool should_export_method(deferred_reification_t* fun, pass_opt_t* opt)
{
  if(!is_callable(fun->ast))
    return false;

  AST_GET_CHILDREN(fun->ast, cap, id, typeparams, params, result);

  if(!has_c_type(fun, result, opt))
    return false;

  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    if(!has_c_type(fun, ast_childidx(param, 1), opt))
      return false;
  }

  return true;
}

// The first method of a member, if it's a public, non-bare, non-generic `fun`.
// Otherwise NULL. The specializations of a method all have the same name,
// receiver capability and number of type parameters, so this doesn't depend on
// which one is selected.
static ast_t* public_method(ast_t* member)
{
  ast_t* method = (ast_id(member) == TK_METHODGROUP) ?
    ast_child(member) : member;

  if(ast_id(method) != TK_FUN)
    return NULL;

  AST_GET_CHILDREN(method, cap, id, typeparams);

  // A bare function has no receiver.
  if((ast_id(cap) == TK_AT) || (ast_name(id)[0] == '_') ||
    (ast_id(typeparams) != TK_NONE))
    return NULL;

  return method;
}

// Return the specialization that C would call for `member`, a member of the
// definition of the type `type`. Return NULL if public_method does, or if C has
// no receiver with the capability of the method. The result can still be a
// method that is_callable rejects. Sets `cap` to the capability that it's
// selected for. `type` has to outlive the result, which the caller frees with
// deferred_reify_free.
static deferred_reification_t* select_method(ast_t* type, ast_t* member,
  token_id* cap, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(type);
  ast_t* first = public_method(member);

  if((first == NULL) || !can_have_receiver(def, ast_id(ast_child(first))))
    return NULL;

  AST_GET_CHILDREN(first, cap_ast, id);
  *cap = ast_id(cap_ast);

  if((ast_id(def) == TK_PRIMITIVE) && (*cap == TK_BOX))
    *cap = TK_VAL;

  return reach_selected_method(type, *cap, ast_name(id), opt);
}

// Set `method` to the export of `member`, a member of the definition of the
// type `type`. Return false if the member isn't exported. `type` has to outlive
// method->fun, which the caller frees with deferred_reify_free.
static bool export_method(const char* type_name, ast_t* type, ast_t* member,
  c_export_t* method, pass_opt_t* opt)
{
  token_id cap = TK_NONE;
  deferred_reification_t* fun = select_method(type, member, &cap, opt);

  if(fun == NULL)
    return false;

  if(!should_export_method(fun, opt))
  {
    deferred_reify_free(fun);
    return false;
  }

  c_export_t result = {type_name, ast_name(ast_childidx(fun->ast, 1)), type,
    member, cap, returns_none(fun, opt), fun};
  *method = result;
  return true;
}

// Call `fn` for each method that the \c_api\ declaration `decl` exports.
static void each_method(ast_t* decl, c_export_fn fn, void* arg,
  pass_opt_t* opt)
{
  ast_t* type = export_type(decl, opt);

  if(type == NULL)
    return;

  ast_t* def = (ast_t*)ast_data(type);

  for(ast_t* member = ast_child(ast_childidx(def, 4)); member != NULL;
    member = ast_sibling(member))
  {
    c_export_t method;

    if(!export_method(ast_name(ast_child(decl)), type, member, &method, opt))
      continue;

    fn(&method, arg, opt);
    deferred_reify_free(method.fun);
  }

  ast_free_unattached(type);
}

// The C type that the compiled function of `fun` has for `type`, from its
// signature, or NULL if C has none. A type that's still a union with the type
// arguments in place is a pointer there. So is None, and only the wrapper for C
// returns void.
static const char* compiled_c_type(deferred_reification_t* fun, ast_t* type,
  pass_opt_t* opt)
{
  ast_t* r_type = reify_signature_type(fun, type, opt);
  const char* c_name = "void*";

  if((ast_id(r_type) == TK_TUPLETYPE) || (ast_id(r_type) == TK_ARROW))
  {
    c_name = NULL;
  } else if(ast_id(r_type) == TK_NOMINAL) {
    const char* number = c_type_for_pony_name(
      ast_name(ast_childidx(r_type, 1)));

    if(number != NULL)
      c_name = number;
  }

  ast_free_unattached(r_type);
  return c_name;
}

// Whether `type`, from the signature of `fun`, is an I128 or a U128.
static bool is_int128(deferred_reification_t* fun, ast_t* type,
  pass_opt_t* opt)
{
  ast_t* r_type = reify_signature_type(fun, type, opt);
  bool int128 = is_literal(r_type, "I128") || is_literal(r_type, "U128");
  ast_free_unattached(r_type);
  return int128;
}

bool genexport_same_c_function(const c_export_t* method,
  deferred_reification_t* fun, pass_opt_t* opt)
{
  if(!is_callable(fun->ast))
    return false;

  AST_GET_CHILDREN(method->fun->ast, cap, id, typeparams, params, result);
  AST_GET_CHILDREN(fun->ast, f_cap, f_id, f_typeparams, f_params, f_result);
  const char* c_name = compiled_c_type(fun, f_result, opt);

  if((c_name == NULL) ||
    (strcmp(c_name, compiled_c_type(method->fun, result, opt)) != 0))
    return false;

  ast_t* f_param = ast_child(f_params);

  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    c_name = compiled_c_type(fun, ast_childidx(f_param, 1), opt);

    if((c_name == NULL) || (strcmp(c_name,
      compiled_c_type(method->fun, ast_childidx(param, 1), opt)) != 0))
      return false;

    f_param = ast_sibling(f_param);
  }

  return true;
}

void genexport_each(ast_t* module, c_export_fn fn, void* arg, pass_opt_t* opt)
{
  for(ast_t* file = ast_child(module); file != NULL; file = ast_sibling(file))
  {
    for(ast_t* node = ast_child(file); node != NULL; node = ast_sibling(node))
    {
      if(is_exported(node, opt))
        each_method(node, fn, arg, opt);
    }
  }
}

// A C function that the program declares with `use @`.
typedef struct c_decl_t
{
  const char* name;
  ast_t* decl;
} c_decl_t;

static size_t c_decl_hash(c_decl_t* d)
{
  return ponyint_hash_ptr(d->name);
}

static bool c_decl_cmp(c_decl_t* a, c_decl_t* b)
{
  return a->name == b->name;
}

static void c_decl_free(c_decl_t* d)
{
  POOL_FREE(c_decl_t, d);
}

DECLARE_HASHMAP(c_decls, c_decls_t, c_decl_t);
DEFINE_HASHMAP(c_decls, c_decls_t, c_decl_t, c_decl_hash, c_decl_cmp,
  c_decl_free);

static ast_t* find_c_decl(c_decls_t* decls, const char* name)
{
  c_decl_t key = {name, NULL};
  size_t index = HASHMAP_UNKNOWN;
  c_decl_t* found = c_decls_get(decls, &key, &index);
  return (found != NULL) ? found->decl : NULL;
}

// Add the first declaration of each C function in the program. This ignores the
// condition of a `use`, so that a program has the same errors on every
// platform.
static void add_c_decls(c_decls_t* decls, ast_t* program, pass_opt_t* opt)
{
  for(ast_t* module = ast_child(program); module != NULL;
    module = ast_sibling(module))
  {
    // The last file of a package comes first in the AST. Go backwards, so that
    // the first declaration is the one in the first file.
    for(ast_t* file = ast_childlast(module); file != NULL;
      file = ast_previous(file))
    {
      for(ast_t* use = ast_child(file); use != NULL; use = ast_sibling(use))
      {
        if(ast_id(use) != TK_USE)
          continue;

        ast_t* decl = ast_childidx(use, 1);

        if(ast_id(decl) != TK_FFIDECL)
          continue;

        // The name in the AST starts with an @.
        const char* name = stringtab(opt->strtab,
          ast_name(ast_child(decl)) + 1);

        if(find_c_decl(decls, name) != NULL)
          continue;

        c_decl_t* d = POOL_ALLOC(c_decl_t);
        d->name = name;
        d->decl = decl;
        c_decls_put(decls, d);
      }
    }
  }
}

typedef struct check_state_t
{
  ast_t* module;
  ast_t* export_decl;
  c_decls_t* c_decls;
  size_t count;
  bool ok;
} check_state_t;

static void check_method(const c_export_t* method, void* arg, pass_opt_t* opt)
{
  check_state_t* state = (check_state_t*)arg;
  state->count++;

  const char* symbol = genname_export(state->module, method->type_name,
    method->method_name, opt->strtab);

  if(strcmp(symbol, GENNAME_RUNTIME_OVERRIDE_DEFAULTS) == 0)
  {
    ast_error(opt->check.errors, method->member, "this method can't be "
      "exported to C as '%s': the runtime calls Main's "
      "runtime_override_defaults method by that name", symbol);
    ast_error_continue(opt->check.errors, method->member,
      "give the method a different name");
    state->ok = false;
    return;
  }

  ast_t* c_decl = find_c_decl(state->c_decls, symbol);

  if(c_decl != NULL)
  {
    errors_t* errors = opt->check.errors;
    ast_error(errors, state->export_decl, "the C function for this type's "
      "method '%s' has the same name as a C function that the program "
      "declares: '%s'", method->method_name, symbol);
    ast_error_continue(errors, c_decl, "the other C function is declared here");

    if(ast_id(state->export_decl) == TK_TYPE)
      ast_error_continue(errors, state->export_decl,
        "give the type alias a different name");
    else
      ast_error_continue(errors, state->export_decl,
        "give the type or the method a different name");

    ast_error_continue(errors, c_decl, "if '%s' is meant to be the Pony method "
      "here, remove this declaration and call the method from Pony", symbol);
    state->ok = false;
  }
}

// Add an Info line to the last error for each method of `type` that would be
// exported with another receiver capability.
static void explain_capabilities(ast_t* type, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(type);
  bool actor = ast_id(def) == TK_ACTOR;

  for(ast_t* member = ast_child(ast_childidx(def, 4)); member != NULL;
    member = ast_sibling(member))
  {
    ast_t* method = public_method(member);

    if(method == NULL)
      continue;

    AST_GET_CHILDREN(method, cap, id);

    if(can_have_receiver(def, ast_id(cap)))
      continue;

    deferred_reification_t* fun = reach_selected_method(type, ast_id(cap),
      ast_name(id), opt);

    if(fun == NULL)
      continue;

    if(should_export_method(fun, opt))
    {
      ast_error_continue(opt->check.errors, method, "C can't call '%s': %s is "
        "never %s, so change the method to a 'fun box', 'fun %s' or 'fun tag'",
        ast_name(id), actor ? "an actor" : "a primitive", ast_get_print(cap),
        actor ? "ref" : "val");
    }

    deferred_reify_free(fun);
  }
}

// Whether the compiler can tell if one member of `type`, from the signature of
// `fun`, covers the others. Reports an error if it can't.
static bool check_union(ast_t* decl, deferred_reification_t* fun, ast_t* type,
  pass_opt_t* opt)
{
  bool undecided;
  ast_t* r_type = export_signature_type(fun, type, &undecided, opt);

  if(undecided)
  {
    ast_error(opt->check.errors, type, "can't export the method '%s' of '%s' "
      "to C: the compiler can't decide whether the members of %s are all one "
      "type", ast_name(ast_childidx(fun->ast, 1)), ast_name(ast_child(decl)),
      ast_print_type(r_type, opt->strtab));
    ast_error_continue(opt->check.errors, decl, "the type is exported here");
  }

  ast_free_unattached(r_type);
  return !undecided;
}

// `decl` exports `type`. Check the unions in the signature of each of its
// methods that C could call, even if the method isn't exported because another
// type in its signature has no C type. Reports at most one error for a method.
static bool check_unions(ast_t* decl, ast_t* type, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(type);
  bool ok = true;

  for(ast_t* member = ast_child(ast_childidx(def, 4)); member != NULL;
    member = ast_sibling(member))
  {
    token_id cap;
    deferred_reification_t* fun = select_method(type, member, &cap, opt);

    if(fun == NULL)
      continue;

    if(is_callable(fun->ast))
    {
      AST_GET_CHILDREN(fun->ast, fun_cap, id, typeparams, params, result);
      bool method_ok = true;

      for(ast_t* param = ast_child(params); (param != NULL) && method_ok;
        param = ast_sibling(param))
        method_ok = check_union(decl, fun, ast_childidx(param, 1), opt);

      if(!method_ok || !check_union(decl, fun, result, opt))
        ok = false;
    }

    deferred_reify_free(fun);
  }

  return ok;
}

// The first 128-bit integer in the signature of `fun`: the type of a parameter,
// or the result. NULL if there's none.
static ast_t* find_int128(deferred_reification_t* fun, pass_opt_t* opt)
{
  ast_t* params = ast_childidx(fun->ast, 3);

  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    ast_t* type = ast_childidx(param, 1);

    if(is_int128(fun, type, opt))
      return type;
  }

  ast_t* result = ast_childidx(fun->ast, 4);
  return is_int128(fun, result, opt) ? result : NULL;
}

typedef struct int128_state_t
{
  ast_t* export_decl;
  bool found;
} int128_state_t;

static void report_int128(const c_export_t* method, void* arg,
  pass_opt_t* opt)
{
  int128_state_t* state = (int128_state_t*)arg;
  errors_t* errors = opt->check.errors;
  ast_t* int128 = find_int128(method->fun, opt);

  if(int128 == NULL)
    return;

  if(!state->found)
    ast_error(errors, state->export_decl, "this type can't be exported to C "
      "for this target: it has methods with an I128 or a U128, and not every C "
      "compiler for the target has a type that matches");

  ast_error_continue(errors, int128, "method '%s' has one here",
    method->method_name);
  state->found = true;
}

// Report a type with methods that pass a 128-bit integer to or from C, if not
// every C compiler for the target has a type that matches.
static bool check_int128(ast_t* decl, ast_t* type, pass_opt_t* opt)
{
  if(target_is_native128(opt->triple))
    return true;

  int128_state_t state = {decl, false};
  each_method(decl, report_int128, &state, opt);

  if(!state.found)
    return true;

  const char* advice;

  switch(ast_id((ast_t*)ast_data(type)))
  {
    case TK_PRIMITIVE:
      advice = "export a primitive that has only the methods that C calls, and "
        "that calls this type's methods; it can pass a 128-bit integer as two "
        "U64s";
      break;

    case TK_ACTOR:
      // Outside the actor, a reference to it is tag, so only the actor itself
      // can create a class that calls most of its methods.
      advice = "make these methods private, or pass each number as two U64s";
      break;

    default:
      advice = "export a class that has this type in a field, and that has "
        "only the methods that C calls; it can pass a 128-bit integer as two "
        "U64s";
      break;
  }

  ast_error_continue(opt->check.errors, decl, "%s", advice);

  return false;
}

// Whether the \c_api\ declaration `decl` in `module` can be exported. Reports
// an error if it can't.
static bool check_export(ast_t* module, ast_t* decl, c_decls_t* c_decls,
  pass_opt_t* opt)
{
  ast_t* type = export_type(decl, opt);
  const char* not_exportable = NULL;

  if(type == NULL)
    not_exportable = "only type aliases for a single concrete type can be "
      "exported";
  else if(ast_id((ast_t*)ast_data(type)) == TK_TRAIT)
    not_exportable = "type alias for \\c_api\\ must refer to a class, "
      "primitive, struct, or actor, not a trait";
  else if(ast_id((ast_t*)ast_data(type)) == TK_INTERFACE)
    not_exportable = "type alias for \\c_api\\ must refer to a class, "
      "primitive, struct, or actor, not an interface";
  else if(is_machine_word(type))
    not_exportable = "type alias for \\c_api\\ can't be for a number or "
      "Bool";

  if(not_exportable != NULL)
  {
    ast_error(opt->check.errors, decl, "%s", not_exportable);
    ast_free_unattached(type);
    return false;
  }

  if(!check_unions(decl, type, opt) || !check_int128(decl, type, opt))
  {
    ast_free_unattached(type);
    return false;
  }

  check_state_t state = {module, decl, c_decls, 0, true};
  each_method(decl, check_method, &state, opt);

  if(state.count == 0)
  {
    ast_error(opt->check.errors, decl,
      "exported type '%s' has no exportable methods",
      ast_name(ast_child(decl)));
    explain_capabilities(type, opt);
    state.ok = false;
  }

  ast_free_unattached(type);
  return state.ok;
}

static bool check_exports(ast_t* program, pass_opt_t* opt)
{
  bool ok = true;
  c_decls_t c_decls;
  c_decls_init(&c_decls, 64);
  add_c_decls(&c_decls, program, opt);

  for(ast_t* module = ast_child(program); module != NULL;
    module = ast_sibling(module))
  {
    for(ast_t* file = ast_child(module); file != NULL;
      file = ast_sibling(file))
    {
      for(ast_t* node = ast_child(file); node != NULL;
        node = ast_sibling(node))
      {
        if(is_exported(node, opt) &&
          !check_export(module, node, &c_decls, opt))
          ok = false;
      }
    }
  }

  c_decls_destroy(&c_decls);
  return ok;
}

// The C name for a method of an exported type. `prefix` is what the names for
// an imported package start with, or NULL for the package's own C code.
static const char* c_function_name(const char* prefix,
  const c_export_t* method, pass_opt_t* opt)
{
  printbuf_t* buf = printbuf_new();

  if(prefix != NULL)
    printbuf(buf, "%s_", prefix);

  printbuf(buf, "%s_%s", method->type_name, method->method_name);
  const char* name = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
  return name;
}

typedef struct header_state_t
{
  printbuf_t* buf;
  ast_t* module;
  const char* prefix;
  const char* type_name;
} header_state_t;

static void print_method(const c_export_t* method, void* arg, pass_opt_t* opt)
{
  header_state_t* state = (header_state_t*)arg;
  printbuf_t* buf = state->buf;
  deferred_reification_t* fun = method->fun;
  ast_t* params = ast_childidx(fun->ast, 3);
  ast_t* return_type = ast_childidx(fun->ast, 4);
  bool first_param = true;

  if(state->type_name != method->type_name)
  {
    printbuf(buf, "\n/* %s */\n", method->type_name);
    state->type_name = method->type_name;
  }

  const char* c_name = c_function_name(state->prefix, method, opt);
  printbuf(buf, "extern ");

  if(method->returns_none)
    printbuf(buf, "void");
  else
    print_c_type(buf, fun, return_type, opt);

  printbuf(buf, " %s(", c_name);

  if(ast_id((ast_t*)ast_data(method->type)) != TK_PRIMITIVE)
  {
    printbuf(buf, "void* pony_this");
    first_param = false;
  }

  if(ast_id(params) != TK_NONE)
  {
    for(ast_t* param = ast_child(params); param != NULL;
      param = ast_sibling(param))
    {
      ast_t* param_id = ast_child(param);
      ast_t* param_type = ast_childidx(param, 1);

      if(!first_param)
        printbuf(buf, ", ");

      char sanitized_param[256];
      strncpy(sanitized_param, ast_nice_name(param_id),
        sizeof(sanitized_param) - 1);
      sanitized_param[sizeof(sanitized_param) - 1] = '\0';
      sanitize_c_name(sanitized_param);

      print_c_type(buf, fun, param_type, opt);
      printbuf(buf, " %s", sanitized_param);
      first_param = false;
    }
  }

  if(first_param)
    printbuf(buf, "void");

  printbuf(buf, ")");

  const char* symbol = genname_export(state->module, method->type_name,
    method->method_name, opt->strtab);

  // An asm label is the whole symbol, so it needs the underscore that every C
  // symbol starts with on macOS.
  if(symbol != c_name)
    printbuf(buf, " __asm__(\"%s%s\")",
      target_is_macosx(opt->triple) ? "_" : "", symbol);

  printbuf(buf, ";\n");
}

// Write the header at `path` for the exported methods of `module`.
static bool write_header(const char* path, ast_t* module, const char* prefix,
  pass_opt_t* opt)
{
  FILE* fp = ponyint_create_file(path, 0666, PONY_CREATE_TEXT);

  if(fp == NULL)
  {
    errorf(opt->check.errors, NULL, "couldn't write export header to %s: %s",
      path, strerror(errno));
    return false;
  }

  fprintf(fp,
    "#pragma once\n"
    "\n"
    "/* Auto-generated by ponyc -- do not edit. */\n"
    "\n"
    "#include <stddef.h>\n"
    "#include <stdint.h>\n"
    "#include <stdbool.h>\n"
    "\n"
    "#ifdef __cplusplus\n"
    "extern \"C\" {\n"
    "#endif\n");

  header_state_t state = {printbuf_new(), module, prefix, NULL};
  genexport_each(module, print_method, &state, opt);
  fwrite(state.buf->m, 1, state.buf->offset, fp);
  printbuf_free(state.buf);

  fprintf(fp,
    "\n"
    "#ifdef __cplusplus\n"
    "}\n"
    "#endif\n");

  // Later calls can overwrite the errno of a failed write, so only fclose's is
  // reported.
  bool write_failed = (ferror(fp) != 0);
  int close_errno = 0;

  if(fclose(fp) != 0)
  {
    write_failed = true;
    close_errno = errno;
  }

  if(close_errno != 0)
  {
    errorf(opt->check.errors, NULL, "couldn't write export header to %s: %s",
      path, strerror(close_errno));
    remove(path);
    return false;
  }

  if(write_failed)
  {
    errorf(opt->check.errors, NULL, "couldn't write export header to %s",
      path);
    remove(path);
    return false;
  }

  if(opt->verbosity >= VERBOSITY_INFO)
    fprintf(stderr, " Export header: %s\n", path);

  return true;
}

// Write the header `<dir>/<name>_export.h`, or `<dir>/export.h` if `name` is
// NULL.
static bool gen_header(const char* dir, const char* name, ast_t* module,
  const char* prefix, pass_opt_t* opt)
{
  char path[FILENAME_MAX];
  int written = snprintf(path, sizeof(path), "%s%c%s%sexport.h", dir,
    PATH_SLASH, (name != NULL) ? name : "", (name != NULL) ? "_" : "");

  if(!pony_snprintf_fits(written, sizeof(path)))
  {
    errorf(opt->check.errors, NULL, "export header path is too long");
    return false;
  }

  return write_header(path, module, prefix, opt);
}

// Return what the C names for an imported package start with. That's p_ and
// the alias in the `use`, or p_ and the last part of the path. It's in the
// string table.
static const char* import_prefix(ast_t* use, pass_opt_t* opt)
{
  AST_GET_CHILDREN(use, alias, locator);
  const char* name;
  size_t len;

  if(ast_id(alias) == TK_ID)
  {
    name = ast_name(alias);
    len = strlen(name);
  } else {
    static const char scheme[] = "package:";
    name = ast_name(locator);

    if(strncmp(name, scheme, sizeof(scheme) - 1) == 0)
      name += sizeof(scheme) - 1;

    len = strlen(name);

    while((len > 0) && ((name[len - 1] == '/') || (name[len - 1] == '\\')))
      len--;

    for(size_t i = len; i > 0; i--)
    {
      if((name[i - 1] == '/') || (name[i - 1] == '\\'))
      {
        name += i;
        len -= i;
        break;
      }
    }
  }

  printbuf_t* buf = printbuf_new();
  printbuf(buf, "p_%.*s", (int)len, name);
  sanitize_c_name(buf->m);
  const char* prefix = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
  return prefix;
}

// Return what the header names for `prefix` are compared by. It's in the
// string table.
static const char* header_key(const char* prefix, pass_opt_t* opt)
{
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s", prefix);

  for(char* p = buf->m; *p != '\0'; p++)
  {
    if((*p >= 'A') && (*p <= 'Z'))
      *p |= 0x20;
  }

  const char* key = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
  return key;
}

// The names in the headers for the C files of a package.
typedef struct shim_names_t
{
  ast_t* module;
  c_names_t headers;
  c_names_t functions;

  // How many names suggest_name has tried.
  size_t suggestions;
} shim_names_t;

// Whether the name of a `use` of any package in `module` has the key `key`, even
// if there's no header for that package.
static bool is_key_used(ast_t* module, const char* key, pass_opt_t* opt)
{
  for(ast_t* file = ast_child(module); file != NULL; file = ast_sibling(file))
  {
    for(ast_t* node = ast_child(file); node != NULL; node = ast_sibling(node))
    {
      if(ast_id(node) != TK_USE)
        continue;

      ast_t* used = (ast_t*)ast_data(node);

      if((used != NULL) && (ast_id(used) == TK_MODULE) &&
        (header_key(import_prefix(node, opt), opt) == key))
        return true;
    }
  }

  return false;
}

// Return a name that a package can be used by. No `use` has it, and it's a
// different one each time.
static const char* suggest_name(shim_names_t* names, pass_opt_t* opt)
{
  while(true)
  {
    char name[32];
    char prefix[40];
    names->suggestions++;

    if(names->suggestions == 1)
      snprintf(name, sizeof(name), "other");
    else
      snprintf(name, sizeof(name), "other" __zu, names->suggestions);

    snprintf(prefix, sizeof(prefix), "p_%s", name);

    if(!is_key_used(names->module, stringtab(opt->strtab, prefix), opt))
      return stringtab(opt->strtab, name);
  }
}

// Add to the last error where the other name comes from, and how to rename
// `use`.
static void explain_clash(shim_names_t* names, ast_t* use, ast_t* other_use,
  pass_opt_t* opt)
{
  errors_t* errors = opt->check.errors;
  const char* name = suggest_name(names, opt);

  // A string literal needs a backslash before each of these.
  printbuf_t* path = printbuf_new();

  for(const char* p = ast_name(ast_childidx(use, 1)); *p != '\0'; p++)
    printbuf(path, ((*p == '\\') || (*p == '"')) ? "\\%c" : "%c", *p);

  ast_error_continue(errors, other_use, "the other name comes from this use");
  ast_error_continue(errors, use,
    "use the package by a different name, as in: use %s = \"%s\"", name,
    path->m);
  ast_error_continue(errors, use, "the C files beside this file then have to "
    "include p_%s_export.h, and call functions whose names start with p_%s_",
    name, name);
  printbuf_free(path);
}

typedef struct import_state_t
{
  shim_names_t* names;
  ast_t* module;
  ast_t* use;
  const char* prefix;
  bool ok;
} import_state_t;

static void check_function_name(const c_export_t* method, void* arg,
  pass_opt_t* opt)
{
  import_state_t* state = (import_state_t*)arg;

  if(!state->ok)
    return;

  const char* c_name = c_function_name(state->prefix, method, opt);
  c_name_t name = {c_name, c_name, state->module, state->use,
    method->type_name, method->method_name};
  c_name_t* other = add_c_name(&state->names->functions, &name);

  if(other == NULL)
    return;

  ast_error(opt->check.errors, state->use,
    "two methods have the same C name '%s': %s.%s in %s and %s.%s in %s",
    c_name, other->type_name, other->method_name, module_path(other->package),
    method->type_name, method->method_name, module_path(state->module));
  explain_clash(state->names, state->use, other->use, opt);
  state->ok = false;
}

// Write the header in `dir` for the package that `use` imports, unless an
// earlier `use` in the same package already gave the same header.
static bool gen_import_header(const char* dir, ast_t* use,
  shim_names_t* names, pass_opt_t* opt)
{
  ast_t* module = (ast_t*)ast_data(use);
  const char* prefix = import_prefix(use, opt);
  c_name_t name = {header_key(prefix, opt), prefix, module, use, NULL, NULL};
  c_name_t* other = add_c_name(&names->headers, &name);

  if(other != NULL)
  {
    if((other->package == module) && (other->name == prefix))
      return true;

    if(other->name == prefix)
      ast_error(opt->check.errors, use,
        "two packages have the same C header '%s_export.h': %s and %s",
        prefix, module_path(other->package), module_path(module));
    else
      ast_error(opt->check.errors, use, "two C headers have names that differ "
        "only in case, which some file systems ignore: '%s_export.h' for %s "
        "and '%s_export.h' for %s", other->name, module_path(other->package),
        prefix, module_path(module));

    explain_clash(names, use, other->use, opt);
    return false;
  }

  import_state_t state = {names, module, use, prefix, true};
  genexport_each(module, check_function_name, &state, opt);

  return state.ok && gen_header(dir, prefix, module, prefix, opt);
}

// Remove the headers that an earlier compile left in `dir`. C code could still
// include one of them after the package stops using what it was for.
static bool remove_shim_headers(const char* dir, pass_opt_t* opt)
{
  PONY_ERRNO err;
  PONY_DIR* entries = pony_opendir(dir, &err);

  if(entries == NULL)
  {
#ifdef PLATFORM_IS_WINDOWS
    errorf(opt->check.errors, NULL, "couldn't read the directory %s for export "
      "headers: Windows error %lu", dir, (unsigned long)err);
#else
    errorf(opt->check.errors, NULL,
      "couldn't read the directory %s for export headers: %s", dir,
      strerror(err));
#endif
    return false;
  }

  static const char prefix[] = "p_";
  static const char suffix[] = "_export.h";
  bool ok = true;
  PONY_DIRINFO* entry;

  while((entry = pony_dir_entry_next(entries)) != NULL)
  {
    const char* name = pony_dir_info_name(entry);
    size_t len = strlen(name);

    if((strcmp(name, "export.h") != 0) &&
      ((strncmp(name, prefix, sizeof(prefix) - 1) != 0) ||
      (len < (sizeof(prefix) + sizeof(suffix) - 2)) ||
      (strcmp(name + len - (sizeof(suffix) - 1), suffix) != 0)))
      continue;

    char path[FILENAME_MAX];
    int written = snprintf(path, sizeof(path), "%s%c%s", dir, PATH_SLASH,
      name);

    if(!pony_snprintf_fits(written, sizeof(path)))
    {
      errorf(opt->check.errors, NULL, "export header path is too long");
      ok = false;
    } else if((remove(path) != 0) && (errno != ENOENT)) {
      errorf(opt->check.errors, NULL,
        "couldn't remove the old export header %s: %s", path,
        strerror(errno));
      ok = false;
    }
  }

  pony_closedir(entries);
  return ok;
}

// Return the package that `node` imports if it's a `use` of a package that has
// exports, and NULL if it isn't.
static ast_t* used_exports(ast_t* node, pass_opt_t* opt)
{
  if(ast_id(node) != TK_USE)
    return NULL;

  ast_t* module = (ast_t*)ast_data(node);

  if((module == NULL) || (ast_id(module) != TK_MODULE) ||
    !module_has_exports(module, opt))
    return NULL;

  // The compiler adds a `use "builtin"` to every file outside builtin. Source
  // code can't have another one without an alias, because the names clash.
  if((module_load_index(module) == 0) && (ast_id(ast_child(node)) == TK_NONE))
    return NULL;

  return module;
}

// Whether there's a header that the C files of `module` can include.
static bool has_shim_headers(ast_t* module, pass_opt_t* opt)
{
  if(module_has_exports(module, opt))
    return true;

  for(ast_t* file = ast_child(module); file != NULL; file = ast_sibling(file))
  {
    for(ast_t* node = ast_child(file); node != NULL; node = ast_sibling(node))
    {
      if(used_exports(node, opt) != NULL)
        return true;
    }
  }

  return false;
}

// Write the headers that the C files of `module` can include.
static bool gen_shim_headers(ast_t* module, const char* program_name,
  const char* output, pass_opt_t* opt)
{
  if(!has_shim_headers(module, opt))
    return true;

  // Packages don't share a directory, even on a file system that ignores the
  // case: symbols are in lower case, no two packages have the same one, and
  // symbol_in_use in package.c keeps main and builtin for the two packages that
  // have none. The program's name keeps programs with the same output directory
  // apart.
  const char* symbol = module_symbol(module);

  if(symbol == NULL)
    symbol = module_is_program(module) ? "main" : "builtin";

  char dir[FILENAME_MAX];
  int written = snprintf(dir, sizeof(dir), "%s%c%s.%s.c_api", output,
    PATH_SLASH, program_name, symbol);

  if(!pony_snprintf_fits(written, sizeof(dir)))
  {
    errorf(opt->check.errors, NULL, "export header path is too long");
    return false;
  }

  if(!ponyint_create_dir(dir))
  {
    if(errno == EEXIST)
      errorf(opt->check.errors, NULL, "couldn't use the directory %s for "
        "export headers: it belongs to another user, or something replaced it "
        "during the compile. Delete it, or use a different output directory",
        dir);
    else
      errorf(opt->check.errors, NULL,
        "couldn't create the directory %s for export headers: %s", dir,
        strerror(errno));

    return false;
  }

  if(!remove_shim_headers(dir, opt))
    return false;

  module_set_export_include(module, stringtab(opt->strtab, dir));

  bool ok = true;
  shim_names_t names;
  names.module = module;
  names.suggestions = 0;
  c_names_init(&names.headers, 8);
  c_names_init(&names.functions, 64);

  if(module_has_exports(module, opt))
    ok = gen_header(dir, NULL, module, NULL, opt);

  // The last file of a package comes first. Go backwards, so that an error is
  // for the later `use`.
  for(ast_t* file = ast_childlast(module); file != NULL;
    file = ast_previous(file))
  {
    for(ast_t* node = ast_child(file); node != NULL; node = ast_sibling(node))
    {
      if((used_exports(node, opt) != NULL) &&
        !gen_import_header(dir, node, &names, opt))
        ok = false;
    }
  }

  c_names_destroy(&names.headers);
  c_names_destroy(&names.functions);
  return ok;
}

bool genexport_header(ast_t* program, pass_opt_t* opt)
{
  if(!check_exports(program, opt))
    return false;

  bool ok = true;
  const char* output = (opt->output != NULL) ? opt->output : ".";
  ast_t* main_module = ast_child(program);
  const char* program_name = module_filename(main_module);

  if((opt->bin_name != NULL) && (opt->bin_name[0] != '\0'))
    program_name = opt->bin_name;

  pony_mkdir(output);

  for(ast_t* module = main_module; module != NULL;
    module = ast_sibling(module))
  {
    if((module_c_sources(module) != NULL) &&
      !gen_shim_headers(module, program_name, output, opt))
      ok = false;
  }

  if(module_has_exports(main_module, opt) &&
    !gen_header(output, program_name, main_module, NULL, opt))
    ok = false;

  return ok;
}
