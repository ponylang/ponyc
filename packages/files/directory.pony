use "time"

use @ponyint_o_rdonly[I32]()
use @ponyint_o_rdwr[I32]()
use @ponyint_o_creat[I32]()
use @ponyint_o_directory[I32]()
use @ponyint_o_cloexec[I32]()
use @ponyint_o_nofollow[I32]() if posix
use @ponyint_o_nonblock[I32]() if posix
use @ponyint_at_fdcwd[I32]() if posix
use @ponyint_at_removedir[I32]()
use @openat[I32](fd: I32, path: Pointer[U8] tag, flags: I32, ...)
  if posix
use @unlinkat[I32](fd: I32, target: Pointer[U8] tag, flags: I32)
use @ponyint_futimes[I32](fd: I32, atime_sec: I64, atime_usec: I64,
  mtime_sec: I64, mtime_usec: I64) if not windows
use @renameat[I32](fd: I32, from: Pointer[U8] tag, tofd: I32,
  to_path: Pointer[U8] tag) if linux or bsd
use @symlinkat[I32](source: Pointer[U8] tag, fd: I32,
  dst: Pointer[U8] tag) if linux or bsd
use @ponyint_utimensat[I32](fd: I32, path: Pointer[U8] tag,
  atime_sec: I64, atime_usec: I64, mtime_sec: I64, mtime_usec: I64)
  if linux or bsd
use @fchownat[I32](fd: I32, path: Pointer[U8] tag, uid: U32, gid: U32,
  flags: I32) if linux or bsd
use @fchmodat[I32](fd: I32, path: Pointer[U8] tag, mode: U32,
  flag: I32) if linux or bsd
use @mkdirat[I32](fd: I32, path: Pointer[U8] tag, mode: U32)
use @fcntl[I32](fd: U32, cmd: I32, ...) if posix
// Call DIR functions other than closedir only through the runtime:
// ponyint_unix_opendir, ponyint_unix_fdopendir and ponyint_unix_readdir in
// src/libponyrt/lang/directory.c. On x86-64 macOS a direct FFI call binds a
// different version of these functions than the runtime's readdir uses. For a
// directory that a direct fdopendir call opened, ponyint_unix_readdir returns
// each entry name one byte short.
use @ponyint_unix_fdopendir[Pointer[_DirectoryHandle]](fd: I32) if posix
use @ponyint_unix_opendir[Pointer[_DirectoryHandle]](name: Pointer[U8] tag)
  if posix
use @closedir[I32](dir: Pointer[_DirectoryHandle] tag) if posix
use @ponyint_unix_readdir[Pointer[U8] iso^](dir: Pointer[None] tag)
use @ponyint_windows_find_data[Pointer[_DirectoryEntry]]()
  if windows
use @ponyint_windows_find_data_free[None](data: Pointer[_DirectoryEntry])
  if windows
use @ponyint_windows_readdir[Pointer[U8] iso^](data: Pointer[_DirectoryEntry])
  if windows
use @FindFirstFileA[Pointer[_DirectoryHandle]](
  file_name: Pointer[U8] tag, data: Pointer[_DirectoryEntry])
  if windows
use @FindNextFileA[Bool](handle: Pointer[None] tag,
  data: Pointer[_DirectoryEntry])
  if windows
use @FindClose[Bool](handle: Pointer[_DirectoryHandle] tag) if windows
use @GetLastError[U32]() if windows

primitive _FGETFL
  fun apply(): I32 => 3

primitive _FSETFL
  fun apply(): I32 => 4

primitive _ErrorNoMoreFiles
  fun apply(): U32 => 18

primitive _DirectoryHandle
primitive _DirectoryEntry

class Directory
  """
  Operations on a directory.

  The directory-relative functions (open, etc) use the *at interface on Linux
  and the BSDs, and `remove` uses it on every POSIX platform. On FreeBSD, this
  allows the directory-relative functions to take advantage of Capsicum.

  Methods that take a `String` path argument validate and clean it by text on
  the same terms as `FilePath.from` before calling the operating system. They
  strip trailing slashes, resolve `..` against the preceding path component
  without following symlinks or checking intermediate components on disk, and
  reject paths outside this directory hierarchy.
  """
  let path: FilePath
    """
    This is the filesystem path locating this directory on the file system
    and an object capability granting access to operate on this directory.
    """
  var _fd: I32 = -1
  // We don't need a file descriptor in Windows. However we do still need to
  // know whether we've disposed of this object, so we use the _fd to indicate
  // this.
  // 0 => not yet disposed of.
  // -1 => disposed of.

  new create(from: FilePath) ? =>
    """
    This will raise an error if the path doesn't exist or it is not a
    directory, or if FileRead or FileStat permission isn't available.
    """
    if not from.caps(FileRead) then
      error
    end

    if not FileInfo(from)?.directory then
      error
    end

    path = from

    ifdef posix then
      _fd =
        @open(
          from.path.cstring(),
          @ponyint_o_rdonly() or
            @ponyint_o_directory() or
            @ponyint_o_cloexec())

      if _fd == -1 then
        error
      end
    elseif windows then
      _fd = 0
    else
      compile_error "unsupported platform"
    end

    try
      _FileDes.set_rights(_fd, path)?
    else
      // _final doesn't run after this constructor raises an error.
      ifdef posix then
        @close(_fd)
      end
      error
    end

  new iso _relative(path': FilePath, fd': I32) ? =>
    """
    Internal constructor. Capsicum rights are already set by inheritance.
    """
    if fd' < 0 then
      error
    end

    path = path'
    _fd = fd'

  fun entries(): Array[String] iso^ ? =>
    """
    The entries will include everything in the directory, but it is not
    recursive. The path for the entry will be relative to the directory, so it
    will contain no directory separators. The entries will not include "." or
    "..".

    Raises an error if this directory is disposed, if `FileRead` permission is
    missing, or if the directory can't be read to its end.
    """
    if not path.caps(FileRead) or (_fd == -1) then
      error
    end

    let path' = path.path
    let fd' = _fd

    ifdef posix then
      let h =
        ifdef linux or bsd then
          let fd =
            @openat(
              fd',
              ".".cstring(),
              @ponyint_o_rdonly() or
                @ponyint_o_directory() or
                @ponyint_o_cloexec())
          let dir = @ponyint_unix_fdopendir(fd)
          if dir.is_null() then @close(fd) end
          dir
        else
          @ponyint_unix_opendir(path'.cstring())
        end

      if h.is_null() then
        error
      end

      try
        _DirectoryNames(h)?
      else
        error
      then
        @closedir(h)
      end
    elseif windows then
      recover
        let list = Array[String]
        let find = @ponyint_windows_find_data()
        let search = path' + "/*"
        let h = @FindFirstFileA(search.cstring(), find)

        // usize() would stop this actor from collecting garbage during its
        // behaviors.
        if (digestof h) == -1 then
          @ponyint_windows_find_data_free(find)
          error
        end

        repeat
          let p = @ponyint_windows_readdir(find)

          if not p.is_null() then
            list.push(recover String.from_cstring(consume p) end)
          end
        until not @FindNextFileA(h, find) end

        let failed = @GetLastError() != _ErrorNoMoreFiles()
        @FindClose(h)
        @ponyint_windows_find_data_free(find)

        if failed then
          error
        end

        list
      end
    else
      compile_error "unsupported platform"
    end

  fun open(target: String): Directory iso^ ? =>
    """
    Open a directory relative to this one. Raises an error if this directory
    is disposed, if `FileLookup` permission is missing, if the target is not
    within this directory hierarchy, or if the target does not exist, is not
    a directory, or cannot be opened.
    """
    if _fd == -1 then
      error
    end

    let path' = FilePath.from(path, target, path.caps)?

    ifdef linux or bsd then
      let rel = _rel_path(path')?
      let fd' =
        @openat(
          _fd,
          rel.cstring(),
          @ponyint_o_rdonly() or
            @ponyint_o_directory() or
            @ponyint_o_cloexec())
      _relative(path', fd')?
    else
      recover create(path')? end
    end

  fun mkdir(target: String): Bool =>
    """
    Creates a directory relative to this one. Returns false if the path is
    not within this directory hierarchy or if FileMkdir permission is missing.
    """
    if
      not path.caps(FileMkdir) or
      not path.caps(FileLookup) or
      (_fd == -1)
    then
      return false
    end

    try
      let path' = FilePath.from(path, target, path.caps)?

      ifdef linux or bsd then
        let rel = _rel_path(path')?
        var offset: ISize = 0

        repeat
          let element =
            try
              offset = rel.find(Path.sep(), offset)? + 1
              rel.substring(0, offset - 1)
            else
              offset = -1
              rel
            end

          @mkdirat(_fd, element.cstring(), U32(0x1FF))
        until offset < 0 end

        FileInfo._relative(_fd, path', rel)?.directory
      else
        path'.mkdir()
      end
    else
      false
    end

  fun create_file(target: String): File iso^ ? =>
    """
    Open for read/write, creating if it doesn't exist, preserving the contents
    if it does exist. Raises an error if this directory is disposed, if
    `FileCreate`, `FileRead`, `FileWrite`, or `FileLookup` permission is
    missing, if the target is outside this directory hierarchy, or if the
    target is a directory or cannot be opened or created. On POSIX, a new
    file's mode is 0666 before the umask.
    """
    if
      not path.caps(FileCreate) or
        not path.caps(FileRead) or
        not path.caps(FileWrite) or
        (_fd == -1)
    then
      error
    end

    let path' = FilePath.from(path, target, path.caps)?

    ifdef linux or bsd then
      let rel = _rel_path(path')?
      let fd' =
        @openat(
          _fd,
          rel.cstring(),
          @ponyint_o_rdwr() or
            @ponyint_o_creat() or
            @ponyint_o_cloexec(),
          _NewFileMode().i32())
      recover File._descriptor(fd', path')? end
    else
      let f = recover File(path') end
      if (not f.valid()) or (f.errno() isnt FileOK) then
        f.dispose()
        error
      end
      consume f
    end

  fun open_file(target: String): File iso^ ? =>
    """
    Open for read only. Raises an error if this directory is disposed, if
    `FileRead` or `FileLookup` permission is missing, if the target is outside
    this directory hierarchy, or if the target does not exist, is a directory
    or named pipe, or cannot be opened.
    """
    if
      not path.caps(FileRead) or
        (_fd == -1)
    then
      error
    end

    let path' = FilePath.from(path, target, path.caps - FileWrite)?

    ifdef linux or bsd then
      let rel = _rel_path(path')?
      // The stat keeps a named pipe already at the path from being opened,
      // which would wake a writer blocked in its own open. A named pipe can
      // still replace the file between this stat and the open. O_NONBLOCK
      // keeps that open from hanging, and finish_read_only_open then rejects
      // the pipe.
      let info' = FileInfo._relative(_fd, path', rel)?
      if info'.directory or info'.pipe then
        error
      end
      let fd' =
        @openat(
          _fd,
          rel.cstring(),
          @ponyint_o_rdonly() or
            @ponyint_o_nonblock() or
            @ponyint_o_cloexec())
      if fd' == -1 then
        error
      end
      if not _FileDes.finish_read_only_open(fd', path') then
        @close(fd')
        error
      end
      recover File._descriptor(fd', path')? end
    else
      let f = recover File.open(path') end
      if (not f.valid()) or (f.errno() isnt FileOK) then
        f.dispose()
        error
      end
      consume f
    end

  fun info(): FileInfo ? =>
    """
    Return a FileInfo for this directory. Raise an error if the fd is invalid
    or if we don't have FileStat permission.
    """
    FileInfo._descriptor(_fd, path)?

  fun chmod(mode: FileMode box): Bool =>
    """
    Set the FileMode for this directory.
    """
    _FileDes.chmod(_fd, path, mode)

  fun chown(uid: U32, gid: U32): Bool =>
    """
    Set the owner and group for this directory. Does nothing on Windows.
    """
    _FileDes.chown(_fd, path, uid, gid)

  fun touch(): Bool =>
    """
    Set the last access and modification times of the directory to now.
    """
    _FileDes.touch(_fd, path)

  fun set_time(atime: (I64, I64), mtime: (I64, I64)): Bool =>
    """
    Set the last access and modification times of the directory to the given
    values.
    """
    _FileDes.set_time(_fd, path, atime, mtime)

  fun infoat(target: String): FileInfo ? =>
    """
    Return a FileInfo for some path relative to this directory.
    """
    if
      not path.caps(FileStat) or
        not path.caps(FileLookup) or
        (_fd == -1)
    then
      error
    end

    let path' = FilePath.from(path, target, path.caps)?

    ifdef linux or bsd then
      let rel = _rel_path(path')?
      FileInfo._relative(_fd, path', rel)?
    else
      FileInfo(path')?
    end

  fun chmodat(target: String, mode: FileMode box): Bool =>
    """
    Set the FileMode for some path relative to this directory.
    """
    if
      not path.caps(FileChmod) or
        not path.caps(FileLookup) or
        (_fd == -1)
    then
      return false
    end

    try
      let path' = FilePath.from(path, target, path.caps)?

      ifdef linux or bsd then
        let rel = _rel_path(path')?
        0 == @fchmodat(_fd, rel.cstring(), mode.u32(), I32(0))
      else
        path'.chmod(mode)
      end
    else
      false
    end

  fun chownat(target: String, uid: U32, gid: U32): Bool =>
    """
    Set the owner and group for some path relative to this directory.
    """
    if
      not path.caps(FileChown) or
        not path.caps(FileLookup) or
        (_fd == -1)
    then
      return false
    end

    try
      let path' = FilePath.from(path, target, path.caps)?

      ifdef linux or bsd then
        let rel = _rel_path(path')?
        0 == @fchownat(_fd, rel.cstring(), uid, gid, I32(0))
      else
        path'.chown(uid, gid)
      end
    else
      false
    end

  fun touchat(target: String): Bool =>
    """
    Set the last access and modification times of a path relative to this
    directory to now. Returns false if `FileTime` or `FileLookup` permission
    is missing.
    """
    set_time_at(target, Time.now(), Time.now())

  fun set_time_at(
    target: String,
    atime: (I64, I64),
    mtime: (I64, I64))
    : Bool
  =>
    """
    Set the last access and modification times of a path relative to this
    directory to the given values. Returns false if `FileTime` or `FileLookup`
    permission is missing.
    """
    if
      not path.caps(FileTime) or
        not path.caps(FileLookup) or
        (_fd == -1)
    then
      return false
    end

    try
      let path' = FilePath.from(path, target, path.caps)?

      ifdef linux or bsd then
        let rel = _rel_path(path')?
        0 == @ponyint_utimensat(
          _fd,
          rel.cstring(),
          atime._1,
          atime._2 / 1000,
          mtime._1,
          mtime._2 / 1000)
      else
        path'.set_time(atime, mtime)
      end
    else
      false
    end

  fun symlink(source: FilePath, link_name: String): Bool =>
    """
    Link the source path to the link_name, where the link_name is relative to
    this directory.
    """
    if
      not path.caps(FileLink) or
        not path.caps(FileLookup) or
        not path.caps(FileCreate) or
        not source.caps(FileLink) or
        (_fd == -1)
    then
      return false
    end

    try
      let path' = FilePath.from(path, link_name, path.caps)?

      ifdef linux or bsd then
        let rel = _rel_path(path')?
        0 == @symlinkat(source.path.cstring(), _fd, rel.cstring())
      else
        source.symlink(path')
      end
    else
      false
    end

  fun remove(target: String): Bool =>
    """
    Remove the file or directory. The directory contents will be removed as
    well, recursively. Symlinks will be removed but not traversed.

    On POSIX, `remove` never follows a symlink at the last component of
    `target` or anywhere below it, even one put in place of a directory while
    the removal runs. A symlink in an earlier component of `target` is
    followed. A target that names this directory itself, such as `"."`,
    returns false and removes nothing. A directory 128 or more levels below
    `target` isn't removed, and `remove` returns false.

    When `remove` returns false, it may already have removed some of the
    tree.
    """
    if
      not path.caps(FileLookup) or
        not path.caps(FileRemove) or
        (_fd == -1)
    then
      return false
    end

    try
      let path' = FilePath.from(path, target, path.caps)?

      ifdef posix then
        // Use the cleaned path, not target: a trailing "/" or "/." would make
        // the open follow a symlink at the last component.
        let name = _rel_path(path')?

        if name == "." then
          return false
        end

        _RemoveTree.at(_fd, name, path.caps)
      else
        path'.remove()
      end
    else
      false
    end

  fun rename(source: String, to: Directory box, target: String): Bool =>
    """
    Rename source (which is relative to this directory) to target (which is
    relative to the `to` directory).
    """
    if
      not path.caps(FileLookup) or
      not path.caps(FileRename) or
      not to.path.caps(FileLookup) or
      not to.path.caps(FileCreate) or
      (_fd == -1) or
      (to._fd == -1)
    then
      return false
    end

    try
      let path' = FilePath.from(path, source, path.caps)?
      let path'' = FilePath.from(to.path, target, to.path.caps)?

      ifdef linux or bsd then
        let rel_source = _rel_path(path')?
        let rel_target = to._rel_path(path'')?
        0 == @renameat(_fd, rel_source.cstring(), to._fd, rel_target.cstring())
      else
        path'.rename(path'')
      end
    else
      false
    end

  fun _rel_path(path': FilePath): String ? =>
    """
    Returns `path'` relative to `path` for `*at` syscalls on `_fd`. Raises an
    error if no relative path exists, or if the result is empty, starts with a
    separator, or begins with a `..` component, so the syscall cannot bypass or
    escape `_fd`.
    """
    let rel = Path.rel(path.path, path'.path)?
    if rel.size() == 0 then
      error
    end
    if Path.is_sep(rel(0)?) or (rel == "..") or rel.at("../") then
      error
    end
    rel

  fun ref dispose() =>
    """
    Close the directory.
    """
    if _fd != -1 then
      ifdef posix then
        @close(_fd)
      end

      _fd = -1
    end

  fun _final() =>
    """
    Close the file descriptor.
    """
    if _fd != -1 then
      ifdef posix then
        @close(_fd)
      end
    end
