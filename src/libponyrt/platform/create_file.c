#include "create_file.h"
#include <errno.h>

#ifdef PLATFORM_IS_WINDOWS
#  include <io.h>
#  include <fcntl.h>
#  define fdopen_file _fdopen
#  define close_file _close
#else
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#  define fdopen_file fdopen
#  define close_file close
#endif

#ifdef PLATFORM_IS_WINDOWS
static int errno_from_win32(DWORD err)
{
  switch(err)
  {
    case ERROR_FILE_EXISTS:
    case ERROR_ALREADY_EXISTS:
      return EEXIST;

    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
      return EACCES;

    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
      return ENOENT;

    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
      return ENOSPC;

    case ERROR_INVALID_NAME:
      return EINVAL;

    case ERROR_FILENAME_EXCED_RANGE:
      return ENAMETOOLONG;

    default:
      return EIO;
  }
}
#endif

int ponyint_create_file_fd(const char* path, int perm, pony_create_mode_t mode)
{
#ifdef PLATFORM_IS_WINDOWS
  (void)perm;

  int unlink_errno = (_unlink(path) == 0) ? 0 : errno;

  // CREATE_NEW fails when anything is at the name. With
  // FILE_FLAG_OPEN_REPARSE_POINT, that includes a symlink or junction, which
  // is then not followed. The handle isn't inherited by child processes.
  HANDLE h = CreateFileA(path, GENERIC_WRITE,
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_NEW,
    FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);

  if(h == INVALID_HANDLE_VALUE)
  {
    int create_errno = errno_from_win32(GetLastError());

    if((create_errno == EEXIST) && (unlink_errno != 0) &&
      (unlink_errno != ENOENT))
      errno = unlink_errno;
    else
      errno = create_errno;

    return -1;
  }

  int flags = _O_WRONLY | ((mode == PONY_CREATE_TEXT) ? _O_TEXT : _O_BINARY);
  int fd = _open_osfhandle((intptr_t)h, flags);

  if(fd == -1)
  {
    int saved = errno;
    CloseHandle(h);
    errno = saved;
  }

  return fd;
#else
  (void)mode;

  int unlink_errno = (unlink(path) == 0) ? 0 : errno;

  // O_EXCL makes the open fail when anything is at the name, including a
  // symlink planted after the unlink, and O_NOFOLLOW keeps it from following
  // one.
  int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
    perm);

  if((fd == -1) && (errno == EEXIST) && (unlink_errno != 0) &&
    (unlink_errno != ENOENT))
    errno = unlink_errno;

  return fd;
#endif
}

FILE* ponyint_create_file(const char* path, int perm, pony_create_mode_t mode)
{
  int fd = ponyint_create_file_fd(path, perm, mode);

  if(fd == -1)
    return NULL;

  FILE* f = fdopen_file(fd, (mode == PONY_CREATE_TEXT) ? "w" : "wb");

  if(f == NULL)
  {
    int saved = errno;
    close_file(fd);
    errno = saved;
  }

  return f;
}

#ifdef PLATFORM_IS_WINDOWS
typedef enum
{
  PATH_MISSING,
  PATH_DIR,
  PATH_DIR_LINK,
  PATH_OTHER
} path_kind_t;

static path_kind_t path_kind(const char* path)
{
  DWORD attributes = GetFileAttributesA(path);

  if(attributes == INVALID_FILE_ATTRIBUTES)
    return PATH_MISSING;

  if((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
    return PATH_OTHER;

  if((attributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
    return PATH_DIR;

  // Symlinks and junctions are reparse points, but so are real directories
  // that a program such as OneDrive manages. The tag tells them apart.
  WIN32_FIND_DATAA data;
  HANDLE h = FindFirstFileA(path, &data);

  if(h == INVALID_HANDLE_VALUE)
    return PATH_DIR_LINK;

  FindClose(h);
  return IsReparseTagNameSurrogate(data.dwReserved0) ? PATH_DIR_LINK : PATH_DIR;
}

bool ponyint_create_dir(const char* path)
{
  path_kind_t kind = path_kind(path);

  if(kind == PATH_DIR)
    return true;

  // For a link, this removes the link and not what it points to.
  if(((kind == PATH_DIR_LINK) && !RemoveDirectoryA(path)) ||
    ((kind == PATH_OTHER) && !DeleteFileA(path)))
  {
    errno = errno_from_win32(GetLastError());
    return false;
  }

  if(CreateDirectoryA(path, NULL))
    return true;

  int create_errno = errno_from_win32(GetLastError());

  // Another ponyc could have made it after the check above.
  if((create_errno == EEXIST) && (path_kind(path) == PATH_DIR))
    return true;

  errno = create_errno;
  return false;
}
#else
// Whether path, which st is for, is a directory that belongs to this user or to
// the owner of its parent directory.
static bool is_trusted_dir(const char* path, const struct stat* st)
{
  if(!S_ISDIR(st->st_mode))
    return false;

  if(st->st_uid == geteuid())
    return true;

  char parent[FILENAME_MAX];
  int written = snprintf(parent, sizeof(parent), "%s/..", path);
  struct stat parent_st;

  return (written > 0) && ((size_t)written < sizeof(parent)) &&
    (stat(parent, &parent_st) == 0) && (st->st_uid == parent_st.st_uid);
}

bool ponyint_create_dir(const char* path)
{
  struct stat st;

  if(lstat(path, &st) == 0)
  {
    if(is_trusted_dir(path, &st))
      return true;

    if(S_ISDIR(st.st_mode))
    {
      errno = EEXIST;
      return false;
    }

    if(unlink(path) != 0)
      return false;
  }

  if(mkdir(path, 0777) == 0)
    return true;

  int mkdir_errno = errno;

  // Another ponyc could have made it after the check above.
  if((mkdir_errno == EEXIST) && (lstat(path, &st) == 0) &&
    is_trusted_dir(path, &st))
    return true;

  errno = mkdir_errno;
  return false;
}
#endif
