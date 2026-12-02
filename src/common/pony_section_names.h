#ifndef PONY_SECTION_NAMES_H
#define PONY_SECTION_NAMES_H

/* The sections the compiler puts its type descriptors and its other constants
 * in, and whose bounds the runtime reads. The ELF names are also in the linker
 * script libponyrt/gc/pony_sections.ld, which can't include this header.
 */

#define PONY_ELF_DESC_SECTION ".data.rel.ro.pony-desc"
#define PONY_ELF_CONST_SECTION ".data.rel.ro.pony-const"

#define PONY_MACHO_SEGMENT "__DATA_CONST"
#define PONY_MACHO_DESC_SECTION "__pony_desc"
#define PONY_MACHO_CONST_SECTION "__pony_const"

/* The COFF linker merges the .ponyc$ sections into one, ordered by the text
 * after the $. The descriptors are between the runtime's markers in the
 * DESC_START and CONST_START sections, and the other constants between the
 * markers in the CONST_START and CONST_END sections.
 */
#define PONY_COFF_DESC_START_SECTION ".ponyc$a"
#define PONY_COFF_DESC_SECTION ".ponyc$d"
#define PONY_COFF_CONST_START_SECTION ".ponyc$e"
#define PONY_COFF_CONST_SECTION ".ponyc$m"
#define PONY_COFF_CONST_END_SECTION ".ponyc$z"

#endif
