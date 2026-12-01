use "buffered"
use "collections"
use "files"

use @geteuid[U32]() if not windows

primitive CoverageError
  """
  A parse or I/O failure when loading the coverage file, or a file that
  `CoverageFile.read` doesn't trust. See `CoverageFile.read` for the checks.
  """

primitive CoverageOk
  """
  The coverage file loaded successfully.
  """

type CoverageResult is
  ( (Array[U64] val, CoverageOk)
  | (String val, CoverageError) )

primitive CoverageFile
  """
  Reads a binary `.coverage` file produced by a `--mutate` build's baseline
  run. The file is little-endian: a 4-byte int32 count followed by count
  8-byte int64 counters, one per coverage slot.
  """

  fun read(path: String val, auth: FileAuth): CoverageResult =>
    """
    Returns an array of per-slot hit counts, or an error string on failure.

    The runtime creates the coverage file as a new regular file with one link,
    owned by the user that runs the program and writable only by that user.
    Anything else at `path` wasn't created by the runtime, so `read` returns
    an error for a symlink, a file with more than one link, or anything other
    than a regular file. On POSIX it also returns an error for a file another
    user owns or can write, or one that was replaced while `read` ran.
    """
    let fp = FilePath(auth, path)
    let checked =
      try
        FileInfo(fp)?
      else
        return ("cannot open " + path, CoverageError)
      end

    if checked.symlink or (not checked.file) or (checked.hard_links != 1) then
      return (path + " isn't a regular file with one link", CoverageError)
    end

    ifdef not windows then
      if checked.uid != @geteuid() then
        return (path + " belongs to another user", CoverageError)
      end

      if checked.mode.group_write or checked.mode.any_write then
        return (path + " can be written by other users", CoverageError)
      end
    end

    let data: Array[U8] val =
      match OpenFile(fp)
      | let file: File =>
        ifdef not windows then
          // The checks above stat the name. Read only if the open file is the
          // one they checked.
          let same =
            try
              let opened = file.info()?
              (opened.device == checked.device) and
                (opened.inode == checked.inode)
            else
              false
            end

          if not same then
            file.dispose()
            return (path + " changed after it was checked", CoverageError)
          end
        end

        let bytes: Array[U8] val = file.read(file.size())
        file.dispose()
        bytes
      else
        return ("cannot open " + path, CoverageError)
      end

    if data.size() < 4 then
      return ("coverage file too small: " + path, CoverageError)
    end

    let reader = Reader
    reader.append(data)

    let count: I32 =
      try reader.i32_le()?
      else return ("cannot read count from " + path, CoverageError)
      end

    if count < 0 then
      return ("negative count in " + path, CoverageError)
    end

    let expected: USize = 4 + (count.usize() * 8)
    if data.size() < expected then
      return ("truncated coverage file: " + path, CoverageError)
    end

    let counters = recover iso Array[U64] end
    try
      for _ in Range[USize].till(0, count.usize()) do
        counters.push(reader.u64_le()?)
      end
    else
      return ("cannot read counters from " + path, CoverageError)
    end

    (consume counters, CoverageOk)
