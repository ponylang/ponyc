use "files"
use "pony_test"
use mutate = ".."

use @link[I32](existing: Pointer[U8] tag, new_path: Pointer[U8] tag)
  if not windows
use @mkfifo[I32](path: Pointer[U8] tag, mode: U32) if not windows

primitive \nodoc\ _CoverageFixture
  """
  Writes a valid coverage file with two counters in a new temporary directory.
  """
  fun apply(h: TestHelper): (FilePath, FilePath) ? =>
    let auth = FileAuth(h.env.root)
    let dir = FilePath.mkdtemp(auth, "pony-mutate-coverage")?
    try
      let file_path = dir.join("prog.coverage")?
      match CreateFile(file_path)
      | let f: File =>
        // Little-endian: count 2, then counters 1 and 0.
        f.write([as U8: 2; 0; 0; 0])
        f.write([as U8: 1; 0; 0; 0; 0; 0; 0; 0])
        f.write([as U8: 0; 0; 0; 0; 0; 0; 0; 0])
        f.dispose()
        // Writable only by its owner, as the runtime creates it.
        file_path.chmod(FileMode .> private())
      else
        error
      end
      (dir, file_path)
    else
      dir.remove()
      error
    end

class \nodoc\ _TestCoverageFileReadsRegularFile is UnitTest
  fun name(): String =>
    "CoverageFile.read: reads a regular file with one link"

  fun apply(h: TestHelper) ? =>
    (let dir, let file_path) = _CoverageFixture(h)?
    let result =
      mutate.CoverageFile.read(file_path.path, FileAuth(h.env.root))
    dir.remove()

    match \exhaustive\ result
    | (let counters: Array[U64] val, mutate.CoverageOk) =>
      h.assert_eq[USize](2, counters.size())
      h.assert_eq[U64](1, counters(0)?)
      h.assert_eq[U64](0, counters(1)?)
    | (let msg: String val, mutate.CoverageError) =>
      h.fail(msg)
    end

class \nodoc\ _TestCoverageFileRejectsMissingFile is UnitTest
  fun name(): String =>
    "CoverageFile.read: nothing at the name is an error"

  fun apply(h: TestHelper) ? =>
    let auth = FileAuth(h.env.root)
    let dir = FilePath.mkdtemp(auth, "pony-mutate-coverage")?
    let result =
      mutate.CoverageFile.read(
        dir.join("prog.coverage")?.path, auth)
    dir.remove()

    match \exhaustive\ result
    | (let counters: Array[U64] val, mutate.CoverageOk) =>
      h.fail("read a coverage file that doesn't exist")
    | (let msg: String val, mutate.CoverageError) =>
      None
    end

class \nodoc\ _TestCoverageFileRejectsSymlink is UnitTest
  fun name(): String =>
    "CoverageFile.read: a symlink to a valid file is an error"

  fun apply(h: TestHelper) ? =>
    (let dir, let file_path) = _CoverageFixture(h)?
    let link_path = dir.join("link.coverage")?

    if not file_path.symlink(link_path) then
      dir.remove()
      h.log("can't create a symlink here; skipping")
      return
    end

    let result =
      mutate.CoverageFile.read(link_path.path, FileAuth(h.env.root))
    dir.remove()

    match \exhaustive\ result
    | (let counters: Array[U64] val, mutate.CoverageOk) =>
      h.fail("read a coverage file through a symlink")
    | (let msg: String val, mutate.CoverageError) =>
      h.assert_true(msg.contains("isn't a regular file with one link"), msg)
    end

class \nodoc\ _TestCoverageFileRejectsHardLink is UnitTest
  fun name(): String =>
    "CoverageFile.read: a valid file with a second hard link is an error"

  fun apply(h: TestHelper) ? =>
    ifdef not windows then
      (let dir, let file_path) = _CoverageFixture(h)?
      let other = dir.join("other.coverage")?
      h.assert_eq[I32](
        0, @link(file_path.path.cstring(), other.path.cstring()))

      let result =
        mutate.CoverageFile.read(file_path.path, FileAuth(h.env.root))
      dir.remove()

      match \exhaustive\ result
      | (let counters: Array[U64] val, mutate.CoverageOk) =>
        h.fail("read a coverage file that has a second hard link")
      | (let msg: String val, mutate.CoverageError) =>
        h.assert_true(msg.contains("isn't a regular file with one link"), msg)
      end
    else
      h.log("hard links aren't tested on Windows; skipping")
    end

class \nodoc\ _TestCoverageFileRejectsFIFO is UnitTest
  fun name(): String =>
    "CoverageFile.read: a FIFO is an error"

  fun apply(h: TestHelper) ? =>
    ifdef not windows then
      let auth = FileAuth(h.env.root)
      let dir = FilePath.mkdtemp(auth, "pony-mutate-coverage")?
      let fifo = dir.join("prog.coverage")?
      h.assert_eq[I32](0, @mkfifo(fifo.path.cstring(), U32(0x180))) // 0600

      // OpenFile also refuses a pipe, so the message is what shows which check
      // rejected it.
      let result = mutate.CoverageFile.read(fifo.path, auth)
      dir.remove()

      match \exhaustive\ result
      | (let counters: Array[U64] val, mutate.CoverageOk) =>
        h.fail("read a coverage file from a FIFO")
      | (let msg: String val, mutate.CoverageError) =>
        h.assert_true(msg.contains("isn't a regular file"), msg)
      end
    else
      h.log("FIFOs aren't tested on Windows; skipping")
    end

class \nodoc\ _TestCoverageFileRejectsWritableByOthers is UnitTest
  fun name(): String =>
    "CoverageFile.read: a file other users can write is an error"

  fun apply(h: TestHelper) ? =>
    ifdef not windows then
      for any in [false; true].values() do
        (let dir, let file_path) = _CoverageFixture(h)?
        let mode: FileMode ref = FileMode .> private()
        if any then mode.any_write = true else mode.group_write = true end
        h.assert_true(file_path.chmod(mode))

        let result =
          mutate.CoverageFile.read(file_path.path, FileAuth(h.env.root))
        dir.remove()

        match \exhaustive\ result
        | (let counters: Array[U64] val, mutate.CoverageOk) =>
          h.fail("read a coverage file that other users can write")
        | (let msg: String val, mutate.CoverageError) =>
          h.assert_true(msg.contains("can be written by other users"), msg)
        end
      end
    else
      h.log("file modes aren't tested on Windows; skipping")
    end
