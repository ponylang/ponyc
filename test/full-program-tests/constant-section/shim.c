#include <stdint.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <errno.h>
#include <unistd.h>
#endif

/* The bounds that ponyint_section_bounds_init sets (gc/sections.c). */
extern uintptr_t ponyint_const_section_start;
extern uintptr_t ponyint_const_section_end;
extern uintptr_t ponyint_desc_section_start;
extern uintptr_t ponyint_desc_section_end;

static int32_t in_range(const void* p, uintptr_t start, uintptr_t end)
{
  return ((uintptr_t)p - start) < (end - start);
}

int32_t shim_constant(const void* object)
{
  return in_range(object, ponyint_const_section_start,
    ponyint_const_section_end);
}

/* Whether the object's descriptor is in the descriptor section, and not in
 * the constant section. */
int32_t shim_descriptor(const void* object)
{
  const void* desc = *(const void* const*)object;

  return in_range(desc, ponyint_desc_section_start, ponyint_desc_section_end) &&
    !in_range(desc, ponyint_const_section_start, ponyint_const_section_end);
}

/* Whether the object is outside the descriptor section. */
int32_t shim_outside_descriptors(const void* object)
{
  return !in_range(object, ponyint_desc_section_start,
    ponyint_desc_section_end);
}

/* Whether the page holding p is mapped without write access. */
static int32_t page_read_only(char* p)
{
#if defined(_WIN32)
  MEMORY_BASIC_INFORMATION info;

  if(VirtualQuery(p, &info, sizeof(info)) == 0)
    return 0;

  return (info.Protect & (PAGE_READWRITE | PAGE_WRITECOPY |
    PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0;
#else
  // read() into a page without write access fails with EFAULT instead of
  // raising a signal. If the page is writable, read() stores the byte write()
  // just copied from it, so the page is unchanged.
  int fds[2];

  if(pipe(fds) != 0)
    return 0;

  int32_t read_only = 0;

  if(write(fds[1], p, 1) == 1)
    read_only = (read(fds[0], p, 1) == -1) && (errno == EFAULT);

  close(fds[0]);
  close(fds[1]);
  return read_only;
#endif
}

/* Whether the pages holding a range's first and last bytes are mapped without
 * write access. */
static int32_t range_read_only(uintptr_t start, uintptr_t end)
{
  if((start == 0) || (end <= start))
    return 0;

  return page_read_only((char*)start) && page_read_only((char*)end - 1);
}

int32_t shim_section_read_only(void)
{
  return range_read_only(ponyint_const_section_start,
      ponyint_const_section_end) &&
    range_read_only(ponyint_desc_section_start, ponyint_desc_section_end);
}
