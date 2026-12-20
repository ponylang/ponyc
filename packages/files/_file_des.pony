use "time"
use "capsicum"

use @fchmod[I32](fildes: I32, mode: U32)
  if not windows
use @fchown[I32](fd: I32, uid: U32, gid: U32)
  if not windows

primitive _FileDes
  """
  Convenience operations on file descriptors.
  """
  fun finish_read_only_open(fd: I32, path: FilePath): Bool =>
    """
    On POSIX, checks a descriptor opened read-only with `O_NONBLOCK` and puts
    it back in blocking mode. Returns false if it is a directory or a named
    pipe, if `fstat` fails (including when `path` lacks `FileStat`), or if
    `O_NONBLOCK` can't be cleared; the caller then closes it. Call it before
    `set_rights`, which can remove the right to use `fcntl`. Returns true on
    Windows without checking.
    """
    ifdef posix then
      try
        let info = FileInfo._descriptor(fd, path)?
        if info.directory or info.pipe then
          return false
        end
      else
        return false
      end
      let flags = @fcntl(fd.u32(), _FGETFL())
      (flags != -1) and
        (@fcntl(fd.u32(), _FSETFL(), flags and not @ponyint_o_nonblock()) != -1)
    else
      true
    end

  fun chmod(fd: I32, path: FilePath, mode: FileMode box): Bool =>
    """
    Set the FileMode for this fd.
    """
    if not path.caps(FileChmod) or (fd == -1) then
      return false
    end

    ifdef windows then
      path.chmod(mode)
    else
      @fchmod(fd, mode.u32()) == 0
    end

  fun chown(fd: I32, path: FilePath, uid: U32, gid: U32): Bool =>
    """
    Set the owner and group for this file. Does nothing on Windows.
    """
    ifdef windows then
      false
    else
      if (fd != -1) and path.caps(FileChown) then
        @fchown(fd, uid, gid) == 0
      else
        false
      end
    end

  fun touch(fd: I32, path: FilePath): Bool =>
    """
    Set the last access and modification times of the file to now.
    """
    set_time(fd, path, Time.now(), Time.now())

  fun set_time(
    fd: I32,
    path: FilePath,
    atime: (I64, I64),
    mtime: (I64, I64))
    : Bool
  =>
    """
    Set the last access and modification times of the file to the given values.
    """
    if (fd == -1) or not path.caps(FileTime) then
      return false
    end

    ifdef windows then
      path.set_time(atime, mtime)
    else
      @ponyint_futimes(
        fd,
        atime._1,
        atime._2 / 1000,
        mtime._1,
        mtime._2 / 1000) == 0
    end

  fun set_rights(fd: I32, path: FilePath, writeable: Bool = true) ? =>
    """
    Set the Capsicum rights on the file descriptor.
    """
    ifdef freebsd or "capsicum" then
      if fd != -1 then
        let cap = CapRights.from(path.caps)

        if not writeable then
          cap.unset(Cap.write())
        end

        if not cap.limit(fd) then
          error
        end
      end
    end
