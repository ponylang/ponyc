#include "genname.h"
#include "../pkg/package.h"
#include "../type/typealias.h"
#include "../type/cap.h"
#include "../type/typeparam.h"
#include "../ast/stringtab.h"
#include "../ast/lexer.h"
#include "../ast/id.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

static void alias_append(printbuf_t* buf, ast_t* type);

// Which types in a name have their `^` in the name.
typedef struct eph_names_t
{
  // Every ^, and each alias is a reference.
  bool written;

  // Every ^ of this type argument, but not those in its own type arguments.
  // This is for the type arguments of a method and of an object literal's type.
  bool all;

  // The type parameter that has this type argument, or NULL. The name has the
  // ^ if the type parameter's constraint has #send* or #any*.
  ast_t* typeparam;
} eph_names_t;

static const eph_names_t eph_names_none = {false, false, NULL};
static const eph_names_t eph_names_written = {true, false, NULL};
static const eph_names_t eph_names_all = {false, true, NULL};

static void type_append(printbuf_t* buf, ast_t* type, bool first,
  eph_names_t names);
static void types_append(printbuf_t* buf, ast_t* elements, eph_names_t names);
static void typeargs_append(printbuf_t* buf, ast_t* typeargs,
  ast_t* typeparams);

// How many aliases a name unfolds for each outermost alias, which counts as one
// of them. The rest are in the name as references.
#define GENNAME_MAX_UNFOLDS 1024

// The references (alias_append) to the aliases that are being unfolded, and how
// many aliases have been unfolded since the outermost one.
static __pony_thread_local printbuf_t* unfold_stack[GENNAME_MAX_ALIAS_DEPTH];
static __pony_thread_local size_t unfold_depth;
static __pony_thread_local size_t unfold_count;

// Unfolds an alias, or returns NULL if the name has to have a reference to it.
// That's so if the alias is already being unfolded with the same type
// arguments, because a recursive alias unfolds to a type that has the alias in
// it again. It's also so if the name has too many aliases in it: each level of
// `type D[X] is (X | Array[X])` doubles the length of the name. Pass the result
// to end_unfold.
static ast_t* begin_unfold(ast_t* alias)
{
  if(unfold_depth == 0)
    unfold_count = 0;

  if((unfold_depth >= GENNAME_MAX_ALIAS_DEPTH) ||
    (unfold_count >= GENNAME_MAX_UNFOLDS))
    return NULL;

  printbuf_t* reference = printbuf_new();
  alias_append(reference, alias);

  for(size_t i = 0; i < unfold_depth; i++)
  {
    if(strcmp(unfold_stack[i]->m, reference->m) == 0)
    {
      printbuf_free(reference);
      return NULL;
    }
  }

  ast_t* unfolded = typealias_unfold(alias);

  // typealias_unfold returns NULL only when reify fails (which is caught at
  // typecheck) or when the defensive depth cap triggers (which means a
  // legality-pass bug let an alias-only cycle through).
  pony_assert(unfolded != NULL);

  if(unfolded == NULL)
  {
    printbuf_free(reference);
    return NULL;
  }

  unfold_stack[unfold_depth++] = reference;
  unfold_count++;
  return unfolded;
}

static void end_unfold(ast_t* unfolded)
{
  ast_free_unattached(unfolded);
  printbuf_free(unfold_stack[--unfold_depth]);
}

// Appends the package of a type and a '$', or nothing for a type of the program
// or a public type of builtin.
//
// type_append separates the parts of a name with '_', and types can follow each
// other in a name. To keep two lists of types from getting the same name, a
// package has to be a part that nothing else can look like. A symbol has only
// a-z, 0-9 and '_' in it (string_to_symbol in package.c), and here a '$' stands
// for each '_'. So the package goes up to the last '$' before the name of the
// type. That name starts with A-Z or '_', or it is "$<number>$<number>" for a
// type that ponyc makes.
//
// '$' is one of the characters that a C identifier can have in clang. gencshim
// uses these names in C code.
static void package_append(printbuf_t* buf, ast_t* module, const char* name)
{
  const char* symbol = module_symbol(module);

  if(symbol == NULL)
  {
    // Neither builtin, which ponyc loads first, nor the program has a symbol. A
    // program can't have a type with the name of a public type of builtin, but
    // it can have one with the name of a private type. No other package gets
    // the symbol "builtin" (symbol_in_use in package.c).
    if((module_load_index(module) != 0) || !is_name_private(name))
      return;

    symbol = "builtin";
  }

  size_t start = buf->offset;
  printbuf(buf, "%s$", symbol);

  for(char* p = buf->m + start; *p != '\0'; p++)
  {
    if(*p == '_')
      *p = '$';
  }
}

// Whether a name has the ^ of X iso^ or X trn^.
//
// G[X iso^] and G[X iso] are different types. For [A: Any #any*], a field of
// type A! is an iso in the first and a tag in the second. Only a type parameter
// with #send* or #any* accepts an iso^ or a trn^, so for any other one there is
// nothing to tell apart (#8005).
static bool names_eph(token_id cap, eph_names_t names)
{
  if(names.written)
    return true;

  // A ref^ is a ref, and so on.
  if((cap != TK_ISO) && (cap != TK_TRN))
    return false;

  return names.all || ((names.typeparam != NULL) &&
    ((typeparam_capset(names.typeparam) &
    (CAPSET_ISO_EPH | CAPSET_TRN_EPH)) != 0));
}

static void cap_append(printbuf_t* buf, token_id cap, token_id eph,
  eph_names_t names)
{
  // Types with one name share a descriptor and a trace function. X iso! is an
  // X tag and X trn! is an X box, so neither is the same type as X iso or
  // X trn, and each needs its own name.
  const char* suffix = "";

  if(cap_is_aliased_iso_or_trn(cap, eph))
    suffix = "alias";
  else if((eph == TK_EPHEMERAL) && names_eph(cap, names))
    suffix = "eph";

  printbuf(buf, "_%s%s", cap_print(cap), suffix);
}

// Appends a reference to a type alias, with everything that its type depends
// on. That includes each ^ in its type arguments: with
// `type A[X] is Array[X!]`, A[String iso^] is Array[String iso] and
// A[String iso] is Array[String iso!]. An alias can't have the name of another
// type in its package, so this isn't the name of any other type.
static void alias_append(printbuf_t* buf, ast_t* type)
{
  // [pkg$]Alias[_Arg1_Arg2][_cap][_alias|_eph]
  AST_GET_CHILDREN(type, name, typeargs, cap, eph);

  ast_t* def = (ast_t*)ast_data(type);
  package_append(buf, ast_nearest(def, TK_MODULE), ast_name(name));
  printbuf(buf, "%s", ast_name(name));
  types_append(buf, typeargs, eph_names_written);

  if(ast_id(cap) != TK_NONE)
    printbuf(buf, "_%s", cap_print(ast_id(cap)));

  if(ast_id(eph) == TK_ALIASED)
    printbuf(buf, "_alias");
  else if(ast_id(eph) == TK_EPHEMERAL)
    printbuf(buf, "_eph");
}

typedef struct member_name_t
{
  printbuf_t* name;
  struct member_name_t* next;
} member_name_t;

// Adds the names of the members of `type` to the end of a list, without
// repeats. `type` is a union or an intersection, as `id` says, or a member of
// one. An alias of another union in a union adds that union's members, so that
// the name is the same as without the alias. The names can still differ if a
// member has a recursive alias in its type arguments.
static void add_member_names(member_name_t** list, size_t* count, ast_t* type,
  token_id id, eph_names_t names)
{
  if(ast_id(type) == id)
  {
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      add_member_names(list, count, c, id, names);

    return;
  }

  printbuf_t* name = printbuf_new();

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = begin_unfold(type);

    if(unfolded != NULL)
    {
      add_member_names(list, count, unfolded, id, names);
      end_unfold(unfolded);
      printbuf_free(name);
      return;
    }

    alias_append(name, type);
  } else {
    type_append(name, type, false, names);
  }

  while(*list != NULL)
  {
    if(strcmp((*list)->name->m, name->m) == 0)
    {
      printbuf_free(name);
      return;
    }

    list = &(*list)->next;
  }

  member_name_t* member = POOL_ALLOC(member_name_t);
  member->name = name;
  member->next = NULL;
  *list = member;
  (*count)++;
}

static void members_append(printbuf_t* buf, ast_t* type, eph_names_t names)
{
  // u3_Arg1_Arg2_Arg3 or i3_Arg1_Arg2_Arg3
  const char* prefix = (ast_id(type) == TK_UNIONTYPE) ? "u" : "i";

  if(names.written)
  {
    printbuf(buf, "%s%d", prefix, ast_childcount(type));
    types_append(buf, type, names);
    return;
  }

  member_name_t* list = NULL;
  size_t count = 0;
  add_member_names(&list, &count, type, ast_id(type), names);
  printbuf(buf, "%s%d", prefix, (int)count);

  while(list != NULL)
  {
    member_name_t* next = list->next;
    printbuf(buf, "_%s", list->name->m);
    printbuf_free(list->name);
    POOL_FREE(member_name_t, list);
    list = next;
  }
}

static void type_append(printbuf_t* buf, ast_t* type, bool first,
  eph_names_t names)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      members_append(buf, type, names);
      return;

    case TK_TUPLETYPE:
    {
      // t3_Arg1_Arg2_Arg3
      printbuf(buf, "t%d", ast_childcount(type));
      types_append(buf, type, names);
      return;
    }

    case TK_NOMINAL:
    {
      // [pkg$]Type[_Arg1_Arg2]_cap
      AST_GET_CHILDREN(type, module, name, typeargs);

      ast_t* def = (ast_t*)ast_data(type);
      package_append(buf, ast_nearest(def, TK_MODULE), ast_name(name));
      printbuf(buf, "%s", ast_name(name));

      // An object literal's type is made for the code around it, which is a
      // method's own code. No other code names the type.
      if(names.written)
        types_append(buf, typeargs, names);
      else if(ast_checkflag(def, AST_FLAG_OBJECT_LITERAL))
        types_append(buf, typeargs, eph_names_all);
      else
        typeargs_append(buf, typeargs, ast_childidx(def, 1));

      if(!first)
        cap_append(buf, type_cap(type), type_eph(type), names);

      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = names.written ? NULL : begin_unfold(type);

      if(unfolded == NULL)
      {
        alias_append(buf, type);
        return;
      }

      type_append(buf, unfolded, first, names);
      end_unfold(unfolded);
      return;
    }

    default: {}
  }

  pony_assert(0);
}

static void types_append(printbuf_t* buf, ast_t* elements, eph_names_t names)
{
  // _Arg1_Arg2
  if(elements == NULL)
    return;

  ast_t* elem = ast_child(elements);

  while(elem != NULL)
  {
    printbuf(buf, "_");
    type_append(buf, elem, false, names);
    elem = ast_sibling(elem);
  }
}

// The type arguments of a type with the type parameters `typeparams`.
static void typeargs_append(printbuf_t* buf, ast_t* typeargs,
  ast_t* typeparams)
{
  ast_t* typeparam = ast_child(typeparams);

  for(ast_t* typearg = ast_child(typeargs); typearg != NULL;
    typearg = ast_sibling(typearg))
  {
    eph_names_t names = {false, false, typeparam};
    printbuf(buf, "_");
    type_append(buf, typearg, false, names);

    if(typeparam != NULL)
      typeparam = ast_sibling(typeparam);
  }
}

static const char* stringtab_buf(printbuf_t* buf, strtable_t* strtab)
{
  const char* r = stringtab(strtab, buf->m);
  printbuf_free(buf);
  return r;
}

static const char* stringtab_two(const char* a, const char* b, strtable_t* strtab)
{
  pony_assert(a != NULL);
  pony_assert(b != NULL);
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s_%s", a, b);
  return stringtab_buf(buf, strtab);
}

// The symbol of something that belongs to a type: Type$name.
//
// C calls the methods of the program's \c_api\ types by names that have only
// letters, digits and underscores. With an underscore after the type, a symbol
// could be one of those names, and C would call the wrong function.
static const char* type_symbol(const char* type, const char* name,
  strtable_t* strtab)
{
  pony_assert(type != NULL);
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s$%s", type, name);
  return stringtab_buf(buf, strtab);
}

const char* genname_type(ast_t* ast, strtable_t* strtab)
{
  // [module$]Type[_Arg1_Arg2]
  printbuf_t* buf = printbuf_new();
  type_append(buf, ast, true, eph_names_none);
  return stringtab_buf(buf, strtab);
}

const char* genname_type_and_cap(ast_t* ast, strtable_t* strtab)
{
  // [module$]Type[_Arg1_Arg2]_cap
  printbuf_t* buf = printbuf_new();
  type_append(buf, ast, false, eph_names_none);
  return stringtab_buf(buf, strtab);
}

const char* genname_written_type(ast_t* ast, strtable_t* strtab)
{
  printbuf_t* buf = printbuf_new();
  type_append(buf, ast, false, eph_names_written);
  return stringtab_buf(buf, strtab);
}

const char* genname_alloc(const char* type, strtable_t* strtab)
{
  return type_symbol(type, "Alloc", strtab);
}

const char* genname_traitmap(const char* type, strtable_t* strtab)
{
  return type_symbol(type, "Traits", strtab);
}

const char* genname_fieldlist(const char* type, strtable_t* strtab)
{
  return type_symbol(type, "Fields", strtab);
}

const char* genname_trace(const char* type, strtable_t* strtab)
{
  return type_symbol(type, "Trace", strtab);
}

const char* genname_dispatch(const char* type, strtable_t* strtab)
{
  return type_symbol(type, "Dispatch", strtab);
}

const char* genname_get_behavior_name(const char* type, strtable_t* strtab)
{
  return type_symbol(type, "GetBehaviourName", strtab);
}

const char* genname_behavior_name(const char* type, const char* name, strtable_t* strtab)
{
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s.%s", type, name);
  return stringtab_buf(buf, strtab);
}

const char* genname_descriptor(const char* type, strtable_t* strtab)
{
  // Without a type, this is the name of the LLVM type for any descriptor.
  if(type == NULL)
    return stringtab(strtab, "__Desc");

  return type_symbol(type, "Desc", strtab);
}

const char* genname_instance(const char* type, strtable_t* strtab)
{
  return type_symbol(type, "Inst", strtab);
}

// Whether a method name starts with a prefix that genname_fun adds.
static bool starts_with_prefix(const char* name)
{
  static const char* const prefixes[] =
    {"iso_", "trn_", "ref_", "val_", "box_", "tag_", "at_"};

  for(size_t i = 0; i < (sizeof(prefixes) / sizeof(prefixes[0])); i++)
  {
    if(!strncmp(name, prefixes[i], strlen(prefixes[i])))
      return true;
  }

  return false;
}

const char* genname_fun(token_id cap, const char* name, ast_t* typeargs, strtable_t* strtab)
{
  // cap_name[__Arg1_Arg2]
  //
  // A bare method has no receiver capability. If its name starts with one of
  // the prefixes, it gets at_, so that @val_f and a val method f get different
  // names. Bare methods don't all get at_, because the runtime calls
  // Main_runtime_override_defaults_oo.
  //
  // A method name in Pony source can't contain "__" or end in '_', so "__"
  // before the type arguments keeps f[U8] apart from a method called f_U8_val.
  printbuf_t* buf = printbuf_new();
  if(cap != TK_AT)
    printbuf(buf, "%s_", lexer_print(cap));
  else if(starts_with_prefix(name))
    printbuf(buf, "at_");

  printbuf(buf, "%s", name);

  if((typeargs != NULL) && (ast_childcount(typeargs) > 0))
    printbuf(buf, "_");

  // Each reification of a method has its own code. Its body can test for the ^
  // of a type argument.
  types_append(buf, typeargs, eph_names_all);
  return stringtab_buf(buf, strtab);
}

const char* genname_method(const char* type, const char* mangled_name,
  strtable_t* strtab)
{
  // The runtime calls this method by its symbol.
  const char* runtime_symbol = GENNAME_RUNTIME_OVERRIDE_DEFAULTS;

  if(!strcmp(type, "Main") &&
    !strcmp(mangled_name, runtime_symbol + strlen("Main_")))
    return stringtab(strtab, runtime_symbol);

  return type_symbol(type, mangled_name, strtab);
}

const char* genname_export(ast_t* module, const char* type, const char* name,
  strtable_t* strtab)
{
  if(module_is_program(module))
    return stringtab_two(type, name, strtab);

  // pkg$Type$c_api$method
  //
  // A bare method named c_api has the symbol pkg$Type$c_api, or
  // pkg$Type$c_api__Arg if it's generic. Neither has a '$' right after c_api.
  // The methods that reach makes for a call that omits its arguments have '$$'
  // there, and no method's name starts with a '$'.
  printbuf_t* buf = printbuf_new();
  package_append(buf, module, type);
  printbuf(buf, "%s$c_api$%s", type, name);
  return stringtab_buf(buf, strtab);
}

const char* genname_be(const char* name, strtable_t* strtab)
{
  return stringtab_two(name, "_send", strtab);
}

const char* genname_box(const char* name, strtable_t* strtab)
{
  return stringtab_two(name, "Box", strtab);
}

const char* genname_unbox(const char* name, strtable_t* strtab)
{
  return stringtab_two(name, "Unbox", strtab);
}

const char* genname_unsafe(const char* name, strtable_t* strtab)
{
  return stringtab_two(name, "unsafe", strtab);
}

const char* genname_program_fn(const char* program, const char* name, strtable_t* strtab)
{
  return stringtab_two(program, name, strtab);
}

const char* genname_ffi_thunk(reach_t* r, ast_t* decl, strtable_t* strtab)
{
  const char* name = ast_name(ast_child(decl));
  size_t earlier = 0;
  list_t* p = r->by_value_ffi;

  while((p != NULL) && (ponyint_list_data(p) != decl))
  {
    if(ast_name(ast_child((ast_t*)ponyint_list_data(p))) == name)
      earlier++;

    p = ponyint_list_next(p);
  }

  pony_assert(p != NULL);

  printbuf_t* buf = printbuf_new();
  // Skip the leading @.
  printbuf(buf, "__pony_thunk.%s", name + 1);

  if(earlier > 0)
    printbuf(buf, "." __zu, earlier);

  return stringtab_buf(buf, strtab);
}
