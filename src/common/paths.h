#ifndef PLATFORM_IO_H
#define PLATFORM_IO_H

/** I/O support.
 *
 */
#ifdef PLATFORM_IS_WINDOWS
#  include <io.h>
#  include <sys/types.h>
#  include <sys/stat.h>
typedef struct PONY_DIR { HANDLE ptr; WIN32_FIND_DATA info; } PONY_DIR;
#  define PONY_DIRINFO WIN32_FIND_DATA
#  define PONY_IO_PATH_TOO_LONG UINT32_MAX
#ifndef S_ISDIR
#  define S_IFDIR _S_IFDIR
#  define S_ISDIR(mode) (((mode) & S_IFDIR) == S_IFDIR)
#endif
#else
#  include <dirent.h>
#  include <limits.h>
#  include <stdlib.h>
#  include <fcntl.h>
#  include <sys/types.h>
#  include <sys/stat.h>
#  include <sys/uio.h>
#  include <errno.h>
#  define PONY_DIR DIR
#  define PONY_DIRINFO struct dirent
#  define PONY_IO_PATH_TOO_LONG UINT32_MAX
#endif

PONY_EXTERN_C_BEGIN

// Whether an snprintf call that returned n wrote its whole result into a
// buffer of this size. A path that was cut short names a different file.
static inline bool pony_snprintf_fits(int n, size_t size)
{
  return (n >= 0) && ((size_t)n < size);
}

PONY_DIR* pony_opendir(const char* path, PONY_ERRNO* err);

char* pony_realpath(const char* path, char* resolved);

char* pony_dir_info_name(PONY_DIRINFO* info);

void pony_closedir(PONY_DIR* dir);

PONY_DIRINFO* pony_dir_entry_next(PONY_DIR* dir);

// Make the specified directory, including any intermediate directories
void pony_mkdir(const char* path);

char* get_file_name(char* path);

char* remove_ext(const char* path, char dot, char sep, size_t* allocated_size);

bool get_compiler_exe_path(char* output_path, const char* argv0);

bool get_compiler_exe_directory(char* output_path, const char* argv0);

PONY_EXTERN_C_END

#endif
