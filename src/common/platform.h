#ifndef PLATFORM_H
#define PLATFORM_H

#ifdef __linux__
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#endif

#include <stdbool.h>
#include <stdint.h>

/** Convenience macro for making extern "C" more succinct.
 *
 */
#if defined(__cplusplus)
#  define PONY_EXTERN_C_BEGIN extern "C" {
#  define PONY_EXTERN_C_END }
#else
#  define PONY_EXTERN_C_BEGIN
#  define PONY_EXTERN_C_END
#endif

/** Inline a function into every caller, whatever the optimiser would choose.
 *
 */
#if defined(_MSC_VER)
#  define PONY_FORCEINLINE __forceinline
#else
#  define PONY_FORCEINLINE inline __attribute__((always_inline))
#endif

/** Keeps the compiler from inlining a function. One use is in code that calls
 * itself very deeply: the local variables of an inlined function are part of
 * the caller's stack frame, also when the caller doesn't get to that code.
 *
 * pony.h has the same definition, because it doesn't include this file.
 */
#if defined(_MSC_VER)
#  define PONY_NOINLINE __declspec(noinline)
#else
#  define PONY_NOINLINE __attribute__((noinline))
#endif

/** An address in the stack frame of the current function, or of the function
 * that it's inlined into. Unlike the address of a local, it's in the thread's
 * own stack under AddressSanitizer too.
 */
#if defined(_MSC_VER) && !defined(__clang__)
#  define PONY_FRAME_ADDRESS() _AddressOfReturnAddress()
#else
#  define PONY_FRAME_ADDRESS() __builtin_frame_address(0)
#endif

/** Determines the operating system.
 *
 */
#if defined(__APPLE__) && defined(__MACH__)
#  define PLATFORM_IS_MACOSX
#elif defined(__linux__)
#  define PLATFORM_IS_LINUX
#elif defined(__FreeBSD__)
#  define PLATFORM_IS_BSD
#  define PLATFORM_IS_FREEBSD
#elif defined(__DragonFly__)
#  define PLATFORM_IS_BSD
#  define PLATFORM_IS_DRAGONFLY
#elif defined(__OpenBSD__)
#  define PLATFORM_IS_BSD
#  define PLATFORM_IS_OPENBSD
#elif defined(__EMSCRIPTEN__)
#  define PLATFORM_IS_EMSCRIPTEN
#elif defined(_WIN32)
#  define PLATFORM_IS_WINDOWS
#  if defined(_MSC_VER)
#    define PLATFORM_IS_VISUAL_STUDIO
/** Disable warnings about default constructors and class operators.
 *
 *  Visual studio complains about the lack of default constructors for
 *  standard C structs (4510). The same applies for assignment operators
 *  (4512). We also do not want to be warned about structs that cannot be
 *  instantiated due to missing default constructors (4610).
 *
 *  http://msdn.microsoft.com/en-us/library/2cf74y2b.aspx
 *  http://msdn.microsoft.com/en-us/library/hsyx7kbz.aspx
 *  http://msdn.microsoft.com/en-us/library/92d6x4xw.aspx
 */
#  pragma warning(disable:4510)
#  pragma warning(disable:4512)
#  pragma warning(disable:4610)
#  pragma warning(disable:4146)
/** Disable warning about __declspec(restrict) not being used at function
 *  definition. According to the documentation, it should not matter.
 *  Also, using extern "C" does not remove this warning.
 *
 *  http://msdn.microsoft.com/en-us/library/8bcxafdh.aspx
 *  http://msdn.microsoft.com/en-us/library/1aysk3y8.aspx
 */
#  pragma warning(disable:4565)
/** Allow formal parameters of functions to remain unused (e.g. actor disp.)
 *
 *  http://msdn.microsoft.com/en-us/library/26kb9fy0.aspx
 */
#  pragma warning(disable:4100)
/** Allow constant conditional expressions (e.g. while(true)).
 *
 *  Microsoft advises to replace expressions like while(true) with for(;;).
 *  http://msdn.microsoft.com/en-us/library/6t66728h%28v=vs.90%29.aspx
 */
#  pragma warning(disable:4127)
/** Although not a standard extension, we want to allow nameless structs and
 *  unions.
 *
 *  http://msdn.microsoft.com/en-us/library/c89bw853.aspx
 */
#  pragma warning(disable:4201)
/** If we pad a structure using __pony_spec_align__ then we really thought
 *  about this before!
 *
 *  http://msdn.microsoft.com/en-us/library/92fdk6xx.aspx
 */
#  pragma warning(disable:4324)
/** Assignments within conditionals expressions are fine, too.
 *
 *  http://msdn.microsoft.com/en-us/library/7hw7c1he.aspx
 */
#  pragma warning(disable:4706)
/** VS2015 warns about a missing delete in Clang 3.6.  Delete actually exists.
 *
 * https://msdn.microsoft.com/en-us/library/cxdxz3x6.aspx
 */
#  pragma warning(disable:4291)
#endif
#  define WIN32_LEAN_AND_MEAN
#  define NOMINMAX
#  include <Windows.h>
#else
#  error PLATFORM NOT SUPPORTED!
#endif

#if defined(PLATFORM_IS_MACOSX) || defined(PLATFORM_IS_LINUX) \
  || defined(PLATFORM_IS_BSD) || defined(PLATFORM_IS_EMSCRIPTEN)
#  define PLATFORM_IS_POSIX_BASED
#endif

#if defined(PLATFORM_IS_POSIX_BASED) || defined(__MINGW64__)
#  define PLATFORM_IS_CLANG_OR_GCC
#endif

/** The platform's programming model.
 *
 */
#if defined(__LP64__)
#  define PLATFORM_IS_LP64
#elif defined(_WIN64)
#  define PLATFORM_IS_LLP64
#else
#  define PLATFORM_IS_ILP32
#endif

/** ARM architecture flags.
 *
 * Detects the ARM architecture version on 32-bit ARM (AArch32). The cascade
 * keeps lower tiers defined once a higher one is. Detection prefers the ACLE
 * __ARM_ARCH version macro so v8 and later are covered: the legacy
 * __ARM_ARCH_Nx__ macros stop at v7, so a 32-bit ARMv8 target (e.g. a Raspberry
 * Pi 4 on a 32-bit OS) would otherwise match none of these and lose the cycle
 * counter. The __ARM_ARCH checks are gated on __arm__ so AArch64 -- which also
 * defines __ARM_ARCH -- is excluded; its cycle counter uses different
 * registers, so the AArch32-only CP15 code in cpu.c must not be enabled there.
 *
 * ponyc's runtime selection (target_runtime_match in
 * src/libponyc/codegen/genopt.cc) accepts a runtime whose tier is the same as
 * or lower than the program's. arm_tier there puts v6 and later in one tier,
 * because runtime code tests only ARMV5 and ARMV6. If runtime code starts to
 * test ARMV7, PLATFORM_IS_ARMHF_WITHOUT_NEON or a new higher tier, raise
 * arm_tier's cap and change the runtime-bitcode section of BUILD.md too, or
 * ponyc merges or links runtime code that the program's CPU can't run.
 */
#if defined(__ARM_ARCH_7__) || \
    defined(__ARM_ARCH_7R__) || \
    defined(__ARM_ARCH_7A__) || \
    (defined(__arm__) && defined(__ARM_ARCH) && (__ARM_ARCH >= 7))
# define ARMV7 1
#endif

#if defined(ARMV7) || \
    defined(__ARM_ARCH_6__) || \
    defined(__ARM_ARCH_6J__) || \
    defined(__ARM_ARCH_6K__) || \
    defined(__ARM_ARCH_6Z__) || \
    defined(__ARM_ARCH_6T2__) || \
    defined(__ARM_ARCH_6ZK__) || \
    (defined(__arm__) && defined(__ARM_ARCH) && (__ARM_ARCH >= 6))
# define ARMV6 1
#endif

#if defined(ARMV6) || \
    defined(__ARM_ARCH_5T__) || \
    defined(__ARM_ARCH_5E__) || \
    defined(__ARM_ARCH_5TE__) || \
    defined(__ARM_ARCH_5TEJ__)
# define ARMV5 1
#endif

#if defined(ARMV5) || \
    defined(__ARM_ARCH_4__) || \
    defined(__ARM_ARCH_4T__)
# define ARMV4 1
#endif

#if defined(ARMV4) || \
    defined(__ARM_ARCH_3__) || \
    defined(__ARM_ARCH_3M__)
# define ARMV3 1
#endif

#if defined(ARMV3) || \
    defined(__ARM_ARCH_2__)
# define ARMV2 1
#endif

/** Architecture flags.
 *
 */
#if defined(ARMV2) || defined(__arm__) || defined(__aarch64__) || defined(_M_ARM64)
# define PLATFORM_IS_ARM
# if defined(__aarch64__) || defined(_M_ARM64)
#  define PLATFORM_IS_ARM64
# else
#  define PLATFORM_IS_ARM32
# endif
#elif defined(__i386__) || defined(_M_IX86) || defined(_X86_) || \
 defined(__amd64__) || defined(__x86_64__) || defined(_M_X64) || \
 defined(_M_AMD64)
# define PLATFORM_IS_X86
#elif defined(__riscv)
# define PLATFORM_IS_RISCV
#endif

/** Data types.
 *
 */
#ifdef PLATFORM_IS_VISUAL_STUDIO
  #include <BaseTsd.h> //Microsoft's version of stddef.h
  typedef SSIZE_T ssize_t;
  typedef SIZE_T size_t;
#elif defined(PLATFORM_IS_CLANG_OR_GCC)
  #include <stddef.h>
#endif

#define PONY_ERRNO uint32_t

/** Format specifiers and snprintf.
 *
 */
#ifdef PLATFORM_IS_VISUAL_STUDIO
#  include <stdarg.h>
#  include <stdio.h>
// Make __attribute__ annotations (e.g. for checking
// printf-like functions a no-op for Visual Studio.
// That way, the known semantics of __attribute__(...)
// remains clear and no wrapper needs to be used.
// clang targeting MSVC also defines _MSC_VER (so PLATFORM_IS_VISUAL_STUDIO),
// but it DOES support __attribute__, and its own intrinsic headers — e.g.
// mmintrin.h, pulled in via <intrin.h> below — rely on
// __attribute__((vector_size)). Stripping it there breaks them, so only do
// this for cl.exe. This is what lets the embedded clang compile this header
// for a C shim on Windows when a shim pulls it in (e.g. via <ponyassert.h>),
// in a build tree or an installed tree (the install ships platform.h's header
// closure for shims, as unstable internal headers).
#  if !defined(__clang__)
#    define __attribute__(X)
#  endif
#  define __zu "%Iu"
#  define strdup _strdup

#  if _MSC_VER < 1900
inline int snprintf(char* str, size_t size, const char* format, ...)
{
  int written;
  va_list argv;

  va_start(argv, format);
  written = vsnprintf(str, size, format, argv);
  va_end(argv);

  return written;
}
#  endif
#else
#  define __zu "%zu"
#endif

/** Standard builtins.
 *
 */
#ifdef PLATFORM_IS_CLANG_OR_GCC

#  ifdef PLATFORM_IS_ARM32
uint32_t __pony_popcount(uint32_t x);
uint32_t __pony_ffs(uint32_t x);
uint32_t __pony_ffsll(uint64_t x);
uint32_t __pony_ctz(uint32_t x);
uint32_t __pony_clz(uint32_t x);
uint32_t __pony_clzll(uint64_t x);
#  else
inline uint32_t __pony_popcount(uint32_t x) {
  return (uint32_t)__builtin_popcount(x);
}

inline uint32_t __pony_ffs(uint32_t x) {
  return (uint32_t)__builtin_ffs((int)x);
}

inline uint32_t __pony_ffsll(uint64_t x) {
  return (uint32_t)__builtin_ffsll((long long int)x);
}

inline uint32_t __pony_ctz(uint32_t x) {
  return (uint32_t)__builtin_ctz(x);
}

inline uint32_t __pony_clz(uint32_t x) {
  return (uint32_t)__builtin_clz(x);
}

inline uint32_t __pony_clzll(uint64_t x) {
  return (uint32_t)__builtin_clzll(x);
}
#endif

#else
#  include <intrin.h>

inline uint32_t __pony_popcount(uint32_t x) {
  return __popcnt(x);
}

inline uint32_t __pony_ffs(uint32_t x)
{
  DWORD i = 0;
  unsigned char non_zero = _BitScanForward(&i, x);
  return non_zero ? i + 1 : 0;
}

inline uint32_t __pony_ffsll(uint64_t x)
{
  DWORD i = 0;
  unsigned char non_zero = _BitScanForward64(&i, x);
  return non_zero ? i + 1 : 0;
}

inline uint32_t __pony_ctz(uint32_t x)
{
  DWORD i = 0;
  _BitScanForward(&i, x);
  return i;
}

inline uint32_t __pony_clz(uint32_t x)
{
  DWORD i = 0;
  _BitScanReverse(&i, x);
  return 31 - i;
}

inline uint32_t __pony_clzll(uint64_t x)
{
  DWORD i = 0;
  _BitScanReverse64(&i, x);
  return 63 - i;
}

#endif

inline uint32_t __pony_ffszu(size_t x) {
#ifdef PLATFORM_IS_ILP32
  return __pony_ffs(x);
#else
  return __pony_ffsll(x);
#endif
}

inline uint32_t __pony_clzzu(size_t x) {
#ifdef PLATFORM_IS_ILP32
  return __pony_clz(x);
#else
  return __pony_clzll(x);
#endif
}

/** Static assert
 *
 */

#if defined(__clang__)
#  if __has_feature(cxx_static_assert)
#    define pony_static_assert(c, m) static_assert(c, m)
#  elif __has_feature(c_static_assert)
#    define pony_static_assert(c, m) _Static_assert(c, m)
#  else
#    error "Clang doesn't support `static_assert` or `_Static_assert`."
#  endif
#else
#  include <assert.h>
#  define pony_static_assert(c, m) static_assert(c, m)
#endif

/** Storage class modifiers.
 *
 */
#ifdef PLATFORM_IS_VISUAL_STUDIO
#  define __pony_spec_malloc__(FUNC) \
            __declspec(restrict) FUNC
#elif defined(PLATFORM_IS_CLANG_OR_GCC)
#  define __pony_spec_malloc__(FUNC) \
            FUNC __attribute__((malloc))
#endif

/** Symbol visibility for the LLVM JIT.
 *
 */
#ifdef PLATFORM_IS_VISUAL_STUDIO
#  define PONY_API __declspec(dllexport)
#elif defined(PLATFORM_IS_CLANG_OR_GCC)
#  ifdef PLATFORM_IS_WINDOWS
#    define PONY_API __attribute__((dllexport))
#  elif defined(PLATFORM_IS_POSIX_BASED)
#    define PONY_API  __attribute__((visibility("default")))
#  endif
#endif

/** Compile time choose expression.
 *
 *  (void)0 will cause a compile-time error in non-cpp environments, as
 *  __pony_choose_expr is based on __builtin_choose_expr.
 */
#if defined(PLATFORM_IS_VISUAL_STUDIO) || defined(__cplusplus)
#  define EXPR_NONE 0
#  define __pony_choose_expr(COND, THEN, ELSE) \
            ((COND) ? (THEN) : (ELSE))
#elif defined(PLATFORM_IS_CLANG_OR_GCC)
#  define EXPR_NONE ((void) 0)
#  define __pony_choose_expr(COND, THEN, ELSE) \
            __builtin_choose_expr(COND, THEN, ELSE)
#endif

#include "threads.h"
#include "paths.h"

#if defined(PLATFORM_IS_WINDOWS)
#  include "vcvars.h"
#endif

#include "nixenv.h"

#if defined(ARMV7) && !defined(__ARM_NEON) && !defined(__ARM_NEON__)
#  define PLATFORM_IS_ARMHF_WITHOUT_NEON 1
#endif

#endif
