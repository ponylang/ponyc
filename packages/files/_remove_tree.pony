primitive _RemoveTree
  """
  Removes a name and, when it is a directory, everything under it. Every step
  works relative to an open directory descriptor, and each name is opened with
  `O_NOFOLLOW`, so the removal never follows a symlink at a name it removes,
  even one put in place of a directory while the removal runs. POSIX only.
  """
  fun max_depth(): USize =>
    """
    The walk holds one descriptor and one stack frame per level, so a deeper
    tree could exhaust either. A directory this many levels below the name
    given to `at`, or more, isn't removed.
    """
    128

  fun path(path': String, caps: FileCaps val): Bool =>
    """
    Remove `path'`, as `at` does, relative to the current directory.
    """
    ifdef posix then
      at(@ponyint_at_fdcwd(), path', caps)
    else
      false
    end

  fun at(dir_fd: I32, name: String, caps: FileCaps val, depth: USize = 0)
    : Bool
  =>
    """
    Remove `name`, relative to `dir_fd`, and everything under it. Return false
    if anything couldn't be removed, stopping at the first failure. Listing a
    directory needs `FileRead` in `caps`, and removing a directory's entries
    needs `FileLookup`.
    """
    ifdef posix then
      let fd =
        @openat(
          dir_fd,
          name.cstring(),
          @ponyint_o_rdonly() or
            @ponyint_o_directory() or
            @ponyint_o_nofollow() or
            @ponyint_o_nonblock() or
            @ponyint_o_cloexec())

      if fd == -1 then
        // Not a directory, or one that can't be opened: remove the name
        // itself. This removes a symlink without following it, and fails for
        // a directory.
        return 0 == @unlinkat(dir_fd, name.cstring(), 0)
      end

      if (depth >= max_depth()) or (not caps(FileRead)) then
        @close(fd)
        return false
      end

      let dir = @ponyint_unix_fdopendir(fd)

      if dir.is_null() then
        @close(fd)
        return false
      end

      // The directory owns fd from here, and closedir closes it.
      let names = Array[String]

      while true do
        let entry = @ponyint_unix_readdir(dir)
        if entry.is_null() then break end
        names.push(recover String.from_cstring(consume entry) end)
      end

      if (names.size() > 0) and (not caps(FileLookup)) then
        @closedir(dir)
        return false
      end

      for entry in names.values() do
        if not at(fd, entry, caps, depth + 1) then
          @closedir(dir)
          return false
        end
      end

      @closedir(dir)
      0 == @unlinkat(dir_fd, name.cstring(), @ponyint_at_removedir())
    else
      false
    end
