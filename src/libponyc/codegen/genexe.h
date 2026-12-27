#ifndef CODEGEN_GENEXE_H
#define CODEGEN_GENEXE_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

LLVMValueRef gen_main(compile_t* c, reach_type_t* t_main, reach_type_t* t_env);

bool genexe(compile_t* c, ast_t* program);

/** Generate the function that C calls for each method of a \c_api\ type.
 */
void gen_export_wrappers(compile_t* c, ast_t* program);

/** Generate the C thunk for each reachable \by_value\ FFI declaration.
 * Returns false after reporting errors if any declaration is invalid,
 * conflicts with another declaration of the same function, or fails to
 * compile or link.
 */
bool gen_by_value_thunks(compile_t* c);

/** The target ponyc's own runtime is built for, as the build recorded it, or
 * NULL when the build records none.
 */
const char* ponyc_own_runtime_triple(void);

/** True if select_runtime_link_inputs, for an ELF link without merged runtime
 * bitcode, would link a static runtime from a --lib-path directory or a
 * program lib path. The sysroot, GCC and fallback directories on -L aren't
 * known before the link, so a runtime found only there doesn't count. When
 * false and refused isn't NULL, *refused lists the directories passed over,
 * for an error. Always false for targets other than Linux and the BSDs.
 */
bool static_runtime_serves_target(compile_t* c, strlist_t** refused);

/** The target a runtime error names: the triple, with the C library when the
 * triple doesn't name the one ponyc found, and on 32-bit ARM the CPU when
 * one is given.
 */
const char* runtime_target_label(compile_t* c);

/** Report one error with heading and one indented line for each entry of
 * lines.
 */
void runtime_dirs_error(errors_t* errors, const char* heading,
  strlist_t* lines);

#ifdef PLATFORM_IS_POSIX_BASED
/** The cross-toolchain sysroot the ELF linker auto-detects for a cross
 * build given no --sysroot (the four standard /usr/<triple> locations,
 * each validated by an arch-matching libc crt). Shared with the C shim
 * compiler so a cross build resolves the same sysroot whether it is
 * linking or compiling a shim. Returns the sysroot path, or NULL after
 * emitting the "requires --sysroot" error when none is found.
 */
const char* find_cross_toolchain_sysroot(pass_opt_t* opt, errors_t* errors);

/** The dynamic linker the ELF link names in the program's PT_INTERP, or NULL
 * for a target ponyc knows no loader for.
 */
const char* dynamic_linker_path(pass_opt_t* opt);

/** The crt object directory and the static runtime for an ELF link. By default,
 * on Linux, ponyc takes the runtime by full path from the first program lib
 * path (c->lib_paths) with crt objects for the target's architecture, if that
 * directory holds it; otherwise the link finds it by name on -L. If that
 * runtime's directory is known to be built for another target, ponyc takes, by
 * full path, the first one that isn't: on Linux among the program lib paths,
 * with crt objects for the target or a runtime known to be built for it; on the
 * BSDs in -L order. system_dirs are the sysroot and GCC directories between the
 * --lib-path directories and the program lib paths on -L. crt objects come from
 * the merged bitcode's directory or the directory of a runtime linked by full
 * path, when it holds them; otherwise from the first program lib path that
 * holds them and whose runtime differs from the target in its C library at
 * most, or records no target. On success *archive is the runtime archive's
 * path, or NULL when the runtime is merged or the link finds it by name, and
 * *crt_dir (if not NULL) is the crt object directory (NULL on the BSDs).
 * Reports an error and returns false when the runtime the link would take is
 * known to be built for another target and no other directory supplies one
 * ponyc can link, or when no crt objects serve the target.
 */
bool select_runtime_link_inputs(compile_t* c, const char* const* system_dirs,
  size_t system_dir_count, const char** crt_dir, const char** archive);

/** The directory holding the newest libgcc.a of a GCC that builds for the
 * target's architecture, OS, C library and ABI, found in sysroot; or else the
 * newest one found under the build machine's GCC directories or in a cross
 * toolchain that sysroot is a part of; or else the library
 * directory holding libgcc.a of a Nix toolchain that builds for the target; or
 * else the directory holding the newest libgcc.a of a GCC for the target's
 * architecture and OS but another C library or ABI; or NULL. arch_prefix is
 * the target's architecture followed by '-'; for 32-bit x86, any i[3-6]86-
 * matches.
 */
const char* find_gcc_lib_dir(const char* sysroot, const char* arch_prefix,
  pass_opt_t* opt);

/** The macOS SDK a macOS target builds against: --sysroot when given,
 * otherwise the directory `xcrun --show-sdk-path` names, or else the
 * CommandLineTools SDK. A root qualifies only if it has both usr/lib and
 * usr/include. Use it for every step of a macOS build that needs the SDK, so
 * the headers and the libraries come from one SDK. Returns the root interned in
 * `opt->strtab`, or NULL after emitting an error when no SDK qualifies.
 */
const char* macos_sdk_root(pass_opt_t* opt, errors_t* errors);

#endif

/** Whether the target C library is musl.
 *
 * Musl exists only on Linux, so the result is false for every other target.
 * With an explicit --triple, or a default triple that names musl, the result
 * comes from the triple. Otherwise, on a POSIX host, ponyc looks for glibc's
 * libc.so.6 and musl's loader in the standard library directories of the
 * sysroot (or of the host, with no --sysroot). Unless a --sysroot holds
 * either, it also looks in the Nix environment's C library directories. The
 * result is musl only when it finds musl's loader and no glibc libc.so.6. On a
 * non-POSIX host, a default triple that names glibc gives false.
 */
bool target_libc_is_musl(pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
