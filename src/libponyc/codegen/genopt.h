#ifndef CODEGEN_GENOPT_H
#define CODEGEN_GENOPT_H

#include <platform.h>
#include "codegen.h"

// Names that codegen writes and genopt.cc reads. Those that libponylto's passes
// read are in src/common/lto_metadata.h and src/common/lto_attributes.h.

// Call metadata. Marks the calls that belong to a message send.
#define PONY_MD_MSGSEND "pony.msgsend"

// Function attribute. Marks a collecting copy of a method. The value is the
// name of the method. Kept through MergeFunctionsPass so collecting copies of
// different methods do not merge before keep_gc_entry_pairs runs.
#define PONY_ATTR_GC_ORIGINAL "pony-gc-original"

PONY_EXTERN_C_BEGIN

// True if func is an LLVM intrinsic that is known to keep no pointer: it has
// only numbers as arguments and results, and LLVM declares that it doesn't
// access memory, or it is llvm.readcyclecounter or llvm.x86.rdtsc. False for
// any other function, even if it keeps none.
bool intrinsic_keeps_no_pointer(LLVMValueRef func);

bool pony_specific_opt(compile_t* c);
bool target_is_linux(char* triple);
bool target_is_bsd(char* triple);
bool target_is_freebsd(char* triple);
bool target_is_dragonfly(char* triple);
bool target_is_openbsd(char* triple);
bool target_enforces_branch_tracking(char* triple);
void add_branch_tracking_flag(LLVMModuleRef module);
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

// How runtime bitcode built for one triple relates to a program for another.
// The values between RUNTIME_MISMATCH and RUNTIME_MATCH are near misses: a
// runtime for the target's architecture and OS that the program can't use.
typedef enum runtime_match_t
{
  // A runtime for another target: another architecture or OS, or a macOS
  // runtime built for a newer macOS than the target.
  RUNTIME_MISMATCH,
  RUNTIME_OTHER_LIBC,
  RUNTIME_OTHER_FLOAT_ABI,
  RUNTIME_OTHER_X32,
  // A runtime for a newer ARM architecture tier than the program's. An ARM
  // architecture tier is the architecture version, with v6 and later counted
  // as one tier.
  RUNTIME_NEWER_ARM,
  RUNTIME_MATCH
} runtime_match_t;

// True if other has the target's C library (on Linux), ARM float ABI (for an
// ARM target) and x86-64 ABI (x32 or 64-bit). other is the name of a GCC
// directory for the target's architecture and OS. When other's environment
// gives no float ABI, other matches either float ABI; the target's float ABI
// comes from its triple. target_is_musl gives the target's C library, because
// LLVM's default triple names glibc on most musl hosts.
bool target_abi_matches(const char* other, const char* target,
  bool target_is_musl);

// What a near miss differs in, as a phrase such as "another C library", or
// NULL for RUNTIME_MISMATCH and RUNTIME_MATCH.
const char* runtime_match_reason(runtime_match_t match);

// How runtime bitcode built for the runtime triple relates to a program for
// the target triple. ARM and Thumb count as one architecture, as Thumb is a
// mode of the same CPU. On macOS, a runtime must be built for the same or an
// older macOS than the target. target_is_musl is as for target_abi_matches; it
// decides only the C library comparison.
// A runtime triple whose environment gives no ARM float ABI is soft-float.
// cpu is the CPU the program is compiled for, or NULL or empty for the
// triple's default. On ARM, when LLVM knows the CPU, the CPU's architecture
// tier is the program's; otherwise the triple's tier is.
runtime_match_t target_runtime_match(const char* runtime, const char* target,
  const char* cpu, bool target_is_musl);

// The section the compiler puts its constant objects in for this target's
// object format, or NULL if it has none. The runtime doesn't trace objects in
// it.
const char* target_constant_section(char* triple);

// The section the compiler puts its type descriptors in for this target's
// object format, or NULL if it has none. The runtime uses it to tell a
// descriptor from other constants.
const char* target_descriptor_section(char* triple);

// True if `target_triple` names a platform different from `host_triple`
// (different arch, OS, or environment). The vendor and an OS version don't
// count. macOS is one platform whether a triple says "darwin" or "macosx".
bool is_cross_target(const char* target_triple, const char* host_triple);

// True if a build for `target_triple` is a cross build. The host is
// `own_runtime_triple` (the triple recorded for ponyc's own runtime; NULL or
// empty when the build recorded none) when the user gave the target and one
// is recorded. Otherwise the host is `default_triple`, LLVM's default triple.
bool is_cross_build(const char* target_triple, bool user_triple,
  const char* own_runtime_triple, const char* default_triple);

// Target introspection that takes pass_opt_t, not a bare triple:
// system_triple and nixenv_probe_target need opt->strtab, and gencshim runs
// before a compile_t exists. The rest take opt too, so the group has one
// calling convention.

// True if opt->triple names a target different from the host. See
// is_cross_build for which triple is the host.
bool is_cross_compiling(pass_opt_t* opt);

// True if the program links against the build machine's libraries: a native
// build does, unless --sysroot names another root file system. On macOS,
// --sysroot names an SDK. That has only the system's libraries, so a native
// build with one still uses the build machine's others.
bool links_build_machine_libs(pass_opt_t* opt);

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
// what nixenv_probe returns if links_build_machine_libs is true, and otherwise
// zeroes nix and returns false. For a cross build, returns true only when the
// Nix toolchain's dynamic linker has the same file name as the path
// triple_dynamic_linker returns, and otherwise zeroes nix and returns false.
bool nixenv_probe_target(pass_opt_t* opt, nixenv_t* nix);

PONY_EXTERN_C_END

#endif
