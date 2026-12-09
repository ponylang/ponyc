#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* A header with a flexible array member, allocated with room for its data,
   as alsa-lib allocates snd_pcm_chmap_t. */
struct positions
{
  uint32_t count;
  uint32_t pos[];
};

struct positions* ffi_positions_make(void)
{
  struct positions* p = malloc(sizeof(struct positions) + 3 * sizeof(uint32_t));
  p->count = 3;
  p->pos[0] = 3;
  p->pos[1] = 4;
  p->pos[2] = 7;
  return p;
}

void ffi_positions_free(struct positions* p)
{
  free(p);
}

/* A zero-length array in the middle of a struct, at the same offset as the
   field after it, as io_uring's sqe->cmd is at the same offset as addr3.
   Callers write command bytes through cmd. */
struct command
{
  uint32_t opcode;
  uint32_t fd;
  uint8_t cmd[0];
  uint64_t data[2];
};

struct command* ffi_command_make(void)
{
  struct command* c = calloc(1, sizeof(struct command));
  c->opcode = 46;
  c->fd = 3;
  return c;
}

/* 1 when the fields around cmd are untouched and data holds the bytes. */
int32_t ffi_command_check(struct command* c, const uint8_t* bytes)
{
  return (c->opcode == 46) && (c->fd == 3) &&
    (memcmp(c->data, bytes, sizeof(c->data)) == 0);
}

void ffi_command_free(struct command* c)
{
  free(c);
}

void ffi_copy_out(void* dst, const void* src, size_t n)
{
  memcpy(dst, src, n);
}

void ffi_copy_in(void* dst, const void* src, size_t n)
{
  memcpy(dst, src, n);
}
