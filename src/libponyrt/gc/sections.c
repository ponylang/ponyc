#include "sections.h"

PONY_EXTERN_C_BEGIN

uintptr_t ponyint_const_section_start;
uintptr_t ponyint_const_section_end;
uintptr_t ponyint_desc_section_start;
uintptr_t ponyint_desc_section_end;

#if defined(PLATFORM_IS_WINDOWS)

// One-byte markers around the descriptors and the other constants
// (pony_section_names.h).
#if defined(_MSC_VER) && !defined(__clang__)
#  pragma section(PONY_COFF_DESC_START_SECTION, read)
#  pragma section(PONY_COFF_CONST_START_SECTION, read)
#  pragma section(PONY_COFF_CONST_END_SECTION, read)
#  define SECTION_MARKER(name) __declspec(allocate(name))
#else
#  define SECTION_MARKER(name) __attribute__((section(name), used))
#endif

SECTION_MARKER(PONY_COFF_DESC_START_SECTION)
  const char ponyint_desc_marker_start[1] = {0};
SECTION_MARKER(PONY_COFF_CONST_START_SECTION)
  const char ponyint_const_marker_start[1] = {0};
SECTION_MARKER(PONY_COFF_CONST_END_SECTION)
  const char ponyint_const_marker_end[1] = {0};

void ponyint_section_bounds_init(void)
{
  ponyint_desc_section_start = (uintptr_t)ponyint_desc_marker_start;
  ponyint_desc_section_end = (uintptr_t)ponyint_const_marker_start;
  ponyint_const_section_start = (uintptr_t)ponyint_const_marker_start;
  ponyint_const_section_end = (uintptr_t)ponyint_const_marker_end;
}

#elif defined(PLATFORM_IS_MACOSX)

// The linker defines these for each section. The runtime puts a one-byte marker
// in each section, so both sections exist in every program that links the
// runtime.
#define MACHO_BOUND(edge, section) \
  __asm("section$" edge "$" PONY_MACHO_SEGMENT "$" section)

extern const char ponyint_const_macho_start[]
  MACHO_BOUND("start", PONY_MACHO_CONST_SECTION);
extern const char ponyint_const_macho_end[]
  MACHO_BOUND("end", PONY_MACHO_CONST_SECTION);
extern const char ponyint_desc_macho_start[]
  MACHO_BOUND("start", PONY_MACHO_DESC_SECTION);
extern const char ponyint_desc_macho_end[]
  MACHO_BOUND("end", PONY_MACHO_DESC_SECTION);

PONY_CONSTANT_SECTION static const char const_section_marker = 0;
PONY_DESCRIPTOR_SECTION static const char desc_section_marker = 0;

void ponyint_section_bounds_init(void)
{
  ponyint_const_section_start = (uintptr_t)ponyint_const_macho_start;
  ponyint_const_section_end = (uintptr_t)ponyint_const_macho_end;
  ponyint_desc_section_start = (uintptr_t)ponyint_desc_macho_start;
  ponyint_desc_section_end = (uintptr_t)ponyint_desc_macho_end;
}

#elif defined(__ELF__)

// A writable byte in .data.rel.ro. If every input to that section is read-only,
// as in code built without PIC, lld gives the program two RELRO regions and
// glibc protects only one of them. One writable input keeps a single region.
__attribute__((section(".data.rel.ro"), used))
static char relro_anchor = 0;

// Defined by the linker script ponyc passes (pony_sections.ld). A program
// linked without it leaves them undefined, and nothing counts as a constant or
// a descriptor.
extern const char ponyint_ld_desc_start[]
  __attribute__((weak, visibility("hidden")));
extern const char ponyint_ld_desc_end[]
  __attribute__((weak, visibility("hidden")));
extern const char ponyint_ld_const_start[]
  __attribute__((weak, visibility("hidden")));
extern const char ponyint_ld_const_end[]
  __attribute__((weak, visibility("hidden")));

void ponyint_section_bounds_init(void)
{
  uintptr_t desc_start = (uintptr_t)ponyint_ld_desc_start;
  uintptr_t desc_end = (uintptr_t)ponyint_ld_desc_end;
  uintptr_t const_start = (uintptr_t)ponyint_ld_const_start;
  uintptr_t const_end = (uintptr_t)ponyint_ld_const_end;

  if((desc_start == 0) || (desc_end < desc_start) ||
    (const_start < desc_end) || (const_end < const_start))
    return;

  ponyint_desc_section_start = desc_start;
  ponyint_desc_section_end = desc_end;
  ponyint_const_section_start = const_start;
  ponyint_const_section_end = const_end;
}

#else

void ponyint_section_bounds_init(void)
{
}

#endif

PONY_EXTERN_C_END
