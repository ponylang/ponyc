#include "genname.h"
#include "../pkg/package.h"
#include "../type/typealias.h"
#include "../type/cap.h"
#include "../ast/stringtab.h"
#include "../ast/lexer.h"
#include "../ast/id.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

static void types_append(printbuf_t* buf, ast_t* elements);

// Recursive aliases unfold to bodies that contain the same alias again.
// type_append walks structural type AST, so without protection it loops
// when it crosses a recursive alias. Track aliases currently being
// expanded; if we'd re-enter one, emit a placeholder and stop. The cap
// is a soft limit — exceeding it falls back to placeholder emission
// rather than crashing, even though real programs are nowhere near it.
#define MAX_ALIAS_DEPTH 64
static __pony_thread_local ast_t* unfold_stack[MAX_ALIAS_DEPTH];
static __pony_thread_local size_t unfold_depth;

static bool unfold_seen(ast_t* def)
{
  for(size_t i = 0; i < unfold_depth; i++)
  {
    if(unfold_stack[i] == def)
      return true;
  }
  return false;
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

static void type_append(printbuf_t* buf, ast_t* type, bool first)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      // u3_Arg1_Arg2_Arg3
      printbuf(buf, "u%d", ast_childcount(type));
      types_append(buf, type);
      return;
    }

    case TK_ISECTTYPE:
    {
      // i3_Arg1_Arg2_Arg3
      printbuf(buf, "i%d", ast_childcount(type));
      types_append(buf, type);
      return;
    }

    case TK_TUPLETYPE:
    {
      // t3_Arg1_Arg2_Arg3
      printbuf(buf, "t%d", ast_childcount(type));
      types_append(buf, type);
      return;
    }

    case TK_NOMINAL:
    {
      // [pkg$]Type[_Arg1_Arg2]_cap
      AST_GET_CHILDREN(type, module, name, typeargs);

      ast_t* def = (ast_t*)ast_data(type);
      package_append(buf, ast_nearest(def, TK_MODULE), ast_name(name));
      printbuf(buf, "%s", ast_name(name));
      types_append(buf, typeargs);

      if(!first)
      {
        // Types with one name share a descriptor and a trace function. X iso!
        // is an X tag and X trn! is an X box, so neither is the same type as
        // X iso or X trn, and each needs its own name.
        token_id cap = type_cap(type);
        bool aliased = (type_eph(type) == TK_ALIASED) &&
          ((cap == TK_ISO) || (cap == TK_TRN));
        printbuf(buf, "_%s%s", cap_print(cap), aliased ? "alias" : "");
      }

      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(unfold_seen(def) || unfold_depth >= MAX_ALIAS_DEPTH)
      {
        // Either we're re-entering a recursive alias (the def is on
        // the stack) or the chain is deeper than the soft cap. Either
        // way, emit the alias name as a terminator. For recursive
        // aliases, every encounter of the same alias produces the
        // same suffix, so two structurally identical types still
        // hash the same. For very deep non-recursive chains, the
        // truncation could in principle conflate two distinct types,
        // but the cap is far above any realistic nesting depth.
        AST_GET_CHILDREN(type, id);
        printbuf(buf, "%s", ast_name(id));
        return;
      }

      unfold_stack[unfold_depth++] = def;

      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
      {
        // typealias_unfold returns NULL only when reify fails (which
        // is caught at typecheck) or when the defensive depth cap
        // triggers (which means a legality-pass bug let an
        // alias-only cycle through). At codegen, neither should
        // happen. Fall back to emitting the alias name as a
        // terminator so the mangled name is well-formed even if a
        // future bug regresses; the asserted invariant is loud
        // enough in debug builds to catch it.
        pony_assert(false);
        AST_GET_CHILDREN(type, id);
        printbuf(buf, "%s", ast_name(id));
        unfold_depth--;
        return;
      }

      type_append(buf, unfolded, first);
      ast_free_unattached(unfolded);

      unfold_depth--;
      return;
    }

    default: {}
  }

  pony_assert(0);
}

static void types_append(printbuf_t* buf, ast_t* elements)
{
  // _Arg1_Arg2
  if(elements == NULL)
    return;

  ast_t* elem = ast_child(elements);

  while(elem != NULL)
  {
    printbuf(buf, "_");
    type_append(buf, elem, false);
    elem = ast_sibling(elem);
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
  if(a == NULL)
    a = "_";

  pony_assert(b != NULL);
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s_%s", a, b);
  return stringtab_buf(buf, strtab);
}

const char* genname_type(ast_t* ast, strtable_t* strtab)
{
  // [module$]Type[_Arg1_Arg2]
  printbuf_t* buf = printbuf_new();
  type_append(buf, ast, true);
  return stringtab_buf(buf, strtab);
}

const char* genname_type_and_cap(ast_t* ast, strtable_t* strtab)
{
  // [module$]Type[_Arg1_Arg2]_cap
  printbuf_t* buf = printbuf_new();
  type_append(buf, ast, false);
  return stringtab_buf(buf, strtab);
}

const char* genname_alloc(const char* type, strtable_t* strtab)
{
  return stringtab_two(type, "Alloc", strtab);
}

const char* genname_traitmap(const char* type, strtable_t* strtab)
{
  return stringtab_two(type, "Traits", strtab);
}

const char* genname_fieldlist(const char* type, strtable_t* strtab)
{
  return stringtab_two(type, "Fields", strtab);
}

const char* genname_trace(const char* type, strtable_t* strtab)
{
  return stringtab_two(type, "Trace", strtab);
}

const char* genname_dispatch(const char* type, strtable_t* strtab)
{
  return stringtab_two(type, "Dispatch", strtab);
}

const char* genname_get_behavior_name(const char* type, strtable_t* strtab)
{
  return stringtab_two(type, "GetBehaviourName", strtab);
}

const char* genname_behavior_name(const char* type, const char* name, strtable_t* strtab)
{
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s.%s", type, name);
  return stringtab_buf(buf, strtab);
}

const char* genname_descriptor(const char* type, strtable_t* strtab)
{
  return stringtab_two(type, "Desc", strtab);
}

const char* genname_instance(const char* type, strtable_t* strtab)
{
  return stringtab_two(type, "Inst", strtab);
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

  types_append(buf, typeargs);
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
  printbuf(buf, "__pony_thunk_%s", name + 1);

  if(earlier > 0)
    printbuf(buf, "." __zu, earlier);

  return stringtab_buf(buf, strtab);
}
