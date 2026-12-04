#ifndef CODEGEN_GENOPT_H
#define CODEGEN_GENOPT_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

// True if func is an LLVM intrinsic whose arguments and result are all
// integers or floats and that doesn't access memory.
bool is_pure_scalar_intrinsic(LLVMValueRef func);

bool pony_specific_opt(compile_t* c);
bool target_is_linux(char* triple);
bool target_is_bsd(char* triple);
bool target_is_freebsd(char* triple);
bool target_is_dragonfly(char* triple);
bool target_is_openbsd(char* triple);
bool target_is_macosx(char* triple);
bool target_is_windows(char* triple);
bool target_is_posix(char* triple);
bool target_is_x86(char* triple);
bool target_is_arm(char* triple);
bool target_is_arm32(char* triple);
bool target_is_ppc(char* triple);
bool target_is_riscv(char* triple);
bool target_is_lp64(char* triple);
bool target_is_llp64(char* triple);
bool target_is_ilp32(char* triple);
bool target_is_native128(char* triple);
bool target_is_bigendian(char* triple);
bool target_is_littleendian(char* triple);

// True if runtime bitcode built for the runtime triple can be merged into a
// program for the target triple: the same architecture and the same OS, and on
// macOS a runtime built for the same or an older macOS than the target. The
// merge keeps the newer of two macOS versions, so a newer runtime would raise
// the program's macOS version. ARM and Thumb count as one architecture, as
// Thumb is a mode of the same CPU. The environment isn't compared, because
// LLVM labels a runtime built on an x86-64 or arm64 musl host as gnu.
bool target_runtime_matches(const char* runtime, const char* target);

// The section the compiler puts its constant objects in for this target's
// object format, or NULL if it has none. The runtime doesn't trace objects in
// it.
const char* target_constant_section(char* triple);

// The section the compiler puts its type descriptors in for this target's
// object format, or NULL if it has none. The runtime uses it to tell a
// descriptor from other constants.
const char* target_descriptor_section(char* triple);

// Target introspection shared by the executable linker (genexe) and the C
// shim compiler (gencshim). They take pass_opt_t rather than the target_is_*
// family's bare triple because system_triple also needs the interned-string
// table, and gencshim runs before a compile_t exists, so all three take opt.

// True if opt->triple names a target different from the host (different
// arch, OS, or environment). Native macOS is not cross even though the host
// triple says "darwin" and the target says "macosx".
bool is_cross_compiling(pass_opt_t* opt);

// The arch-os-environment form distros use for multiarch directories
// (e.g. x86_64-linux-gnu), interned in opt->strtab.
const char* system_triple(pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
