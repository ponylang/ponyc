#ifndef PONY_COMMON_REMOVE_TREE_H
#define PONY_COMMON_REMOVE_TREE_H

#include <platform.h>

#ifdef PLATFORM_IS_POSIX_BASED

#include <dirent.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

// The walk leaves in place each directory that is this many levels below path,
// or more. The walk holds one open directory and one stack frame per level, so
// a deeper planted tree could exhaust either.
#define PONY_REMOVE_TREE_MAX_DEPTH 64

// Remove name, relative to parent_fd, and everything under it when it is a
// directory. Below the top level, each step names an entry in a directory that
// the walk holds open, so putting a symlink in place of an entry while the walk
// runs can't make the walk follow the symlink.
static inline void pony_remove_tree_at(int parent_fd, const char* name,
  size_t depth)
{
  // O_NOFOLLOW makes the open fail on a symlink, which is then unlinked as a
  // link. O_NONBLOCK keeps the open from blocking on a FIFO, as in opendir.
  int fd = openat(parent_fd, name,
    O_RDONLY | O_NONBLOCK | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

  if(fd < 0)
  {
    unlinkat(parent_fd, name, 0);
    return;
  }

  if(depth >= PONY_REMOVE_TREE_MAX_DEPTH)
  {
    close(fd);
    return;
  }

  DIR* dir = fdopendir(fd);

  if(dir == NULL)
  {
    close(fd);
    return;
  }

  // Each entry is removed as readdir returns it. Deleting the just-returned
  // entry and continuing to iterate is the standard recursive-delete idiom
  // (glibc, macOS, and the BSDs all tolerate it); don't "fix" this into a
  // collect-then-delete pass.
  struct dirent* entry;
  while((entry = readdir(dir)) != NULL)
  {
    if((strcmp(entry->d_name, ".") == 0) ||
      (strcmp(entry->d_name, "..") == 0))
      continue;

    pony_remove_tree_at(dirfd(dir), entry->d_name, depth + 1);
  }

  closedir(dir);
  unlinkat(parent_fd, name, AT_REMOVEDIR);
}

// Remove path, and everything under it when it is a directory, without running
// a shell or any other program. If the last component of path, or any entry
// under it, is a symlink, the walk never follows it. A symlink that is already
// there is removed as a link. A symlink that appears while the walk runs can
// stay in place. Symlinks in the leading directories of path are followed. A
// path that ends in a slash is not removed, because the system follows a
// symlink named that way. Best effort: errors are ignored, and a missing path
// is not an error.
static inline void pony_remove_tree(const char* path)
{
  size_t len = strlen(path);

  if((len == 0) || (path[len - 1] == '/'))
    return;

  pony_remove_tree_at(AT_FDCWD, path, 0);
}

#endif

#endif
