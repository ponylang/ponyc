use @_open[I32](path: Pointer[U8] tag, flags: I32, ...) if windows
use @open[I32](path: Pointer[U8] tag, flags: I32, ...) if not windows
use @_read[I32](fd: I32, buffer: Pointer[None], bytes_to_read: I32) if windows
use @read[ISize](fd: I32, buffer: Pointer[None], bytes_to_read: USize)
  if not windows
use @_write[I32](fd: I32, buffer: USize, bytes_to_send: I32) if windows
use @writev[ISize](fd: I32, buffer: Pointer[None], num_to_send: I32)
  if not windows
use @pony_os_lseek[I64](fd: I32, offset: I64, base: I32)
use @FlushFileBuffers[I32](file_handle: Pointer[None]) if windows
use @_get_osfhandle[Pointer[None]](fd: I32) if windows
use @fsync[I32](fd: I32) if not windows
use @fdatasync[I32](fd: I32) if not windows
use @pony_os_ftruncate[I32](fd: I32, len: I64)
use @_close[I32](fd: I32) if windows
use @close[I32](fd: I32) if not windows
use @pony_os_writev_max[I32]()
use @pony_os_errno[I32]()

use "collections"

primitive FileOK
  """
  File operation succeeded.
  """

primitive FileError
  """
  An unspecified file error occurred.
  """

primitive FileEOF
  """
  End of file reached.
  """

primitive FileBadFileNumber
  """
  The file descriptor is invalid.
  """

primitive FileExists
  """
  The file already exists.
  """

primitive FilePermissionDenied
  """
  Permission to access the file was denied.
  """

primitive _EBADF
  fun apply(): I32 => 9

primitive _EEXIST
  fun apply(): I32 => 17

primitive _EACCES
  fun apply(): I32 => 13

type FileErrNo is
  ( FileOK
  | FileError
  | FileEOF
  | FileBadFileNumber
  | FileExists
  | FilePermissionDenied
  )

primitive CreateFile
  """
  Open a File for read/write, creating if it doesn't exist, preserving the
  contents if it does exist. On POSIX, a new file's mode is 0666 before the
  umask.
  """
  fun apply(from: FilePath): (File | FileErrNo) =>
    let file = File(from)
    let err = file.errno()

    match err
    | FileOK => file
    else
      err
    end

primitive OpenFile
  """
  Open a File for read only.
  """
  fun apply(from: FilePath): (File | FileErrNo) =>
    let file = File.open(from)
    let err = file.errno()

    match err
    | FileOK => file
    else
      err
    end

primitive _NewFileMode
  """
  The mode for a file that `File.create` or `Directory.create_file` creates,
  before the umask.
  """
  fun apply(): U32 => 0x1B6

primitive _WindowsWriteSize
  """
  The byte count to pass to Windows `_write`. It returns the number of bytes
  written as an `int`, so pass at most `I32.max_value()` bytes; the caller's
  partial-write handling writes the rest.
  """
  fun apply(bytes: USize): I32 =>
    bytes.min(I32.max_value().usize()).i32()

class File
  """
  Operations on a file.

  Call `dispose` when you are done with a file. It writes any queued data,
  syncs the file if it was written and its path has the `FileSync`
  capability, and closes it. A file that is garbage collected without
  `dispose` is closed, but its queued data is not written, and it is not
  synced unless a `FileStream` owns it.
  """
  let path: FilePath
    """
    This is the filesystem path locating this file on the file system
    and an object capability granting access to operate on this file.
    """
  let writeable: Bool
    """
    `true` if the underlying file descriptor has been opened as writeable.
    """
  let _newline: String = "\n"
  var _unsynced_data: Bool = false
  var _unsynced_metadata: Bool = false
  // Set for a File that a FileStream owns. The sync has to happen in
  // _final itself: an owner's _final can run after this one has closed _fd.
  var _sync_when_collected: Bool = false
  var _fd: I32
  var _errno: FileErrNo = FileOK
  // An address and a length for each queued buffer, laid out as writev's
  // iovec entries. A resume after a partial write moves the first entry's
  // address forward.
  embed _pending_writev: Array[(USize, USize)] = _pending_writev.create()
  // The pointer to each queued buffer, in the same order as _pending_writev.
  // The garbage collector traces these pointers, so the memory behind each
  // address stays allocated until it is written, even if the caller resizes
  // the buffer into new memory.
  embed _pending_buffers: Array[Pointer[U8] tag] = _pending_buffers.create()
  var _pending_writev_total: USize = 0

  new create(from: FilePath) =>
    """
    Attempt to open for read/write, creating if it doesn't exist, preserving
    the contents if it does exist. Creating the file needs `FileCreate`. On
    POSIX, a new file's mode is 0666 before the umask.
    Set errno according to result.
    """
    path = from
    writeable = true
    _fd = -1

    if not from.caps(FileRead) or not from.caps(FileWrite) then
      _errno = FileError
    else
      var flags: I32 = @ponyint_o_rdwr() or @ponyint_o_cloexec()
      let mode = _NewFileMode()
      if path.caps(FileCreate) and (not path.exists()) then
        flags = flags or @ponyint_o_creat()
      end

      _fd =
        ifdef windows then
          @_open(path.path.cstring(), flags, mode.i32())
        else
          @open(path.path.cstring(), flags, mode)
        end

      if _fd == -1 then
        _errno = _get_error()
      else
        try
          _FileDes.set_rights(_fd, path, writeable)?
        else
          _errno = FileError
        end
      end
    end

  new open(from: FilePath) =>
    """
    Open for read only.
    Set _errno according to result.
    """
    path = from
    writeable = false
    _fd = -1

    if
      not path.caps(FileRead) or
      try
        let info' = FileInfo(path)?
        info'.directory or info'.pipe
      else
        true
      end
    then
      _errno = FileError
    else
      // The check above keeps a named pipe already at the path from being
      // opened, which would wake a writer blocked in its own open. On POSIX,
      // O_NONBLOCK keeps the open from hanging if a named pipe replaces the
      // file after that check; finish_read_only_open then rejects it.
      _fd =
        ifdef windows then
          @_open(
            path.path.cstring(),
            @ponyint_o_rdonly() or @ponyint_o_cloexec())
        else
          var flags = @ponyint_o_rdonly() or @ponyint_o_cloexec()
          ifdef posix then
            flags = flags or @ponyint_o_nonblock()
          end
          @open(path.path.cstring(), flags)
        end

      if _fd == -1 then
        _errno = _get_error()
      elseif not _FileDes.finish_read_only_open(_fd, path) then
        ifdef windows then
          @_close(_fd)
        else
          @close(_fd)
        end
        _fd = -1
        _errno = FileError
      else
        try
          _FileDes.set_rights(_fd, path, writeable)?
        else
          _errno = FileError
        end
      end
    end

  new _descriptor(fd: I32, from: FilePath) ? =>
    """
    Internal constructor from a file descriptor and a path.
    """
    if fd == -1 then error end

    // `_final` doesn't run after this constructor raises an error, so each
    // error below closes `fd`.
    if not from.caps(FileRead) then
      ifdef windows then
        @_close(fd)
      else
        @close(fd)
      end
      error
    end

    path = from
    writeable = from.caps(FileWrite)
    _fd = fd

    try
      _FileDes.set_rights(_fd, path, writeable)?
    else
      ifdef windows then
        @_close(_fd)
      else
        @close(_fd)
      end
      error
    end

  fun _os_descriptor(): I32 =>
    """
    The file's descriptor. On Windows, a C runtime descriptor.
    """
    _fd

  fun errno(): FileErrNo =>
    """
    Returns the last error code set for this File
    """
    _errno

  fun ref clear_errno() =>
    """
    Clears the last error code set for this File.
    Clears the error indicator for the stream.
    """
    _errno = FileOK

  fun _get_error(): FileErrNo =>
    """
    Fetch errno from the OS.
    """
    let os_errno = @pony_os_errno()
    match os_errno
    | _EBADF() => return FileBadFileNumber
    | _EEXIST() => return FileExists
    | _EACCES() => return FilePermissionDenied
    else
      return FileError
    end

  fun valid(): Bool =>
    """
    Returns true if the file is currently open.
    """
    not (_fd == -1)

  fun ref read(len: USize): Array[U8] iso^ =>
    """
    Returns up to len bytes. Returns an empty array without changing `errno()`
    if the file is not open or `len` is 0, or returns an empty array and sets
    `errno()` on end of file or error.
    """
    if (_fd != -1) and (len > 0) then
      let read_len = _read_len(len)
      let result = recover Array[U8] .> undefined(read_len) end
      let n = _read_into(result.cpointer(), read_len)
      if n > 0 then
        result.truncate(n)
        consume result
      else
        recover Array[U8] end
      end
    else
      recover Array[U8] end
    end

  fun ref read_string(len: USize): String iso^ =>
    """
    Returns up to len bytes. The resulting string may have internal null
    characters. Returns an empty string without changing `errno()` if the file
    is not open or `len` is 0, or returns an empty string and sets `errno()` on
    end of file or error.
    """
    if (_fd != -1) and (len > 0) then
      let read_len = _read_len(len)
      let result = recover String(read_len) end
      let n = _read_into(result.cpointer(), read_len)
      if n > 0 then
        result.truncate(n)
        consume result
      else
        recover String end
      end
    else
      recover String end
    end

  fun _read_len(len: USize): USize =>
    """
    Clamp a requested read size to what the platform read call accepts.
    """
    ifdef windows or osx then
      len.min(I32.max_value().usize())
    else
      len.min(ISize.max_value().usize())
    end

  fun ref _read_into(buf: Pointer[U8] tag, len: USize): USize =>
    """
    Read up to `len` bytes into `buf`, updating `_errno` on EOF or error,
    and return the number of bytes read. Requires an open file, a non-null
    `buf`, and `0 < len <= _read_len(len)`.
    """
    let r: ISize =
      ifdef windows then
        @_read(_fd, buf, len.i32()).isize()
      else
        @read(_fd, buf, len)
      end

    if r < 0 then
      _errno = _get_error()
      0
    elseif r == 0 then
      _errno = FileEOF
      0
    else
      r.usize().min(len)
    end

  fun ref print(data: ByteSeq box): Bool =>
    """
    Same as write, buts adds a newline.
    """
    queue(data)
    queue(_newline)

    _pending_writes()

  fun ref printv(data: ByteSeqIter box): Bool =>
    """
    Print an iterable collection of ByteSeqs.
    """
    for bytes in data.values() do
      queue(bytes)
      queue(_newline)
    end

    _pending_writes()

  fun ref write(data: ByteSeq box): Bool =>
    """
    Returns false if the file wasn't opened with write permission.
    Returns false, closes the file, and discards remaining queued writes on a
    write error.
    """
    queue(data)

    _pending_writes()

  fun ref writev(data: ByteSeqIter box): Bool =>
    """
    Write an iterable collection of ByteSeqs.
    """
    for bytes in data.values() do
      queue(bytes)
    end

    _pending_writes()

  fun ref queue(data: ByteSeq box) =>
    """
    Queue data to be written
    NOTE: Queue'd data will always be written before normal print/write
    requested data. Queued data is written by `flush`, `dispose` or the next
    print or write, and is lost if the file is garbage collected first.
    """
    let ptr = data.cpointer()
    // usize() would stop this actor from collecting garbage during its
    // behaviors. _pending_buffers keeps the bytes alive.
    _pending_writev.push((digestof ptr, data.size()))
    _pending_buffers.push(ptr)
    _pending_writev_total = _pending_writev_total + data.size()

  fun ref queuev(data: ByteSeqIter box) =>
    """
    Queue an iterable collection of ByteSeqs to be written
    NOTE: Queue'd data will always be written before normal print/write
    requested data. Queued data is written by `flush`, `dispose` or the next
    print or write, and is lost if the file is garbage collected first.
    """
    for bytes in data.values() do
      queue(bytes)
    end

  fun ref flush(): Bool =>
    """
    Flush any queued data
    """
    _pending_writes()

  fun ref _pending_writes(): Bool =>
    """
    Write pending data.
    Returns false if the file wasn't opened with write permission.
    Returns false, closes the file, and discards remaining queued writes on a
    write error.
    Returns true if all pending data was written.
    """
    try
      repeat
        (let result, let num_written, let new_pending_total,
          let partial_offset) = _write_to_disk()?

        if (num_written > 0) or (partial_offset > 0) then
          _unsynced_data = true
          _unsynced_metadata = true
        end

        _drop_written(num_written, partial_offset, new_pending_total)?

        if not result then return false end
      until _pending_writev_total == 0 end

      _pending_writev.clear()
      _pending_buffers.clear()
      return true
    else
      // TODO: error recovery? EINTR?

      // check error
      let err = _get_error()

      _close()
      _errno = err
      return false
    end

  fun ref _drop_written(
    num_written: USize,
    partial_offset: USize,
    remaining_total: USize)
    ?
  =>
    """
    Remove the first `num_written` queued buffers, which are fully written.
    Then move the start of the next buffer past its first `partial_offset`
    bytes, which are written too. `remaining_total` is the number of queued
    bytes still to write.
    """
    _pending_writev_total = remaining_total

    for d in Range[USize].till(0, num_written, 1) do
      _pending_writev.shift()?
      _pending_buffers.shift()?
    end

    if partial_offset > 0 then
      (let addr, let len) = _pending_writev(0)?
      _pending_writev(0)? = (addr + partial_offset, len - partial_offset)
    end

  fun _write_to_disk(): (Bool, USize, USize, USize) ? =>
    """
    Write pending data to the file descriptor.
    Returns false if the file wasn't opened with write permission.
    Raises an error on a write failure.
    Returns (writeable, num_buffers_consumed, remaining_pending_total,
    partial_buffer_offset).
    """
    var num_to_send: I32 = 0
    var num_sent: USize = 0
    var bytes_to_send: USize = 0
    var pending_total = _pending_writev_total
    var partial_offset: USize = 0

    if (not writeable) or (_fd == -1) then
      return (false, num_sent, pending_total, partial_offset)
    end

    // TODO: Make writev_batch_size user configurable
    let writev_batch_size = @pony_os_writev_max()
    while pending_total > 0 do
      // Determine the number of bytes and buffers to send.
      num_to_send = _pending_writev.size().i32() - num_sent.i32()
      if num_to_send <= writev_batch_size then
        bytes_to_send = pending_total
      else
        // We have more buffers than a single writev can handle.
        // We must iterate over the buffers being sent to add up to the total.
        num_to_send = writev_batch_size
        bytes_to_send = 0
        var counter: I32 = num_sent.i32()
        repeat
          bytes_to_send = bytes_to_send + _pending_writev(counter.usize())?._2
          counter = counter + 1
        until counter >= (num_sent.i32() + num_to_send) end
      end

      if bytes_to_send == 0 then
        num_sent = num_sent + num_to_send.usize()
      else
        // Write as much data as possible (vectored i/o).
        // On Windows only write 1 buffer at a time.
        var len =
          ifdef windows then
            let ptr =
              try
                _pending_writev(num_sent)?._1
              else
                _InvariantViolation()
                return (false, 0, 0, 0)
              end
            @_write(_fd, ptr, _WindowsWriteSize(bytes_to_send)).isize()
          else
            let ptr =
              try
                if num_sent >= _pending_writev.size() then error end
                _pending_writev.cpointer_at(num_sent)?
              else
                _InvariantViolation()
                return (false, 0, 0, 0)
              end
            @writev(_fd, ptr, num_to_send).isize()
          end

        if len <= 0 then error end

        if len.usize() < bytes_to_send then
          var bytes_written = len.usize()
          pending_total = pending_total - bytes_written
          while bytes_written > 0 do
            let buf_size = _pending_writev(num_sent)?._2
            if bytes_written >= buf_size then
              bytes_written = bytes_written - buf_size
              num_sent = num_sent + 1
            else
              partial_offset = bytes_written
              bytes_written = 0
            end
          end
          break
        else
          pending_total = pending_total - bytes_to_send
          num_sent = num_sent + num_to_send.usize()
        end
      end
    end

    (true, num_sent, pending_total, partial_offset)

  fun ref position(): USize =>
    """
    Return the current cursor position in the file. Returns 0 without changing
    `errno()` if the file is not open, or returns 0 and sets `errno()` on error.
    """
    let r = _seek(0, 1)
    if r < 0 then 0 else r.usize() end

  fun ref size(): USize =>
    """
    Return the total length of the file. Returns 0 without changing `errno()`
    if the file is not open, or returns 0 and sets `errno()` on error.
    """
    let pos = _seek(0, 1)
    if pos < 0 then return 0 end
    let len = _seek(0, 2)
    if len < 0 then return 0 end
    if _seek(pos, 0) < 0 then return 0 end
    len.usize()

  fun ref seek_start(offset: USize) =>
    """
    Set the cursor position relative to the start of the file.
    """
    if path.caps(FileSeek) then
      _seek(offset.i64(), 0)
    end

  fun ref seek_end(offset: USize) =>
    """
    Set the cursor position relative to the end of the file.
    """
    if path.caps(FileSeek) then
      _seek(-offset.i64(), 2)
    end

  fun ref seek(offset: ISize) =>
    """
    Move the cursor position.
    """
    if path.caps(FileSeek) then
      _seek(offset.i64(), 1)
    end

  fun ref sync() =>
    """
    Sync the file contents to physical storage. Sets `errno()` if the sync
    fails. On Windows, it fails if the file is open only for reading. Does
    nothing, without changing `errno()`, if the file is not open or its path
    doesn't have the `FileSync` capability.
    """
    if path.caps(FileSync) and (_fd != -1) then
      ifdef windows then
        let r = @FlushFileBuffers(@_get_osfhandle(_fd))
        if r == 0 then
          _errno = FileError
        end
      else
        let r = @fsync(_fd)
        if r < 0 then
          _errno = _get_error()
        end
      end
    end
    _unsynced_data = false
    _unsynced_metadata = false

  fun ref datasync() =>
    """
    Sync the file contents to physical storage. Sets `errno()` if the sync
    fails. On Windows, it fails if the file is open only for reading. Does
    nothing, without changing `errno()`, if the file is not open or its path
    doesn't have the `FileSync` capability.
    """
    if path.caps(FileSync) and (_fd != -1) then
      ifdef windows then
        let r = @FlushFileBuffers(@_get_osfhandle(_fd))
        if r == 0 then
          _errno = FileError
        end
      else
        let r = @fdatasync(_fd)
        if r < 0 then
          _errno = _get_error()
        end
      end
    end
    _unsynced_data = false

  fun ref set_length(len: USize): Bool =>
    """
    Change the file size. If it is made larger, the new contents are undefined.
    """
    if path.caps(FileTruncate) and writeable and (_fd != -1) then
      let pos = position()
      let result =  @pony_os_ftruncate(_fd, len.i64())

      if pos >= len then
        _seek(0, 2)
      end

      if result == 0 then
        true
      else
        _errno = _get_error()
        false
      end
    else
      false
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

  fun ref lines(): FileLines =>
    """
    Returns an iterator for reading lines from the file.
    """
    FileLines(this)

  fun ref dispose() =>
    """
    Write any queued data, sync the file if it was written and its path has
    the `FileSync` capability, and close it. Sets `errno()` if any of that
    fails. Future operations will do nothing.
    """
    if _fd != -1 then
      if _pending_writev_total > 0 then
        flush()
      end
      _close()
    end

  fun ref _close() =>
    """
    Sync unsynced writes, close the file descriptor, and discard any queued
    writes.
    """
    if _fd != -1 then
      if _unsynced_data or _unsynced_metadata then
        sync()
      end
      let r =
        ifdef windows then
          @_close(_fd)
        else
          @close(_fd)
        end
      if r < 0 then
        _errno = _get_error()
      end
      _fd = -1

      _pending_writev_total = 0
      _pending_writev.clear()
      _pending_buffers.clear()
    end

  fun ref _seek(offset: I64, base: I32): I64 =>
    """
    Move the cursor position and return the resulting offset. Returns -1
    without changing `_errno` if the file is not open, or returns -1 and
    updates `_errno` on error.
    """
    if _fd != -1 then
      let r = @pony_os_lseek(_fd, offset, base)
      if r < 0 then
        _errno = _get_error()
      end
      r
    else
      -1
    end

  fun ref _set_sync_on_collection() =>
    """
    Make `_final` sync the file before closing it, if the file was written
    and its path has the `FileSync` capability. For an owner such as
    `FileStream` that has no way to call `dispose`.
    """
    _sync_when_collected = path.caps(FileSync)

  fun _final() =>
    """
    Close the file. Queued data is lost, and unless `_set_sync_on_collection`
    was called nothing is synced to storage: call `dispose` to write queued
    data, sync and close.
    """
    if _fd != -1 then
      if _sync_when_collected and (_unsynced_data or _unsynced_metadata) then
        ifdef windows then
          @FlushFileBuffers(@_get_osfhandle(_fd))
        else
          @fsync(_fd)
        end
      end

      ifdef windows then
        @_close(_fd)
      else
        @close(_fd)
      end
    end
