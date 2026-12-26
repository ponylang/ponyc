#define PONY_WANT_ATOMIC_DEFS

#include <platform.h>
#include <pony.h>
#include <string.h>

#if defined(PLATFORM_IS_WINDOWS)
#include "../mem/pool.h"
#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#elif defined(PLATFORM_IS_POSIX_BASED)
#include <errno.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#endif

#include "../sched/annotate.h"

PONY_EXTERN_C_BEGIN

PONY_ATOMIC(const char*) cwd_cache;

PONY_API int pony_os_eexist()
{
  return EEXIST;
}

static bool skip_entry(const char* entry, size_t len)
{
  if((len == 1) && (entry[0] == '.'))
    return true;

  if((len == 2) && (entry[0] == '.') && (entry[1] == '.'))
    return true;

  return false;
}

PONY_API char* pony_os_cwd()
{
  const char* cwd = atomic_load_explicit(&cwd_cache, memory_order_relaxed);

  if(cwd == NULL)
  {
    char* cwd_alloc;
#if defined(PLATFORM_IS_WINDOWS)
    cwd_alloc = _getcwd(NULL, 0);
#else
    cwd_alloc = getcwd(NULL, 0);
#endif

    if(cwd_alloc == NULL)
      cwd_alloc = strdup(".");

#if defined(PLATFORM_IS_WINDOWS)
    for(char* p = cwd_alloc; *p != '\0'; p++)
      if(*p == '\\')
        *p = '/';
#endif

    PONY_HAPPENS_BEFORE(&cwd_cache);
    if(!atomic_compare_exchange_strong_explicit(&cwd_cache, &cwd,
      (const char*)cwd_alloc, memory_order_acq_rel, memory_order_acquire))
    {
      PONY_HAPPENS_AFTER(&cwd_cache);
      free(cwd_alloc);
    } else {
      cwd = cwd_alloc;
    }
  } else {
    atomic_thread_fence(memory_order_acquire);
    PONY_HAPPENS_AFTER_FENCE(&cwd_cache);
  }

  size_t len = strlen(cwd) + 1;
  char* cstring = (char*)pony_alloc(pony_ctx(), len);
  memcpy(cstring, cwd, len);

  return cstring;
}

#if defined(PLATFORM_IS_WINDOWS)

PONY_API WIN32_FIND_DATA* ponyint_windows_find_data()
{
  return POOL_ALLOC(WIN32_FIND_DATA);
}

PONY_API void ponyint_windows_find_data_free(WIN32_FIND_DATA* data)
{
  POOL_FREE(WIN32_FIND_DATA, data);
}

PONY_API const char* ponyint_windows_readdir(WIN32_FIND_DATA* find)
{
  size_t len = strlen(find->cFileName) + 1;

  if(skip_entry(find->cFileName, len - 1))
    return NULL;

  char* cstring = (char*)pony_alloc(pony_ctx(), len);
  memcpy(cstring, find->cFileName, len);

  return cstring;
}

#endif

PONY_API int ponyint_o_rdonly()
{
#if defined(PLATFORM_IS_WINDOWS)
  return _O_RDONLY | _O_BINARY;
#else
  return O_RDONLY;
#endif
}

PONY_API int ponyint_o_rdwr()
{
#if defined(PLATFORM_IS_WINDOWS)
  return _O_RDWR | _O_BINARY;
#else
  return O_RDWR;
#endif
}

PONY_API int ponyint_o_creat()
{
#if defined(PLATFORM_IS_WINDOWS)
  return _O_CREAT | _O_BINARY;
#else
  return O_CREAT;
#endif
}

PONY_API int ponyint_o_trunc()
{
#if defined(PLATFORM_IS_WINDOWS)
  return _O_TRUNC | _O_BINARY;
#else
  return O_TRUNC;
#endif
}

PONY_API int ponyint_o_cloexec()
{
#if defined(PLATFORM_IS_WINDOWS)
  return _O_NOINHERIT;
#else
  return O_CLOEXEC;
#endif
}

#if defined(PLATFORM_IS_POSIX_BASED)

PONY_API int ponyint_o_directory()
{
  return O_DIRECTORY;
}

PONY_API int ponyint_o_nofollow()
{
  return O_NOFOLLOW;
}

PONY_API int ponyint_o_nonblock()
{
  return O_NONBLOCK;
}

PONY_API int ponyint_at_fdcwd()
{
  return AT_FDCWD;
}

PONY_API int ponyint_at_removedir()
{
  return AT_REMOVEDIR;
}

// Open directories here, not with a direct FFI call to opendir or fdopendir.
// On x86-64 macOS, the system headers bind the DIR functions other than
// closedir to their $INODE64 versions, but an FFI call binds the legacy
// version by its plain name. Opening here keeps the open and the readdir in
// ponyint_unix_readdir on the same version. For a directory that the legacy
// fdopendir opened, the $INODE64 readdir returns each entry name one byte
// short.
PONY_API DIR* ponyint_unix_opendir(const char* path)
{
  return opendir(path);
}

PONY_API DIR* ponyint_unix_fdopendir(int fd)
{
  return fdopendir(fd);
}

// Returns NULL at the end of the directory and if the read fails. errno is 0
// at the end, and isn't 0 after a failure.
PONY_API const char* ponyint_unix_readdir(DIR* dir)
{
  struct dirent* d;

  while(true)
  {
    errno = 0;
    d = readdir(dir);

    if(d == NULL)
      break;

#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_EMSCRIPTEN)
    size_t len = strlen(d->d_name);
#elif defined(PLATFORM_IS_BSD) || defined(PLATFORM_IS_MACOSX)
    size_t len = d->d_namlen;
#endif

    if(skip_entry(d->d_name, len))
      continue;

    char* cstring = pony_alloc(pony_ctx(), len + 1);
    memcpy(cstring, d->d_name, len + 1);
    return cstring;
  }

  return NULL;
}

#endif

PONY_EXTERN_C_END
