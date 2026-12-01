#ifndef PONY_COMMON_CREATE_FILE_H
#define PONY_COMMON_CREATE_FILE_H

#include <platform.h>
#include <stdio.h>

PONY_EXTERN_C_BEGIN

typedef enum
{
  PONY_CREATE_BINARY,
  PONY_CREATE_TEXT
} pony_create_mode_t;

/** Remove what is at path and create path as a new, empty file for writing.
 *
 * The open fails if anything is still at the name after the removal, and it
 * never follows a symlink at the last component of path, so a link that
 * another user puts at a predictable output name can't redirect the write.
 * Symlinks in the directories above path are followed as usual.
 *
 * On POSIX, perm gives the new file's permission bits (less the umask), and
 * mode has no effect. On Windows, mode chooses text or binary translation for
 * the returned descriptor, and perm has no effect.
 *
 * Returns a file descriptor, or -1 with errno set. When the removal failed and
 * the name still exists, errno is the removal's error.
 */
int ponyint_create_file_fd(const char* path, int perm, pony_create_mode_t mode);

/** As ponyint_create_file_fd, but returns a stream, or NULL with errno set.
 */
FILE* ponyint_create_file(const char* path, int perm, pony_create_mode_t mode);

PONY_EXTERN_C_END

#endif
