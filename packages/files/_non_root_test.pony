use "pony_test"
use "collections"
use "buffered"
use "term"
use "random"
use "time"

use @getuid[U32]() if not windows
use @umask[U32](mask: U32) if posix
use @mkfifo[I32](path: Pointer[U8] tag, mode: U32) if not windows
use @pipe[I32](fds: Pointer[(I32, I32)]) if not windows
use @dup2[I32](old_fd: I32, new_fd: I32) if posix
use @GetHandleInformation[Bool](handle: USize, flags: Pointer[U32])
  if windows

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)

  new make() => None

  fun tag tests(test: PonyTest) =>
    // Tests below function across all systems and are listed alphabetically
    test(_TestDirectoryCreateFileErrors)
    test(_TestDirectoryFileOpen)
    test(_TestDirectoryOpen)
    test(_TestDirectoryOpenFileErrors)
    test(_TestDirectoryOpenRelative)
    test(_TestDirectoryRelPath)
    test(_TestDirectoryRelativeAtCrossPlatform)
    test(_TestDirectoryRemoveReadOnly)
    test(_TestDirectorySetTimeAtCaps)
    test(_TestFileCreate)
    test(_TestFileCreateExistsNotWriteable)
    test(_TestFileCreateMissingCaps)
    test(_TestFileCreateMode)
    test(_TestFileCreatePreservesWithoutFileStat)
    test(_TestFileCreateWithoutCreateCap)
    test(_TestFileDisposeFlushesAfterEOF)
    test(_TestFileDisposeReadOnlyQueued)
    test(_TestFileEOF)
    test(_TestFileFlush)
    test(_TestFileLinesEmptyFile)
    test(_TestFileLinesMovingCursor)
    test(_TestFileLinesMultiLine)
    test(_TestFileLinesSingleLine)
    test(_TestFileLinesZeroMinReadSize)
    test(_TestFileLongLine)
    test(_TestFileMixedWriteQueue)
    test(_TestFileNotInherited)
    test(_TestFileReadStringSmall)
    test(_TestFileOpen)
    test(_TestFileOpenError)
    test(_TestFileOpenWrite)
    test(_TestFilePathFileAuth)
    test(_TestFilePathFrom)
    test(_TestFilePathFromContainment)
    test(_TestFilePathFromError)
    test(_TestFilePathFromNetworkEscape)
    test(_TestFilePathFromNul)
    test(_TestFilePositionAndSize)
    test(_TestFileQueue)
    test(_TestFileQueueResumeAfterPartialWrite)
    test(_TestFileQueueKeepsBufferAlive)
    test(_TestFileQueuev)
    test(_TestFileReadLen)
    test(_TestFileReadMore)
    test(_TestFileReadNotOpen)
    test(_TestFileReadZero)
    test(_TestFileRemoveReadOnly)
    test(_TestFileSync)
    test(_TestFileSyncError)
    test(_TestFileWindowsWriteSize)
    test(_TestFileWrite)
    test(_TestFileWritev)
    test(_TestFileWritevLarge)
    test(_TestMkdtemp)
    test(_TestMkdtempMissingMkdirCap)
    test(_TestMkdtempNameTooLong)
    test(_TestMkdtempNestedPrefix)
    test(_TestPathAbs)
    test(_TestPathBase)
    test(_TestPathClean)
    test(_TestPathCleanBackslash)
    test.property(_TestPathCleanIdempotent)
    test(_TestPathCleanRootBoundary)
    test.property(_TestPathCleanRootedNoDotDot)
    test(_TestPathBackslashDirBaseExt)
    test(_TestPathDir)
    test(_TestPathExt)
    test(_TestPathIsAbs)
    test(_TestPathJoin)
    test(_TestPathRel)
    test.property(_TestPathRelContained)
    test(_TestPathSplit)
    test(_TestPathNormcase)
    test(_TestPathToOs)
    test(_TestPathVolume)
    test(_TestPathVolumeRejectTraversal)
    test(_TestRemoveNeedsFileLookup)
    test(_TestRemoveNeedsFileRead)
    test(_TestRemoveNeedsFileStat)
    test(_TestWalk)

    // Tests below exclude windows and are listed alphabetically
    ifdef not windows then
      test(_TestDirectoryOpenCreateFilePermissionDenied)
      test(_TestDirectoryOpenFileUnixSpecials)
      test(_TestDirectoryOpenPermissionDenied)
      test(_TestDirectoryRemoveNested)
      test(_TestDirectoryRemoveSelf)
      test(_TestDirectoryRemoveTrailingSlashLink)
      test(_TestDirectorySymlinkDotDotDoesNotEscape)
      test(_TestFileCreateDirNotWriteable)
      test(_TestFileDisposeFlushErrorPreservesErrno)
      // Windows UCRT _lseeki64 triggers the invalid-parameter handler on a
      // negative target offset.
      test(_TestFileDisposeFlushesAfterPriorError)
      test(_TestFileOpenInDirNotWriteable)
      test(_TestFileOpenPermissionDenied)
      test(_TestFileOpenUnixSpecials)
      test(_TestMkdtempDirNotWriteable)
      test(_TestPathRoot)
      test(_TestRemoveDepthLimit)
      test(_TestRemoveDoesNotFollowSymlinkInTree)
      test(_TestRemoveSymlinkToDirectory)
      test(_TestSymlink)
    end

    ifdef posix then
      test(_TestDirectoryReadError)
      test(_TestFileDesFinishReadOnlyOpen)
      test(_TestFileLinesReadError)
      test(_TestFilePositionAndSizeError)
      test(_TestFileReadError)
    end

    ifdef linux or bsd then
      test(_TestDirectoryAtResolvesThroughFd)
    end

primitive \nodoc\ _FileHelper
  fun make_files(h: TestHelper, files: Array[String]): FilePath ? =>
    let top =
      Directory(
        FilePath.mkdtemp(
          FileAuth(h.env.root),
          "tmp._FileHelper.")?)?
    for f in files.values() do
      try
        let dir_head = Path.split(f)
        let fp = FilePath.from(top.path, dir_head._1)?
        let r = fp.mkdir()
        if dir_head._2 != "" then
          Directory(fp)?.create_file(dir_head._2)?.dispose()
        end
      else
        h.fail("Failed to create file: " + f)
        h.assert_true(top.path.remove())
        error
      end
    end
    top.path

primitive \nodoc\ _GetUID
  fun apply(): U32 =>
    ifdef not windows then
      @getuid()
    else
      compile_error "getuid not available on windows"
    end

trait \nodoc\ iso _NonRootTest is UnitTest
  fun apply_as_non_root(h: TestHelper) ?

  fun apply(h: TestHelper) ? =>
    if runs_as_root(h) then
      h.env.err.print(
        ANSI.red() + ANSI.bold() +
        "[" + name() + "] " +
        "This test is disabled as it cannot be run as root." +
        ANSI.reset())
    else
      apply_as_non_root(h)?
    end

  fun runs_as_root(h: TestHelper): Bool =>
    if h.env.vars.contains("USER=root") then
      true
    else
      ifdef not windows then
        _GetUID() == 0
      else
        false
      end
    end

class \nodoc\ iso _TestMkdtemp is UnitTest
  fun name(): String => "files/FilePath.mkdtemp"

  fun apply(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestMkdtemp.")?
    try
      h.assert_true(FileInfo(tmp)?.directory)
    else
      h.fail("couldn't get FileInfo for the new directory")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestMkdtempMissingMkdirCap is UnitTest
  fun name(): String => "files/FilePath.mkdtemp-missing-mkdir-cap"

  fun apply(h: TestHelper) ? =>
    let base =
      FilePath.mkdtemp(
        FileAuth(h.env.root),
        "tmp.TestMkdtempMissingMkdirCap.")?
    try
      let caps = recover val FileCaps .> all() .> unset(FileMkdir) end
      let no_mkdir = FilePath.from(base, "", caps)?
      h.assert_error({()? => FilePath.mkdtemp(no_mkdir, "pre.")? })
    else
      h.fail("couldn't make a FilePath without FileMkdir")
    then
      h.assert_true(base.remove())
    end

class \nodoc\ iso _TestMkdtempNameTooLong is UnitTest
  fun name(): String => "files/FilePath.mkdtemp-name-too-long"

  fun apply(h: TestHelper) ? =>
    let base =
      FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestMkdtempNameTooLong.")?
    try
      // The new directory's name is longer than the 255-byte name limit of
      // common file systems.
      h.assert_error({()? => FilePath.mkdtemp(base, "x" * 300)? })
    then
      h.assert_true(base.remove())
    end

class \nodoc\ iso _TestMkdtempNestedPrefix is UnitTest
  fun name(): String => "files/FilePath.mkdtemp-nested-prefix"

  fun apply(h: TestHelper) ? =>
    let base =
      FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestMkdtempNestedPrefix.")?
    try
      let tmp =
        FilePath.mkdtemp(base, Path.join("a", Path.join("b", "pre.")))?
      h.assert_true(FileInfo(tmp)?.directory)
      h.assert_eq[String](
        Path.join(base.path, Path.join("a", "b")),
        Path.dir(tmp.path))
      h.assert_true(Path.base(tmp.path).at("pre."))
    else
      h.fail("couldn't create or inspect the nested directory")
    then
      h.assert_true(base.remove())
    end

class \nodoc\ iso _TestMkdtempDirNotWriteable is _NonRootTest
  fun name(): String => "files/FilePath.mkdtemp-dir-not-writeable"

  fun apply_as_non_root(h: TestHelper) ? =>
    let base =
      FilePath.mkdtemp(
        FileAuth(h.env.root),
        "tmp.TestMkdtempDirNotWriteable.")?
    let mode: FileMode ref = FileMode .> private()
    try
      mode.owner_write = false
      mode.owner_exec = true
      h.assert_true(base.chmod(mode))
      h.assert_error({()? => FilePath.mkdtemp(base, "pre.")? })
    then
      mode.owner_write = true
      h.assert_true(base.chmod(mode))
      h.assert_true(base.remove())
    end

class \nodoc\ iso _TestWalk is UnitTest
  fun name(): String => "files/FilePath.walk"

  fun apply(h: TestHelper) ? =>
    let top =
      _FileHelper.make_files(
        h,
        ["a/1"; "a/2"; "b"; "c/3"; "c/4"; "d/5"; "d/6"])?
    try
      top.walk(
        {(dir: FilePath, entries: Array[String] ref)(p = top.path) =>
          if dir.path == p then
            h.assert_array_eq_unordered[String](["b"; "c"; "a"; "d"], entries)
          elseif dir.path.at("a", -1) then
            h.assert_array_eq_unordered[String](["1"; "2"], entries)
          elseif dir.path.at("c", -1) then
            h.assert_array_eq_unordered[String](["3"; "4"], entries)
          elseif dir.path.at("d", -1) then
            h.assert_array_eq_unordered[String](["5"; "6"], entries)
          else
            h.fail("Unexpected dir: " + dir.path)
          end
        })
    then
      h.assert_true(top.remove())
    end

class \nodoc\ iso _TestSymlink is UnitTest
  var tmp_dir: (FilePath | None) = None

  fun ref set_up(h: TestHelper) ? =>
    tmp_dir = FilePath.mkdtemp(FileAuth(h.env.root), "symlink")?

  fun ref tear_down(h: TestHelper) =>
    try
      (tmp_dir as FilePath).remove()
    end

  fun name(): String => "files/FilePath.symlink"

  fun ref apply(h: TestHelper) ? =>
    test_file(h)?
    test_directory(h)?

  fun ref test_file(h: TestHelper) ? =>
    let target_path = (tmp_dir as FilePath).join("target_file")?
    let content = "abcdef"
    with target_file = CreateFile(target_path) as File do
      h.assert_true(
        target_file.write(content),
        "could not write to file: " + target_path.path)
    end

    let link_path = (tmp_dir as FilePath).join("symlink_file")?
    h.assert_true(
      target_path.symlink(link_path),
      "could not create symbolic link to: " + target_path.path)

    with link_file = OpenFile(link_path) as File do
      let fl = FileLines(link_file)
      h.assert_true(fl.has_next())
      h.assert_eq[String](fl.next()?, content)
    end

  fun ref test_directory(h: TestHelper) ? =>
    let target_path = (tmp_dir as FilePath).join("target_dir")?
    h.assert_true(target_path.mkdir(true))

    let link_path = (tmp_dir as FilePath).join("symlink_dir")?
    h.assert_true(
      target_path.symlink(link_path),
      "could not create symbolic link to: " + target_path.path)

class \nodoc\ iso _TestFilePathFileAuth is UnitTest
  """
  _TestFilePathFileAuth checks that it is error-free to produce a filepath
  using `FileAuth` created from `AmbientAuth`.
  """
  fun name(): String => "files/FilePath.create-w-fileauth"

  fun apply(h: TestHelper) =>
    let path = "tmp.filepath"
    let filepath = FilePath(FileAuth(h.env.root), path)
    h.assert_no_error({()? => FilePath.from(filepath, path)? })

class \nodoc\ iso _TestFilePathFrom is UnitTest
  """
  _TestFilePathFrom checks that it is error-free to produce a filepath
  using the from constructor to the same path of the provided `FilePath`.

  That is, a FilePath to some user file/directory can then be used to produce
  a FilePath to the same file/directory.
  """
  fun name(): String => "files/FilePath.from-success"

  fun apply(h: TestHelper) =>
    let path = "tmp.filepath"
    let filepath = FilePath(FileAuth(h.env.root), path)
    h.assert_no_error({()? => FilePath.from(filepath, path)? })

class \nodoc\ iso _TestFilePathFromContainment is UnitTest
  """
  _TestFilePathFromContainment checks that `FilePath.from` rejects a sibling
  whose name merely begins with the base path's name, while still allowing a
  genuine child. The containment check must fall on a path separator, not on a
  raw byte prefix. It also checks that a result on another volume is rejected
  even when its text starts with the base path.
  """
  fun name(): String => "files/FilePath.from-containment"

  fun apply(h: TestHelper) =>
    let base = FilePath(FileAuth(h.env.root), "/tmp/pony_sandbox")
    // A genuine child is within the hierarchy.
    h.assert_no_error({()? => FilePath.from(base, "child")? })
    // A sibling that extends the base name is not, even though its absolute
    // path has the base path as a byte prefix.
    h.assert_error({()? => FilePath.from(base, "../pony_sandbox_evil")? })

    // A network path under `/` matches by bytes but is another volume.
    let root = FilePath(FileAuth(h.env.root), "/")
    h.assert_error({()? => FilePath.from(root, "//host/share/a")? })
    h.assert_no_error({()? => FilePath.from(root, "tmp")? })
    let share = FilePath(FileAuth(h.env.root), "//host/share")
    h.assert_no_error({()? => FilePath.from(share, "a")? })

class \nodoc\ iso _TestFilePathFromNul is UnitTest
  """
  _TestFilePathFromNul checks that `FilePath.from` rejects a path containing an
  embedded NUL byte. A Pony string may hold a NUL; the OS, reading a C string,
  stops at it and acts on a shorter, different path.
  """
  fun name(): String => "files/FilePath.from-nul"

  fun apply(h: TestHelper) =>
    let base = FilePath(FileAuth(h.env.root), "/tmp/pony_sandbox")
    h.assert_error(
      {()? => FilePath.from(base, "..\x00/etc")? },
      "a NUL byte surviving into the joined path must be rejected")
    h.assert_error(
      {()? => FilePath.from(base, "../secret\x00/../pony_sandbox/child")? },
      "a NUL byte that cleaning removes must still be rejected")

class \nodoc\ iso _TestFilePathFromError is UnitTest
  """
  _TestFilePathFromError checks that it is an error to produce a filepath
  using the from constructor which is not a subpath of the provided `FilePath`.

  That is, a FilePath to some user file/directory cannot be used to
  create a FilePath to the root directory.
  """
  fun name(): String => "files/FilePath.from-error"

  fun apply(h: TestHelper) =>
    let path = "tmp.filepath"
    let filepath = FilePath(FileAuth(h.env.root), path)
    h.assert_error({()? => FilePath.from(filepath, "/")? })

class \nodoc\ iso _TestFilePathFromNetworkEscape is UnitTest
  """
  `..` past a `//host/share` volume is discarded by `clean`, so
  `FilePath.from` resolves the path within the base rather than escaping it.
  The joined path stays under the base directory.
  """
  fun name(): String => "files/FilePath.from-network-escape"

  fun apply(h: TestHelper) ? =>
    // .. that would have escaped is discarded by clean() at the volume
    // boundary. The resulting path is within the base.
    let base2 = FilePath(FileAuth(h.env.root), "//usr/share")
    let p1 = FilePath.from(base2, "../../etc/passwd")?
    h.assert_eq[String](p1.path, "//usr/share/etc/passwd")

    let p2 = FilePath.from(base2, "../share2")?
    h.assert_eq[String](p2.path, "//usr/share/share2")

    // A child within the base still works
    let p3 = FilePath.from(base2, "doc/pony")?
    h.assert_eq[String](p3.path, "//usr/share/doc/pony")

    // .. at the volume root resolves to the base itself
    let p_self = FilePath.from(base2, "..")?
    h.assert_eq[String](p_self.path, "//usr/share/")

    // With a three-component // base, .. past the volume root lands outside
    // the base text and fails the containment check.
    let base3 = FilePath(FileAuth(h.env.root), "//usr/share/doc")
    h.assert_error(
      {()? => FilePath.from(base3, "../../../etc/passwd")? },
      ".. absorbed at volume root lands outside the three-component base")

    // One .. within a three-component // base resolves normally
    let p4 = FilePath.from(base3, "../doc/pony")?
    h.assert_eq[String](p4.path, "//usr/share/doc/pony")

class \nodoc\ iso _TestDirectoryOpen is UnitTest
  fun name(): String => "files/File.open.directory"

  fun apply(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDiropen.")?

    try
      h.assert_true(FileInfo(tmp)?.directory)
      with file = File.open(tmp) do
        h.assert_true(file.errno() is FileError)
        h.assert_false(file.valid())
      end
    else
      h.fail("couldn't get FileInfo for the new directory")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestDirectoryOpenRelative is UnitTest
  fun name(): String => "files/Directory.open"

  fun apply(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirectoryOpen.")?

    try
      let sub_path = tmp.join("sub")?
      h.assert_true(sub_path.mkdir())
      with f = CreateFile(sub_path.join("inside")?) as File do
        None
      end
      with f = CreateFile(tmp.join("regular")?) as File do
        None
      end

      with dir = Directory(tmp)? do
        let sub_dir: Directory = dir.open("sub")?
        with sub = sub_dir do
          h.assert_array_eq[String](["inside"], sub.entries()?)
        end

        h.assert_error(
          {() ? => dir.open("does-not-exist")?.dispose() },
          "Directory.open should error on a non-existent target")
        h.assert_error(
          {() ? => dir.open("regular")?.dispose() },
          "Directory.open should error on a regular file")
        h.assert_error(
          {() ? => dir.open("..")?.dispose() },
          "Directory.open should error on a target outside the directory")
      end

      let no_lookup_caps =
        recover val FileCaps .> all() .> unset(FileLookup) end
      let no_lookup_path =
        FilePath(FileAuth(h.env.root), tmp.path, no_lookup_caps)
      with no_lookup = Directory(no_lookup_path)? do
        h.assert_error(
          {() ? => no_lookup.open("sub")?.dispose() },
          "Directory.open should error without FileLookup")
      end

      let disposed = Directory(tmp)?
      disposed.dispose()
      h.assert_error(
        {() ? => disposed.open("sub")?.dispose() },
        "Directory.open should error on a disposed Directory")
    else
      h.fail("Unhandled error in Directory.open")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestDirectoryRelPath is UnitTest
  fun name(): String => "files/Directory._rel_path"

  fun apply(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirRelPath.")?

    try
      with dir = Directory(tmp)? do
        h.assert_eq[String](".", dir._rel_path(tmp)?)
        h.assert_eq[String]("sub", dir._rel_path(tmp.join("sub")?)?)
        h.assert_eq[String]("..hidden", dir._rel_path(tmp.join("..hidden")?)?)
        h.assert_eq[String]("...", dir._rel_path(tmp.join("...")?)?)

        let parent = FilePath(FileAuth(h.env.root), Path.dir(tmp.path))
        h.assert_error(
          {() ? => dir._rel_path(parent)? },
          "_rel_path must reject parent directory (..)")

        let sibling =
          FilePath(
            FileAuth(h.env.root),
            Path.join(Path.dir(tmp.path), "other"))
        h.assert_error(
          {() ? => dir._rel_path(sibling)? },
          "_rel_path must reject sibling path (../other)")

        let other_vol = FilePath(FileAuth(h.env.root), "//host/share/a")
        h.assert_error(
          {() ? => dir._rel_path(other_vol)? },
          "_rel_path must reject path on another volume")
      end

      let caps = recover val FileCaps .> all() end
      with dot_dir = Directory(FilePath._create(".", caps))? do
        h.assert_error(
          {() ? => dot_dir._rel_path(FilePath._create("/abs", caps))? },
          "_rel_path must reject a result starting with a separator")
      end
    else
      h.fail("Unhandled error in Directory._rel_path")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestDirectoryRelativeAtCrossPlatform is UnitTest
  fun name(): String => "files/Directory.relative-at"

  fun apply(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirRelAt.")?

    try
      let sub_path = tmp.join("sub")?
      h.assert_true(sub_path.mkdir())
      with f = CreateFile(sub_path.join("inside")?) as File do
        None
      end
      with f = CreateFile(tmp.join("regular")?) as File do
        f.write("hi")
      end

      with dir = Directory(tmp)? do
        let self_dir: Directory = dir.open("")?
        with d = self_dir do
          let entries = Sort[Array[String], String](d.entries()?)
          h.assert_array_eq[String](["regular"; "sub"], entries)
        end
        h.assert_true(dir.infoat("")?.directory)
        h.assert_true(dir.mkdir(""))
        for self_target in [""; "."; tmp.path; "sub/.."].values() do
          h.assert_error(
            {() ? => dir.open_file(self_target)?.dispose() },
            "Directory.open_file must not open the directory itself: " +
              self_target)
        end

        h.assert_true(dir.mkdir(Path.join(tmp.path, "abs_sub/nested")))
        h.assert_true(
          FileInfo(tmp.join("abs_sub")?.join("nested")?)?.directory)

        let abs_dir: Directory = dir.open(Path.join(tmp.path, "sub"))?
        with d = abs_dir do
          h.assert_array_eq[String](["inside"], d.entries()?)
        end

        let abs_created = Path.join(tmp.path, "abs_created.txt")
        let abs_renamed = Path.join(tmp.path, "abs_renamed.txt")
        let cf: File = dir.create_file(abs_created)?
        with f = cf do
          h.assert_true(f.valid())
          f.write("created")
        end

        let of: File = dir.open_file(abs_created)?
        with f = of do
          h.assert_true(f.valid())
          h.assert_eq[String]("created", f.read_string(7))
        end

        h.assert_true(dir.infoat(abs_created)?.file)
        h.assert_true(dir.touchat(abs_created))
        h.assert_true(dir.rename(abs_created, dir, abs_renamed))
        h.assert_true(tmp.join("abs_renamed.txt")?.exists())
        h.assert_false(tmp.join("abs_created.txt")?.exists())

        let hf: File = dir.create_file("..hidden")?
        with f = hf do
          h.assert_true(f.valid())
          f.write("dot")
        end
        let hof: File = dir.open_file("..hidden")?
        with f = hof do
          h.assert_true(f.valid())
          h.assert_eq[String]("dot", f.read_string(3))
        end
        h.assert_true(dir.infoat("..hidden")?.file)
        h.assert_true(dir.remove("..hidden"))
        h.assert_false(tmp.join("..hidden")?.exists())

        let lex_dir: Directory = dir.open("sub/nonexistent/..")?
        with d = lex_dir do
          h.assert_array_eq[String](["inside"], d.entries()?)
        end

        let rf: File = dir.open_file("regular/")?
        with f = rf do
          h.assert_true(f.valid())
          h.assert_eq[String]("hi", f.read_string(2))
        end
      end
    else
      h.fail("Unhandled error in Directory.relative-at")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestDirectoryAtResolvesThroughFd is UnitTest
  """
  On Linux and BSD, `Directory` `*at` methods must pass directory-relative
  paths to the `*at` syscalls so resolution goes through `_fd`, even when the
  caller passes an absolute path inside the directory and the directory has
  moved while open.
  """
  fun name(): String => "files/Directory.at-resolves-through-fd"

  fun apply(h: TestHelper) =>
    ifdef linux or bsd then
      try
        let tmp =
          FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirThroughFd.")?
        try
          let dir_a = tmp.join("dir_a")?
          let dir_b = tmp.join("dir_b")?
          let dest_a = tmp.join("dest_a")?
          let dest_b = tmp.join("dest_b")?
          let src_file = tmp.join("src_file")?

          h.assert_true(dir_a.mkdir())
          let sub_a = dir_a.join("sub")?
          h.assert_true(sub_a.mkdir())
          with f = CreateFile(sub_a.join("marker")?) as File do
            None
          end
          with f = CreateFile(dir_a.join("file.txt")?) as File do
            f.write("hello")
          end
          with f = CreateFile(src_file) as File do
            f.write("src")
          end
          h.assert_true(dest_a.mkdir())

          with dir = Directory(dir_a)?, dest = Directory(dest_a)? do
            h.assert_true(dir_a.rename(dir_b))
            h.assert_true(dest_a.rename(dest_b))
            h.assert_false(dir_a.exists())
            h.assert_false(dest_a.exists())

            let sub_dir: Directory = dir.open(dir_a.path + "/sub")?
            with sub = sub_dir do
              h.assert_array_eq[String](["marker"], sub.entries()?)
            end

            h.assert_true(dir.mkdir(dir_a.path + "/nested/dir"))
            h.assert_true(
              FileInfo(dir_b.join("nested")?.join("dir")?)?.directory)

            let cf: File = dir.create_file(dir_a.path + "/created.txt")?
            with f = cf do
              h.assert_true(f.valid())
              f.write("ok")
            end
            h.assert_true(dir_b.join("created.txt")?.exists())

            let of: File = dir.open_file(dir_a.path + "/file.txt")?
            with f = of do
              h.assert_true(f.valid())
              h.assert_eq[String]("hello", f.read_string(5))
            end

            h.assert_true(dir.infoat(dir_a.path + "/file.txt")?.file)

            let mode: FileMode ref = FileMode .> private()
            mode.owner_exec = true
            h.assert_true(dir.chmodat(dir_a.path + "/file.txt", mode))
            h.assert_true(FileInfo(dir_b.join("file.txt")?)?.mode.owner_exec)

            // POSIX -1 uid/gid leaves ownership unchanged while `chownat`
            // still resolves the path through `_fd`.
            h.assert_true(
              dir.chownat(
                dir_a.path + "/file.txt",
                U32.max_value(),
                U32.max_value()))

            h.assert_true(
              dir.set_time_at(
                dir_a.path + "/file.txt",
                (1_000_000, 0),
                (1_000_000, 0)))
            h.assert_eq[I64](
              1_000_000,
              FileInfo(dir_b.join("file.txt")?)?.modified_time._1)

            h.assert_true(dir.touchat(dir_a.path + "/file.txt"))
            h.assert_true(
              FileInfo(dir_b.join("file.txt")?)?.modified_time._1 > 1_000_000)

            h.assert_true(dir.symlink(src_file, dir_a.path + "/link"))
            h.assert_true(FileInfo(dir_b.join("link")?)?.symlink)

            h.assert_true(
              dir.rename(
                dir_a.path + "/file.txt",
                dest,
                dest_a.path + "/moved.txt"))
            h.assert_true(dest_b.join("moved.txt")?.exists())
            h.assert_false(dir_b.join("file.txt")?.exists())

            h.assert_true(dir.remove(dir_a.path + "/created.txt"))
            h.assert_false(dir_b.join("created.txt")?.exists())
          end
        else
          h.fail("Unhandled error in Directory.at-resolves-through-fd")
        then
          h.assert_true(tmp.remove())
        end
      else
        h.fail("Failed to create temp dir in Directory.at-resolves-through-fd")
      end
    end

class \nodoc\ iso _TestDirectorySymlinkDotDotDoesNotEscape is UnitTest
  """
  `Directory` methods clean paths containing `..` after a symlink (such as
  `a/link/..`) by text before calling the OS, so the OS cannot follow `link`
  and resolve outside the directory hierarchy.
  """
  fun name(): String => "files/Directory.symlink-dotdot-does-not-escape"

  fun apply(h: TestHelper) =>
    ifdef not windows then
      try
        let tmp =
          FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirSymDotDot.")?
        try
          let sandbox = tmp.join("sandbox")?
          let sandbox_a = sandbox.join("a")?
          let outside = tmp.join("outside")?
          let canary = tmp.join("canary")?

          h.assert_true(sandbox_a.mkdir())
          h.assert_true(outside.mkdir())
          with f = CreateFile(canary) as File do
            f.write("secret")
          end
          let init_mode: FileMode ref = FileMode .> private()
          init_mode.owner_exec = false
          h.assert_true(canary.chmod(init_mode))
          h.assert_true(canary.set_time((1_000_000, 0), (1_000_000, 0)))
          h.assert_true(outside.symlink(sandbox_a.join("link")?))

          with dir = Directory(sandbox)? do
            let opened_dir: Directory = dir.open("a/link/..")?
            with opened = opened_dir do
              h.assert_array_eq[String](["link"], opened.entries()?)
            end

            h.assert_eq[U64](
              FileInfo(sandbox_a)?.inode,
              dir.infoat("a/link/..")?.inode)

            h.assert_true(dir.infoat("a/link/")?.symlink)

            h.assert_error(
              {() ? => dir.infoat("a/link/../canary")? },
              "infoat should not follow symlink before .. outside directory")

            h.assert_error(
              {() ? => dir.open_file("a/link/../canary")?.dispose() },
              "open_file should not follow symlink before .. outside dir")

            let exec_mode: FileMode ref = FileMode .> private()
            exec_mode.owner_exec = true
            h.assert_false(dir.chmodat("a/link/../canary", exec_mode))
            h.assert_false(FileInfo(canary)?.mode.owner_exec)

            h.assert_false(
              dir.chownat(
                "a/link/../canary",
                U32.max_value(),
                U32.max_value()))

            h.assert_false(
              dir.set_time_at(
                "a/link/../canary",
                (2_000_000, 0),
                (2_000_000, 0)))
            h.assert_eq[I64](1_000_000, FileInfo(canary)?.modified_time._1)

            h.assert_false(dir.touchat("a/link/../canary"))
            h.assert_eq[I64](1_000_000, FileInfo(canary)?.modified_time._1)

            h.assert_false(dir.remove("a/link/../canary"))
            h.assert_true(canary.exists())

            h.assert_false(dir.rename("a/link/../canary", dir, "a/stolen"))
            h.assert_true(canary.exists())
            h.assert_false(sandbox_a.join("stolen")?.exists())

            h.assert_true(dir.mkdir("a/link/../new_dir"))
            h.assert_true(FileInfo(sandbox_a.join("new_dir")?)?.directory)
            h.assert_false(tmp.join("new_dir")?.exists())

            let cf: File = dir.create_file("a/link/../new_file")?
            with f = cf do
              h.assert_true(f.valid())
              f.write("in")
            end
            h.assert_true(sandbox_a.join("new_file")?.exists())
            h.assert_false(tmp.join("new_file")?.exists())

            h.assert_true(dir.symlink(canary, "a/link/../new_link"))
            h.assert_true(FileInfo(sandbox_a.join("new_link")?)?.symlink)
            h.assert_false(tmp.join("new_link")?.exists())

            h.assert_true(
              dir.rename("a/link/../new_file", dir, "a/link/../moved_file"))
            h.assert_true(sandbox_a.join("moved_file")?.exists())
            h.assert_false(sandbox_a.join("new_file")?.exists())
            h.assert_false(tmp.join("moved_file")?.exists())
          end
        else
          h.fail("Unhandled error in Directory.symlink-dotdot-does-not-escape")
        then
          h.assert_true(tmp.remove())
        end
      else
        h.fail("Failed to create temp dir in symlink-dotdot-does-not-escape")
      end
    end

class \nodoc\ iso _TestDirectoryOpenPermissionDenied is _NonRootTest
  fun name(): String => "files/Directory.open-permission-denied"

  fun apply_as_non_root(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirOpenPerm.")?

    try
      let locked = tmp.join("locked")?
      h.assert_true(locked.mkdir())

      with dir = Directory(tmp)? do
        let mode: FileMode ref = FileMode .> private()
        mode.owner_read = false
        mode.owner_write = false
        mode.owner_exec = false
        h.assert_true(locked.chmod(mode))
        h.assert_error(
          {() ? => dir.open("locked")?.dispose() },
          "Directory.open should error on an unreadable directory")
        mode.owner_read = true
        mode.owner_write = true
        mode.owner_exec = true
        h.assert_true(locked.chmod(mode))
      end
    else
      h.fail("Unhandled error in Directory.open-permission-denied")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestDirectoryFileOpen is UnitTest
  fun name(): String => "files/Directory.open-file"

  fun apply(h: TestHelper) =>
  try
    // make a temporary directory
    let dir_path =
      FilePath.mkdtemp(
        FileAuth(h.env.root),
        "tmp.directory.open-file")?
    try
      let dir = Directory(dir_path)?

      // create a file (rw)
      let created: File = dir.create_file("created")?
      h.assert_true(created.valid())
      created.dispose()

      // open a file (ro)
      let readonly: File = dir.open_file("created")?
      h.assert_true(readonly.valid())
      readonly.dispose()
    else
      h.fail("Unhandled inner error!")
    then
      dir_path.remove()
    end
  else
    h.fail("Unhandled error!")
  end

class \nodoc\ iso _TestDirectoryCreateFileErrors is UnitTest
  fun name(): String => "files/Directory.create-file-errors"

  fun apply(h: TestHelper) ? =>
    let tmp =
      FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirCreateFileErr.")?

    try
      let sub = tmp.join("sub")?
      h.assert_true(sub.mkdir())

      with dir = Directory(tmp)? do
        let cf: File = dir.create_file("existing.txt")?
        with f = cf do
          h.assert_true(f.valid())
          h.assert_true(f.writeable)
          f.write("keep")
        end

        let reopen: File = dir.create_file("existing.txt")?
        with f = reopen do
          h.assert_true(f.valid())
          h.assert_eq[String]("keep", f.read_string(4))
        end

        for target in [""; "."; tmp.path; "sub"; "missing/file.txt"; ".."]
          .values()
        do
          h.assert_error(
            {() ? => dir.create_file(target)?.dispose() },
            "Directory.create_file should error on: \"" + target + "\"")
        end
      end

      let missing_caps: Array[(FileCreate | FileWrite | FileLookup, String)] =
        [ (FileCreate, "FileCreate")
          (FileWrite, "FileWrite")
          (FileLookup, "FileLookup") ]
      for (flag, cap_name) in missing_caps.values() do
        let caps = recover val FileCaps .> all() .> unset(flag) end
        let limited_path = FilePath(FileAuth(h.env.root), tmp.path, caps)
        with limited = Directory(limited_path)? do
          h.assert_error(
            {() ? => limited.create_file("denied.txt")?.dispose() },
            "Directory.create_file should error without " + cap_name)
        end
      end

      let disposed = Directory(tmp)?
      disposed.dispose()
      h.assert_error(
        {() ? => disposed.create_file("after-dispose.txt")?.dispose() },
        "Directory.create_file should error on a disposed Directory")
    else
      h.fail("Unhandled error in Directory.create-file-errors")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestDirectoryOpenFileErrors is UnitTest
  fun name(): String => "files/Directory.open-file-errors"

  fun apply(h: TestHelper) ? =>
    let tmp =
      FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirOpenFileErr.")?

    try
      let sub = tmp.join("sub")?
      h.assert_true(sub.mkdir())
      with f = CreateFile(tmp.join("regular.txt")?) as File do
        f.write("hello")
      end

      with dir = Directory(tmp)? do
        let rf: File = dir.open_file("regular.txt")?
        with f = rf do
          h.assert_true(f.valid())
          h.assert_false(f.writeable)
          h.assert_eq[String]("hello", f.read_string(5))
        end

        let targets =
          [ "does-not-exist"; ""; "."; tmp.path; "sub"
            "sub/nonexistent/.."; ".." ]
        for target in targets.values() do
          h.assert_error(
            {() ? => dir.open_file(target)?.dispose() },
            "Directory.open_file should error on: \"" + target + "\"")
        end
      end

      let no_lookup = recover val FileCaps .> all() .> unset(FileLookup) end
      let limited_path = FilePath(FileAuth(h.env.root), tmp.path, no_lookup)
      with limited = Directory(limited_path)? do
        h.assert_error(
          {() ? => limited.open_file("regular.txt")?.dispose() },
          "Directory.open_file should error without FileLookup")
      end

      let disposed = Directory(tmp)?
      disposed.dispose()
      h.assert_error(
        {() ? => disposed.open_file("regular.txt")?.dispose() },
        "Directory.open_file should error on a disposed Directory")
    else
      h.fail("Unhandled error in Directory.open-file-errors")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileDesFinishReadOnlyOpen is UnitTest
  """
  `_FileDes.finish_read_only_open` rejects a directory and a named pipe, and
  puts a regular file's descriptor back in blocking mode.
  """
  fun name(): String => "files/_FileDes.finish-read-only-open"

  fun apply(h: TestHelper) =>
    ifdef posix then
      try
        let tmp =
          FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestFinishReadOnly.")?
        try
          let regular = tmp.join("regular.txt")?
          with f = CreateFile(regular) as File do
            f.write("data")
          end
          let fifo = tmp.join("fifo")?
          h.assert_eq[I32](0, @mkfifo(fifo.path.cstring(), U32(0x180)))
          let flags =
            @ponyint_o_rdonly() or
              @ponyint_o_nonblock() or
              @ponyint_o_cloexec()

          let rfd = @open(regular.path.cstring(), flags)
          h.assert_ne[I32](-1, rfd)
          h.assert_true(_FileDes.finish_read_only_open(rfd, regular))
          h.assert_eq[I32](
            0,
            @fcntl(rfd.u32(), _FGETFL()) and @ponyint_o_nonblock(),
            "a regular file's descriptor must be back in blocking mode")
          @close(rfd)

          let no_stat = recover val FileCaps .> all() .> unset(FileStat) end
          let regular_no_stat =
            FilePath(FileAuth(h.env.root), regular.path, no_stat)
          let nfd = @open(regular.path.cstring(), flags)
          h.assert_ne[I32](-1, nfd)
          h.assert_false(
            _FileDes.finish_read_only_open(nfd, regular_no_stat),
            "finish_read_only_open accepted a path without FileStat")
          @close(nfd)

          for target in [fifo; tmp].values() do
            let fd = @open(target.path.cstring(), flags)
            h.assert_ne[I32](-1, fd)
            h.assert_false(
              _FileDes.finish_read_only_open(fd, target),
              "finish_read_only_open accepted " + target.path)
            @close(fd)
          end
        else
          h.fail("Unhandled error in _FileDes.finish-read-only-open")
        then
          h.assert_true(tmp.remove())
        end
      else
        h.fail("Failed to create temp dir in _FileDes.finish-read-only-open")
      end
    end

class \nodoc\ iso _TestFileOpenUnixSpecials is UnitTest
  """
  `File.open` rejects a named pipe, and a symlink to one, without blocking,
  and returns a regular file's descriptor in blocking mode.
  """
  fun name(): String => "files/File.open-unix-specials"

  fun apply(h: TestHelper) =>
    ifdef not windows then
      try
        let tmp =
          FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestFileOpenSpecials.")?
        try
          let regular = tmp.join("regular.txt")?
          with f = CreateFile(regular) as File do
            f.write("data")
          end
          let fifo = tmp.join("fifo")?
          h.assert_eq[I32](0, @mkfifo(fifo.path.cstring(), U32(0x180)))
          let link_fifo = tmp.join("link_fifo")?
          h.assert_true(fifo.symlink(link_fifo))

          with f = File.open(regular) do
            h.assert_true(f.valid())
            h.assert_eq[String]("data", f.read_string(4))
            ifdef posix then
              let flags = @fcntl(f._os_descriptor().u32(), _FGETFL())
              h.assert_ne[I32](-1, flags)
              h.assert_eq[I32](
                0,
                flags and @ponyint_o_nonblock(),
                "File.open must return a descriptor in blocking mode")
            end
          end

          for target in [fifo; link_fifo].values() do
            with f = File.open(target) do
              h.assert_false(f.valid(), "File.open accepted " + target.path)
              h.assert_is[FileErrNo](FileError, f.errno())
            end
          end
        else
          h.fail("Unhandled error in File.open-unix-specials")
        then
          h.assert_true(tmp.remove())
        end
      else
        h.fail("Failed to create temp dir in File.open-unix-specials")
      end
    end

class \nodoc\ iso _TestDirectoryOpenFileUnixSpecials is UnitTest
  fun name(): String => "files/Directory.open-file-unix-specials"

  fun apply(h: TestHelper) =>
    ifdef not windows then
      try
        let tmp =
          FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirOpenSpecials.")?
        try
          let sub = tmp.join("sub")?
          h.assert_true(sub.mkdir())
          let regular = tmp.join("regular.txt")?
          with f = CreateFile(regular) as File do
            f.write("data")
          end
          let fifo = tmp.join("fifo")?
          h.assert_eq[I32](0, @mkfifo(fifo.path.cstring(), U32(0x180)))

          with dir = Directory(tmp)? do
            // Relative targets: on FreeBSD, Capsicum keeps lookups through a
            // directory descriptor beneath it, so an absolute target fails.
            let caps = recover val FileCaps .> all() end
            let rel = {(p: String): FilePath => FilePath._create(p, caps) }
            h.assert_true(dir.symlink(rel("regular.txt"), "link_file"))
            h.assert_true(dir.symlink(rel("sub"), "link_dir"))
            h.assert_true(dir.symlink(rel("."), "self_link"))
            h.assert_true(dir.symlink(rel("missing.txt"), "broken_link"))
            h.assert_true(dir.symlink(rel("fifo"), "link_fifo"))

            let lf: File = dir.open_file("link_file")?
            with f = lf do
              h.assert_true(f.valid())
              h.assert_eq[String]("data", f.read_string(4))
              ifdef posix then
                let flags = @fcntl(f._os_descriptor().u32(), _FGETFL())
                h.assert_ne[I32](-1, flags)
                h.assert_eq[I32](
                  0,
                  flags and @ponyint_o_nonblock(),
                  "open_file must return a descriptor in blocking mode")
              end
            end

            let targets =
              [ "link_dir"; "self_link"; "broken_link"; "fifo"; "link_fifo" ]
            for target in targets.values() do
              h.assert_error(
                {() ? => dir.open_file(target)?.dispose() },
                "Directory.open_file should error on: \"" + target + "\"")
            end
          end
        else
          h.fail("Unhandled error in Directory.open-file-unix-specials")
        then
          h.assert_true(tmp.remove())
        end
      else
        h.fail("Failed to create temp dir in Directory.open-file-unix-specials")
      end
    end

class \nodoc\ iso _TestDirectoryOpenCreateFilePermissionDenied is _NonRootTest
  fun name(): String => "files/Directory.open-create-file-permission-denied"

  fun apply_as_non_root(h: TestHelper) =>
    ifdef not windows then
      try
        let tmp =
          FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirFilePerm.")?
        let unreadable = tmp.join("unreadable.txt")?
        let readonly = tmp.join("readonly.txt")?
        let ro_dir = tmp.join("ro_dir")?
        try
          with f = CreateFile(unreadable) as File do
            f.write("secret")
          end
          with f = CreateFile(readonly) as File do
            f.write("locked")
          end
          h.assert_true(ro_dir.mkdir())

          let no_access: FileMode ref = FileMode .> private()
          no_access.owner_read = false
          no_access.owner_write = false
          h.assert_true(unreadable.chmod(no_access))

          let ro_file_mode: FileMode ref = FileMode .> private()
          ro_file_mode.owner_write = false
          h.assert_true(readonly.chmod(ro_file_mode))

          let ro_dir_mode: FileMode ref = FileMode .> private()
          ro_dir_mode.owner_write = false
          ro_dir_mode.owner_exec = true
          h.assert_true(ro_dir.chmod(ro_dir_mode))

          with dir = Directory(tmp)? do
            h.assert_error(
              {() ? => dir.open_file("unreadable.txt")?.dispose() },
              "Directory.open_file should error on unreadable file")
            h.assert_error(
              {() ? => dir.create_file("readonly.txt")?.dispose() },
              "Directory.create_file should error on read-only file")
          end

          with rdir = Directory(ro_dir)? do
            h.assert_error(
              {() ? => rdir.create_file("new.txt")?.dispose() },
              "Directory.create_file should error in non-writable directory")
          end
        else
          h.fail(
            "Unhandled error in Directory.open-create-file-permission-denied")
        then
          let rw_mode: FileMode ref = FileMode .> private()
          unreadable.chmod(rw_mode)
          readonly.chmod(rw_mode)
          let rwx_mode: FileMode ref = FileMode .> private()
          rwx_mode.owner_exec = true
          ro_dir.chmod(rwx_mode)
          h.assert_true(tmp.remove())
        end
      else
        h.fail(
          "Failed to create temp dir in " +
            "Directory.open-create-file-permission-denied")
      end
    end

class \nodoc\ iso _TestPathClean is UnitTest
  fun name(): String => "files/Path.clean"

  fun apply(h: TestHelper) =>
    let res1 = Path.clean("//foo/bar///")
    let res2 = Path.clean("foo/./bar")
    let res3 = Path.clean("foo/../foo")
    let res4 = Path.clean("///foo///bar///base.ext")
    let res5 = Path.clean("/foo/bar/baz/../..")
    let res6 = Path.clean("/foo/bar/baz/..")
    let res7 = Path.clean("/foo/bar/baz/../../qux")

    h.assert_eq[String](res1, "//foo/bar/")
    h.assert_eq[String](res2, "foo/bar")
    h.assert_eq[String](res3, "foo")
    h.assert_eq[String](res4, "/foo/bar/base.ext")
    h.assert_eq[String](res5, "/foo")
    h.assert_eq[String](res6, "/foo/bar")
    h.assert_eq[String](res7, "/foo/qux")

    // The bare "/" root is preserved
    h.assert_eq[String](Path.clean("/"), "/")

class \nodoc\ iso _TestPathCleanBackslash is UnitTest
  """
  On Windows, `clean()` normalizes backslash-separated paths to forward
  slashes. On other platforms backslash is an ordinary character.
  """
  fun name(): String => "files/Path.clean-backslash"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](Path.clean("C:\\foo\\bar"), "C:/foo/bar")
      h.assert_eq[String](Path.clean("\\\\server\\share"), "//server/share")
      h.assert_eq[String](
        Path.clean("\\\\server\\share\\dir\\file"),
        "//server/share/dir/file")
      h.assert_eq[String](Path.clean("\\\\server/share\\dir"), "//server/share/dir")
      h.assert_eq[String](Path.clean("foo\\bar\\..\\baz"), "foo/baz")
    end

class \nodoc\ iso _TestPathCleanRootBoundary is UnitTest
  """
  `clean()` discards `..` that would climb above a rooted path's root.
  In a non-rooted path (including drive-relative), leading `..` that cannot
  be resolved is preserved.
  """
  fun name(): String => "files/Path.clean-root-boundary"

  fun apply(h: TestHelper) =>
    // .. at a plain root is discarded
    h.assert_eq[String](Path.clean("/../foo"), "/foo")
    h.assert_eq[String](Path.clean("/../../foo"), "/foo")
    h.assert_eq[String](Path.clean("/foo/../.."), "/")

    // .. at a //host/share volume root is discarded
    h.assert_eq[String](
      Path.clean("//srv/share/../../etc"), "//srv/share/etc")
    h.assert_eq[String](
      Path.clean("//srv/share/../foo"), "//srv/share/foo")
    h.assert_eq[String](
      Path.clean("//srv/share/.."), "//srv/share/")

    // Multiple components above a volume backtrack correctly, then stop
    h.assert_eq[String](
      Path.clean("//a/b/c/../../../etc"), "//a/b/etc")
    h.assert_eq[String](
      Path.clean("//a/b/c/d/../../../../etc"), "//a/b/etc")

    // Relative paths preserve leading ..
    h.assert_eq[String](Path.clean("../foo"), "../foo")
    h.assert_eq[String](Path.clean("../../foo"), "../../foo")
    h.assert_eq[String](Path.clean("../.."), "../..")

    // Root directory retains its trailing separator
    h.assert_eq[String](Path.clean("//srv/share/"), "//srv/share/")
    // Bare volume without trailing separator stays unchanged
    h.assert_eq[String](Path.clean("//srv/share"), "//srv/share")
    ifdef windows then
      h.assert_eq[String](Path.clean("C:/"), "C:/")
      h.assert_eq[String](Path.clean("C:\\"), "C:/")
    end

    // Incomplete // paths collapse to / (empty share rejected)
    h.assert_eq[String](Path.clean("//"), "/")
    h.assert_eq[String](Path.clean("//usr/"), "/usr")
    h.assert_eq[String](Path.clean("//a"), "/a")

    // Drive-relative paths (C:foo) are not rooted — leading .. is preserved
    ifdef windows then
      h.assert_eq[String](Path.clean("C:../foo"), "C:../foo")
      h.assert_eq[String](Path.clean("C:../../foo"), "C:../../foo")
      h.assert_eq[String](Path.clean("C:foo/../bar"), "C:bar")
      h.assert_eq[String](Path.clean("C:foo/bar/../../baz"), "C:baz")
      h.assert_eq[String](Path.clean("C:foo/.."), "C:")
      h.assert_eq[String](Path.clean("C:"), "C:")
      h.assert_eq[String](Path.clean("C:.."), "C:..")
      h.assert_eq[String](Path.clean("C:foo/bar/../.."), "C:")
      h.assert_eq[String](Path.clean("C:foo/bar/../../../baz"), "C:../baz")
      h.assert_eq[String](Path.clean("C:foo/../../../bar"), "C:../../bar")

      // join calls clean, so drive-relative .. propagates correctly
      h.assert_eq[String](Path.join("C:foo", "../bar"), "C:bar")
    end

    // .. that resolves within a relative path is still removed
    h.assert_eq[String](Path.clean("foo/../bar"), "bar")
    h.assert_eq[String](Path.clean("foo/bar/../../baz"), "baz")

class \nodoc\ iso _TestPathBackslashDirBaseExt is UnitTest
  """
  On Windows, `dir()`, `base()`, and `ext()` accept backslash-separated paths
  from external input. `dir()` returns a cleaned (forward-slash) result.
  """
  fun name(): String => "files/Path.backslash-dir-base-ext"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](Path.dir("C:\\foo\\bar.pony"), "C:/foo")
      h.assert_eq[String](Path.base("C:\\foo\\bar.ext"), "bar.ext")
      h.assert_eq[String](Path.base("C:\\foo\\bar.ext", false), "bar")
      h.assert_eq[String](Path.ext("C:\\foo\\bar.ext"), "ext")
      h.assert_eq[String](Path.ext("C:\\foo\\.hidden"), "hidden")
    end

class \nodoc\ iso _TestPathIsAbs is UnitTest
  fun name(): String => "files/Path.is_abs"

  fun apply(h: TestHelper) =>
    h.assert_true(Path.is_abs("/foo"))
    h.assert_true(Path.is_abs("/"))
    h.assert_false(Path.is_abs("foo"))
    h.assert_false(Path.is_abs(""))
    h.assert_false(Path.is_abs("./foo"))
    h.assert_false(Path.is_abs("../foo"))

    h.assert_true(Path.is_abs("//h/s/foo"))

    ifdef windows then
      h.assert_true(Path.is_abs("C:/foo"))
      h.assert_true(Path.is_abs("C:/"))
      h.assert_true(Path.is_abs("C:\\foo"))
      h.assert_true(Path.is_abs("C:\\"))
      h.assert_false(Path.is_abs("C:"))
      h.assert_false(Path.is_abs("C:foo"))

      h.assert_eq[String](Path.join("/base", "C:"), "/base/C:")
    end

class \nodoc\ iso _TestPathAbs is UnitTest
  fun name(): String => "files/Path.abs"

  fun apply(h: TestHelper) =>
    // A plain relative path resolves against the CWD.
    let cwd_path = Path.cwd()
    h.assert_eq[String](Path.abs("foo"), Path.join(cwd_path, "foo"))

    // An already-absolute path is returned cleaned.
    h.assert_eq[String](Path.abs("/a/b/../c"), "/a/c")

    ifdef windows then
      // Drive-relative paths are resolved to absolute paths, not
      // concatenated literally onto the CWD.
      let abs_dr = Path.abs("C:foo")
      h.assert_true(
        Path.is_abs(abs_dr),
        "Path.abs(\"C:foo\") must be absolute, got: " + abs_dr)

      // The result must not contain the drive-relative form as a literal
      // component.
      h.assert_false(
        abs_dr.contains("C:foo"),
        "Path.abs(\"C:foo\") must not contain literal \"C:foo\", got: " +
        abs_dr)

      // A bare drive letter resolves to the CWD on that drive.
      let abs_bare = Path.abs("C:")
      h.assert_true(
        Path.is_abs(abs_bare),
        "Path.abs(\"C:\") must be absolute, got: " + abs_bare)

      let drive = cwd_path.trim(0, 1).upper()

      // When CWD is on C, the bare drive resolves to the CWD itself.
      if drive == "C" then
        h.assert_eq[String](abs_bare, cwd_path)
      end

      // When the CWD is on the same drive, drive-relative resolution
      // matches joining with the CWD.
      let abs_same = Path.abs(drive + ":foo")
      h.assert_eq[String](abs_same, Path.join(cwd_path, "foo"))
    end

class \nodoc\ iso _TestPathJoin is UnitTest
  fun name(): String => "files/Path.join"

  fun apply(h: TestHelper) =>
    let path1 = "//foo/bar///"
    let path2 = "foo/./bar"
    let path3 = "foo/../foo"
    let path4 = "///foo///dir///base.ext"

    let res1 = Path.join(path1, path2)
    let res2 = Path.join(res1, path3)
    let res3 = Path.join(res2, path4)

    h.assert_eq[String](res1, "//foo/bar/foo/bar")
    h.assert_eq[String](res2, "//foo/bar/foo/bar/foo")
    h.assert_eq[String](res3, "/foo/dir/base.ext")

class \nodoc\ iso _TestPathRel is UnitTest
  fun name(): String => "files/Path.rel"

  fun apply(h: TestHelper) ? =>
    let res = Path.rel("foo/bar", "foo/bar/baz")?
    h.assert_eq[String](res, "baz")

    // Same network volume, child path
    let r1 = Path.rel("//h/s", "//h/s/a")?
    h.assert_eq[String](r1, "a")

    // Same network volume, sibling path
    let r2 = Path.rel("//h/s/a", "//h/s/b")?
    h.assert_eq[String](r2, "../b")

    // Same network volume, deeper traversal
    let r3 = Path.rel("//h/s/a/b", "//h/s/c")?
    h.assert_eq[String](r3, "../../c")

    // Same network volume, round-trip
    let r4 = Path.rel("//h/s/x", "//h/s/y/z")?
    h.assert_eq[String](r4, "../y/z")
    h.assert_eq[String](Path.clean(Path.join("//h/s/x", r4)), "//h/s/y/z")

    // Different hosts
    h.assert_error({()? => Path.rel("//a/b/x", "//c/d/y")? })

    // Same host, different shares
    h.assert_error({()? => Path.rel("//h/s1/a", "//h/s2/b")? })

    // Network volume vs no volume
    h.assert_error({()? => Path.rel("//h/s/a", "/b")? })

    // Base of "." — target is already relative to current directory
    let rd1 = Path.rel(".", "a")?
    h.assert_eq[String](rd1, "a")
    h.assert_eq[String](Path.join(".", rd1), "a")

    let rd2 = Path.rel(".", "a/b")?
    h.assert_eq[String](rd2, "a/b")
    h.assert_eq[String](Path.join(".", rd2), "a/b")

    // Base of "" cleans to "."
    let rd3 = Path.rel("", "a")?
    h.assert_eq[String](rd3, "a")

    // Base of "." with ".." in target
    let rd4 = Path.rel(".", "../a")?
    h.assert_eq[String](rd4, "../a")
    h.assert_eq[String](Path.clean(Path.join(".", rd4)), Path.clean("../a"))

    // Base of "." with absolute target
    let rd5 = Path.rel(".", "/a/b")?
    h.assert_eq[String](rd5, "/a/b")
    h.assert_eq[String](Path.join(".", rd5), "/a/b")

    // Non-trivial base that cleans to "."
    let rd6 = Path.rel("foo/..", "a")?
    h.assert_eq[String](rd6, "a")
    h.assert_eq[String](Path.join("foo/..", rd6), "a")

    // Same-form volume round-trip
    let rv4 = Path.rel("//h/s/", "//h/s/")?
    h.assert_eq[String](
      Path.join("//h/s/", rv4), Path.clean("//h/s/"))

    h.assert_eq[String](Path.rel("//h/s", "//h/s/")?, ".")
    h.assert_eq[String](Path.rel("//h/s/", "//h/s")?, ".")

    // An absolute and a relative path have nothing in common to start from.
    ifdef not windows then
      for (to, target) in
        [ ("a", "/b"); ("/a", "b"); ("a/b", "/"); ("/", "a"); ("/", "")
          ("/a", "."); ("a", "/a"); ("/a", "a"); ("..", "/a"); ("/a", "..")
        ].values()
      do
        h.assert_error({()? => Path.rel(to, target)? }, to + " " + target)
      end
    end

    h.assert_eq[String](Path.rel("/", "/a")?, "a")
    h.assert_eq[String](Path.rel("/", "/")?, ".")

    // Non-volume trailing slashes: clean strips them, so the
    // clean(target) contract applies to any path with a trailing slash.
    let rt1 = Path.rel("foo", "foo/bar/")?
    h.assert_eq[String](
      Path.join("foo", rt1), Path.clean("foo/bar/"))

    let rt2 = Path.rel("/a", "/a/b/")?
    h.assert_eq[String](
      Path.join("/a", rt2), Path.clean("/a/b/"))

    ifdef windows then
      // Same-drive drive-relative paths produce a meaningful result.
      let cwd_path = Path.cwd()
      let drive = cwd_path.trim(0, 1).upper()

      // rel from the CWD drive-relative to an absolute path on same drive
      let rdr1 = Path.rel(drive + ":", cwd_path + "/sub")?
      h.assert_eq[String](rdr1, "sub")

      // Different drives must error.
      h.assert_error({()? => Path.rel("C:foo", "D:bar")? })

      // Paths that differ as text but are the same after abs().
      h.assert_eq[String](".", Path.rel("sub", Path.join(cwd_path, "sub"))?)
      h.assert_eq[String](".", Path.rel(drive + ":", cwd_path)?)
    end

class \nodoc\ iso _TestPathSplit is UnitTest
  fun name(): String => "files/Path.split"

  fun apply(h: TestHelper) =>
    // Multi-component absolute path
    var r = Path.split("/foo/bar/dir/")
    h.assert_eq[String](r._1, "/foo/bar/dir")
    h.assert_eq[String](r._2, "")

    r = Path.split("/foo/bar/dir")
    h.assert_eq[String](r._1, "/foo/bar")
    h.assert_eq[String](r._2, "dir")

    r = Path.split("/foo/bar")
    h.assert_eq[String](r._1, "/foo")
    h.assert_eq[String](r._2, "bar")

    r = Path.split("/foo")
    h.assert_eq[String](r._1, "/")
    h.assert_eq[String](r._2, "foo")

    // Root
    r = Path.split("/")
    h.assert_eq[String](r._1, "/")
    h.assert_eq[String](r._2, "")

    // Relative paths
    r = Path.split("foo/bar")
    h.assert_eq[String](r._1, "foo")
    h.assert_eq[String](r._2, "bar")

    r = Path.split("foo")
    h.assert_eq[String](r._1, "")
    h.assert_eq[String](r._2, "foo")

    // Empty
    r = Path.split("")
    h.assert_eq[String](r._1, "")
    h.assert_eq[String](r._2, "")

    // Network paths
    r = Path.split("//h/s/a")
    h.assert_eq[String](r._1, "//h/s/")
    h.assert_eq[String](r._2, "a")

    r = Path.split("//h/s")
    h.assert_eq[String](r._1, "//h/s")
    h.assert_eq[String](r._2, "")

    // join(head, tail) round-trips
    let paths: Array[String] val =
      [
        "/a"; "/"; "/a/b"; "a"; "a/b"; "//h/s/a"; "//h/s/"; "//h/s"; ""
      ]
    for p in paths.values() do
      (let head, let tail) = Path.split(p)
      h.assert_eq[String](Path.join(head, tail), Path.clean(p))
    end

    ifdef windows then
      let bs = Path.split("C:\\foo\\bar")
      h.assert_eq[String](bs._1, "C:/foo")
      h.assert_eq[String](bs._2, "bar")

      // Drive-root round-trip
      (let dh, let dt) = Path.split("C:/a")
      h.assert_eq[String](dh, "C:/")
      h.assert_eq[String](dt, "a")
      h.assert_eq[String](Path.join(dh, dt), "C:/a")
    end

class \nodoc\ iso _TestPathDir is UnitTest
  fun name(): String => "files/Path.dir"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](Path.dir("/foo/bar/dir/base.ext"), "/foo/bar/dir")
    h.assert_eq[String](Path.dir("/foo/bar/dir/"), "/foo/bar/dir")
    h.assert_eq[String](Path.dir("/a"), "/")
    h.assert_eq[String](Path.dir("/"), "/")
    h.assert_eq[String](Path.dir("//h/s/a"), "//h/s/")
    h.assert_eq[String](Path.dir("//h/s"), "//h/s")

class \nodoc\ iso _TestPathBase is UnitTest
  fun name(): String => "files/Path.base"

  fun apply(h: TestHelper) =>
    let p1 = "/dir/base.ext"
    let p2 = "/dir/"

    h.assert_eq[String](Path.base(p1), "base.ext")
    h.assert_eq[String](Path.base(p1, false), "base")
    h.assert_eq[String](Path.base(p2), "")

class \nodoc\ iso _TestPathExt is UnitTest
  fun name(): String => "files/Path.ext"

  fun apply(h: TestHelper) =>
    let res1 = Path.ext("/dir/base.ext")
    let res2 = Path.ext("/dir/base.ext/")

    h.assert_eq[String](res1, "ext")
    h.assert_eq[String](res2, "")

class \nodoc\ iso _TestPathVolume is UnitTest
  fun name(): String => "files/Path.volume"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](Path.volume("C:/foo"), "C:")
      h.assert_eq[String](Path.volume("C:\\foo"), "C:")
      h.assert_eq[String](Path.volume("/foo"), "")
      h.assert_eq[String](Path.volume("//foo/bar"), "//foo/bar")
      h.assert_eq[String](Path.volume("\\\\server\\share"), "\\\\server\\share")
      h.assert_eq[String](Path.volume("\\\\server\\share\\dir"), "\\\\server\\share")
      h.assert_eq[String](Path.volume("\\\\a\\b"), "\\\\a\\b")
      h.assert_eq[String](Path.volume("\\\\a\\b\\c"), "\\\\a\\b")
      h.assert_eq[String](Path.volume("\\\\server/share"), "\\\\server/share")
      h.assert_eq[String](Path.volume("///foo/bar"), "")
    else
      h.assert_eq[String](Path.volume("C:/foo"), "")
      h.assert_eq[String](Path.volume("/foo"), "")
      h.assert_eq[String](Path.volume("//foo/bar"), "//foo/bar")
      h.assert_eq[String](Path.volume("///foo/bar"), "")
    end

class \nodoc\ iso _TestPathVolumeRejectTraversal is UnitTest
  """
  `volume()` rejects `.`, `..`, and empty strings as host or share components
  in a `//host/share` network path.
  """
  fun name(): String => "files/Path.volume-reject-traversal"

  fun apply(h: TestHelper) =>
    // .. as share
    h.assert_eq[String](Path.volume("//usr/.."), "")
    h.assert_eq[String](Path.volume("//usr/../etc"), "")
    // . as host
    h.assert_eq[String](Path.volume("//./share"), "")
    // . as share
    h.assert_eq[String](Path.volume("//host/."), "")
    h.assert_eq[String](Path.volume("//host/./dir"), "")
    // .. as host
    h.assert_eq[String](Path.volume("//../share"), "")
    // empty share (trailing slash after host, nothing after)
    h.assert_eq[String](Path.volume("//host/"), "")
    // valid paths still accepted
    h.assert_eq[String](Path.volume("//host/share"), "//host/share")
    h.assert_eq[String](Path.volume("//host/share/dir"), "//host/share")

class \nodoc\ iso _TestPathNormcase is UnitTest
  fun name(): String => "files/Path.normcase"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](Path.normcase("C:/Foo/BAR"), "c:/foo/bar")
      h.assert_eq[String](Path.normcase("C:\\Foo\\BAR"), "c:\\foo\\bar")
    elseif osx then
      h.assert_eq[String](Path.normcase("/Foo/BAR"), "/foo/bar")
    else
      h.assert_eq[String](Path.normcase("/Foo/BAR"), "/Foo/BAR")
    end

class \nodoc\ iso _TestPathToOs is UnitTest
  fun name(): String => "files/Path.to_os"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](Path.to_os("C:/foo/bar"), "C:\\foo\\bar")
      h.assert_eq[String](Path.to_os("/foo/bar"), "\\foo\\bar")
      h.assert_eq[String](Path.to_os("foo"), "foo")
    else
      h.assert_eq[String](Path.to_os("/foo/bar"), "/foo/bar")
    end

class \nodoc\ iso _TestPathRoot is UnitTest
  fun name(): String => "files/Path.root"

  fun apply(h: TestHelper) =>
    let res1 = Path.abs("/")
    let res2 = Path.abs("/foo/../")
    h.assert_eq[String](res1, "/")
    h.assert_eq[String](res2, "/")

class \nodoc\ iso _TestFileDisposeFlushesAfterEOF is UnitTest
  fun name(): String => "files/File.dispose-flushes-after-eof"

  fun apply(h: TestHelper) ? =>
    let tmp =
      FilePath.mkdtemp(
        FileAuth(h.env.root),
        "tmp.TestFileDisposeFlushesAfterEOF.")?
    try
      let path = tmp.join("data")?
      let file = CreateFile(path) as File
      try
        h.assert_true(file.write("abc"))
        file.seek_start(0)
        file.read(100)
        file.read(100)
        h.assert_is[FileErrNo](FileEOF, file.errno())
        file.queue("XYZ")
      then
        file.dispose()
      end
      h.assert_false(file.valid())

      with reader = OpenFile(path) as File do
        h.assert_eq[String]("abcXYZ", reader.read_string(100))
      end
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileDisposeReadOnlyQueued is UnitTest
  fun name(): String => "files/File.dispose-readonly-queued"

  fun apply(h: TestHelper) ? =>
    let tmp =
      FilePath.mkdtemp(
        FileAuth(h.env.root),
        "tmp.TestFileDisposeReadOnlyQueued.")?
    try
      let path = tmp.join("data")?
      with writer = CreateFile(path) as File do
        h.assert_true(writer.write("abc"))
      end

      let reader = OpenFile(path) as File
      try
        reader.queue("XYZ")
      then
        reader.dispose()
      end
      h.assert_false(reader.valid())
      h.assert_is[FileErrNo](FileOK, reader.errno())

      with verify = OpenFile(path) as File do
        h.assert_eq[String]("abc", verify.read_string(100))
      end
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileDisposeFlushesAfterPriorError is UnitTest
  fun name(): String => "files/File.dispose-flushes-after-prior-error"

  fun apply(h: TestHelper) ? =>
    let tmp =
      FilePath.mkdtemp(
        FileAuth(h.env.root),
        "tmp.TestFileDisposeFlushesAfterPriorError.")?
    try
      let path = tmp.join("data")?
      let file = CreateFile(path) as File
      try
        h.assert_true(file.write("abc"))
        file.seek_start(0)
        file.seek(-1)
        h.assert_is[FileErrNo](FileError, file.errno())
        h.assert_true(file.valid())
        file.seek_end(0)
        file.queue("XYZ")
      then
        file.dispose()
      end
      h.assert_false(file.valid())

      with reader = OpenFile(path) as File do
        h.assert_eq[String]("abcXYZ", reader.read_string(100))
      end
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileDisposeFlushErrorPreservesErrno is UnitTest
  fun name(): String => "files/File.dispose-flush-error-preserves-errno"

  fun apply(h: TestHelper) ? =>
    ifdef not windows then
      let caps =
        recover val
          FileCaps .> set(FileRead) .> set(FileWrite) .> set(FileSync)
        end
      let path = FilePath(FileAuth(h.env.root), ".", caps)

      var fds1: (I32, I32) = (-1, -1)
      if not h.assert_eq[I32](0, @pipe(addressof fds1)) then return end
      @close(fds1._1)
      let f1 = File._descriptor(fds1._2, path)?
      f1.queue("XYZ")
      f1.dispose()
      h.assert_false(f1.valid())
      h.assert_is[FileErrNo](FileError, f1.errno())

      // Write first so dispose() must sync before closing.
      var fds2: (I32, I32) = (-1, -1)
      if not h.assert_eq[I32](0, @pipe(addressof fds2)) then return end
      var fds2_read_open = true
      try
        let f2 = File._descriptor(fds2._2, path)?
        try
          h.assert_true(f2.write("abc"))
          @close(fds2._1)
          fds2_read_open = false
          f2.queue("XYZ")
        then
          f2.dispose()
        end
        h.assert_false(f2.valid())
        h.assert_is[FileErrNo](FileError, f2.errno())
      then
        if fds2_read_open then
          @close(fds2._1)
        end
      end

      var fds3: (I32, I32) = (-1, -1)
      if not h.assert_eq[I32](0, @pipe(addressof fds3)) then return end
      @close(fds3._1)
      let f3 = File._descriptor(fds3._2, path)?
      h.assert_false(f3.write("XYZ"))
      h.assert_false(f3.valid())
      h.assert_is[FileErrNo](FileError, f3.errno())
      f3.dispose()
      h.assert_is[FileErrNo](FileError, f3.errno())
    end

class \nodoc\ iso _TestFileSync is UnitTest
  """
  A sync that succeeds leaves `errno()` as it is, and so does `dispose`, which
  syncs what was written.
  """
  fun name(): String => "files/File.sync"

  fun apply(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.sync")?
    try
      let file = File(tmp.join("file")?)
      h.assert_true(file.write("sync"))
      file.sync()
      h.assert_is[FileErrNo](FileOK, file.errno(), "sync")
      file.clear_errno()
      h.assert_true(file.write("datasync"))
      file.datasync()
      h.assert_is[FileErrNo](FileOK, file.errno(), "datasync")
      file.clear_errno()
      h.assert_true(file.write("dispose"))
      file.dispose()
      h.assert_is[FileErrNo](FileOK, file.errno(), "dispose")

      let file' = File(tmp.join("file")?)
      file'.seek_end(0)
      file'.read(1)
      h.assert_is[FileErrNo](FileEOF, file'.errno(), "read")
      file'.sync()
      h.assert_is[FileErrNo](FileEOF, file'.errno(), "sync at the end")
      file'.datasync()
      h.assert_is[FileErrNo](FileEOF, file'.errno(), "datasync at the end")
      file'.dispose()
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileSyncError is UnitTest
  """
  A sync that fails sets `errno()`. Windows can't sync a file that is open only
  for reading, and the other platforms can't sync a pipe.
  """
  fun name(): String => "files/File.sync-error"

  fun apply(h: TestHelper) ? =>
    ifdef windows then
      let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.sync-error")?
      try
        let path = tmp.join("file")?
        File(path).dispose()
        with file = OpenFile(path) as File do
          file.sync()
          h.assert_is[FileErrNo](FileError, file.errno(), "sync")
          file.clear_errno()
          file.datasync()
          h.assert_is[FileErrNo](FileError, file.errno(), "datasync")
        end
      then
        h.assert_true(tmp.remove())
      end
    else
      var fds: (I32, I32) = (-1, -1)
      if not h.assert_eq[I32](0, @pipe(addressof fds)) then return end
      try
        let path = FilePath(FileAuth(h.env.root), ".")
        let file = File._descriptor(fds._2, path)?
        file.sync()
        h.assert_is[FileErrNo](FileError, file.errno(), "sync")
        file.clear_errno()
        file.datasync()
        h.assert_is[FileErrNo](FileError, file.errno(), "datasync")
        file.clear_errno()
        h.assert_true(file.write("dispose"))
        h.assert_is[FileErrNo](FileOK, file.errno(), "write")
        file.dispose()
        h.assert_is[FileErrNo](FileError, file.errno(), "dispose")
      then
        @close(fds._1)
      end
    end

class \nodoc\ iso _TestFileEOF is UnitTest
  fun name(): String => "files/File.eof-error"

  fun apply(h: TestHelper) =>
    let path = "tmp.eof"
    let filepath = FilePath(FileAuth(h.env.root), path)
    with file = File(filepath) do
      file.write("foobar")
      file.sync()
      file.seek_start(0)
      let line1 = file.read_string(6)
      h.assert_eq[String]("foobar", consume line1)

      let line2 = file.read_string(1)
      h.assert_eq[USize](line2.size(), 0, "Read beyond EOF without error!")
      h.assert_true(file.errno() is FileEOF)
    end
    filepath.remove()

class \nodoc\ iso _TestFileReadStringSmall is UnitTest
  fun name(): String => "files/File.read_string-small"

  fun apply(h: TestHelper) =>
    let path = "tmp.read_string_small"
    let filepath = FilePath(FileAuth(h.env.root), path)
    with file = File(filepath) do
      // 40 bytes, larger than the allocator's 32-byte minimum block.
      file.write("0123456789012345678901234567890123456789")
      file.sync()
      file.seek_start(0)
      // read_string(5) must return exactly 5 bytes, not the buffer's capacity.
      let chunk = file.read_string(5)
      h.assert_eq[USize](5, chunk.size())
      h.assert_eq[String]("01234", consume chunk)
    end
    filepath.remove()

class \nodoc\ iso _TestFileCreate is UnitTest
  fun name(): String => "files/File.create"

  fun apply(h: TestHelper) =>
    try
      let path = "tmp.create"
      let filepath = FilePath(FileAuth(h.env.root), path)
      with file = CreateFile(filepath) as File do
        file.print("foobar")
      end
      with file2 = CreateFile(filepath) as File do
        h.assert_eq[String]("foobar", "".join(file2.lines()))
      end
      filepath.remove()
    else
      h.fail("Unhandled error!")
    end

class \nodoc\ iso _TestFileCreateExistsNotWriteable is _NonRootTest
  fun name(): String => "files/File.create-exists-not-writeable"

  fun apply_as_non_root(h: TestHelper) ? =>
    let content = "unwriteable"
    let path = "tmp.create-not-writeable"
    let filepath = FilePath(FileAuth(h.env.root), path)
    let mode: FileMode ref = FileMode .> private()
    mode.owner_read = true
    mode.owner_write = false

    // preparing the non-writable, but readable file
    with file = CreateFile(filepath) as File do
      file.write(content)
    end

    h.assert_true(filepath.chmod(mode))

    with file2 = File(filepath) do
      h.assert_false(file2.valid())
      h.assert_is[FileErrNo](file2.errno(), FilePermissionDenied)

      let line = file2.read(6)
      h.assert_eq[USize](0, line.size(), "read on invalid file succeeded")
    end

    mode.owner_write = true
    h.assert_true(filepath.chmod(mode))
    filepath.remove()

class \nodoc\ iso _TestFileCreateDirNotWriteable is _NonRootTest
  fun name(): String => "files/File.create-dir-not-writeable"

  fun apply_as_non_root(h: TestHelper) =>
    ifdef not windows then
      try
        let dir_path =
          FilePath.mkdtemp(
            FileAuth(h.env.root),
            "tmp.create-dir-not-writeable")?
        let mode: FileMode ref = FileMode .> private()
        mode.owner_read = true
        mode.owner_write = false
        mode.owner_exec = false
        h.assert_true(dir_path.chmod(mode))

        try
          let file_path = dir_path.join("trycreateme")?
          let file = File(file_path)

          h.assert_false(file.valid())
          h.assert_true(file.writeable)
          h.assert_is[FileErrNo](file.errno(), FilePermissionDenied)
        else
          h.fail("couldn't make a path for the new file")
        then
          mode.owner_write = true
          mode.owner_exec = true
          h.assert_true(dir_path.chmod(mode))
          dir_path.remove()
        end
      else
        h.fail("Unhandled error!")
      end
    end

class \nodoc\ iso _TestFileOpenInDirNotWriteable is UnitTest
  fun name(): String => "files/File.open-dir-not-writeable"

  fun apply(h: TestHelper) =>
    ifdef not windows then
      try
        // make a temporary directory
        let dir_path =
          FilePath.mkdtemp(
            FileAuth(h.env.root),
            "tmp.open-dir-not-writeable")?
        try
          let dir = Directory(dir_path)?

          // create a file (rw)
          let created: File = dir.create_file("created")?
          h.assert_true(created.valid())
          h.assert_true(created.writeable)
          created.dispose()

          // open a file (ro)
          let readonly: File = dir.open_file("created")?
          h.assert_true(readonly.valid())
          h.assert_false(readonly.writeable)
          readonly.dispose()
        else
          h.fail("Unhandled inner error!")
        then
          dir_path.remove()
        end
      else
        h.fail("Unhandled error!")
      end
    end

class \nodoc\ iso _TestFileCreatePreservesWithoutFileStat is UnitTest
  """
  `File.create` keeps an existing file's contents when its `FilePath` lacks
  `FileStat`, so `FilePath.exists()` returns false.
  """
  fun name(): String => "files/File.create-preserves-without-filestat"

  fun apply(h: TestHelper) ? =>
    let tmp =
      FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestCreatePreserves.")?
    try
      let file = tmp.join("keep.txt")?
      with f = CreateFile(file) as File do
        f.write("keep")
      end

      let no_stat = recover val FileCaps .> all() .> unset(FileStat) end
      with f = File(FilePath(FileAuth(h.env.root), file.path, no_stat)) do
        h.assert_true(f.valid())
        h.assert_is[FileErrNo](FileOK, f.errno())
      end

      with f = OpenFile(file) as File do
        h.assert_eq[String]("keep", f.read_string(4))
      end
    else
      h.fail("Unhandled error in File.create-preserves-without-filestat")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileCreateWithoutCreateCap is UnitTest
  """
  Without `FileCreate`, `File.create` opens an existing file normally, even
  when the `FilePath` also lacks `FileStat`, and doesn't create a missing
  one.
  """
  fun name(): String => "files/File.create-without-create-cap"

  fun apply(h: TestHelper) ? =>
    let tmp =
      FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestCreateNoCreateCap.")?
    try
      let file = tmp.join("exists.txt")?
      with f = CreateFile(file) as File do
        f.write("keep")
      end

      let caps =
        recover val
          FileCaps .> all() .> unset(FileStat) .> unset(FileCreate)
        end
      with f = File(FilePath(FileAuth(h.env.root), file.path, caps)) do
        h.assert_true(f.valid())
        h.assert_is[FileErrNo](FileOK, f.errno())
        h.assert_eq[String]("keep", f.read_string(4))
      end

      let missing = tmp.join("missing.txt")?
      with f = File(FilePath(FileAuth(h.env.root), missing.path, caps)) do
        h.assert_false(f.valid())
        h.assert_is[FileErrNo](FileError, f.errno())
      end
      h.assert_false(missing.exists())
    else
      h.fail("Unhandled error in File.create-without-create-cap")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileCreateMode is UnitTest
  """
  `File.create` and `Directory.create_file` give a new file read/write for
  everyone, less the umask. With a umask of 0, group and others can write.
  """
  fun name(): String => "files/File.create-mode"

  fun apply(h: TestHelper) =>
    ifdef posix then
      try
        let tmp =
          FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestFileCreateMode.")?
        try
          let by_file = tmp.join("by_file")?
          // The umask is process-wide, so keep the window to the two creates.
          let old = @umask(0)
          try
            with f = File(by_file) do h.assert_true(f.valid()) end
            with dir = Directory(tmp)? do
              let cf: File = dir.create_file("by_dir")?
              with f = cf do h.assert_true(f.valid()) end
            end
          then
            @umask(old)
          end

          for p in [by_file; tmp.join("by_dir")?].values() do
            let mode = FileInfo(p)?.mode
            h.assert_true(mode.owner_read and mode.owner_write, p.path)
            h.assert_true(mode.group_read and mode.group_write, p.path)
            h.assert_true(mode.any_read and mode.any_write, p.path)
            h.assert_false(
              mode.owner_exec or mode.group_exec or mode.any_exec, p.path)
          end
        else
          h.fail("Unhandled error in File.create-mode")
        then
          h.assert_true(tmp.remove())
        end
      else
        h.fail("Failed to create temp dir in File.create-mode")
      end
    end

class \nodoc\ iso _TestFileCreateMissingCaps is UnitTest
  fun name(): String => "files/File.create-missing-caps"

  fun apply(h: TestHelper) =>
    let no_create_caps = FileCaps .> all() .> unset(FileCreate)
    let no_read_caps = FileCaps .> all() .> unset(FileWrite)
    let no_write_caps = FileCaps .> all() .> unset(FileRead)

    let file_path1 =
      FilePath(
        FileAuth(h.env.root),
        "tmp.create-missing-caps1",
        consume no_create_caps)
    let file1 = File(file_path1)
    h.assert_false(file1.valid())
    h.assert_is[FileErrNo](file1.errno(), FileError)

    let file_path2 =
      FilePath(
        FileAuth(h.env.root),
        "tmp.create-missing-caps2",
        consume no_read_caps)
    let file2 = File(file_path2)
    h.assert_false(file2.valid())
    h.assert_is[FileErrNo](file2.errno(), FileError)

    let file_path3 =
      FilePath(
        FileAuth(h.env.root),
        "tmp.create-missing-caps3",
        consume no_write_caps)
    let file3 = File(file_path3)
    h.assert_false(file3.valid())
    h.assert_is[FileErrNo](file3.errno(), FileError)

class \nodoc\ iso _TestFileOpen is UnitTest
  fun name(): String => "files/File.open"

  fun apply(h: TestHelper) =>
    try
      let path = "tmp.open"
      let filepath = FilePath(FileAuth(h.env.root), path)
      with file = CreateFile(filepath) as File do
        file.print("foobar")
      end
      try
        let file2 = OpenFile(filepath) as File
        h.assert_eq[String]("foobar", "".join(file2.lines()))
        h.assert_true(file2.valid())
        h.assert_false(file2.writeable)
        file2.dispose()
      else
        h.fail("Failed read on opened file!")
      end
      filepath.remove()
    else
      h.fail("Unhandled error!")
    end

class \nodoc\ iso _TestFileNotInherited is UnitTest
  """
  A file from `File.create` or `File.open` is close-on-exec (POSIX) or not
  inheritable (Windows), so a child process started outside `StartProcess`
  doesn't get it.
  """
  fun name(): String => "files/File.not-inherited"

  fun apply(h: TestHelper) =>
    let filepath = FilePath(FileAuth(h.env.root), "tmp.not-inherited")
    let created = File.create(filepath)
    _check(h, created, "File.create")
    created.dispose()
    let opened = File.open(filepath)
    _check(h, opened, "File.open")
    opened.dispose()
    filepath.remove()

  fun _check(h: TestHelper, file: File, how: String) =>
    let fd = file._os_descriptor()
    if not h.assert_true(fd >= 0, how + " didn't open the file") then
      return
    end

    ifdef posix then
      let flags = @fcntl(fd.u32(), _FGETFD())
      if h.assert_true(flags >= 0, how + ": fcntl(F_GETFD) failed") then
        h.assert_true(
          (flags and _FDCLOEXEC()) != 0,
          how + " isn't close-on-exec")
      end
    elseif windows then
      let handle = @_get_osfhandle(fd).usize()
      if h.assert_true(
        handle != USize.max_value(),
        how + ": _get_osfhandle failed")
      then
        var flags: U32 = 0
        if h.assert_true(
          @GetHandleInformation(handle, addressof flags),
          how + ": GetHandleInformation failed")
        then
          h.assert_true(
            (flags and _HANDLEFLAGINHERIT()) == 0,
            how + " is inheritable")
        end
      end
    end

primitive \nodoc\ _FGETFD
  fun apply(): I32 => 1

primitive \nodoc\ _OWRONLY
  fun apply(): I32 => 1

primitive \nodoc\ _FDCLOEXEC
  fun apply(): I32 => 1

primitive \nodoc\ _HANDLEFLAGINHERIT
  fun apply(): U32 => 1

class \nodoc\ iso _TestFileReadLen is UnitTest
  fun name(): String => "files/File._read_len"

  fun apply(h: TestHelper) =>
    let no_caps = recover val FileCaps end
    let file = File(FilePath(FileAuth(h.env.root), ".", no_caps))
    let limit: USize =
      ifdef windows or osx then
        I32.max_value().usize()
      else
        ISize.max_value().usize()
      end
    h.assert_eq[USize](0, file._read_len(0))
    h.assert_eq[USize](10, file._read_len(10))
    h.assert_eq[USize](limit - 1, file._read_len(limit - 1))
    h.assert_eq[USize](limit, file._read_len(limit))
    h.assert_eq[USize](limit, file._read_len(limit + 1))
    h.assert_eq[USize](limit, file._read_len(USize.max_value()))
    let above_i32 = I32.max_value().usize() + 1
    if limit >= above_i32 then
      h.assert_eq[USize](above_i32, file._read_len(above_i32))
    end

class \nodoc\ iso _TestFileReadNotOpen is UnitTest
  fun name(): String => "files/File.read-not-open"

  fun apply(h: TestHelper) ? =>
    let no_caps = recover val FileCaps end
    let unopened = File(FilePath(FileAuth(h.env.root), ".", no_caps))
    h.assert_false(unopened.valid())
    h.assert_is[FileErrNo](FileError, unopened.errno())
    h.assert_eq[USize](0, unopened.read(10).size())
    h.assert_is[FileErrNo](FileError, unopened.errno())
    h.assert_eq[String]("", unopened.read_string(10))
    h.assert_is[FileErrNo](FileError, unopened.errno())

    let tmp =
      FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestFileReadNotOpen.")?
    try
      let path = tmp.join("data")?
      let file = CreateFile(path) as File
      file.dispose()
      h.assert_false(file.valid())
      h.assert_is[FileErrNo](FileOK, file.errno())
      h.assert_eq[USize](0, file.read(10).size())
      h.assert_is[FileErrNo](FileOK, file.errno())
      h.assert_eq[String]("", file.read_string(10))
      h.assert_is[FileErrNo](FileOK, file.errno())
    else
      h.fail("Unhandled error in File.read-not-open")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileReadZero is UnitTest
  fun name(): String => "files/File.read-zero"

  fun apply(h: TestHelper) ? =>
    let no_caps = recover val FileCaps end
    let unopened = File(FilePath(FileAuth(h.env.root), ".", no_caps))
    h.assert_false(unopened.valid())
    h.assert_is[FileErrNo](FileError, unopened.errno())
    h.assert_eq[USize](0, unopened.read(0).size())
    h.assert_is[FileErrNo](FileError, unopened.errno())
    h.assert_eq[String]("", unopened.read_string(0))
    h.assert_is[FileErrNo](FileError, unopened.errno())

    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestFileReadZero.")?
    try
      let path = tmp.join("data")?
      with writer = CreateFile(path) as File do
        h.assert_true(writer.write("hello\nworld\n"))
      end

      with file = OpenFile(path) as File do
        h.assert_is[FileErrNo](FileOK, file.errno())
        h.assert_eq[USize](0, file.read(0).size())
        h.assert_is[FileErrNo](FileOK, file.errno())
        h.assert_eq[USize](0, file.position())

        h.assert_eq[String]("", file.read_string(0))
        h.assert_is[FileErrNo](FileOK, file.errno())
        h.assert_eq[USize](0, file.position())

        h.assert_eq[String]("hello\n", String.from_array(file.read(6)))
        h.assert_is[FileErrNo](FileOK, file.errno())
        h.assert_eq[String]("world\n", file.read_string(6))
        h.assert_is[FileErrNo](FileOK, file.errno())

        h.assert_eq[USize](0, file.read(0).size())
        h.assert_is[FileErrNo](FileOK, file.errno())
        h.assert_eq[String]("", file.read_string(0))
        h.assert_is[FileErrNo](FileOK, file.errno())

        h.assert_eq[USize](0, file.read(1).size())
        h.assert_is[FileErrNo](FileEOF, file.errno())
        h.assert_eq[USize](0, file.read(0).size())
        h.assert_is[FileErrNo](FileEOF, file.errno())
        h.assert_eq[String]("", file.read_string(0))
        h.assert_is[FileErrNo](FileEOF, file.errno())
      end

      ifdef posix then
        let caps = recover val FileCaps .> set(FileRead) end
        let read_path = FilePath.from(tmp, "data", caps)?
        let fd =
          @open(read_path.path.cstring(), _OWRONLY() or @ponyint_o_cloexec())
        if h.assert_true(fd >= 0, "open(O_WRONLY) failed") then
          let wronly = File._descriptor(fd, read_path)?
          try
            h.assert_is[FileErrNo](FileOK, wronly.errno())
            h.assert_eq[USize](0, wronly.read(0).size())
            h.assert_is[FileErrNo](FileOK, wronly.errno())
            h.assert_eq[String]("", wronly.read_string(0))
            h.assert_is[FileErrNo](FileOK, wronly.errno())

            h.assert_eq[USize](0, wronly.read(1).size())
            h.assert_is[FileErrNo](FileBadFileNumber, wronly.errno())
            h.assert_eq[USize](0, wronly.read(0).size())
            h.assert_is[FileErrNo](FileBadFileNumber, wronly.errno())
            h.assert_eq[String]("", wronly.read_string(0))
            h.assert_is[FileErrNo](FileBadFileNumber, wronly.errno())
          then
            wronly.dispose()
          end
        end
      end

      let closed = OpenFile(path) as File
      closed.dispose()
      h.assert_false(closed.valid())
      h.assert_is[FileErrNo](FileOK, closed.errno())
      h.assert_eq[USize](0, closed.read(0).size())
      h.assert_is[FileErrNo](FileOK, closed.errno())
      h.assert_eq[String]("", closed.read_string(0))
      h.assert_is[FileErrNo](FileOK, closed.errno())
    else
      h.fail("Unhandled error in File.read-zero")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFilePositionAndSize is UnitTest
  fun name(): String => "files/File.position-and-size"

  fun apply(h: TestHelper) ? =>
    let no_caps = recover val FileCaps end
    let unopened = File(FilePath(FileAuth(h.env.root), ".", no_caps))
    h.assert_false(unopened.valid())
    h.assert_is[FileErrNo](FileError, unopened.errno())
    h.assert_eq[USize](0, unopened.position())
    h.assert_is[FileErrNo](FileError, unopened.errno())
    h.assert_eq[USize](0, unopened.size())
    h.assert_is[FileErrNo](FileError, unopened.errno())

    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestFilePosAndSize.")?
    try
      let data_path = tmp.join("data")?
      with writer = CreateFile(data_path) as File do
        h.assert_true(writer.write("hello\nworld\n"))
      end

      with file = OpenFile(data_path) as File do
        h.assert_eq[USize](0, file.position())
        h.assert_eq[USize](12, file.size())
        h.assert_eq[USize](0, file.position())
        h.assert_is[FileErrNo](FileOK, file.errno())

        file.seek_start(5)
        h.assert_eq[USize](5, file.position())
        h.assert_eq[USize](12, file.size())
        h.assert_eq[USize](5, file.position())
        h.assert_is[FileErrNo](FileOK, file.errno())
        h.assert_eq[String]("\nworld\n", file.read_string(7))
      end

      let empty_path = tmp.join("empty")?
      with writer = CreateFile(empty_path) as File do
        None
      end
      with empty = OpenFile(empty_path) as File do
        h.assert_eq[USize](0, empty.position())
        h.assert_eq[USize](0, empty.size())
        h.assert_is[FileErrNo](FileOK, empty.errno())
      end

      let closed = OpenFile(data_path) as File
      closed.dispose()
      h.assert_false(closed.valid())
      h.assert_is[FileErrNo](FileOK, closed.errno())
      h.assert_eq[USize](0, closed.position())
      h.assert_is[FileErrNo](FileOK, closed.errno())
      h.assert_eq[USize](0, closed.size())
      h.assert_is[FileErrNo](FileOK, closed.errno())
    else
      h.fail("Unhandled error in File.position-and-size")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFilePositionAndSizeError is UnitTest
  fun name(): String => "files/File.position-and-size-error"

  fun apply(h: TestHelper) =>
    ifdef posix then
      let caps = recover val FileCaps .> set(FileRead) .> set(FileSeek) end
      let path = FilePath(FileAuth(h.env.root), ".", caps)
      var fds: (I32, I32) = (-1, -1)
      if not h.assert_eq[I32](0, @pipe(addressof fds)) then return end
      try
        with file = File._descriptor(fds._1, path)? do
          h.assert_is[FileErrNo](FileOK, file.errno())
          h.assert_eq[USize](0, file.position())
          h.assert_is[FileErrNo](FileError, file.errno())

          file.clear_errno()
          h.assert_eq[USize](0, file.size())
          h.assert_is[FileErrNo](FileError, file.errno())
        end
      else
        h.fail("couldn't create File from pipe read descriptor")
      then
        @close(fds._2)
      end
    end

class \nodoc\ iso _TestFileReadError is UnitTest
  fun name(): String => "files/File.read-error"

  fun apply(h: TestHelper) =>
    ifdef posix then
      let caps = recover val FileCaps .> set(FileRead) end
      let path = FilePath(FileAuth(h.env.root), ".", caps)
      var fds: (I32, I32) = (-1, -1)
      if not h.assert_eq[I32](0, @pipe(addressof fds)) then return end
      try
        if @fcntl(fds._1.u32(), _FSETFL(), @ponyint_o_nonblock()) < 0 then
          @close(fds._1)
          h.fail("fcntl(F_SETFL, O_NONBLOCK) failed")
          return
        end
        let file = File._descriptor(fds._1, path)?
        try
          let bytes = file.read(10)
          h.assert_eq[USize](0, bytes.size())
          h.assert_is[FileErrNo](FileError, file.errno())

          file.clear_errno()
          let str = file.read_string(10)
          h.assert_eq[USize](0, str.size())
          h.assert_eq[String]("", consume str)
          h.assert_is[FileErrNo](FileError, file.errno())
        then
          file.dispose()
        end
      else
        h.fail("couldn't create File from pipe read descriptor")
      then
        @close(fds._2)
      end
    end

class \nodoc\ iso _TestFileLinesReadError is UnitTest
  fun name(): String => "files/FileLines.read-error"

  fun apply(h: TestHelper) =>
    ifdef posix then
      try
        let tmp =
          FilePath.mkdtemp(
            FileAuth(h.env.root),
            "tmp.TestFileLinesReadError.")?
        try
          let data_path = tmp.join("data")?
          with writer = CreateFile(data_path) as File do
            h.assert_true(writer.write("line1\n"))
          end

          let caps = recover val FileCaps .> set(FileRead) .> set(FileSeek) end
          let read_path = FilePath.from(tmp, "data", caps)?
          let fd =
            @open(read_path.path.cstring(), _OWRONLY() or @ponyint_o_cloexec())
          if not h.assert_true(fd >= 0, "open(O_WRONLY) failed") then
            return
          end

          let file = File._descriptor(fd, read_path)?
          try
            h.assert_is[FileErrNo](FileOK, file.errno())
            let lines = FileLines(file)
            var count: USize = 0
            for _ in lines do
              count = count + 1
              break
            end
            h.assert_eq[USize](0, count)
            h.assert_false(lines.has_next())
            h.assert_is[FileErrNo](FileBadFileNumber, file.errno())
          then
            file.dispose()
          end
        else
          h.fail("Unhandled error in FileLines.read-error")
        then
          h.assert_true(tmp.remove())
        end
      else
        h.fail("couldn't create temp directory")
      end
    end

class \nodoc\ iso _TestFileLinesZeroMinReadSize is UnitTest
  fun name(): String => "files/FileLines.zero-min-read-size"

  fun apply(h: TestHelper) ? =>
    let tmp =
      FilePath.mkdtemp(
        FileAuth(h.env.root),
        "tmp.TestFileLinesZeroMinReadSize.")?
    try
      let lf_path = tmp.join("lf")?
      with writer = CreateFile(lf_path) as File do
        h.assert_true(writer.write("hello\nworld\n"))
      end
      with file = OpenFile(lf_path) as File do
        let lines = FileLines(file, 0)
        let got = Array[String]
        for line in lines do
          got.push(consume line)
        end
        h.assert_array_eq[String](["hello"; "world"], got)
        h.assert_eq[USize](12, file.position())
        h.assert_false(lines.has_next())
      end

      let crlf_path = tmp.join("crlf")?
      with writer = CreateFile(crlf_path) as File do
        h.assert_true(writer.write("hello\r\nworld"))
      end
      with file = OpenFile(crlf_path) as File do
        let lines = FileLines(file, 0)
        let got = Array[String]
        for line in lines do
          got.push(consume line)
        end
        h.assert_array_eq[String](["hello"; "world"], got)
        h.assert_eq[USize](12, file.position())
        h.assert_false(lines.has_next())
      end

      let empty_path = tmp.join("empty")?
      with writer = CreateFile(empty_path) as File do
        None
      end
      with file = OpenFile(empty_path) as File do
        let lines = FileLines(file, 0)
        var count: USize = 0
        for _ in lines do
          count = count + 1
        end
        h.assert_eq[USize](0, count)
        h.assert_false(lines.has_next())
      end
    else
      h.fail("Unhandled error in FileLines.zero-min-read-size")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileOpenError is UnitTest
  fun name(): String => "files/File.open-error"

  fun apply(h: TestHelper) =>
    let path = "tmp.openerror"
    let filepath = FilePath(FileAuth(h.env.root), path)
    h.assert_false(filepath.exists())
    let file = OpenFile(filepath)
    h.assert_true(file is FileError)

class _TestFileOpenWrite is UnitTest
  fun name(): String => "files/File.open.write"

  fun apply(h: TestHelper) =>
    try
      let path = "tmp.open-write"
      let filepath = FilePath(FileAuth(h.env.root), path)
      with file = CreateFile(filepath) as File do
        file.print("write on file opened read-only")
      end
      h.assert_true(filepath.exists())
      with opened = File.open(filepath) do
        h.assert_is[FileErrNo](FileOK, opened.errno())
        h.assert_true(opened.valid(), "read-only file not marked as valid")
        h.assert_false(opened.writeable)
        h.assert_false(opened.write("oh, noes!"))
      end
      filepath.remove()
    else
      h.fail("Unhandled error!")
    end

class \nodoc\ iso _TestFileOpenPermissionDenied is _NonRootTest
  fun name(): String => "files/File.open-permission-denied"

  fun apply_as_non_root(h: TestHelper) =>
    ifdef not windows then
        // on windows all files are always writeable
        // with chmod there is no way to make a file not readable
      try
        let filepath = FilePath(FileAuth(h.env.root), "tmp.open-not-readable")
        with file = CreateFile(filepath) as File do
          file.print("unreadable")
        end
        let mode: FileMode ref = FileMode .> private()
        mode.owner_read = false
        mode.owner_write = false
        h.assert_true(filepath.chmod(mode))
        let opened = File.open(filepath)
        h.assert_true(opened.errno() is FilePermissionDenied)
        h.assert_false(opened.valid())
        let read = opened.read(10)
        h.assert_eq[USize](read.size(), 0)

        mode.owner_read = true
        mode.owner_write = true
        filepath.chmod(mode)
        filepath.remove()
      else
        h.fail("Unhandled error!")
      end
    end

class \nodoc\ iso _TestFileLongLine is UnitTest
  fun name(): String => "files/File.longline"

  fun apply(h: TestHelper) =>
    let path = "tmp.longline"
    let filepath = FilePath(FileAuth(h.env.root), path)
    with file = File(filepath) do
      var longline = "foobar"
      for d in Range[USize].till(0, 10) do
        longline = longline + longline
      end
      file.print(longline)
      file.sync()
      file.seek_start(0)
      let line1 = file.read_string(longline.size())
      h.assert_eq[String](longline, consume line1)
    end
    filepath.remove()

class \nodoc\ iso _TestFileWrite is UnitTest
  fun name(): String => "files/File.write"

  fun apply(h: TestHelper) =>
    try
      let path = "tmp.write"
      let filepath = FilePath(FileAuth(h.env.root), path)
      with file = CreateFile(filepath) as File do
        file.write("foobar\n")
      end
      with file2 = CreateFile(filepath) as File do
        let line1 = file2.read_string(8)
        h.assert_eq[String]("foobar\n", consume line1)
      end
      filepath.remove()
    else
      h.fail("Unhandled error!")
    end

class \nodoc\ iso _TestFileWritev is UnitTest
  fun name(): String => "files/File.writev"

  fun apply(h: TestHelper) =>
    try
      let wb: Writer ref = Writer
      let line1 = "foobar\n"
      let line2 = "barfoo\n"
      wb.write(line1)
      wb.write(line2)
      let path = "tmp.writev"
      let filepath = FilePath(FileAuth(h.env.root), path)
      with file = CreateFile(filepath) as File do
        h.assert_true(file.writev(wb.done()))
      end
      with file2 = CreateFile(filepath) as File do
        h.assert_eq[String](
          "foobar barfoo",
          " ".join(file2.lines())
        )
      end
      filepath.remove()
    else
      h.fail("Unhandled error!")
    end

class \nodoc\ iso _TestFileQueue is UnitTest
  fun name(): String => "files/File.queue"

  fun apply(h: TestHelper) =>
    try
      let path = "tmp.queue"
      let filepath = FilePath(FileAuth(h.env.root), path)
      with file = CreateFile(filepath) as File do
        file.queue("foobar\n")
      end
      with file2 = CreateFile(filepath) as File do
        h.assert_eq[String]("foobar", "".join(file2.lines()))
      end
      filepath.remove()
    else
      h.fail("Unhandled error!")
    end

class \nodoc\ iso _TestFileQueuev is UnitTest
  fun name(): String => "files/File.queuev"

  fun apply(h: TestHelper) =>
    try
      let wb: Writer ref = Writer
      let line1 = "foobar\n"
      let line2 = "barfoo\n"
      wb.write(line1)
      wb.write(line2)
      let path = "tmp.queuev"
      let filepath = FilePath(FileAuth(h.env.root), path)
      with file = CreateFile(filepath) as File do
        file.queuev(wb.done())
      end
      with file2 = CreateFile(filepath) as File do
        h.assert_eq[String]("foobar barfoo", " ".join(file2.lines()))
      end
      filepath.remove()
    else
      h.fail("Unhandled error!")
    end

class \nodoc\ iso _TestFileMixedWriteQueue is UnitTest
  fun name(): String => "files/File.mixedwrite"

  fun apply(h: TestHelper) =>
    try
      let wb: Writer ref = Writer
      let line1 = "foobar\n"
      let line2 = "barfoo\n"
      let line3 = "foobar2"
      let line4 = "barfoo2"
      let line5 = "foobar3\n"
      let line6 = "barfoo3\n"
      wb.write(line1)
      wb.write(line2)
      let writev_data = wb.done()
      wb.write(line3)
      wb.write(line4)
      let printv_data = wb.done()
      wb.write(line5)
      wb.write(line6)
      let queuev_data = wb.done()
      let path = "tmp.mixedwrite"
      let filepath = FilePath(FileAuth(h.env.root), path)
      with file = CreateFile(filepath) as File do
        file.print(line3)
        file.queue(line5)
        file.write(line1)
        file.printv(consume printv_data)
        file.queuev(consume queuev_data)
        file.writev(consume writev_data)
      end
      with file2 = CreateFile(filepath) as File do
        h.assert_eq[String](
          "".join(
            [
              line3 + "\n"
              line5
              line1
              line3
              line4 + "\n"
              line5
              line6
              line1
              line2
            ].values()),
          file2.read_string(256))
      end
      filepath.remove()
    else
      h.fail("Unhandled error!")
    end

class \nodoc\ iso _TestFileWindowsWriteSize is UnitTest
  """
  `_WindowsWriteSize` passes counts that fit in an `I32` through unchanged
  and clamps larger ones to `I32.max_value()` instead of wrapping.
  """
  fun name(): String => "files/File._windows_write_size"

  fun apply(h: TestHelper) =>
    let max = I32.max_value()
    h.assert_eq[I32](0, _WindowsWriteSize(0))
    h.assert_eq[I32](5, _WindowsWriteSize(5))
    h.assert_eq[I32](max, _WindowsWriteSize(max.usize()))
    h.assert_eq[I32](max, _WindowsWriteSize(max.usize() + 1))
    h.assert_eq[I32](max, _WindowsWriteSize(USize.max_value()))

class \nodoc\ iso _TestFileWritevLarge is UnitTest
  """
  `writev` with more buffers than one system call takes writes every buffer
  once, in order.
  """
  fun name(): String => "files/File.writevlarge"

  fun apply(h: TestHelper) =>
    try
      let buffer_count: USize = 10 + @pony_os_writev_max().usize()
      // One buffer per line. A `Writer` would join the lines into fewer
      // buffers than one system call takes.
      let data =
        recover val
          let a = Array[ByteSeq](buffer_count)
          var i: USize = 0
          while i < buffer_count do
            a.push(i.string() + "\n")
            i = i + 1
          end
          a
        end
      let path = "tmp.writevlarge"
      let filepath = FilePath(FileAuth(h.env.root), path)
      with file = CreateFile(filepath) as File do
        h.assert_true(file.writev(data))
      end
      with file2 = CreateFile(filepath) as File do
        var count: USize = 0
        for line in file2.lines() do
          h.assert_eq[String](count.string(), consume line)
          count = count + 1
        end
        h.assert_eq[USize](buffer_count, count)
      end
      filepath.remove()
    else
      h.fail("Unhandled error!")
    end

class \nodoc\ iso _TestFileQueueKeepsBufferAlive is UnitTest
  """
  `flush` writes the bytes a buffer held when it was queued, even after the
  caller grows the buffer into new memory and garbage collection runs
  before the flush.
  """
  fun name(): String => "files/File.queue-keeps-buffer-alive"

  fun apply(h: TestHelper) ? =>
    let dir = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestQueueAlive.")?
    let path = FilePath.from(dir, "out")?
    h.long_test(30_000_000_000)
    _QueueKeepsBufferAlive(h, dir, path)

actor \nodoc\ _QueueKeepsBufferAlive
  let _h: TestHelper
  let _dir: FilePath
  let _path: FilePath
  let _file: File
  let _buffer: String ref = String.create(5)
  var _rounds: USize = 0

  new create(h: TestHelper, dir: FilePath, path: FilePath) =>
    _h = h
    _dir = dir
    _path = path
    _file = File.create(path)
    _buffer.append("hello")
    _file.queue(_buffer)
    // Growing past the allocation moves the data to new memory. Only the
    // queued write still refers to the old memory.
    _buffer.append("Z" * 200)
    _churn()

  be _churn() =>
    // Allocate garbage over several behaviours so that garbage collection
    // runs and the allocator reuses the memory it freed.
    var i: USize = 0
    while i < 2000 do
      String.create(5) .> append("QQQQQ")
      i = i + 1
    end
    _rounds = _rounds + 1
    if _rounds < 200 then _churn() else _finish() end

  be _finish() =>
    _h.assert_true(_file.flush())
    _file.dispose()
    try
      with file = OpenFile(_path) as File do
        _h.assert_eq[String]("hello", file.read_string(100))
      end
    else
      _h.fail("couldn't read the file back")
    end
    _dir.remove()
    _h.complete(true)

class \nodoc\ iso _TestFileQueueResumeAfterPartialWrite is UnitTest
  """
  After a partial write, `flush` writes the rest of the queued data from
  where the write stopped. The test records a partial write by hand: the
  first buffer and two bytes of the second are written.
  """
  fun name(): String => "files/File.queue-resume-after-partial-write"

  fun apply(h: TestHelper) ? =>
    let dir = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestQueueResume.")?
    try
      let path = FilePath.from(dir, "out")?
      with file = File.create(path) do
        file.queue("hello")
        file.queue("world")
        file._drop_written(1, 2, 3)?
        h.assert_true(file.flush())
      end
      with file = OpenFile(path) as File do
        h.assert_eq[String]("rld", file.read_string(100))
      end
    else
      h.fail("couldn't write or read the file")
    end
    dir.remove()

class \nodoc\ iso _TestFileFlush is UnitTest
  fun name(): String => "files/File.flush"

  fun apply(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestFileFlush.")?
    try
      let path = tmp.join("flush")?
      with file = CreateFile(path) as File do
        // Flush with no writes succeeds trivially, but does nothing.
        h.assert_true(file.flush())

        file.queue("foobar\n")

        // Without flushing, the file size is still zero.
        with read_file = CreateFile(path) as File do
          h.assert_eq[USize](0, read_file.size())
        end

        h.assert_true(file.flush())

        // Now expect to be able to see the data.
        with read_file = CreateFile(path) as File do
          h.assert_eq[String]("foobar", "".join(read_file.lines()))
        end
      end
    else
      h.fail("Unhandled error!")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestFileReadMore is UnitTest
  fun name(): String => "files/File.read-more"

  fun apply(h: TestHelper) ? =>
    let path = FilePath(FileAuth(h.env.root), "tmp-read-more")
    with file = CreateFile(path) as File do
      h.assert_true(file.write("foobar"))
    end

    with read_file = OpenFile(path) as File do
      let content = read_file.read(10)
      h.assert_eq[USize](6, content.size())
      h.assert_is[FileErrNo](
        read_file.errno(),
        FileOK,
        "File errno is not OK after reading fewer bytes than requested")
      h.assert_eq[USize](0, read_file.read(10).size())
      h.assert_is[FileErrNo](
        read_file.errno(),
        FileEOF,
        "File errno is not EOF after reading past the last byte")
    end
    path.remove()

class \nodoc\ iso _TestFileRemoveReadOnly is UnitTest
  fun name(): String => "files/File.remove-readonly-file"

  fun apply(h: TestHelper) ? =>
    let path = FilePath(FileAuth(h.env.root), "tmp-read-only")
    with file = CreateFile(path) as File do
      None
    end

    let mode: FileMode ref = FileMode
    mode.owner_read = true
    mode.owner_write = false
    mode.group_read = true
    mode.group_write = false
    mode.any_read = true
    mode.any_write = false
    h.assert_true(path.chmod(mode))
    h.assert_true(path.remove())

class \nodoc\ iso _TestDirectorySetTimeAtCaps is UnitTest
  """
  `Directory.set_time_at` and `Directory.touchat` need `FileTime`, not
  `FileChown`.
  """
  fun name(): String => "files/Directory.set-time-at-caps"

  fun apply(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestSetTimeAtCaps.")?
    try
      let file = tmp.join("f.txt")?
      with f = CreateFile(file) as File do
        f.write("x")
      end
      h.assert_true(file.set_time((1_000_000, 0), (1_000_000, 0)))

      let no_time = recover val FileCaps .> all() .> unset(FileTime) end
      with dir = Directory(FilePath(FileAuth(h.env.root), tmp.path, no_time))?
      do
        h.assert_false(
          dir.set_time_at("f.txt", (2_000_000, 0), (2_000_000, 0)),
          "set_time_at must fail without FileTime")
        h.assert_false(
          dir.touchat("f.txt"),
          "touchat must fail without FileTime")
      end
      h.assert_eq[I64](1_000_000, FileInfo(file)?.modified_time._1)

      let no_lookup = recover val FileCaps .> all() .> unset(FileLookup) end
      with dir = Directory(FilePath(FileAuth(h.env.root), tmp.path, no_lookup))?
      do
        h.assert_false(
          dir.set_time_at("f.txt", (2_000_000, 0), (2_000_000, 0)),
          "set_time_at must fail without FileLookup")
      end
      h.assert_eq[I64](1_000_000, FileInfo(file)?.modified_time._1)

      let no_chown = recover val FileCaps .> all() .> unset(FileChown) end
      with dir = Directory(FilePath(FileAuth(h.env.root), tmp.path, no_chown))?
      do
        h.assert_true(
          dir.set_time_at("f.txt", (2_000_000, 0), (2_000_000, 0)),
          "set_time_at must not need FileChown")
        h.assert_eq[I64](2_000_000, FileInfo(file)?.modified_time._1)
        h.assert_true(dir.touchat("f.txt"), "touchat must not need FileChown")
        h.assert_true(FileInfo(file)?.modified_time._1 > 2_000_000)
      end
    else
      h.fail("Unhandled error in Directory.set-time-at-caps")
    then
      h.assert_true(tmp.remove())
    end

class \nodoc\ iso _TestDirectoryReadError is UnitTest
  """
  A failed read is an error. On Linux, this checks a failure before any entry
  and one after an entry. The read fails because a regular file takes the place
  of the directory's descriptor.
  """
  fun name(): String => "files/Directory.entries.read_error"

  fun apply(h: TestHelper) ? =>
    let tmp = FilePath.mkdtemp(FileAuth(h.env.root), "tmp.TestDirReadError.")?

    try
      with f = CreateFile(tmp.join("regular")?) as File do
        h.assert_true(f.write("content"))
      end

      h.assert_array_eq[String](["regular"], _read(h, tmp, false, false)?)

      // On macOS, `fdopendir` already reads the first part of the directory.
      // The directory has to be larger than that part, or there is no read left
      // to fail.
      let long_name: String = "f".mul(200)
      for i in Range[USize].till(0, 200) do
        with f = CreateFile(tmp.join(long_name + i.string())?) as File do
          h.assert_true(f.valid())
        end
      end

      h.assert_eq[USize](201, _read(h, tmp, false, false)?.size())
      h.assert_error(
        {()? => _TestDirectoryReadError._read(h, tmp, true, false)? })

      ifdef linux then
        // On other platforms, the first read can also report the end of the
        // directory. Then there is no second read to fail.
        h.assert_error(
          {()? => _TestDirectoryReadError._read(h, tmp, true, true)? })
      end
    else
      h.fail("couldn't read the directory")
    then
      h.assert_true(tmp.remove())
    end

  fun _read(h: TestHelper, tmp: FilePath, fails: Bool, after_entry: Bool)
    : Array[String] iso^ ?
  =>
    ifdef posix then
      let flags = @ponyint_o_rdonly() or @ponyint_o_cloexec()
      let at = @ponyint_at_fdcwd()
      let dir_fd = @openat(at, tmp.path.cstring(), flags)
      let dir = @ponyint_unix_fdopendir(dir_fd)

      if dir.is_null() then
        @close(dir_fd)
        h.fail("couldn't open the directory")
        error
      end

      if after_entry then
        h.assert_false(@ponyint_unix_readdir(dir).is_null())
      end

      if fails then
        let file_fd =
          @openat(at, Path.join(tmp.path, "regular").cstring(), flags)
        h.assert_eq[I32](dir_fd, @dup2(file_fd, dir_fd))
        @close(file_fd)
      end

      try
        _DirectoryNames(dir)?
      else
        error
      then
        @closedir(dir)
      end
    else
      error
    end

class \nodoc\ iso _TestDirectoryRemoveReadOnly is UnitTest
  fun name(): String => "files/File.remove-readonly-directory"

  fun apply(h: TestHelper) ? =>
    let path = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-read-only-dir")?
    let dir = Directory(path)?
    let mode: FileMode ref = FileMode
    mode.owner_read = true
    mode.owner_write = false
    mode.owner_exec = true
    mode.group_read = true
    mode.group_write = false
    mode.group_exec = true
    mode.any_read = true
    mode.any_write = false
    mode.any_exec = true
    h.assert_true(path.chmod(mode))
    h.assert_true(path.remove())

class \nodoc\ iso _TestFileLinesEmptyFile is UnitTest
  var tmp_dir: (FilePath | None) = None

  fun ref set_up(h: TestHelper) ? =>
    tmp_dir = FilePath.mkdtemp(FileAuth(h.env.root), "empty")?

  fun ref tear_down(h: TestHelper) =>
    try (tmp_dir as FilePath).remove() end

  fun name(): String => "files/FileLines.empty"

  fun ref apply(h: TestHelper) ? =>
    let tmp_file = (tmp_dir as FilePath).join("empty")?
    with file = CreateFile(tmp_file) as File do
      file.write(Array[U8])
    end

    with f = OpenFile(tmp_file) as File do
      let fl = FileLines(f)
      var lines_returned: USize = 0
      for _ in fl do
        lines_returned = lines_returned + 1
      end
      h.assert_eq[USize](
        lines_returned,
        0,
        "FileLines returned a line for an empty file")
    end

class \nodoc\ iso _TestFileLinesSingleLine is UnitTest
  let lines: Array[String] =
    [ as String:
      "a"
      "a\n"
      "a\r\n"
      "abcd"
      "ABCD\n"
      "ABCD\r\n"
      String.from_array(recover val Array[U8].init('a', 255) end)
      String.from_array(recover val Array[U8].init('a', 255) end) + "\n"
      String.from_array(recover val Array[U8].init('a', 255) end) + "\r\n"
      String.from_array(recover val Array[U8].init('b', 256) end)
      String.from_array(recover val Array[U8].init('b', 256) end) + "\n"
      String.from_array(recover val Array[U8].init('b', 256) end) + "\r\n"
      String.from_array(recover val Array[U8].init('c', 257) end)
      String.from_array(recover val Array[U8].init('c', 257) end) + "\n"
      String.from_array(recover val Array[U8].init('c', 257) end) + "\r\n"
      String.from_array(recover val Array[U8].init('d', 100_000) end)
    ]
  var tmp_dir: (FilePath | None) = None

  fun ref set_up(h: TestHelper) ? =>
    tmp_dir = FilePath.mkdtemp(FileAuth(h.env.root), "single-line")?

  fun ref tear_down(h: TestHelper) =>
    try
      (tmp_dir as FilePath).remove()
    end

  fun name(): String => "files/FileLines.single_line"

  fun ref apply(h: TestHelper) ? =>
    var i: USize = 0
    for line in lines.values() do
      let tmp_file = (tmp_dir as FilePath).join("single-line-" + i.string())?
      with file = CreateFile(tmp_file) as File do
        h.assert_true(
          file.write(line),
          "could not write to file: " + tmp_file.path)
      end

      with file = OpenFile(tmp_file) as File do
        let fl = FileLines(file)
        var lines_returned: USize = 0
        for read_line in fl do
          let compare_line =
            if line.contains("\r\n") then
              line.substring(0, line.size().isize() - 2)
            elseif line.contains("\n") then
              line.substring(0, line.size().isize() - 1)
            else
              line
            end
          h.assert_eq[String](consume read_line, compare_line)
          lines_returned = lines_returned + 1
        end
        h.assert_eq[USize](
          lines_returned,
          1,
          "FileLines returned " +
            lines_returned.string() +
            " for single line: '" + line + "'")
        h.assert_eq[USize](
          file.position(),
          line.size(),
          "FileLines advanced the file cursor to " +
            file.position().string() +
            " though the line has " +
            line.size().string() + " bytes.")
      end
      i = i + 1
    end

class \nodoc\ _TestFileLinesMultiLine is UnitTest
  var tmp_dir: (FilePath | None) = None
  let line_endings: Array[String] val = ["\n"; "\r\n"]
  let file_contents: Array[(Array[String] val, USize)] val =
    [
      (["a"; "b"], 2)
      (["a"; ""; "b"], 3)
      (["a"; "b"; ""], 2)
      ([""; "b"; "c"], 3)
      ([""; ""], 1)
      ([""; " "], 2)
      ([""; ""; ""], 2)
      (
        [
          String.from_array(recover val Array[U8].init('a', 254) end)
          String.from_array(recover val Array[U8].init('a', 257) end)
        ], 2)
      (
        [
          String.from_array(recover val Array[U8].init('b', 256) end)
          ""
          String.from_array(recover val Array[U8].init('c', 256) end)
        ], 3)
    ]

  fun ref set_up(h: TestHelper) ? =>
    tmp_dir = FilePath.mkdtemp(FileAuth(h.env.root), "multi-line")?

  fun ref tear_down(h: TestHelper) =>
    try
      (tmp_dir as FilePath).remove()
    end

  fun name(): String => "files/FileLines.multi_line"

  fun ref apply(h: TestHelper) ? =>
    var i: USize = 0
    for lines_and_count in file_contents.values() do
      let lines = lines_and_count._1
      for line_ending in line_endings.values() do
        let tmp_file = (tmp_dir as FilePath).join("multi-line-" + i.string())?
        let content = recover val line_ending.join(lines.values()) end

        with file = CreateFile(tmp_file) as File do
          h.assert_true(
            file.write(content),
            "could not write to file: " + tmp_file.path)
        end

        with file = OpenFile(tmp_file) as File do
          let fl = FileLines(file)
          var lines_returned: USize = 0
          for read_line in fl do
            lines_returned = lines_returned + 1
          end
          let expected_line_count = lines_and_count._2
          h.assert_eq[USize](
            lines_returned,
            expected_line_count,
            "FileLines returned " + lines_returned.string() + " (expected " +
            expected_line_count.string() + ") lines for file
            content:\n----\n" + content + "\n----\n")
        end
        i = i + 1
      end
    end

class \nodoc\ _TestFileLinesMovingCursor is UnitTest
  var tmp_dir: (FilePath | None) = None

  fun ref set_up(h: TestHelper) ? =>
    tmp_dir = FilePath.mkdtemp(FileAuth(h.env.root), "moving-cursor")?

  fun ref tear_down(h: TestHelper) =>
    try
      (tmp_dir as FilePath).remove()
    end

  fun name(): String => "files/FileLines.moving_cursor"

  fun ref apply(h: TestHelper) ? =>
    let tmp_file = (tmp_dir as FilePath).join("moving-cursor")?
    let content = "a\nb\nc\nd"
    with file = CreateFile(tmp_file) as File do
      h.assert_true(
        file.write(content),
        "could not write to file: " + tmp_file.path)
    end

    with file = OpenFile(tmp_file) as File do
      h.assert_eq[USize](file.position(), 0)
      let fl1 = FileLines(file)
      h.assert_eq[String](" ".join(fl1), "a b c d")
      h.assert_eq[USize](file.position(), content.size())

      file.seek_start(2)
      let fl2 = FileLines(file)
      h.assert_eq[String](" ".join(fl2), "b c d")
      h.assert_eq[USize](file.position(), content.size())

      file.seek_start(0)
      let fl3 = FileLines(file)
      file.seek_start(3)
      h.assert_true(fl3.has_next())
      h.assert_eq[String](fl3.next()?, "a")
      h.assert_eq[USize](file.position(), 2)
      file.seek_start(5)
      h.assert_true(fl3.has_next())
      h.assert_eq[String](fl3.next()?, "b")
      h.assert_eq[USize](file.position(), 4)
      file.seek_start(0)
      h.assert_true(fl3.has_next())
      h.assert_eq[String](fl3.next()?, "c")
      h.assert_eq[USize](file.position(), 6)
      file.seek_start(10)
      h.assert_true(fl3.has_next())
      h.assert_eq[String](fl3.next()?, "d")
      h.assert_eq[USize](file.position(), 7)
    end

primitive \nodoc\ _PathGen
  fun apply(): Generator[String] =>
    let segments: Array[String val] val = ["a"; "b"; "c"; ".."; "."; "x"]
    let prefixes: Array[String val] val = ["/"; "//host/share"; ""]
    Generator[String](
      object is GenObj[String]
        fun generate(rnd: Randomness): String^ =>
          let prefix =
            try
              prefixes(rnd.usize(0, prefixes.size() - 1))?
            else
              ""
            end
          let count = rnd.usize(0, 8)
          recover val
            let s: String ref = prefix.clone()
            var i: USize = 0
            while i < count do
              if s.size() > 0 then s.append("/") end
              try
                s.append(segments(rnd.usize(0, segments.size() - 1))?)
              end
              i = i + 1
            end
            s
          end
      end)

class \nodoc\ iso _TestPathCleanIdempotent is Property[String]
  """
  `clean(clean(p)) == clean(p)` for any path.
  """
  fun name(): String => "files/Path.clean-idempotent"

  fun gen(): Generator[String] =>
    _PathGen()

  fun ref property(sample: String, ph: PropertyHelper) =>
    let once = Path.clean(sample)
    let twice = Path.clean(once)
    ph.assert_eq[String](once, twice)

class \nodoc\ iso _TestPathCleanRootedNoDotDot is Property[String]
  """
  For any rooted path, `clean` never produces a result containing `/../`
  or ending with `/..`.
  """
  fun name(): String => "files/Path.clean-rooted-no-dotdot"

  fun gen(): Generator[String] =>
    _PathGen()

  fun ref property(sample: String, ph: PropertyHelper) =>
    let cleaned = Path.clean(sample)
    let vol = Path.volume(cleaned)
    let is_rooted =
      (try Path.is_sep(cleaned(0)?) else false end) or
      (try Path.is_sep(vol(0)?) else false end) or
      (try Path.is_sep(cleaned(vol.size())?) else false end)
    if is_rooted then
      try
        cleaned.find("/../")?
        ph.fail(
          "cleaned rooted path contains /../: " + cleaned +
            " (from: " + sample + ")")
      end
      let ends_dotdot =
        (cleaned.size() >= 3) and
          (cleaned.compare_sub(
            "/..", 3, cleaned.size().isize() - 3) is Equal)
      if ends_dotdot then
        ph.fail(
          "cleaned rooted path ends with /..: " + cleaned +
            " (from: " + sample + ")")
      end
    end

class \nodoc\ iso _TestPathRelContained is Property[(String, String)]
  """
  Whenever `Path.join(base, target)` stays on the same volume and within
  `base`, `Path.rel(base, Path.join(base, target))` succeeds and returns a
  non-empty relative path without a leading separator or `..` traversal.
  """
  fun name(): String => "files/Path.rel-contained"

  fun gen(): Generator[(String, String)] =>
    let bases: Array[String val] val =
      ["/"; "/a/b"; "//host/share"; "//host/share/"; "//host/share/a"]
    let segments: Array[String val] val =
      ["a"; "b"; ".."; "."; "..hidden"; "..."]
    Generator[(String, String)](
      object is GenObj[(String, String)]
        fun generate(rnd: Randomness): (String, String) =>
          let base =
            try
              bases(rnd.usize(0, bases.size() - 1))?
            else
              "/"
            end
          let target =
            if rnd.bool() then
              let count = rnd.usize(0, 6)
              recover val
                let s = String
                var i: USize = 0
                while i < count do
                  if s.size() > 0 then s.append("/") end
                  try
                    s.append(segments(rnd.usize(0, segments.size() - 1))?)
                  end
                  i = i + 1
                end
                if rnd.bool() then s.append("/") end
                s
              end
            else
              if rnd.bool() then Path.join(base, "a/b") else base end
            end
          (base, target)
      end)

  fun ref property(sample: (String, String), ph: PropertyHelper) =>
    (let base, let target) = sample
    let joined = Path.join(base, target)
    let contained =
      (Path.volume(base) == Path.volume(joined)) and
        joined.at(base, 0) and
        ((joined.size() == base.size()) or
          (try Path.is_sep(base(base.size() - 1)?) else false end) or
          (try Path.is_sep(joined(base.size())?) else false end))
    if contained then
      try
        let rel = Path.rel(base, joined)?
        ph.assert_true(rel.size() > 0)
        ph.assert_false(Path.is_sep(rel(0)?))
        ph.assert_ne[String]("..", rel)
        ph.assert_false(rel.at("../"))
        if (base == joined) and (base == Path.volume(base)) then
          ph.assert_eq[String](".", rel)
        else
          ph.assert_eq[String](joined, Path.join(base, rel))
        end
      else
        ph.fail(
          "Path.rel failed for contained pair: base=" + base +
            " target=" + target + " joined=" + joined)
      end
    end

primitive \nodoc\ _RemoveHelper
  fun present(fp: FilePath): Bool =>
    """
    Whether anything, including a broken symlink, is at `fp`.
    """
    try
      FileInfo(fp)?
      true
    else
      false
    end

  fun write(dir: FilePath, name: String): FilePath ? =>
    let fp = dir.join(name)?
    match CreateFile(fp)
    | let f: File =>
      f.print("keep")
      f.dispose()
    else
      error
    end
    fp

  fun caps_without(flag: (FileLookup | FileRead | FileStat)): FileCaps val =>
    recover val FileCaps .> all() .> unset(flag) end

  fun chain(top: FilePath, levels: USize): FilePath ? =>
    """
    Make `levels` nested directories named `d` under `top` and return the
    deepest one.
    """
    var p = top
    var i: USize = 0
    while i < levels do
      p = p.join("d")?
      i = i + 1
    end
    if not p.mkdir() then error end
    p

class \nodoc\ iso _TestRemoveDoesNotFollowSymlinkInTree is UnitTest
  """
  A tree that holds a symlink to another directory: removing the tree removes
  the link, not the files in the directory it points to.
  """
  fun name(): String => "files/FilePath.remove-symlink-in-tree"

  fun apply(h: TestHelper) ? =>
    let top = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-remove-tree")?
    try
      let target = top.join("target")?
      h.assert_true(target.mkdir())
      let kept = _RemoveHelper.write(target, "kept")?

      for use_directory in [false; true].values() do
        let root = top.join("root")?
        h.assert_true(root.mkdir())
        _RemoveHelper.write(root, "file")?
        let sub = root.join("sub")?
        h.assert_true(sub.mkdir())
        _RemoveHelper.write(sub, "file")?
        h.assert_true(target.symlink(root.join("link")?))

        if use_directory then
          h.assert_true(Directory(top)?.remove("root"))
        else
          h.assert_true(root.remove())
        end

        h.assert_false(root.exists())
        h.assert_true(kept.exists())
      end
    then
      top.remove()
    end

class \nodoc\ iso _TestRemoveSymlinkToDirectory is UnitTest
  fun name(): String => "files/FilePath.remove-symlink-to-directory"

  fun apply(h: TestHelper) ? =>
    let top = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-remove-link")?
    try
      let target = top.join("target")?
      h.assert_true(target.mkdir())
      let kept = _RemoveHelper.write(target, "kept")?
      let link = top.join("link")?
      h.assert_true(target.symlink(link))

      h.assert_true(link.remove())
      h.assert_false(_RemoveHelper.present(link))
      h.assert_true(kept.exists())
    then
      top.remove()
    end

class \nodoc\ iso _TestDirectoryRemoveTrailingSlashLink is UnitTest
  """
  `remove("link/")` removes the link. A trailing slash makes an open follow a
  symlink, so the name must come from the cleaned path.
  """
  fun name(): String => "files/Directory.remove-trailing-slash-link"

  fun apply(h: TestHelper) ? =>
    let top = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-remove-slash")?
    try
      let target = top.join("target")?
      h.assert_true(target.mkdir())
      let kept = _RemoveHelper.write(target, "kept")?
      let link = top.join("link")?
      h.assert_true(target.symlink(link))

      h.assert_true(Directory(top)?.remove("link/"))
      h.assert_false(_RemoveHelper.present(link))
      h.assert_true(kept.exists())
    then
      top.remove()
    end

class \nodoc\ iso _TestDirectoryRemoveNested is UnitTest
  """
  A target with more than one component removes only its last component and
  what is under it.
  """
  fun name(): String => "files/Directory.remove-nested"

  fun apply(h: TestHelper) ? =>
    let top = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-remove-nested")?
    try
      let a = top.join("a")?
      let b = a.join("b")?
      h.assert_true(b.mkdir())
      _RemoveHelper.write(b, "file")?
      let kept = _RemoveHelper.write(a, "kept")?

      h.assert_true(Directory(top)?.remove("a/b"))
      h.assert_false(_RemoveHelper.present(b))
      h.assert_true(kept.exists())
    then
      top.remove()
    end

class \nodoc\ iso _TestDirectoryRemoveSelf is UnitTest
  fun name(): String => "files/Directory.remove-self"

  fun apply(h: TestHelper) ? =>
    let top = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-remove-self")?
    try
      let kept = _RemoveHelper.write(top, "kept")?
      with dir = Directory(top)? do
        h.assert_false(dir.remove("."))
        h.assert_false(dir.remove(""))
        h.assert_false(dir.remove(top.path))
      end
      h.assert_true(kept.exists())
    then
      top.remove()
    end

class \nodoc\ iso _TestRemoveNeedsFileStat is UnitTest
  fun name(): String => "files/FilePath.remove-needs-FileStat"

  fun apply(h: TestHelper) ? =>
    let top = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-remove-stat")?
    try
      let file = _RemoveHelper.write(top, "file")?
      let caps = _RemoveHelper.caps_without(FileStat)
      let limited = FilePath(FileAuth(h.env.root), file.path, caps)
      h.assert_false(limited.remove())
      h.assert_true(file.exists())
    then
      top.remove()
    end

class \nodoc\ iso _TestRemoveNeedsFileLookup is UnitTest
  fun name(): String => "files/FilePath.remove-needs-FileLookup"

  fun apply(h: TestHelper) ? =>
    let top = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-remove-lookup")?
    try
      let dir = top.join("dir")?
      h.assert_true(dir.mkdir())
      let file = _RemoveHelper.write(dir, "file")?
      let caps = _RemoveHelper.caps_without(FileLookup)
      let limited = FilePath(FileAuth(h.env.root), dir.path, caps)
      h.assert_false(limited.remove())
      h.assert_true(file.exists())
    then
      top.remove()
    end

class \nodoc\ iso _TestRemoveNeedsFileRead is UnitTest
  """
  Without `FileRead`, a directory can't be listed, so it isn't removed, but a
  file still is.
  """
  fun name(): String => "files/FilePath.remove-needs-FileRead"

  fun apply(h: TestHelper) ? =>
    let top = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-remove-read")?
    try
      let caps = _RemoveHelper.caps_without(FileRead)
      let dir = top.join("dir")?
      h.assert_true(dir.mkdir())
      let in_dir = _RemoveHelper.write(dir, "file")?
      h.assert_false(FilePath(FileAuth(h.env.root), dir.path, caps).remove())
      h.assert_true(in_dir.exists())

      let file = _RemoveHelper.write(top, "file")?
      h.assert_true(FilePath(FileAuth(h.env.root), file.path, caps).remove())
      h.assert_false(file.exists())
    then
      top.remove()
    end

class \nodoc\ iso _TestRemoveDepthLimit is UnitTest
  """
  A directory 127 levels below the removed path is removed; one 128 levels
  below isn't, and `remove` returns false.
  """
  fun name(): String => "files/FilePath.remove-depth-limit"

  fun apply(h: TestHelper) ? =>
    let top = FilePath.mkdtemp(FileAuth(h.env.root), "tmp-remove-depth")?
    try
      let shallow = top.join("shallow")?
      _RemoveHelper.write(_RemoveHelper.chain(shallow, 127)?, "file")?
      h.assert_true(shallow.remove())
      h.assert_false(shallow.exists())

      let deep = top.join("deep")?
      let deepest = _RemoveHelper.chain(deep, 128)?
      let file = _RemoveHelper.write(deepest, "file")?
      h.assert_false(deep.remove())
      h.assert_true(file.exists())

      // Clean up from partway down, then from the top.
      var middle = deep
      var i: USize = 0
      while i < 64 do
        middle = middle.join("d")?
        i = i + 1
      end
      h.assert_true(middle.remove())
      h.assert_true(deep.remove())
    then
      top.remove()
    end
