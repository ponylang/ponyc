#include <platform.h>
#include "../../common/exe_path.h"
#include "../../libponyrt/mem/pool.h"
#include <string.h>
#include <stdio.h>

PONY_DIR* pony_opendir(const char* path, PONY_ERRNO* err)
{
#ifdef PLATFORM_IS_WINDOWS
  size_t path_len = strlen(path);

  if(path_len > (MAX_PATH - 3))
  {
    *err = PONY_IO_PATH_TOO_LONG;
    return NULL;
  }

  TCHAR win_path[MAX_PATH];
  strcpy(win_path, path);
  strcat(win_path, "\\*");

  PONY_DIR* dir = POOL_ALLOC(PONY_DIR);

  dir->ptr = FindFirstFile(win_path, &dir->info);

  if(dir->ptr == INVALID_HANDLE_VALUE)
  {
    *err = GetLastError();
    FindClose(dir->ptr);
    POOL_FREE(PONY_DIR, dir);

    return NULL;
  }

  return dir;
#elif defined(PLATFORM_IS_POSIX_BASED)
  PONY_DIR* dir = opendir(path);
  if(dir == NULL)
  {
    *err = errno;
    return NULL;
  }

  return dir;
#else
  return NULL;
#endif
}

char* pony_realpath(const char* path, char* resolved)
{
  return pony_exe_path_realpath(path, resolved);
}

char* pony_dir_info_name(PONY_DIRINFO* info)
{
#ifdef PLATFORM_IS_WINDOWS
  return info->cFileName;
#elif defined(PLATFORM_IS_POSIX_BASED)
  return info->d_name;
#endif
}

void pony_closedir(PONY_DIR* dir)
{
#ifdef PLATFORM_IS_WINDOWS
  FindClose(dir->ptr);
  POOL_FREE(PONY_DIR, dir);
#elif defined(PLATFORM_IS_POSIX_BASED)
  closedir(dir);
#endif
}

PONY_DIRINFO* pony_dir_entry_next(PONY_DIR* dir)
{
#ifdef PLATFORM_IS_WINDOWS
  if(FindNextFile(dir->ptr, &dir->info) != 0)
    return &dir->info;

  return NULL;
#elif defined(PLATFORM_IS_POSIX_BASED)
  return readdir(dir);
#else
  return NULL;
#endif
}

void pony_mkdir(const char* path)
{
  // Copy the given path into a new buffer, one directory at a time, creating
  // each as we go
  size_t path_len = strlen(path);
  char* buf = (char*)ponyint_pool_alloc_size(path_len + 1); // +1 for terminator

  for(size_t i = 0; i < path_len; i++)
  {
    buf[i] = path[i];

    if(path[i] == '/'
#ifdef PLATFORM_IS_WINDOWS
      || path[i] == '\\'
#endif
      )
    {
      // Create an intermediate dir
      buf[i + 1] = '\0';

#ifdef PLATFORM_IS_WINDOWS
      CreateDirectory(buf, NULL);
#else
      mkdir(buf, 0777);
#endif
    }
  }

  // Create final directory
#ifdef PLATFORM_IS_WINDOWS
  CreateDirectory(path, NULL);
#else
  mkdir(path, 0777);
#endif

  ponyint_pool_free_size(path_len + 1, buf);
}

#ifdef PLATFORM_IS_WINDOWS
#  include <shlwapi.h>
#  pragma comment(lib, "shlwapi.lib")
#else
#  include <libgen.h>
#endif


char* get_file_name(char* filename)
{
#ifdef PLATFORM_IS_WINDOWS
  PathStripPath((LPSTR) filename);
  return filename;
#else
  return basename(filename);
#endif
}

// https://stackoverflow.com/questions/2736753/how-to-remove-extension-from-file-name
// remove_ext: removes the "extension" from a file spec.
//   path is the string to process.
//   dot is the extension separator.
//   sep is the path separator (0 means to ignore).
// Returns an allocated string identical to the original but
//   with the extension removed. It must be freed when you're
//   finished with it.
// If you pass in NULL or the new string can't be allocated,
//   it returns NULL.
char* remove_ext(const char* path, char dot, char sep, size_t* allocated_size) 
{
    char *retstr, *lastdot, *lastsep;
    // Error checks and allocate string.
    if (path == NULL)
      return NULL;

    *allocated_size = strlen(path) + 1;

    retstr = (char*) ponyint_pool_alloc_size(*allocated_size);

    // Make a copy and find the relevant characters.
    memcpy(retstr, path, *allocated_size);
    lastdot = strrchr(retstr, dot);
    lastsep = (sep == 0) ? NULL : strrchr(retstr, sep);

    // If it has an extension separator.
    if (lastdot != NULL) {
      // and it's before the extension separator.
      if (lastsep != NULL) {
        if (lastsep < lastdot) {
          // then remove it.
          *lastdot = '\0';
        }
      }
      else {
        // Has extension separator with no path separator.
        *lastdot = '\0';
      }
    }
    // Return the modified string.
    return retstr;
}

bool get_compiler_exe_path(char* output_path, const char* argv0)
{
  return pony_exe_path_get(output_path, argv0);
}

bool get_compiler_exe_directory(char* output_path, const char* argv0)
{
  return pony_exe_path_directory(output_path, argv0);
}
