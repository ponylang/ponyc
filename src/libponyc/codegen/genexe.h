#ifndef CODEGEN_GENEXE_H
#define CODEGEN_GENEXE_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

LLVMValueRef gen_main(compile_t* c, reach_type_t* t_main, reach_type_t* t_env);

bool genexe(compile_t* c, ast_t* program);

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

/** The directory holding the newest libgcc.a of a GCC that builds for the
 * target's architecture and OS, found under the build machine's GCC
 * directories or relative to sysroot; or else the library directory holding
 * libgcc.a of a Nix toolchain that builds for the target; or NULL. arch_prefix
 * is the target's architecture followed by '-'; for 32-bit x86, any
 * i[3-6]86- matches.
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

/** Whether the target C library is musl.
 *
 * Musl exists only on Linux; the result is false for every other target. An
 * explicit --triple is authoritative and is never overridden. Otherwise the
 * libc that will actually be linked is identified directly: glibc ships
 * libc.so.6 alongside its crt startup objects and musl never does, so the
 * dynamic linker stamped into the executable stays consistent with the libc
 * it is linked against. Shared with the C shim compiler (gencshim) so a
 * build's interpreter choice and its shim header ordering agree. Not
 * memoized -- a handful of stat() calls, recomputed at each call site.
 */
bool target_libc_is_musl(pass_opt_t* opt);
#endif

PONY_EXTERN_C_END

#endif
