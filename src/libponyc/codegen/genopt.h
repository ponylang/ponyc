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

// Target introspection that takes pass_opt_t, not a bare triple:
// system_triple and nixenv_probe_target need opt->strtab, and gencshim runs
// before a compile_t exists. The rest take opt too, so the group has one
// calling convention.

// True if opt->triple names a target different from the host (different
// arch, OS, or environment). Native macOS is not cross even though the host
// triple says "darwin" and the target says "macosx".
bool is_cross_compiling(pass_opt_t* opt);

// The arch-os-environment form distros use for multiarch directories
// (e.g. x86_64-linux-gnu), interned in opt->strtab. 32-bit x86 is always
// i386 here (i386-linux-gnu), whichever i*86 opt->triple names.
const char* system_triple(pass_opt_t* opt);

// The arch-os-environment form a cross toolchain installs under, as in
// /usr/<triple> (e.g. aarch64-linux-gnu), interned in opt->strtab. It differs
// from system_triple for 32-bit x86 only: it keeps the triple's i*86, because
// Debian's i386 cross toolchain installs under /usr/i686-linux-gnu.
const char* cross_toolchain_triple(pass_opt_t* opt);

// The path of the dynamic linker a binary for opt->triple names in PT_INTERP,
// or NULL for a target ponyc knows no loader for (any OS other than Linux,
// FreeBSD, DragonFly and OpenBSD, or a Linux architecture with no loader
// entry). is_musl picks the musl loader over the glibc one on Linux.
const char* target_dynamic_linker(pass_opt_t* opt, bool is_musl);

// The dynamic linker target_dynamic_linker returns for opt->triple, with the C
// library the triple names, or NULL.
const char* triple_dynamic_linker(pass_opt_t* opt);

// nixenv_probe, limited to a Nix toolchain that builds for opt->triple.
// NIX_CC wraps the build machine's toolchain in a native Nix shell and the
// target's toolchain in a nixpkgs cross shell. For a native build, returns
// what nixenv_probe returns. For a cross build, returns true only when the Nix
// toolchain's dynamic linker has the same file name as the path
// triple_dynamic_linker returns, and otherwise zeroes nix and returns
// false.
bool nixenv_probe_target(pass_opt_t* opt, nixenv_t* nix);

PONY_EXTERN_C_END

#endif
