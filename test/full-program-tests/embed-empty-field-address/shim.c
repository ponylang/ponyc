#include <stddef.h>
#include <stdint.h>

/* C declarations of the structs in main.pony. Each member with no size is a
   zero-length array, which takes no space and has alignment 1 in GNU and in
   Microsoft layout, as an embedded Pony struct with no fields does. In
   Microsoft layout an empty C struct, or one that holds only a zero-length
   array, has size 4; struct b is only used where its size moves no field. */
struct b { uint8_t z[0]; };
struct s { uint64_t y; uint8_t z[0]; };
struct t { uint64_t v; };

struct at_start { uint8_t z[0]; uint64_t x; };
struct in_middle { uint32_t a; uint8_t z[0]; uint64_t x; };
struct two_at_one_offset
{
  uint64_t a;
  uint8_t y[0];
  uint8_t z[0];
  uint64_t b;
};
struct at_end { uint64_t x; uint8_t y; uint8_t z[0]; };
struct __attribute__((packed)) packed { uint8_t x; uint8_t z[0]; };
struct nested_no_size { uint64_t x; struct b b; };
struct nested_sized { uint64_t x; struct s s; };
struct after_ends_in_z { struct s s; struct t t; };

size_t c_offset(int32_t which)
{
  switch(which)
  {
    case 0: return offsetof(struct at_start, z);
    case 1: return offsetof(struct in_middle, z);
    case 2: return offsetof(struct two_at_one_offset, y);
    case 3: return offsetof(struct two_at_one_offset, z);
    case 4: return offsetof(struct at_end, z);
    case 5: return offsetof(struct packed, z);
    case 6: return offsetof(struct nested_no_size, b.z);
    case 7: return offsetof(struct nested_sized, s.z);
    case 8: return offsetof(struct after_ends_in_z, t);
    default: return (size_t)-1;
  }
}
