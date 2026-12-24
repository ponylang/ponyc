#ifndef PONY_COMMON_CREATE_FILE_H
#define PONY_COMMON_CREATE_FILE_H

#include <platform.h>
#include <stdbool.h>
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

/** Create the directory at path for output files. Its parent has to exist.
 *
 * A directory that's already at path stays, with what's in it. On POSIX, its
 * owner has to be this user, or the owner of the parent directory, who can
 * replace what's in the parent anyway. Any other owner is an error, because the
 * directory could have any files in it. On Windows, the owner isn't checked.
 *
 * Anything else at path is removed first, such as a symlink to a directory, so
 * files aren't written through a link that another user put at a predictable
 * name. A change to path after the call isn't detected.
 *
 * Returns false with errno set if it fails. errno is EEXIST for a directory
 * with another owner.
 */
bool ponyint_create_dir(const char* path);

PONY_EXTERN_C_END

#endif
