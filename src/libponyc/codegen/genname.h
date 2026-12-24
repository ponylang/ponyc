#ifndef CODEGEN_GENNAME_H
#define CODEGEN_GENNAME_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

/// How many nested type aliases a type's name unfolds. An alias nested deeper
/// than that is in the name as a reference.
#define GENNAME_MAX_ALIAS_DEPTH 64

/// The symbol of the runtime_override_defaults method of Main, which the
/// runtime calls. Main_runtime_override_defaults_oo in
/// src/libponyrt/sched/start.c has to be the same, or programs don't link.
#define GENNAME_RUNTIME_OVERRIDE_DEFAULTS "Main_runtime_override_defaults_oo"

const char* genname_type(ast_t* ast, strtable_t* strtab);

const char* genname_type_and_cap(ast_t* ast, strtable_t* strtab);

/** A name for a type as it's written: aliases are in it by name, not unfolded,
 * and it has each ^. Two different types never have the same written name, but
 * one type can have several.
 */
const char* genname_written_type(ast_t* ast, strtable_t* strtab);

const char* genname_alloc(const char* type, strtable_t* strtab);

const char* genname_traitmap(const char* type, strtable_t* strtab);

const char* genname_fieldlist(const char* type, strtable_t* strtab);

const char* genname_trace(const char* type, strtable_t* strtab);

const char* genname_dispatch(const char* type, strtable_t* strtab);

const char* genname_get_behavior_name(const char* type, strtable_t* strtab);

const char* genname_behavior_name(const char* type, const char* name,
  strtable_t* strtab);

const char* genname_descriptor(const char* type, strtable_t* strtab);

const char* genname_instance(const char* type, strtable_t* strtab);

const char* genname_fun(token_id cap, const char* name, ast_t* typeargs,
  strtable_t* strtab);

/// The symbol of a method. `type` is the name of the method's type, and
/// `mangled_name` is from the method's reach_method_t.
const char* genname_method(const char* type, const char* mangled_name,
  strtable_t* strtab);

/// The symbol that C code uses to call an exported method. `type` is the name
/// of the \c_api\ declaration in `module`, and `name` is the method's name.
/// For the program's own package it's Type_method, which C code that ponyc
/// doesn't compile can use too. For another package it has a '$' in it, so it's
/// never an ISO C name. Exports of different packages never have the same one.
const char* genname_export(ast_t* module, const char* type, const char* name,
  strtable_t* strtab);

const char* genname_be(const char* name, strtable_t* strtab);

const char* genname_box(const char* name, strtable_t* strtab);

const char* genname_unbox(const char* name, strtable_t* strtab);

const char* genname_unsafe(const char* name, strtable_t* strtab);

const char* genname_program_fn(const char* program, const char* name,
  strtable_t* strtab);

/**
 * The symbol of the function that passes structs by value to a C function, for
 * the FFI declaration `decl`, one of `by_value_ffi` in `r`. Declarations of the
 * same C function have different symbols.
 */
const char* genname_ffi_thunk(reach_t* r, ast_t* decl, strtable_t* strtab);

PONY_EXTERN_C_END

#endif
