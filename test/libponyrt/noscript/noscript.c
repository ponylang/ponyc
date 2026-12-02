// A program linked with the runtime but without ponyc's linker script, as a C
// program that embeds the runtime is. The bounds symbols of the descriptor and
// constant sections are then undefined, and the runtime must treat nothing as
// a descriptor or a constant.
#include <platform.h>
#include <gc/sections.h>
#include <stdio.h>

int main(void)
{
  ponyint_section_bounds_init();

  if((ponyint_desc_section_start != 0) || (ponyint_desc_section_end != 0) ||
    (ponyint_const_section_start != 0) || (ponyint_const_section_end != 0))
  {
    printf("bounds not 0: desc %lx-%lx const %lx-%lx\n",
      (unsigned long)ponyint_desc_section_start,
      (unsigned long)ponyint_desc_section_end,
      (unsigned long)ponyint_const_section_start,
      (unsigned long)ponyint_const_section_end);
    return 1;
  }

  return 0;
}
