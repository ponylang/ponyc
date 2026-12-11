actor FileStream is OutStream
  """
  Asynchronous access to a File object. Wraps file operations print, write,
  printv and writev; each writes its data when the behaviour runs. When the
  FileStream is garbage collected, its file is synced to storage, if its path
  has the `FileSync` capability, and closed.
  """
  let _file: File

  new create(file: File iso) =>
    _file = consume file
    _file._set_sync_on_collection()

  be print(data: ByteSeq) =>
    """
    Print some bytes and insert a newline afterwards.
    """
    _file.print(data)

  be write(data: ByteSeq) =>
    """
    Print some bytes without inserting a newline afterwards.
    """
    _file.write(data)

  be printv(data: ByteSeqIter) =>
    """
    Print an iterable collection of ByteSeqs.
    """
    _file.printv(data)

  be writev(data: ByteSeqIter) =>
    """
    Write an iterable collection of ByteSeqs.
    """
    _file.writev(data)

  be flush() =>
    """
    Flush pending data to write.
    """
    _file.flush()
