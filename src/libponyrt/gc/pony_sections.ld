/* Puts the compiler's type descriptors and then its other constants first in
 * .data.rel.ro, which the loader makes read-only after relocation. musl
 * applies no RELRO to a static binary, so there both stay writable.
 * ponyint_ld_desc_start and ponyint_ld_desc_end mark where the descriptors
 * begin and end, and ponyint_ld_const_start and ponyint_ld_const_end where the
 * other constants begin and end; gc/sections.c reads them. The section names
 * are the ELF names in pony_section_names.h. A program linked without this
 * script keeps the descriptors and the other constants in .data.rel.ro and
 * leaves the symbols undefined. */
SECTIONS
{
  .data.rel.ro : {
    PROVIDE_HIDDEN(ponyint_ld_desc_start = .);
    *(.data.rel.ro.pony-desc)
    PROVIDE_HIDDEN(ponyint_ld_desc_end = .);
    PROVIDE_HIDDEN(ponyint_ld_const_start = .);
    *(.data.rel.ro.pony-const)
    PROVIDE_HIDDEN(ponyint_ld_const_end = .);
    *(.data.rel.ro.local* .data.rel.ro .data.rel.ro.*)
  }
}
INSERT BEFORE .got;
