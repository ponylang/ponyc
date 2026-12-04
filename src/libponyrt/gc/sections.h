#ifndef gc_sections_h
#define gc_sections_h

#include <platform.h>
#include <pony_section_names.h>
#include "../pony.h"
#include <stdbool.h>
#include <stdint.h>

PONY_EXTERN_C_BEGIN

// The bounds of the section that holds the objects the compiler emits as
// constants: string literals, constant array literals and primitive instances.
// Both are 0 until ponyint_section_bounds_init runs, and stay 0 in an ELF
// program linked without ponyc's linker script and on a target with no constant
// section, where no address counts as a constant.
extern uintptr_t ponyint_const_section_start;
extern uintptr_t ponyint_const_section_end;

// The bounds of the section that holds the compiler's type descriptors, set
// with the bounds above.
extern uintptr_t ponyint_desc_section_start;
extern uintptr_t ponyint_desc_section_end;

// Finds both sections. Call it before any scheduler thread starts and before
// any actor is created. The bounds must not change while actors exist: whether
// an actor has a pagemap entry is decided from them when it is created and
// again when it is destroyed.
void ponyint_section_bounds_init(void);

// Places a C object in the constant section, as the compiler places its
// constants.
#if defined(PLATFORM_IS_WINDOWS)
#  if defined(_MSC_VER) && !defined(__clang__)
#    pragma section(PONY_COFF_CONST_SECTION, read)
#    define PONY_CONSTANT_SECTION __declspec(allocate(PONY_COFF_CONST_SECTION))
#  else
#    define PONY_CONSTANT_SECTION \
      __attribute__((section(PONY_COFF_CONST_SECTION), used))
#  endif
#elif defined(PLATFORM_IS_MACOSX)
#  define PONY_CONSTANT_SECTION __attribute__((section( \
    PONY_MACHO_SEGMENT "," PONY_MACHO_CONST_SECTION), used))
#elif defined(__ELF__)
#  define PONY_CONSTANT_SECTION \
    __attribute__((section(PONY_ELF_CONST_SECTION), used))
#else
#  define PONY_CONSTANT_SECTION
#endif

// Places a C type descriptor in the descriptor section, as the compiler places
// its descriptors.
#if defined(PLATFORM_IS_WINDOWS)
#  if defined(_MSC_VER) && !defined(__clang__)
#    pragma section(PONY_COFF_DESC_SECTION, read)
#    define PONY_DESCRIPTOR_SECTION __declspec(allocate(PONY_COFF_DESC_SECTION))
#  else
#    define PONY_DESCRIPTOR_SECTION \
      __attribute__((section(PONY_COFF_DESC_SECTION), used))
#  endif
#elif defined(PLATFORM_IS_MACOSX)
#  define PONY_DESCRIPTOR_SECTION __attribute__((section( \
    PONY_MACHO_SEGMENT "," PONY_MACHO_DESC_SECTION), used))
#elif defined(__ELF__)
#  define PONY_DESCRIPTOR_SECTION \
    __attribute__((section(PONY_ELF_DESC_SECTION), used))
#else
#  define PONY_DESCRIPTOR_SECTION
#endif

// Whether p is in the compiler's constant section. Nothing writes an object
// there at run time, so the GC traces neither the object nor what it points
// to.
static inline bool ponyint_in_const_section(const void* p)
{
  return ((uintptr_t)p - ponyint_const_section_start) <
    (ponyint_const_section_end - ponyint_const_section_start);
}

// Whether all of a type descriptor is in the descriptor section, so every field
// of it can be read. Only type descriptors and the runtime's one-byte markers
// are there, so a pointer to any other constant fails this.
static inline bool ponyint_desc_section_holds(const pony_type_t* type)
{
  uintptr_t size = ponyint_desc_section_end - ponyint_desc_section_start;

  return (((uintptr_t)type - ponyint_desc_section_start) < size) &&
    (((uintptr_t)type + sizeof(*type) - 1 - ponyint_desc_section_start) < size);
}

PONY_EXTERN_C_END

#endif
