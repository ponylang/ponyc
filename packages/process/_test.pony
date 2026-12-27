use "constrained_types"
use "pony_test"
use "backpressure"
use "collections"
use "files"
use "itertools"
use "promises"
use "signals"
use "time"

use @_open[I32](path: Pointer[U8] tag, flags: I32, ...) if windows
use @_close[I32](fd: I32) if windows
use @ponyint_o_creat[I32]() if windows
use @ponyint_o_rdwr[I32]() if windows
use @GetHandleInformation[Bool](handle: USize, flags: Pointer[U32])
  if windows
use @signal[Pointer[None]](signum: I32, handler: Pointer[None])
use @waitid[I32](idtype: I32, id: I32, info: Pointer[U8] tag, options: I32)
  if linux
use @ponyint_child_pidfd_open[I32](pid: I32) if linux

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    // factory precondition failures (synchronous)
    test(_TestFileExecCapabilityIsRequired)
    test(_TestExecutableNotFound)
    // real-process behaviour
    test(_TestStdinStdout)
    test(_TestStderr)
    test(_TestExpect)
    test(_TestWritevOrdering)
    test(_TestPrintvOrdering)
    test(_TestWriteAfterDoneWritingIsDropped)
    test(_TestChdir)
    test(_TestBadChdir)
    test(_TestBadExec)
    test(_TestWindowsEmptyEnvironment)
    test(_TestStdinWriteBuf)
    test(_TestStdinWriteBufContent)
    test(_TestLongRunningChild)
    test(_TestKillLongRunningChild)
    test(_TestWaitingOnClosedProcessTwice)
    // the child inherits only its std handles
    test(_TestChildDoesNotInheritOpenDescriptor)
    test(_TestChildHasOnlyStdDescriptors)
    test(_TestPipeEndsNotInherited)
    test(_TestWindowsFileRemovableWhileChildRuns)
    // the child gets the signal dispositions from before the runtime changed
    // them. Signal dispositions are process-global, so these share the
    // signals package's exclusion group. Every signal these tests raise in
    // the test process must be in PASS_THROUGH_SIGNALS in
    // .ci-scripts/run_under_debugger.py, or the debugger stops on it during a
    // crash re-run. POSIX only: Windows has no SIGUSR1, no SIGUSR2 and no fork.
    ifdef posix then
      test(_TestChildDiesFromSubscribedSignal)
      test(_TestChildKeepsSignalIgnoredBeforeTheRuntime)
      test(_TestChildKeepsUnsubscribedIgnoredSignal)
    end
    // exit detected independent of the child's pipes
    test(_TestGrandchildDoesNotBlockExit)
    test(_TestWindowsGrandchildDoesNotBlockExit)
    test(_TestStdinOpenChildExits)
    test(_TestGrandchildDeliversBufferedOutput)
    test(_TestChildClosesOutputKeepsRunning)
    test(_TestFloodingGrandchildDoesNotStallTeardown)
    // state-machine invariants via the injectable seam
    test(_TestExitReportsExactlyOnce)
    test(_TestExitSignalRetriesUntilReapable)
    test(_TestRetryWhileDisposing)
    test(_TestExitSignalReapErrorReportsFailed)
    test(_TestDisposeThenExit)
    test(_TestDoubleDispose)
    test(_TestNoKillAfterReap)
    test(_TestWriteAfterExitIsDropped)
    test(_TestExpectAccumulatesShortReadsAndInterleavedStderr)
    test(_TestWindowsPipeLen)
    test(_TestExpectLoweredFromStderrDeliversBuffered)
    test(_TestExpectLargerThanMaxSizeAndYield)
    test(_TestExpectYieldResumesUnreadPipe)
    test(_TestExpectReallocatesChoppedBuffer)
    test(_TestExpectChangeInsideStdout)
    test(_TestExpectLoweredFromStderrDuringDrain)
    // Linux pidfd child check and signaling
    ifdef linux then
      test(_TestLinuxPidfdProbe)
      test(_TestChildPidfdRefusesNonChild)
      test(_TestChildPidfdRefusesThread)
      test(_TestChildPidfdOpensZombieChild)
      test(_TestPidfdSignalRefusedIsNotBlocked)
    end
    // backpressure release (real process)
    test(_TestBackpressureAppliedThenReleased)

class \nodoc\ _PathResolver
  let _path: Array[FilePath] val

  new create(env_vars: Array[String] val, auth: FileAuth) =>
    let path =
      for env_var in env_vars.values() do
        try
          if env_var.find("PATH=")? == 0 then
            let paths = Path.split_list(env_var.trim(5))
            let size = paths.size()

            break
              recover val
                Iter[String]((consume paths).values())
                  .map[FilePath]({(str_path) => FilePath(auth, str_path) })
                  .collect[Array[FilePath] ref](Array[FilePath](size))
              end
          end
        end
      end
    match path
    | let paths: Array[FilePath] val => _path = paths
    else
      _path = []
    end

  fun resolve(name: String): FilePath ? =>
    for path_candidate in _path.values() do
      try
        let candidate = path_candidate.join(name)?
        if candidate.exists() then
          return candidate
        end
      end
    end
    error

primitive \nodoc\ _CatCommand
  fun path(path_resolver: _PathResolver): String ? =>
    ifdef windows then
      "C:\\Windows\\System32\\find.exe"
    else
      path_resolver.resolve("cat")?.path
    end

  fun args(): Array[String] val =>
    ifdef windows then
      ["find"; "/v"; "\"\""]
    else
      ["cat"]
    end

class \nodoc\ iso _TestFileExecCapabilityIsRequired is UnitTest
  fun name(): String =>
    "process/TestFileExecCapabilityIsRequired"

  fun exclusion_group(): String =>
    "process-monitor"

  fun apply(h: TestHelper) =>
    try
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let path =
        FilePath(
          file_auth,
          _CatCommand.path(path_resolver)?,
          recover val FileCaps .> all() .> unset(FileExec) end)
      let args: Array[String] val = ["dontcare"]
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]
      let notifier = _NoStartNotify(h)

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        h.fail("StartProcess should have returned an error")
        pm.dispose()
      | let err: ProcessError =>
        h.assert_true(err.error_type is CapError)
      end
    else
      h.fail("Could not create FilePath!")
    end

class \nodoc\ iso _TestExecutableNotFound is UnitTest
  fun name(): String =>
    "process/ExecutableNotFound"

  fun exclusion_group(): String =>
    "process-monitor"

  fun apply(h: TestHelper) =>
    try
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path = FilePath.mkdtemp(file_auth, "pony_execve_test")?
      let args: Array[String] val = []
      let vars: Array[String] val = []
      let notifier = _NoStartNotify(h)

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        h.fail("StartProcess should have returned an error")
        pm.dispose()
      | let err: ProcessError =>
        h.assert_true(err.error_type is ExecutableNotFound)
      end
      path.remove()
    else
      h.fail("Could not create temporary FilePath!")
    end

class \nodoc\ iso _TestStdinStdout is UnitTest
  fun name(): String =>
    "process/STDIN-STDOUT"

  fun exclusion_group(): String =>
    "process-monitor"

  fun apply(h: TestHelper) =>
    let input = "one, two, three"
    let size: USize = input.size() + ifdef windows then 2 else 0 end
    let notifier: ProcessNotify iso = _ProcessClient(size, "", 0, h)
    try
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)

      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let path = FilePath(file_auth, _CatCommand.path(path_resolver)?)
      let args: Array[String] val = _CatCommand.args()
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.write(input)
        pm.done_writing() // closing stdin allows "cat" to terminate
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
      end
      h.long_test(30_000_000_000)
    else
      h.fail("Could not create FilePath!")
    end

class \nodoc\ iso _TestChildDoesNotInheritOpenDescriptor is UnitTest
  """
  #6760 on POSIX. The test makes a pipe without close-on-exec, and a second
  copy of its write end at descriptor 200 or above, so that one copy is below
  the process package's own pipes and one is above them. It starts a shell
  while both copies are open. Then it closes its own copies of the write end
  and writes a line to the shell's stdin. The shell reads that line and prints
  "ready", so the test reads from the pipe's read end only after it closed its
  own copies. The read returns end-of-file only if the shell doesn't hold a
  copy of the write end.
  """
  var _read_fd: I32 = -1

  fun name(): String => "process/child-does-not-inherit-open-descriptor"
  fun exclusion_group(): String => "process-monitor"

  fun ref apply(h: TestHelper) ? =>
    ifdef posix then
      let file_auth = FileAuth(h.env.root)
      let sleep = _SleepPath(_PathResolver(h.env.vars, file_auth))?
      var fds: (U32, U32) = (0, 0)
      if @pipe(addressof fds) < 0 then
        h.fail("couldn't make a pipe")
        return
      end
      (let read_fd, let write_fd) = fds
      _read_fd = read_fd.i32()
      if @fcntl(read_fd, _FSETFL(), _ONONBLOCK()) < 0 then
        @close(write_fd)
        h.fail("couldn't make the read end non-blocking")
        return
      end
      let high_write_fd = @fcntl(write_fd, _FDUPFD(), I32(200))
      if high_write_fd < 0 then
        @close(write_fd)
        h.fail("couldn't copy the write end to a high descriptor")
        return
      end

      let notifier =
        object iso is ProcessNotify
          var _checked: Bool = false

          fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
            if not _checked then
              _checked = true
              ifdef posix then
                var byte: U8 = 0
                let n = @read(read_fd, addressof byte, USize(1))
                h.assert_eq[ISize](
                  0,
                  n,
                  "the child holds a copy of the pipe's write end")
              end
              process.dispose()
            end

          fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
            h.fail("failed: " + err.string())
            h.complete(false)

          fun ref dispose(process: ProcessMonitor ref,
            child_exit_status: ProcessExitStatus)
          =>
            // process.dispose() above sends SIGTERM. Any other exit means
            // the shell or sleep ended early, so the read could have seen
            // end-of-file even with a leaked copy.
            match child_exit_status
            | Signaled(Sig.term()) => h.complete(true)
            else
              h.fail("expected Signaled(SIGTERM), got " +
                child_exit_status.string())
              h.complete(false)
            end
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let path = FilePath(file_auth, "/bin/sh")
      let args: Array[String] val =
        ["sh"; "-c"; "read line; echo ready; exec \"$1\" 10"; "sh"; sleep]
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        @close(write_fd)
        @close(high_write_fd.u32())
        pm.write("go\n")
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        @close(write_fd)
        @close(high_write_fd.u32())
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
      end
      h.long_test(10_000_000_000)
    else
      // posix-only.
      h.complete(true)
    end

  fun ref tear_down(h: TestHelper) =>
    if _read_fd >= 0 then
      @close(_read_fd.u32())
      _read_fd = -1
    end

class \nodoc\ iso _TestChildHasOnlyStdDescriptors is UnitTest
  """
  #6760 on Linux and macOS. The test first copies stderr to a descriptor at
  100 or above without close-on-exec, so the program has a descriptor that
  could leak. Up to execve, the child also keeps the error pipe that reports a
  failed chdir or execve, with close-on-exec set. The shell that the child
  execs must have no open descriptor other than 0, 1, 2 and the descriptor 9
  that it opens itself. The shell exits 2 if its listing of
  /dev/fd doesn't include descriptor 9, so a /dev/fd that lists nothing can't
  make the test pass. On the BSDs, /dev/fd can list fixed entries whether or
  not they are open, so the test checks nothing there.
  """
  var _fd: I32 = -1

  fun name(): String => "process/child-has-only-std-descriptors"
  fun exclusion_group(): String => "process-monitor"

  fun ref apply(h: TestHelper) =>
    ifdef linux or osx then
      _fd = @fcntl(U32(2), _FDUPFD(), I32(100))
      if _fd < 0 then
        h.fail("couldn't copy stderr to a high descriptor")
        return
      end

      let notifier =
        object iso is ProcessNotify
          var _output: String = ""

          fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
            _output = _output + String.from_array(consume data)

          fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
            h.fail("failed: " + err.string())
            h.complete(false)

          fun ref dispose(process: ProcessMonitor ref,
            child_exit_status: ProcessExitStatus)
          =>
            match child_exit_status
            | Exited(0) => h.complete(true)
            | Exited(2) =>
              h.fail("/dev/fd doesn't list the shell's open descriptors")
              h.complete(false)
            | Exited(3) =>
              h.fail("the shell has descriptor " + _output +
                ", other than 0, 1, 2 and 9")
              h.complete(false)
            else
              h.fail("unexpected " + child_exit_status.string())
              h.complete(false)
            end
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let path = FilePath(FileAuth(h.env.root), "/bin/sh")
      // Listing /dev/fd/* opens a descriptor for the listing itself. That
      // descriptor is closed again before the loop runs, so `test -e` is
      // false for it.
      let script =
        "exec 9</dev/null; seen=no; " +
          "for f in /dev/fd/*; do n=\"${f##*/}\"; case \"$n\" in " +
          "0|1|2) ;; 9) seen=yes ;; " +
          "*) if test -e \"$f\"; then printf %s \"$n\"; exit 3; fi ;; " +
          "esac; done; test \"$seen\" = yes || exit 2; exit 0"
      let args: Array[String] val = ["sh"; "-c"; script]
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
      end
      h.long_test(10_000_000_000)
    else
      // See the docstring for the BSDs. Windows has no /dev/fd.
      h.complete(true)
    end

  fun ref tear_down(h: TestHelper) =>
    if _fd >= 0 then
      @close(_fd.u32())
      _fd = -1
    end

class \nodoc\ iso _TestWindowsFileRemovableWhileChildRuns is UnitTest
  """
  #6760 on Windows. The test starts a child while it holds an inheritable
  handle to a file, then closes the handle and removes its directory while the
  child still runs. The removal must succeed: `StartProcess`'s handle list
  keeps the child from getting a copy of the file's handle.
  """
  var _tmp: (FilePath | None) = None

  fun name(): String => "process/windows-file-removable-while-child-runs"
  fun exclusion_group(): String => "process-monitor"

  fun ref apply(h: TestHelper) ? =>
    ifdef windows then
      let file_auth = FileAuth(h.env.root)
      let tmp = FilePath.mkdtemp(file_auth, "tmp.process-inherit.")?
      _tmp = tmp

      let notifier =
        object iso is ProcessNotify
          fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
            h.fail("failed: " + err.string())
            h.complete(false)

          fun ref dispose(process: ProcessMonitor ref,
            child_exit_status: ProcessExitStatus)
          =>
            match child_exit_status
            | Exited(0) => h.complete(true)
            else
              h.fail("expected Exited(0), got " + child_exit_status.string())
              h.complete(false)
            end
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let path = FilePath(file_auth, _SleepPath(path_resolver)?)
      // The child runs for about five seconds, well past the removal below.
      let args = _SleepArgs(6)
      let vars: Array[String] val =
        ["SystemRoot=C:\\Windows"; "PATH=C:\\Windows\\System32"]

      // `File` handles aren't inheritable, so open the file with `_open` to
      // give the child something to inherit.
      let file_path = tmp.join("open-during-start")?
      let fd =
        @_open(
          file_path.path.cstring(),
          @ponyint_o_creat() or @ponyint_o_rdwr(),
          _WindowsReadWriteMode())
      if not h.assert_true(fd != -1, "file opened") then
        h.complete(false)
        return
      end

      if not _inheritable(h, fd) then
        @_close(fd)
        h.complete(false)
        return
      end

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        @_close(fd)
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
        return
      end
      @_close(fd)

      h.assert_true(tmp.remove(), "remove while the child runs")
      h.long_test(30_000_000_000)
    else
      // Windows-only.
      h.complete(true)
    end

  fun _inheritable(h: TestHelper, fd: I32): Bool =>
    """
    Fails the test and returns false unless `fd`'s handle is inheritable.
    With a non-inheritable handle, the test passes whether or not the handle
    list works.
    """
    ifdef windows then
      var flags: U32 = 0
      let handle = @_get_osfhandle(fd.u32()).usize()
      if h.assert_true(
        @GetHandleInformation(handle, addressof flags),
        "GetHandleInformation failed")
      then
        h.assert_true(
          (flags and _HANDLEFLAGINHERIT()) != 0,
          "the test's handle isn't inheritable")
      else
        false
      end
    else
      false
    end

  fun ref tear_down(h: TestHelper) =>
    match _tmp
    | let tmp: FilePath => tmp.remove()
    end

primitive \nodoc\ _HANDLEFLAGINHERIT
  fun apply(): U32 => 1

primitive \nodoc\ _WindowsReadWriteMode
  """
  `_S_IREAD | _S_IWRITE`, the permission argument to `_open` when it creates
  a file.
  """
  fun apply(): I32 => 0x180

class \nodoc\ iso _TestPipeEndsNotInherited is UnitTest
  """
  Neither end of a pipe can be inherited (close-on-exec on POSIX), so a child
  started outside `StartProcess` gets neither.
  """
  fun name(): String => "process/pipe-ends-not-inherited"

  fun apply(h: TestHelper) ? =>
    _check(h, _Pipe.outgoing()?, "outgoing")
    _check(h, _Pipe.incoming()?, "incoming")

  fun _check(h: TestHelper, pipe: _Pipe, which: String) =>
    ifdef posix then
      _check_cloexec(h, pipe.near_fd, which + " near end")
      _check_cloexec(h, pipe.far_fd, which + " far end")
    elseif windows then
      _check_not_inheritable(h, pipe.near_fd, which + " near end")
      _check_not_inheritable(h, pipe.far_fd, which + " far end")
    end
    pipe.close()

  fun _check_cloexec(h: TestHelper, fd: U32, what: String) =>
    let flags = @fcntl(fd, _FGETFD())
    if h.assert_true(flags >= 0, what + ": fcntl(F_GETFD) failed") then
      h.assert_true(
        (flags and _FDCLOEXEC()) != 0,
        what + " isn't close-on-exec")
    end

  fun _check_not_inheritable(h: TestHelper, fd: U32, what: String) =>
    ifdef windows then
      let handle = @_get_osfhandle(fd).usize()
      if not h.assert_true(
        handle != USize.max_value(),
        what + ": _get_osfhandle failed")
      then
        return
      end
      var flags: U32 = 0
      if h.assert_true(
        @GetHandleInformation(handle, addressof flags),
        what + ": GetHandleInformation failed")
      then
        h.assert_true(
          (flags and _HANDLEFLAGINHERIT()) == 0,
          what + " is inheritable")
      end
    end

class \nodoc\ iso _TestLongRunningChild is UnitTest
  fun name(): String => "process/long-running-child"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) ? =>
    let notifier =
      object iso is ProcessNotify
        fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
          h.fail(err.string())

        fun ref dispose(process: ProcessMonitor ref,
          child_exit_status: ProcessExitStatus)
        =>
          match child_exit_status
          | Exited(0) => h.complete(true)
          else
            h.fail("process exited with " + child_exit_status.string())
          end
      end

    let process_auth = StartProcessAuth(h.env.root)
    let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
    let file_auth = FileAuth(h.env.root)

    let path_resolver = _PathResolver(h.env.vars, file_auth)
    let path = FilePath(file_auth, _SleepPath(path_resolver)?)
    let args = _SleepArgs(2)
    let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

    match \exhaustive\ StartProcess(
      process_auth,
      backpressure_auth,
      consume notifier,
      path,
      args,
      vars)
    | let pm: ProcessMonitor =>
      pm.done_writing()
      h.dispose_when_done(pm)
    | let err: ProcessError =>
      h.fail("StartProcess failed: " + err.string())
    end
    h.long_test(10_000_000_000)

class \nodoc\ iso _TestKillLongRunningChild is UnitTest
  fun name(): String => "process/kill-long-running-child"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) ? =>
    let notifier =
      object iso is ProcessNotify
        fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
          h.fail(err.string())

        fun ref dispose(process: ProcessMonitor ref,
          child_exit_status: ProcessExitStatus)
        =>
          match child_exit_status
          | Signaled(Sig.term()) =>
            ifdef posix then h.complete(true)
            else h.fail("should not happen on windows.") end
          | Exited(0) =>
            ifdef windows then h.complete(true)
            else h.fail("should be signaled on posix.") end
          else
            h.fail("process exited with " + child_exit_status.string())
            h.complete(false)
          end
      end

    let process_auth = StartProcessAuth(h.env.root)
    let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
    let file_auth = FileAuth(h.env.root)

    let path_resolver = _PathResolver(h.env.vars, file_auth)
    let path = FilePath(file_auth, _SleepPath(path_resolver)?)
    let args = _SleepArgs(2)
    let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

    match \exhaustive\ StartProcess(
      process_auth,
      backpressure_auth,
      consume notifier,
      path,
      args,
      vars)
    | let pm: ProcessMonitor =>
      pm.dispose()
      pm.done_writing()
    | let err: ProcessError =>
      h.fail("StartProcess failed: " + err.string())
    end
    h.long_test(10_000_000_000)

class \nodoc\ iso _TestGrandchildDoesNotBlockExit is UnitTest
  """
  #5764: the child backgrounds a long-lived grandchild that inherits
  stdout/stderr, then exits. The pipes stay open for the grandchild's life,
  but the exit must be reported promptly from the exit event. The timeout is
  well under the grandchild's life, so a pass proves exit was detected without
  waiting on the pipes closing.
  """
  fun name(): String => "process/grandchild-does-not-block-exit"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) ? =>
    ifdef windows then
      // posix-only shell semantics; covered on posix.
      h.complete(true)
    else
      let notifier =
        object iso is ProcessNotify
          fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
            h.fail("failed: " + err.string())
            h.complete(false)

          fun ref dispose(process: ProcessMonitor ref,
            child_exit_status: ProcessExitStatus)
          =>
            match child_exit_status
            | Exited(7) => h.complete(true)
            else
              h.fail("expected Exited(7), got " + child_exit_status.string())
              h.complete(false)
            end
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path = FilePath(file_auth, "/bin/sh")
      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let sleep = path_resolver.resolve("sleep")?.path
      let args: Array[String] val =
        ["sh"; "-c"; "\"$1\" 30 & exit 7"; "sh"; sleep]
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
      end
      // 10s is well under the grandchild's 30s life.
      h.long_test(10_000_000_000)
    end

class \nodoc\ iso _TestWindowsGrandchildDoesNotBlockExit is UnitTest
  """
  #5764 on Windows. cmd launches a long-lived grandchild (ping) with `start /b`,
  so ping inherits and holds cmd's stdout pipe, then cmd exits 7. The stdout
  pipe stays open for ping's life, but the exit must be reported promptly from
  the process-exit event. The 10s timeout is well under ping's ~30s life, so a
  pass proves exit was detected from the OS, not from the stdout pipe closing.
  """
  fun name(): String => "process/windows-grandchild-does-not-block-exit"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) =>
    ifdef windows then
      let notifier =
        object iso is ProcessNotify
          fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
            h.fail("failed: " + err.string())
            h.complete(false)

          fun ref dispose(process: ProcessMonitor ref,
            child_exit_status: ProcessExitStatus)
          =>
            match child_exit_status
            | Exited(7) => h.complete(true)
            else
              h.fail("expected Exited(7), got " + child_exit_status.string())
              h.complete(false)
            end
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path = FilePath(file_auth, "C:\\Windows\\System32\\cmd.exe")
      // `start /b` runs ping without a new console, so it inherits cmd's stdout
      // pipe and keeps it open; cmd then exits 7. A populated environment is
      // required: cmd's `start /b` hangs when the environment block is empty.
      let args: Array[String] val =
        ["cmd"; "/c"; "start /b ping -n 30 127.0.0.1 & exit 7"]
      let vars: Array[String] val =
        ["SystemRoot=C:\\Windows"; "PATH=C:\\Windows\\System32"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
      end
      h.long_test(10_000_000_000)
    else
      // Windows-only; on posix there is nothing to run here.
      h.complete(true)
    end

class \nodoc\ iso _TestWindowsEmptyEnvironment is UnitTest
  """
  A child starts with an empty environment. The Windows environment block for
  no variables is two null bytes; CreateProcess rejects a lone null.
  """
  fun name(): String => "process/windows-empty-environment"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) =>
    ifdef windows then
      let notifier =
        object iso is ProcessNotify
          fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
            h.fail("failed: " + err.string())
            h.complete(false)

          fun ref dispose(process: ProcessMonitor ref,
            child_exit_status: ProcessExitStatus)
          =>
            match child_exit_status
            | Exited(0) => h.complete(true)
            else
              h.fail("expected Exited(0), got " + child_exit_status.string())
              h.complete(false)
            end
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path = FilePath(file_auth, "C:\\Windows\\System32\\cmd.exe")
      let args: Array[String] val = ["cmd"; "/c"; "exit 0"]
      let vars: Array[String] val = []

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
      end
      h.long_test(10_000_000_000)
    else
      // Windows-only: the empty environment block is a Windows CreateProcess
      // concern.
      h.complete(true)
    end

class \nodoc\ iso _TestStdinOpenChildExits is UnitTest
  """
  #5748: the child exits on its own while we still hold its stdin open (we
  never call done_writing). The exit must still be reported. This also
  exercises the fast-exit probe: the child exits before, or racing with, the
  exit event being armed.
  """
  fun name(): String => "process/stdin-open-child-exits"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.complete(true)
    else
      let notifier =
        object iso is ProcessNotify
          fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
            h.fail("failed: " + err.string())
            h.complete(false)

          fun ref dispose(process: ProcessMonitor ref,
            child_exit_status: ProcessExitStatus)
          =>
            match child_exit_status
            | Exited(7) => h.complete(true)
            else
              h.fail("expected Exited(7), got " + child_exit_status.string())
              h.complete(false)
            end
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path = FilePath(file_auth, "/bin/sh")
      let args: Array[String] val = ["sh"; "-c"; "exit 7"]
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        // Deliberately do NOT call done_writing(): stdin stays open.
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
      end
      h.long_test(10_000_000_000)
    end

class \nodoc\ iso _TestStderr is UnitTest
  fun name(): String => "process/STDERR"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) =>
    let errmsg =
      ifdef windows then
        "message-to-stderr\r\n"
      else
        "cat: file_does_not_exist: No such file or directory\n"
      end
    let exit_code: I32 = ifdef windows then 0 else 1 end
    let notifier: ProcessNotify iso = _ProcessClient(0, errmsg, exit_code, h)
    try
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)

      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let path =
        FilePath(
          file_auth,
          ifdef windows then
            "C:\\Windows\\System32\\cmd.exe"
          else
            _CatCommand.path(path_resolver)?
          end)
      let args: Array[String] val =
        ifdef windows then
          ["cmd"; "/c"; "\"(echo message-to-stderr)1>&2\""]
        else
          ["cat"; "file_does_not_exist"]
        end
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
      end
      h.long_test(30_000_000_000)
    else
      h.fail("Could not create FilePath!")
    end

class \nodoc\ iso _TestExpect is UnitTest
  fun name(): String => "process/Expect"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) =>
    let notifier =
      recover object is ProcessNotify
        let _h: TestHelper = h
        var _expect: USize = 0
        let _out: Array[String] = Array[String]

        fun ref created(process: ProcessMonitor ref) =>
          process.expect(2)

        fun ref expect(process: ProcessMonitor ref, qty: USize): USize =>
          _expect = qty
          _expect

        fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
          _h.assert_eq[USize](_expect, data.size())
          process.expect(if _expect == 2 then 4 else 2 end)
          _out.push(String.from_array(consume data))

        fun ref dispose(process: ProcessMonitor ref,
          child_exit_status: ProcessExitStatus)
        =>
          match child_exit_status
          | Exited(0) =>
            let expected: Array[String] val =
              ifdef windows then
                ["he"; "lloc"; "ar"; "l! \r"]
              else
                ["he"; "llo "; "th"; "ere!"]
              end
            _h.assert_array_eq[String](_out, expected)
            _h.complete(true)
          else
            _h.fail("child exited with: " + child_exit_status.string())
            _h.complete(false)
          end
      end end

    try
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)

      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let path = FilePath(file_auth, _EchoPath(path_resolver)?)
      let args: Array[String] val =
        ifdef windows then
          ["cmd"; "/c"; "echo"; "hellocarl!"]
        else
          ["echo"; "hello there!"]
        end
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
      end
      h.long_test(30_000_000_000)
    else
      h.fail("Could not create FilePath!")
    end

class \nodoc\ iso _TestWritevOrdering is UnitTest
  fun name(): String => "process/WritevOrdering"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) =>
    let expected: USize = ifdef windows then 13 else 11 end
    let notifier: ProcessNotify iso = _ProcessClient(expected, "", 0, h)
    try
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)

      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let path = FilePath(file_auth, _CatCommand.path(path_resolver)?)
      let args: Array[String] val = _CatCommand.args()
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.writev(["one"; "two"; "three"])
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
      end
      h.long_test(30_000_000_000)
    else
      h.fail("Could not create FilePath!")
    end

class \nodoc\ iso _TestPrintvOrdering is UnitTest
  fun name(): String => "process/PrintvOrdering"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) =>
    let expected: USize = ifdef windows then 17 else 14 end
    let notifier: ProcessNotify iso = _ProcessClient(expected, "", 0, h)
    try
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)

      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let path = FilePath(file_auth, _CatCommand.path(path_resolver)?)
      let args: Array[String] val = _CatCommand.args()
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.printv(["one"; "two"; "three"])
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
      end
      h.long_test(30_000_000_000)
    else
      h.fail("Could not create FilePath!")
    end

class \nodoc\ iso _TestWriteAfterDoneWritingIsDropped is UnitTest
  """
  After `done_writing()`, data passed to `write`, `print`, `writev`, and
  `printv` is silently dropped. The initial write is large enough to overflow
  the pipe buffer, so data is still pending when `done_writing()` arrives and
  STDIN remains open. Without the `_done_writing` guard, `writev` and `printv`
  would push their data onto the pending queue and it would reach the child.
  """
  fun name(): String => "process/write-after-done-writing-is-dropped"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.complete(true)
    else
      let big: USize = 200_000
      let first: Array[U8] val = recover Array[U8].init('a', big) end
      let notifier: ProcessNotify iso = _ProcessClient(big, "", 0, h)
      try
        let process_auth = StartProcessAuth(h.env.root)
        let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
        let file_auth = FileAuth(h.env.root)

        let path_resolver = _PathResolver(h.env.vars, file_auth)
        let path = FilePath(file_auth, _CatCommand.path(path_resolver)?)
        let args: Array[String] val = _CatCommand.args()
        let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

        match \exhaustive\ StartProcess(
          process_auth,
          backpressure_auth,
          consume notifier,
          path,
          args,
          vars)
        | let pm: ProcessMonitor =>
          pm.write(first)
          pm.done_writing()
          pm.write("W")
          pm.print("P")
          pm.writev(["V1"; "V2"])
          pm.printv(["Q1"; "Q2"])
          h.dispose_when_done(pm)
        | let err: ProcessError =>
          h.fail("StartProcess failed: " + err.string())
        end
        h.long_test(30_000_000_000)
      else
        h.fail("Could not create FilePath!")
      end
    end

class \nodoc\ _TestChdir is UnitTest
  fun name(): String => "process/Chdir"
  fun exclusion_group(): String => "process-monitor"

  fun ref apply(h: TestHelper) ? =>
    let process_auth = StartProcessAuth(h.env.root)
    let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
    let file_auth = FileAuth(h.env.root)

    let parent = Path.dir(Path.cwd())
    let notifier: ProcessNotify iso =
      _ProcessClient(
        parent.size() + (ifdef windows then 2 else 1 end),
        "",
        0,
        h)

    let path_resolver = _PathResolver(h.env.vars, file_auth)
    let path = FilePath(file_auth, _PwdPath(path_resolver)?)
    let args: Array[String] val = _PwdArgs()
    let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

    match \exhaustive\ StartProcess(
      process_auth,
      backpressure_auth,
      consume notifier,
      path,
      args,
      vars,
      FilePath(file_auth, parent))
    | let pm: ProcessMonitor =>
      pm.done_writing()
      h.dispose_when_done(pm)
    | let err: ProcessError =>
      h.fail("StartProcess failed: " + err.string())
    end
    h.long_test(30_000_000_000)

class \nodoc\ _TestBadChdir is UnitTest
  fun name(): String => "process/BadChdir"
  fun exclusion_group(): String => "process-monitor"

  fun ref apply(h: TestHelper) ? =>
    let badpath = Path.abs(Path.random(10))
    let process_auth = StartProcessAuth(h.env.root)
    let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
    let file_auth = FileAuth(h.env.root)
    let path_resolver = _PathResolver(h.env.vars, file_auth)
    let path = FilePath(file_auth, _PwdPath(path_resolver)?)
    let args: Array[String] val = _PwdArgs()
    let vars: Array[String] val = []
    let bad_wdir = FilePath(file_auth, badpath)

    ifdef windows then
      // Windows CreateProcess fails synchronously for a bad working directory,
      // so StartProcess returns the error rather than reporting it through the
      // notifier; there is no fork/exec split to defer it to.
      let notifier = _NoStartNotify(h)
      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars,
        bad_wdir)
      | let pm: ProcessMonitor =>
        h.fail("StartProcess should have returned an error")
        pm.dispose()
      | let err: ProcessError =>
        h.assert_true(err.error_type is ChdirError)
      end
    else
      let notifier: ProcessNotify iso = _FailAndExitClient(h, ChdirError)
      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars,
        bad_wdir)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
      end
      h.long_test(30_000_000_000)
    end

class \nodoc\ _TestBadExec is UnitTest
  let _bad_exec_sh_contents: String =
    """
    #!/usr/bin/please-dont-exist

    true
    """
  var _tmp_dir: (FilePath | None) = None
  var _bad_exec_path: (FilePath | None) = None

  fun name(): String => "process/BadExec"
  fun exclusion_group(): String => "process-monitor"

  fun ref set_up(h: TestHelper) ? =>
    let file_auth = FileAuth(h.env.root)
    ifdef windows then
      _bad_exec_path = FilePath(file_auth, "C:\\Windows\\system.ini")
    else
      let tmp_dir =
        FilePath.mkdtemp(
          file_auth, "pony_stdlib_test_process_bad_exec")?
      _tmp_dir = tmp_dir
      let bad_exec_path = tmp_dir.join("_bad_exec.sh")?
      _bad_exec_path = bad_exec_path
      let file = File(bad_exec_path)
      file.write(_bad_exec_sh_contents)
      if not file.chmod(FileMode .> exec()) then error end
    end

  fun ref tear_down(h: TestHelper) =>
    try (_tmp_dir as FilePath).remove() end

  fun ref apply(h: TestHelper) =>
    try
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let path = _bad_exec_path as FilePath

      ifdef windows then
        // Windows CreateProcess fails synchronously on a non-executable
        // file, so StartProcess returns the error rather than reporting
        // it through the notifier.
        let notifier = _NoStartNotify(h)
        match \exhaustive\ StartProcess(
          process_auth,
          backpressure_auth,
          consume notifier,
          path,
          [],
          [])
        | let pm: ProcessMonitor =>
          h.fail("StartProcess should have returned an error")
          pm.dispose()
        | let err: ProcessError =>
          h.assert_true(err.error_type is ExecveError)
        end
      else
        let notifier: ProcessNotify iso = _FailAndExitClient(h, ExecveError)
        match \exhaustive\ StartProcess(
          process_auth,
          backpressure_auth,
          consume notifier,
          path,
          [],
          [])
        | let pm: ProcessMonitor =>
          pm.done_writing()
          h.dispose_when_done(pm)
        | let err: ProcessError =>
          h.fail("StartProcess failed: " + err.string())
        end
        h.long_test(30_000_000_000)
      end
    else
      h.fail("bad_exec_path not set!")
    end

class \nodoc\ iso _TestStdinWriteBuf is UnitTest
  var _pm: (ProcessMonitor | None) = None
  let _test_start: U64 = Time.nanos()

  fun name(): String => "process/STDIN-WriteBuf"
  fun exclusion_group(): String => "process-monitor"

  fun ref apply(h: TestHelper) =>
    let pipe_cap: USize = 65536
    let message: Array[U8] val = recover Array[U8].init('\n', pipe_cap + 1) end
    let out_size = ifdef windows then message.size() * 2 else message.size() end
    let notifier: ProcessNotify iso = _ProcessClient(out_size, "", 0, h)
    try
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)

      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let path = FilePath(file_auth, _CatCommand.path(path_resolver)?)
      let args: Array[String] val = _CatCommand.args()
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        _pm = pm
        pm.write(message)
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
      end
      h.long_test(30_000_000_000)
    else
      h.fail("Error running STDIN-WriteBuf test")
    end

  fun timed_out(h: TestHelper) =>
    h.log("_TestStdinWriteBuf.timed_out: ran for " +
      (Time.nanos() - _test_start).string() + " ns")
    try (_pm as ProcessMonitor).dispose() end

class \nodoc\ iso _TestStdinWriteBufContent is UnitTest
  """
  Data larger than the pipe buffer reaches the child in order. The pipe
  takes only part of the data in one write, so the rest is written from
  where the last write stopped. `cat` echoes the data, and every byte must
  come back unchanged. The test sends 256 KiB, so it covers the resume only
  where a pipe holds less than that; Linux pipes hold 64 KiB by default.
  """
  var _pm: (ProcessMonitor | None) = None

  fun name(): String => "process/STDIN-WriteBuf-content"
  fun exclusion_group(): String => "process-monitor"

  fun ref apply(h: TestHelper) =>
    ifdef windows then
      // `find`, the Windows stand-in for `cat`, changes line endings.
      h.complete(true)
    else
      let size: USize = 256 * 1024
      let message: Array[U8] val =
        recover val
          let a = Array[U8](size)
          var i: USize = 0
          while i < size do
            a.push((i % 251).u8())
            i = i + 1
          end
          a
        end
      try
        let process_auth = StartProcessAuth(h.env.root)
        let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
        let file_auth = FileAuth(h.env.root)

        let path_resolver = _PathResolver(h.env.vars, file_auth)
        let path = FilePath(file_auth, _CatCommand.path(path_resolver)?)
        let args: Array[String] val = _CatCommand.args()
        let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

        match \exhaustive\ StartProcess(
          process_auth,
          backpressure_auth,
          _EchoCheckClient(message, h),
          path,
          args,
          vars)
        | let pm: ProcessMonitor =>
          _pm = pm
          pm.write(message)
          pm.done_writing()
          h.dispose_when_done(pm)
        | let err: ProcessError =>
          h.fail("StartProcess failed: " + err.string())
        end
        h.long_test(30_000_000_000)
      else
        h.fail("Error running STDIN-WriteBuf-content test")
      end
    end

  fun timed_out(h: TestHelper) =>
    try (_pm as ProcessMonitor).dispose() end

class \nodoc\ _EchoCheckClient is ProcessNotify
  let _expected: Array[U8] val
  let _h: TestHelper
  embed _received: Array[U8] = _received.create()

  new iso create(expected: Array[U8] val, h: TestHelper) =>
    _expected = expected
    _h = h

  fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
    _received.append(consume data)

  fun ref failed(process: ProcessMonitor ref, actual: ProcessError) =>
    _h.fail(actual.string())
    _h.complete(false)

  fun ref dispose(process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    _h.assert_eq[USize](_expected.size(), _received.size())
    var i: USize = 0
    while i < _expected.size().min(_received.size()) do
      try
        if _expected(i)? != _received(i)? then
          _h.fail("first wrong byte at index " + i.string())
          break
        end
      end
      i = i + 1
    end
    _h.complete(true)

class \nodoc\ _TestWaitingOnClosedProcessTwice is UnitTest
  """
  #5765 regression, real process: dispose() twice must report the exit status
  exactly once. We start a short-lived process, let it finish, then send two
  dispose() messages and verify the notifier's dispose fires only once.
  """
  var _timers: (Timers | None) = None

  fun name(): String => "process/wait-on-closed-process-twice"
  fun exclusion_group(): String => "process-monitor"

  fun ref tear_down(h: TestHelper) =>
    try (_timers as Timers).dispose() end

  fun ref apply(h: TestHelper) ? =>
    let process_auth = StartProcessAuth(h.env.root)
    let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
    let file_auth = FileAuth(h.env.root)

    let path_resolver = _PathResolver(h.env.vars, file_auth)
    let path = FilePath(file_auth, _SleepPath(path_resolver)?)
    let args = _SleepArgs(1)
    let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

    let timers = Timers
    _timers = timers

    let pn =
      object iso is ProcessNotify
      var n: USize = 0
      fun ref dispose(pm: ProcessMonitor ref, status: ProcessExitStatus) =>
        n = n + 1
        h.log("dispose() called " + n.string() + " time")
        match status
        | Exited(0) => h.log("child exited")
        else
          h.fail("child did not exit cleanly")
          h.complete(false)
          return
        end

        if n == 1 then
          let timer2 =
            Timer(
              object iso is TimerNotify
                fun ref apply(timer: Timer, count: U64): Bool =>
                  if n == 1 then
                    h.complete(true)
                  else
                    h.fail("notifier received dispose() more than once")
                    h.complete(false)
                  end
                  true
              end,
              500_000_000,
              0)
          timers(consume timer2)
        end
    end

    match \exhaustive\ StartProcess(
      process_auth,
      backpressure_auth,
      consume pn,
      path,
      args,
      vars)
    | let pm: ProcessMonitor =>
      let timer1 =
        Timer(
          object iso is TimerNotify
            fun ref apply(timer: Timer, count: U64): Bool =>
              pm.dispose()
              pm.dispose()
              true
          end,
          3_000_000_000,
          0)
      timers(consume timer1)
    | let err: ProcessError =>
      h.fail("StartProcess failed: " + err.string())
    end
    h.long_test(10_000_000_000)

primitive \nodoc\ _EchoPath
  fun apply(path_resolver: _PathResolver): String ? =>
    ifdef windows then
      "C:\\Windows\\System32\\cmd.exe"
    else
      path_resolver.resolve("echo")?.path
    end

primitive \nodoc\ _PwdPath
  fun apply(path_resolver: _PathResolver): String ? =>
    ifdef windows then
      "C:\\Windows\\System32\\cmd.exe"
    else
      path_resolver.resolve("pwd")?.path
    end

primitive \nodoc\ _PwdArgs
  fun apply(): Array[String] val =>
    ifdef windows then
      ["cmd"; "/c"; "cd"]
    else
      ["pwd"]
    end

primitive \nodoc\ _FDUPFD
  fun apply(): I32 => 0

primitive \nodoc\ _SleepPath
  fun apply(path_resolver: _PathResolver): String ? =>
    ifdef windows then
      "C:\\Windows\\System32\\ping.exe"
    else
      path_resolver.resolve("sleep")?.path
    end

primitive \nodoc\ _SleepArgs
  fun apply(seconds: USize): Array[String] val =>
    ifdef windows then
      ["ping"; "127.0.0.1"; "-n"; seconds.string()]
    else
      ["sleep"; seconds.string()]
    end

class \nodoc\ _NoStartNotify is ProcessNotify
  let _h: TestHelper

  new iso create(h: TestHelper) =>
    _h = h

  fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
    _h.fail("stdout shouldn't be called")

  fun ref stderr(process: ProcessMonitor ref, data: Array[U8] iso) =>
    _h.fail("stderr shouldn't be called")

  fun ref failed(process: ProcessMonitor ref, actual: ProcessError) =>
    _h.fail("failed shouldn't be called")

  fun ref dispose(process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    _h.fail("dispose shouldn't be called")

class \nodoc\ _ProcessClient is ProcessNotify
  let _out: USize
  let _err: String
  let _exit_code: I32
  let _h: TestHelper
  var _d_stdout_chars: USize = 0
  let _d_stderr: String ref = String
  let _expected_err: (ProcessError | None)

  new iso create(
    out: USize,
    err: String,
    exit_code: I32,
    h: TestHelper,
    expected_err: (ProcessError | None) = None)
  =>
    _out = out
    _err = err
    _exit_code = exit_code
    _expected_err = expected_err
    _h = h

  fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
    _h.log("\tReceived from stdout: " + data.size().string() + " bytes")
    _d_stdout_chars = _d_stdout_chars + data.size()

  fun ref stderr(process: ProcessMonitor ref, data: Array[U8] iso) =>
    _h.log("\tReceived from stderr: " + data.size().string() + " bytes")
    _d_stderr.append(consume data)

  fun ref failed(process: ProcessMonitor ref, actual: ProcessError) =>
    match _expected_err
    | let expected: ProcessError =>
      if actual.error_type is expected.error_type then
        _h.complete(true)
      else
        _h.fail("Expected '" + expected.string() + "'; actual was '" +
          actual.string() + "'")
      end
    else
      _h.fail(actual.string())
    end

  fun ref dispose(process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    match \exhaustive\ child_exit_status
    | let e: Exited =>
      _h.log("dispose: child exit code: " + e.exit_code().string())
      _h.assert_eq[I32](_exit_code, e.exit_code())
    | let s: Signaled =>
      _h.log("dispose: child terminated by signal: " + s.signal().string())
      _h.fail("didn't expect that.")
    end
    _h.assert_eq[USize](_out, _d_stdout_chars)
    _h.assert_eq[USize](_err.size(), _d_stderr.size())
    _h.assert_eq[String box](_err, _d_stderr)
    _h.complete(true)

// --------------------------------------------------------------------------
// The redesign's motivating cases, continued
// --------------------------------------------------------------------------
class \nodoc\ iso _TestGrandchildDeliversBufferedOutput is UnitTest
  """
  The child writes output, then backgrounds a long-lived grandchild that
  inherits stdout, then exits. The child's own output must be delivered before
  `dispose`, and `dispose` must arrive promptly (well under the grandchild's
  life), not wait for the grandchild.
  """
  fun name(): String => "process/grandchild-delivers-buffered-output"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) ? =>
    ifdef windows then
      h.complete(true)
    else
      let notifier: ProcessNotify iso = _ProcessClient(6, "", 0, h)
      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path = FilePath(file_auth, "/bin/sh")
      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let sleep = path_resolver.resolve("sleep")?.path
      let args: Array[String] val =
        ["sh"; "-c"; "echo hello; \"$1\" 30 & exit 0"; "sh"; sleep]
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
      end
      h.long_test(10_000_000_000)
    end

class \nodoc\ iso _TestChildClosesOutputKeepsRunning is UnitTest
  """
  The child closes its own stdout and stderr, then keeps running and exits on
  its own while we still hold its stdin open. Closing output must not tear the
  monitor down; the exit is reported from the exit event when the child
  actually exits.
  """
  fun name(): String => "process/child-closes-output-keeps-running"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) ? =>
    ifdef windows then
      h.complete(true)
    else
      let notifier =
        object iso is ProcessNotify
          fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
            h.fail("failed: " + err.string())
            h.complete(false)

          fun ref dispose(process: ProcessMonitor ref,
            status: ProcessExitStatus)
          =>
            match status
            | Exited(5) => h.complete(true)
            else
              h.fail("expected Exited(5), got " + status.string())
              h.complete(false)
            end
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path = FilePath(file_auth, "/bin/sh")
      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let sleep = path_resolver.resolve("sleep")?.path
      // close stdout+stderr, sleep, exit 5 — all while we hold stdin open.
      let args: Array[String] val =
        ["sh"; "-c"; "exec 1>&- 2>&-; \"$1\" 1; exit 5"; "sh"; sleep]
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        // Deliberately do not call done_writing(): stdin stays open.
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
      end
      h.long_test(10_000_000_000)
    end

class \nodoc\ iso _TestBackpressureAppliedThenReleased is UnitTest
  """
  A child that ignores its stdin, written more than a pipe buffer, makes the
  monitor queue the overflow and apply backpressure. Disposing must release it.
  The test asserts backpressure was applied first, so a never-applies
  implementation cannot pass.
  """
  fun name(): String => "process/backpressure-applied-then-released"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) ? =>
    ifdef windows then
      h.complete(true)
    else
      let notifier =
        object iso is ProcessNotify
          fun ref dispose(process: ProcessMonitor ref,
            status: ProcessExitStatus)
          =>
            None
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let path = FilePath(file_auth, _SleepPath(path_resolver)?)
      let args: Array[String] val = ["sleep"; "5"]
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      // 256 KB, well over a default pipe buffer, so the write queues and
      // applies backpressure.
      let message: Array[U8] val = recover Array[U8].init('x', 262144) end

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.write(message)
        let applied_q = Promise[Bool]
        pm._test_query_backpressure(applied_q)
        applied_q.next[None]({(applied)(h, pm) =>
          h.assert_true(
            applied,
            "backpressure should be applied after an over-buffer write")
          pm.dispose()
          let released_q = Promise[Bool]
          pm._test_query_backpressure(released_q)
          released_q.next[None]({(still)(h) =>
            if still then
              h.fail("backpressure still applied after dispose")
              h.complete(false)
            else
              h.complete(true)
            end
          })
        })
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
      end
      h.long_test(10_000_000_000)
    end

// --------------------------------------------------------------------------
// State-machine invariants via the injectable _Process seam
// --------------------------------------------------------------------------
class \nodoc\ val _SpyResults
  let disposes: USize
  let failures: USize
  let kills: USize
  let kill_after_reap: Bool
  let last_status: (ProcessExitStatus | None)
  let backpressure_applied: Bool

  new val create(
    disposes': USize,
    failures': USize,
    kills': USize,
    kill_after_reap': Bool,
    last_status': (ProcessExitStatus | None),
    backpressure_applied': Bool)
  =>
    disposes = disposes'
    failures = failures'
    kills = kills'
    kill_after_reap = kill_after_reap'
    last_status = last_status'
    backpressure_applied = backpressure_applied'

  fun last_is(s: ProcessExitStatus): Bool =>
    match last_status
    | let x: ProcessExitStatus => x == s
    else
      false
    end

  fun string(): String =>
    recover val
      String
        .> append("disposes=" + disposes.string())
        .> append(" failures=" + failures.string())
        .> append(" kills=" + kills.string())
        .> append(" kill_after_reap=" + kill_after_reap.string())
        .> append(" backpressure=" + backpressure_applied.string())
    end

actor \nodoc\ _SpyRecorder
  var _kills: USize = 0
  var _disposes: USize = 0
  var _failures: USize = 0
  var _reaped: Bool = false
  var _kill_after_reap: Bool = false
  var _last_status: (ProcessExitStatus | None) = None

  be on_kill() =>
    _kills = _kills + 1
    if _reaped then _kill_after_reap = true end

  be on_reap() =>
    _reaped = true

  be on_dispose(s: ProcessExitStatus) =>
    _disposes = _disposes + 1
    _last_status = s

  be on_failed() =>
    _failures = _failures + 1

  be results(backpressure_applied: Bool, p: Promise[_SpyResults]) =>
    p(
      _SpyResults(
        _disposes,
        _failures,
        _kills,
        _kill_after_reap,
        _last_status,
        backpressure_applied))

class \nodoc\ _ProcessSpy is _Process
  """
  A stand-in for a real child. Records `kill()` to a recorder and returns a
  chosen result from `wait()`. The first `wait()` (the constructor probe)
  returns `_StillRunning`; a later `wait()` (a triggered exit) reaps. `lag`
  extends the `_StillRunning` window past the probe by that many `wait()` calls,
  standing in for waitpid trailing the OS exit notification. With `fail`, the
  reap returns `WaitpidError` instead of the status.
  """
  let _recorder: _SpyRecorder
  let _status: ProcessExitStatus
  let _lag: USize
  let _fail: Bool
  var _waits: USize = 0

  new create(
    recorder: _SpyRecorder,
    status: ProcessExitStatus,
    lag: USize = 0,
    fail: Bool = false)
  =>
    _recorder = recorder
    _status = status
    _lag = lag
    _fail = fail

  fun box kill() =>
    _recorder.on_kill()

  fun ref wait(): _WaitResult =>
    _waits = _waits + 1
    if _waits <= (1 + _lag) then
      _StillRunning
    elseif _fail then
      WaitpidError
    else
      _recorder.on_reap()
      _status
    end

  fun ref arm_exit_event(): AsioEventID =>
    AsioEvent.none()

  fun ref close_exit_source(event: AsioEventID) =>
    None

class \nodoc\ _SpyNotify is ProcessNotify
  let _recorder: _SpyRecorder

  new iso create(recorder: _SpyRecorder) =>
    _recorder = recorder

  fun ref dispose(process: ProcessMonitor ref, s: ProcessExitStatus) =>
    _recorder.on_dispose(s)

  fun ref failed(process: ProcessMonitor ref, e: ProcessError) =>
    _recorder.on_failed()

class \nodoc\ _ExpectDisposeClient is ProcessNotify
  """
  Completes the test when `dispose` reports the expected status. Used where the
  reap arrives after a retry that outlives the seam's settle query, so the test
  must wait on `dispose` itself rather than a one-shot settle.
  """
  let _h: TestHelper
  let _expected: ProcessExitStatus

  new iso create(h: TestHelper, expected: ProcessExitStatus) =>
    _h = h
    _expected = expected

  fun ref dispose(process: ProcessMonitor ref, s: ProcessExitStatus) =>
    if s == _expected then
      _h.complete(true)
    else
      _h.fail("expected dispose(" + _expected.string() + "), got " +
        s.string())
      _h.complete(false)
    end

  fun ref failed(process: ProcessMonitor ref, e: ProcessError) =>
    _h.fail("expected dispose, got failed(" + e.error_type.string() + ")")
    _h.complete(false)

class \nodoc\ _ExpectFailedClient is ProcessNotify
  """
  Completes the test when `failed` reports the expected error type. Mirrors
  `_ExpectDisposeClient` for the reap-error path.
  """
  let _h: TestHelper
  let _expected: ProcessErrorType

  new iso create(h: TestHelper, expected: ProcessErrorType) =>
    _h = h
    _expected = expected

  fun ref failed(process: ProcessMonitor ref, e: ProcessError) =>
    if e.error_type is _expected then
      _h.complete(true)
    else
      _h.fail("expected failed(" + _expected.string() + "), got " +
        e.error_type.string())
      _h.complete(false)
    end

  fun ref dispose(process: ProcessMonitor ref, s: ProcessExitStatus) =>
    _h.fail("expected failed, got dispose(" + s.string() + ")")
    _h.complete(false)

primitive \nodoc\ _Spy
  fun monitor(
    h: TestHelper,
    recorder: _SpyRecorder,
    status: ProcessExitStatus)
    : ProcessMonitor
  =>
    let bp_auth = ApplyReleaseBackpressureAuth(h.env.root)
    ProcessMonitor._create(
      bp_auth,
      _SpyNotify(recorder),
      recover iso _ProcessSpy(recorder, status) end,
      recover iso _Pipe.none() end,
      recover iso _Pipe.none() end,
      recover iso _Pipe.none() end,
      recover iso _Pipe.none() end)

  fun settle_then_check(
    h: TestHelper,
    pm: ProcessMonitor,
    recorder: _SpyRecorder,
    check: {(_SpyResults): (Bool, String)} val)
  =>
    // The query is sent after the driving events, so it resolves once all of
    // them have been processed by the (single-threaded) monitor actor.
    let bp = Promise[Bool]
    pm._test_query_backpressure(bp)
    bp.next[None]({(applied)(h, recorder, check) =>
      let rp = Promise[_SpyResults]
      recorder.results(applied, rp)
      rp.next[None]({(r)(h, check) =>
        (let ok, let msg) = check(r)
        if ok then
          h.complete(true)
        else
          h.fail(msg + " (" + r.string() + ")")
          h.complete(false)
        end
      })
    })

class \nodoc\ iso _TestExitReportsExactlyOnce is UnitTest
  """
  A duplicate exit event after the reap is a no-op: `dispose` fires once.
  """
  fun name(): String => "process/exit-reports-exactly-once"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) =>
    let recorder = _SpyRecorder
    let pm = _Spy.monitor(h, recorder, Exited(3))
    pm._test_trigger_exit()
    pm._test_trigger_exit()
    _Spy.settle_then_check(
      h,
      pm,
      recorder,
      {(r: _SpyResults): (Bool, String) =>
        ((r.disposes == 1) and r.last_is(Exited(3)) and
          (not r.kill_after_reap) and (not r.backpressure_applied),
          "expected exactly one dispose of Exited(3), " +
            "no kill after reap")
      })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestExitSignalRetriesUntilReapable is UnitTest
  """
  When the OS signals the child exited but waitpid still reports it running for
  a few polls, the monitor retries the reap until the status appears and reports
  the exit. Pins the retry that covers the window where waitpid trails the OS
  exit notification (the macOS EVFILT_PROC ESRCH race).
  """
  fun name(): String => "process/exit-signal-retries-until-reapable"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) =>
    let recorder = _SpyRecorder
    let bp_auth = ApplyReleaseBackpressureAuth(h.env.root)
    // lag = 5: the probe and the first five exit-signal reaps return
    // `_StillRunning`; the reap converges only by retrying.
    let pm =
      ProcessMonitor._create(
        bp_auth,
        _ExpectDisposeClient(h, Exited(4)),
        recover iso _ProcessSpy(recorder, Exited(4), 5) end,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end)
    pm._test_trigger_exit()
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestRetryWhileDisposing is UnitTest
  """
  dispose() runs first, moving the monitor to `_Disposing`; the exit-signal reap
  then retries entirely within `_Disposing` and reports the exit once via
  `dispose`. Pins that the retry converges while the monitor is disposing.
  """
  fun name(): String => "process/retry-while-disposing"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) =>
    let recorder = _SpyRecorder
    let bp_auth = ApplyReleaseBackpressureAuth(h.env.root)
    let pm =
      ProcessMonitor._create(
        bp_auth,
        _ExpectDisposeClient(h, Exited(0)),
        recover iso _ProcessSpy(recorder, Exited(0), 3) end,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end)
    pm.dispose()
    pm._test_trigger_exit()
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestExitSignalReapErrorReportsFailed is UnitTest
  """
  A reap that errors after the exit signal (waitpid fails once the retry finally
  polls) reports `failed(WaitpidError)`. Pins the reap-error branch on the
  exit-signal path, which the other seam tests never reach.
  """
  fun name(): String => "process/exit-signal-reap-error-reports-failed"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) =>
    let recorder = _SpyRecorder
    let bp_auth = ApplyReleaseBackpressureAuth(h.env.root)
    // lag = 2, fail = true: the probe and two exit-signal reaps return
    // `_StillRunning`, then the reap returns `WaitpidError`.
    let pm =
      ProcessMonitor._create(
        bp_auth,
        _ExpectFailedClient(h, WaitpidError),
        recover iso
          _ProcessSpy(recorder, Exited(0), 2 where fail = true)
        end,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end)
    pm._test_trigger_exit()
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestDisposeThenExit is UnitTest
  """
  Client dispose() then the child exits: the child is killed once and the exit
  status is reported once.
  """
  fun name(): String => "process/dispose-then-exit"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) =>
    let recorder = _SpyRecorder
    let pm = _Spy.monitor(h, recorder, Exited(0))
    pm.dispose()
    pm._test_trigger_exit()
    _Spy.settle_then_check(
      h,
      pm,
      recorder,
      {(r: _SpyResults): (Bool, String) =>
        ((r.disposes == 1) and (r.kills == 1) and
          (not r.kill_after_reap),
          "expected one kill, one dispose, no kill after reap")
      })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestDoubleDispose is UnitTest
  """
  Two dispose() calls kill the child once and never report an exit that has not
  happened.
  """
  fun name(): String => "process/double-dispose"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) =>
    let recorder = _SpyRecorder
    let pm = _Spy.monitor(h, recorder, Exited(0))
    pm.dispose()
    pm.dispose()
    _Spy.settle_then_check(
      h,
      pm,
      recorder,
      {(r: _SpyResults): (Bool, String) =>
        ((r.kills == 1) and (r.disposes == 0) and
          (not r.backpressure_applied),
          "expected exactly one kill and no dispose")
      })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestNoKillAfterReap is UnitTest
  """
  #5765: dispose() after the child has been reaped never signals the reaped pid.
  """
  fun name(): String => "process/no-kill-after-reap"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) =>
    let recorder = _SpyRecorder
    let pm = _Spy.monitor(h, recorder, Exited(7))
    pm._test_trigger_exit()
    pm.dispose()
    _Spy.settle_then_check(
      h,
      pm,
      recorder,
      {(r: _SpyResults): (Bool, String) =>
        ((r.kills == 0) and (not r.kill_after_reap) and
          (r.disposes == 1) and r.last_is(Exited(7)),
          "expected no kill after reap and exactly one dispose")
      })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestWriteAfterExitIsDropped is UnitTest
  """
  A write() that arrives after the child has been reaped is dropped, not
  queued: it must not fire a second dispose or strand backpressure.
  """
  fun name(): String => "process/write-after-exit-is-dropped"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) =>
    let recorder = _SpyRecorder
    let pm = _Spy.monitor(h, recorder, Exited(0))
    pm._test_trigger_exit()
    pm.write("late data")
    pm.done_writing()
    _Spy.settle_then_check(
      h,
      pm,
      recorder,
      {(r: _SpyResults): (Bool, String) =>
        ((r.disposes == 1) and (not r.backpressure_applied),
          "a write after exit must not add a dispose or strand " +
            "backpressure")
      })
    h.long_test(5_000_000_000)

primitive \nodoc\ _ExpectSeam
  fun pipe_pair(): (_Pipe iso^, _Pipe iso^, U32) ? =>
    let reader = recover iso _Pipe.incoming()? end
    let far_fd = reader.far_fd
    let near_fd = reader.near_fd
    // Detach the write end so `ProcessMonitor._create`'s `begin()` does not
    // close the descriptor the test writer uses.
    reader.far_fd = -1
    let writer =
      recover iso
        let p = _Pipe.none()
        p.near_fd = far_fd
        p
      end
    (consume reader, consume writer, near_fd)

class \nodoc\ _ReapWriteProcess is _Process
  """
  A stand-in child whose reap `wait()` writes a payload to stderr synchronously
  on the monitor's actor turn before `_do_reap` runs `_drain()`, so the stderr
  data is guaranteed to be read during `_drain()` without racing ASIO.
  """
  let _h: TestHelper
  let _err_writer: _Pipe
  let _err_data: ByteSeq
  var _waits: USize = 0

  new iso create(
    h: TestHelper,
    err_writer: _Pipe iso,
    err_data: ByteSeq)
  =>
    _h = h
    _err_writer = consume err_writer
    _err_data = err_data

  fun box kill() =>
    None

  fun ref wait(): _WaitResult =>
    _waits = _waits + 1
    if _waits == 1 then
      _StillRunning
    else
      (let n, let err) = _err_writer.write(_err_data, 0)
      if (n < 0) or (n.usize() != _err_data.size()) then
        _h.fail(
          "reap stderr pipe write failed: n=" + n.string() +
          " errno=" + err.string())
        _h.complete(false)
      end
      _err_writer.close()
      Exited(0)
    end

  fun ref arm_exit_event(): AsioEventID =>
    AsioEvent.none()

  fun ref close_exit_source(event: AsioEventID) =>
    None

actor \nodoc\ _PipeWriter
  let _h: TestHelper
  let _pm: ProcessMonitor
  let _out: _Pipe
  let _err: _Pipe
  let _out_near_fd: U32
  let _err_near_fd: U32

  new create(
    h: TestHelper,
    pm: ProcessMonitor,
    out_writer: _Pipe iso,
    err_writer: _Pipe iso,
    out_near_fd: U32,
    err_near_fd: U32)
  =>
    _h = h
    _pm = pm
    _out = consume out_writer
    _err = consume err_writer
    _out_near_fd = out_near_fd
    _err_near_fd = err_near_fd

  be write_stdout(data: ByteSeq, p: Promise[None], settle_turns: USize = 1) =>
    (let n, let err) = _out.write(data, 0)
    if (n < 0) or (n.usize() != data.size()) then
      _h.fail(
        "stdout pipe write failed: n=" + n.string() +
        " errno=" + err.string())
      _h.complete(false)
      return
    end
    _pm._read_again(_out_near_fd)
    _settle(_pm, settle_turns, p)

  be write_stderr(data: ByteSeq, p: Promise[None]) =>
    (let n, let err) = _err.write(data, 0)
    if (n < 0) or (n.usize() != data.size()) then
      _h.fail(
        "stderr pipe write failed: n=" + n.string() +
        " errno=" + err.string())
      _h.complete(false)
      return
    end
    _pm._read_again(_err_near_fd)
    _settle(_pm, 1, p)

  be write_stdout_and_exit(data: ByteSeq) =>
    (let n, let err) = _out.write(data, 0)
    if (n < 0) or (n.usize() != data.size()) then
      _h.fail(
        "stdout pipe write failed: n=" + n.string() +
        " errno=" + err.string())
      _h.complete(false)
      return
    end
    // Leave `_out` open (as when a grandchild inherits stdout) so `_drain()`
    // stops on EAGAIN rather than closing `_stdout` on EOF.
    _pm._test_trigger_exit()

  be close_and_exit() =>
    _out.close()
    _err.close()
    _pm._test_trigger_exit()

  be dispose() =>
    _out.close()
    _err.close()

  fun tag _settle(pm: ProcessMonitor, remaining: USize, done: Promise[None]) =>
    if remaining == 0 then
      done(None)
      return
    end
    let bp = Promise[Bool]
    pm._test_query_backpressure(bp)
    bp.next[None]({(_)(self = this, pm, r = remaining - 1, done) =>
      self._settle(pm, r, done)
    })

class \nodoc\ iso _TestExpectAccumulatesShortReadsAndInterleavedStderr
  is UnitTest
  """
  Short stdout reads accumulate across turns until `expect` bytes arrive,
  interleaved stderr reads neither clobber nor wait for stdout, and incomplete
  trailing bytes at EOF are discarded.
  """
  fun name(): String =>
    "process/expect-accumulates-short-reads-and-interleaved-stderr"

  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) ? =>
    (let out_pipe, let out_writer, let out_fd) = _ExpectSeam.pipe_pair()?
    (let err_pipe, let err_writer, let err_fd) =
      try
        _ExpectSeam.pipe_pair()?
      else
        out_pipe.close()
        out_writer.close()
        error
      end

    let notifier =
      recover object is ProcessNotify
        let _out: Array[String] = Array[String]
        let _err: Array[String] = Array[String]

        fun ref created(process: ProcessMonitor ref) =>
          process.expect(4)

        fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
          _out.push(String.from_array(consume data))

        fun ref stderr(process: ProcessMonitor ref, data: Array[U8] iso) =>
          _err.push(String.from_array(consume data))

        fun ref dispose(
          process: ProcessMonitor ref,
          status: ProcessExitStatus)
        =>
          h.assert_eq[ProcessExitStatus](Exited(0), status)
          h.assert_array_eq[String](["abcd"; "efgh"], _out)
          h.assert_array_eq[String](["ERR!"], _err)
          h.complete(true)
      end end

    let recorder = _SpyRecorder
    let pm =
      ProcessMonitor._create(
        ApplyReleaseBackpressureAuth(h.env.root),
        consume notifier,
        recover iso _ProcessSpy(recorder, Exited(0)) end,
        recover iso _Pipe.none() end,
        consume out_pipe,
        consume err_pipe,
        recover iso _Pipe.none() end)
    let writer =
      _PipeWriter(h, pm, consume out_writer, consume err_writer, out_fd, err_fd)
    h.dispose_when_done(pm)
    h.dispose_when_done(writer)

    let p1 = Promise[None]
    writer.write_stdout("ab", p1)
    p1.next[None]({(_)(writer) =>
      let p2 = Promise[None]
      writer.write_stderr("ERR!", p2)
      p2.next[None]({(_)(writer) =>
        let p3 = Promise[None]
        writer.write_stdout("cd", p3)
        p3.next[None]({(_)(writer) =>
          let p4 = Promise[None]
          writer.write_stdout("efghxy", p4)
          p4.next[None]({(_)(writer) =>
            writer.close_and_exit()
          })
        })
      })
    })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestExpectLoweredFromStderrDeliversBuffered is UnitTest
  """
  Lowering `expect` (or setting it to 0) from `stderr` delivers buffered stdout
  bytes that satisfy the new threshold without waiting for another stdout read,
  while holding bytes below the current threshold until the next transition.
  """
  fun name(): String => "process/expect-lowered-from-stderr-delivers-buffered"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) ? =>
    (let out_pipe, let out_writer, let out_fd) = _ExpectSeam.pipe_pair()?
    (let err_pipe, let err_writer, let err_fd) =
      try
        _ExpectSeam.pipe_pair()?
      else
        out_pipe.close()
        out_writer.close()
        error
      end

    let got_ef = Promise[None]
    let got_g = Promise[None]

    let notifier =
      recover object is ProcessNotify
        let _out: Array[String] = Array[String]
        var _phase: USize = 0

        fun ref created(process: ProcessMonitor ref) =>
          process.expect(10)

        fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
          let s: String val = String.from_array(consume data)
          _out.push(s)
          if _out.size() <= 3 then
            h.assert_eq[USize](1, _phase)
          else
            h.assert_eq[USize](2, _phase)
          end
          if _out.size() == 3 then
            got_ef(None)
          elseif _out.size() == 4 then
            got_g(None)
          end

        fun ref stderr(process: ProcessMonitor ref, data: Array[U8] iso) =>
          let s: String val = String.from_array(consume data)
          if s == "1" then
            h.assert_eq[USize](0, _out.size())
            _phase = 1
            process.expect(2)
          elseif s == "2" then
            h.assert_eq[USize](3, _out.size())
            _phase = 2
            process.expect(0)
          end

        fun ref dispose(
          process: ProcessMonitor ref,
          status: ProcessExitStatus)
        =>
          h.assert_eq[ProcessExitStatus](Exited(0), status)
          h.assert_array_eq[String](["ab"; "cd"; "ef"; "g"], _out)
          h.complete(true)
      end end

    let recorder = _SpyRecorder
    let pm =
      ProcessMonitor._create(
        ApplyReleaseBackpressureAuth(h.env.root),
        consume notifier,
        recover iso _ProcessSpy(recorder, Exited(0)) end,
        recover iso _Pipe.none() end,
        consume out_pipe,
        consume err_pipe,
        recover iso _Pipe.none() end)
    let writer =
      _PipeWriter(h, pm, consume out_writer, consume err_writer, out_fd, err_fd)
    h.dispose_when_done(pm)
    h.dispose_when_done(writer)

    let p1 = Promise[None]
    writer.write_stdout("abcdefg", p1)
    p1.next[None]({(_)(writer) =>
      let p2 = Promise[None]
      writer.write_stderr("1", p2)
    })
    got_ef.next[None]({(_)(writer) =>
      let p3 = Promise[None]
      writer.write_stderr("2", p3)
    })
    got_g.next[None]({(_)(writer) =>
      writer.close_and_exit()
    })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestExpectLargerThanMaxSizeAndYield is UnitTest
  """
  An `expect` larger than `_max_size` (4096) grows the stdout buffer and
  preserves buffered bytes across a 4 KB yield turn before the rest arrives.
  """
  fun name(): String => "process/expect-larger-than-max-size-and-yield"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) ? =>
    (let out_pipe, let out_writer, let out_fd) = _ExpectSeam.pipe_pair()?
    let part1: String val = "a" * 5000
    let part2: String val = "b" * 2000
    let expected: String val = part1 + part2

    let notifier =
      recover object is ProcessNotify
        let _out: Array[String] = Array[String]

        fun ref created(process: ProcessMonitor ref) =>
          process.expect(7000)

        fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
          _out.push(String.from_array(consume data))

        fun ref dispose(
          process: ProcessMonitor ref,
          status: ProcessExitStatus)
        =>
          h.assert_eq[ProcessExitStatus](Exited(0), status)
          h.assert_eq[USize](1, _out.size())
          try
            h.assert_eq[String](expected, _out(0)?)
          else
            h.fail("missing expected stdout chunk")
          end
          h.complete(true)
      end end

    let recorder = _SpyRecorder
    let pm =
      ProcessMonitor._create(
        ApplyReleaseBackpressureAuth(h.env.root),
        consume notifier,
        recover iso _ProcessSpy(recorder, Exited(0)) end,
        recover iso _Pipe.none() end,
        consume out_pipe,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end)
    let writer =
      _PipeWriter(
        h,
        pm,
        consume out_writer,
        recover iso _Pipe.none() end,
        out_fd,
        -1)
    h.dispose_when_done(pm)
    h.dispose_when_done(writer)

    let p1 = Promise[None]
    // 5000 > 4096 triggers a yield via `_read_again`, so settle two turns:
    // the initial read turn and the yielded resume turn.
    writer.write_stdout(part1, p1, 2)
    p1.next[None]({(_)(writer, part2) =>
      let p2 = Promise[None]
      writer.write_stdout(part2, p2)
      p2.next[None]({(_)(writer) =>
        writer.close_and_exit()
      })
    })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestExpectYieldResumesUnreadPipe is UnitTest
  """
  A single stdout burst exceeding the 4 KB yield threshold leaves unread bytes
  in the pipe and resumes reading them via `_read_again` without another write
  or exit drain.
  """
  fun name(): String => "process/expect-yield-resumes-unread-pipe"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) ? =>
    (let out_pipe, let out_writer, let out_fd) = _ExpectSeam.pipe_pair()?
    // 10 x 1500 = 15000 bytes (< 16 KiB pipe buffer on every platform) needs
    // 3 read turns (7096 + 6000 + 1904), so the initial `_read_again` plus a
    // single ASIO edge event cannot finish without the yield's `_read_again`.
    let expected: Array[String] val =
      recover val
        let a = Array[String](10)
        var i: U8 = 0
        while i < 10 do
          let chunk = recover val Array[U8].init('a' + i, 1500) end
          a.push(String.from_array(chunk))
          i = i + 1
        end
        a
      end
    let burst: String val =
      recover val
        let s = String(15_000)
        for chunk in expected.values() do
          s.append(chunk)
        end
        s
      end
    let got_all = Promise[None]

    let notifier =
      recover object is ProcessNotify
        let _out: Array[String] = Array[String]

        fun ref created(process: ProcessMonitor ref) =>
          process.expect(1500)

        fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
          _out.push(String.from_array(consume data))
          if _out.size() == 10 then
            got_all(None)
          end

        fun ref dispose(
          process: ProcessMonitor ref,
          status: ProcessExitStatus)
        =>
          h.assert_eq[ProcessExitStatus](Exited(0), status)
          h.assert_array_eq[String](expected, _out)
          h.complete(true)
      end end

    let recorder = _SpyRecorder
    let pm =
      ProcessMonitor._create(
        ApplyReleaseBackpressureAuth(h.env.root),
        consume notifier,
        recover iso _ProcessSpy(recorder, Exited(0)) end,
        recover iso _Pipe.none() end,
        consume out_pipe,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end)
    let writer =
      _PipeWriter(
        h,
        pm,
        consume out_writer,
        recover iso _Pipe.none() end,
        out_fd,
        -1)
    h.dispose_when_done(pm)
    h.dispose_when_done(writer)

    let p1 = Promise[None]
    writer.write_stdout(burst, p1)
    got_all.next[None]({(_)(writer) =>
      writer.close_and_exit()
    })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestExpectReallocatesChoppedBuffer is UnitTest
  """
  When `chop` leaves buffered tail bytes filling the remainder of `_read_buf`,
  `_ensure_stdout_buf` reallocates the chopped buffer while preserving those
  bytes so the next read completes the chunk.
  """
  fun name(): String => "process/expect-reallocates-chopped-buffer"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) ? =>
    (let out_pipe, let out_writer, let out_fd) = _ExpectSeam.pipe_pair()?
    // 3000 + 1096 == 4096 (`_max_size`), so chopping 3000 leaves 1096 buffered
    // bytes with 0 free bytes remaining in `_read_buf`.
    let first: String val = "a" * 3000
    let tail: String val = "b" * 1096
    let rest: String val = "c" * 1904
    let burst: String val = first + tail
    let second: String val = tail + rest

    let notifier =
      recover object is ProcessNotify
        let _out: Array[String] = Array[String]

        fun ref created(process: ProcessMonitor ref) =>
          process.expect(3000)

        fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
          _out.push(String.from_array(consume data))

        fun ref dispose(
          process: ProcessMonitor ref,
          status: ProcessExitStatus)
        =>
          h.assert_eq[ProcessExitStatus](Exited(0), status)
          h.assert_eq[USize](2, _out.size())
          try
            h.assert_eq[String](first, _out(0)?)
            h.assert_eq[String](second, _out(1)?)
          else
            h.fail("missing expected stdout chunks")
          end
          h.complete(true)
      end end

    let recorder = _SpyRecorder
    let pm =
      ProcessMonitor._create(
        ApplyReleaseBackpressureAuth(h.env.root),
        consume notifier,
        recover iso _ProcessSpy(recorder, Exited(0)) end,
        recover iso _Pipe.none() end,
        consume out_pipe,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end)
    let writer =
      _PipeWriter(
        h,
        pm,
        consume out_writer,
        recover iso _Pipe.none() end,
        out_fd,
        -1)
    h.dispose_when_done(pm)
    h.dispose_when_done(writer)

    let p1 = Promise[None]
    writer.write_stdout(burst, p1)
    p1.next[None]({(_)(writer, rest) =>
      let p2 = Promise[None]
      writer.write_stdout(rest, p2)
      p2.next[None]({(_)(writer) =>
        writer.close_and_exit()
      })
    })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestExpectChangeInsideStdout is UnitTest
  """
  Changing `expect` from inside `ProcessNotify.stdout` while bytes remain
  buffered: raising `expect` above `_max_size` preserves the buffered tail on
  growth, lowering back down shrinks the empty buffer, and setting `expect(0)`
  flushes the buffered remainder in the same turn.
  """
  fun name(): String => "process/expect-change-inside-stdout"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) ? =>
    (let out_pipe, let out_writer, let out_fd) = _ExpectSeam.pipe_pair()?
    let body_rest: String val = "z" * 5998
    let expected_body: String val = "XY" + body_rest

    let notifier =
      recover object is ProcessNotify
        let _out: Array[String] = Array[String]

        fun ref created(process: ProcessMonitor ref) =>
          process.expect(4)

        fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
          _out.push(String.from_array(consume data))
          if _out.size() == 1 then
            // "XY" is buffered inside a 4092-byte chopped buffer; raising
            // expect above `_max_size` exercises truncating `_read_buf` to
            // `_read_len` before growing.
            process.expect(6000)
          elseif _out.size() == 2 then
            process.expect(4)
          elseif _out.size() == 3 then
            // "tail" is already buffered; switching to 0 must deliver it
            // immediately within the same `_deliver_stdout` loop.
            process.expect(0)
          end

        fun ref dispose(
          process: ProcessMonitor ref,
          status: ProcessExitStatus)
        =>
          h.assert_eq[ProcessExitStatus](Exited(0), status)
          h.assert_array_eq[String](
            ["abcd"; expected_body; "1234"; "tail"],
            _out)
          h.complete(true)
      end end

    let recorder = _SpyRecorder
    let pm =
      ProcessMonitor._create(
        ApplyReleaseBackpressureAuth(h.env.root),
        consume notifier,
        recover iso _ProcessSpy(recorder, Exited(0)) end,
        recover iso _Pipe.none() end,
        consume out_pipe,
        recover iso _Pipe.none() end,
        recover iso _Pipe.none() end)
    let writer =
      _PipeWriter(
        h,
        pm,
        consume out_writer,
        recover iso _Pipe.none() end,
        out_fd,
        -1)
    h.dispose_when_done(pm)
    h.dispose_when_done(writer)

    let p1 = Promise[None]
    writer.write_stdout("abcdXY", p1)
    p1.next[None]({(_)(writer, body_rest) =>
      let p2 = Promise[None]
      // 5998 > 4096 triggers a yield via `_read_again`.
      writer.write_stdout(body_rest, p2, 2)
      p2.next[None]({(_)(writer) =>
        let p3 = Promise[None]
        writer.write_stdout("1234tail", p3)
        p3.next[None]({(_)(writer) =>
          writer.close_and_exit()
        })
      })
    })
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestExpectLoweredFromStderrDuringDrain is UnitTest
  """
  If `stderr` lowers `expect` during the reap-edge `_drain()` while `_stdout`
  is still open with buffered bytes, `_drain()` delivers those bytes before
  `_close_all()` discards them and `dispose` fires.
  """
  fun name(): String => "process/expect-lowered-from-stderr-during-drain"
  fun exclusion_group(): String => "process-monitor-seam"

  fun apply(h: TestHelper) ? =>
    (let out_pipe, let out_writer, let out_fd) = _ExpectSeam.pipe_pair()?
    (let err_pipe, let err_writer, _) =
      try
        _ExpectSeam.pipe_pair()?
      else
        out_pipe.close()
        out_writer.close()
        error
      end

    let notifier =
      recover object is ProcessNotify
        let _out: Array[String] = Array[String]
        let _err: Array[String] = Array[String]

        fun ref created(process: ProcessMonitor ref) =>
          process.expect(10)

        fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
          _out.push(String.from_array(consume data))

        fun ref stderr(process: ProcessMonitor ref, data: Array[U8] iso) =>
          _err.push(String.from_array(consume data))
          process.expect(0)

        fun ref dispose(
          process: ProcessMonitor ref,
          status: ProcessExitStatus)
        =>
          h.assert_eq[ProcessExitStatus](Exited(0), status)
          h.assert_array_eq[String](["abcd"], _out)
          h.assert_array_eq[String](["flush"], _err)
          h.complete(true)
      end end

    let pm =
      ProcessMonitor._create(
        ApplyReleaseBackpressureAuth(h.env.root),
        consume notifier,
        _ReapWriteProcess(h, consume err_writer, "flush"),
        recover iso _Pipe.none() end,
        consume out_pipe,
        consume err_pipe,
        recover iso _Pipe.none() end)
    let writer =
      _PipeWriter(
        h,
        pm,
        consume out_writer,
        recover iso _Pipe.none() end,
        out_fd,
        -1)
    h.dispose_when_done(pm)
    h.dispose_when_done(writer)

    let p1 = Promise[None]
    writer.write_stdout("ab", p1)
    p1.next[None]({(_)(writer) =>
      writer.write_stdout_and_exit("cd")
    })
    h.long_test(5_000_000_000)

// --------------------------------------------------------------------------
// The drain cap and the no-fd-leak invariant (real processes)
// --------------------------------------------------------------------------
class \nodoc\ iso _TestFloodingGrandchildDoesNotStallTeardown is UnitTest
  """
  The child backgrounds a grandchild that floods the inherited stdout without
  end, then exits. Teardown must complete and `dispose` must arrive: the child
  exits, its status is reported, and the flooding descendant is left behind (it
  gets EPIPE once we close our read end). This exercises the reap-edge drain
  against a live flooder; the `_drain_cap` is the backstop that bounds the
  drain if the reads never reach EAGAIN.
  """
  fun name(): String => "process/flooding-grandchild-does-not-stall-teardown"
  fun exclusion_group(): String => "process-monitor"

  fun apply(h: TestHelper) ? =>
    ifdef windows then
      h.complete(true)
    else
      let notifier =
        object iso is ProcessNotify
          fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
            h.fail("failed: " + err.string())
            h.complete(false)

          fun ref dispose(process: ProcessMonitor ref,
            status: ProcessExitStatus)
          =>
            match status
            | Exited(0) => h.complete(true)
            else
              h.fail("expected Exited(0), got " + status.string())
              h.complete(false)
            end
        end

      let process_auth = StartProcessAuth(h.env.root)
      let backpressure_auth = ApplyReleaseBackpressureAuth(h.env.root)
      let file_auth = FileAuth(h.env.root)
      let path = FilePath(file_auth, "/bin/sh")
      let path_resolver = _PathResolver(h.env.vars, file_auth)
      let cat = path_resolver.resolve("cat")?.path
      // cat /dev/zero floods the inherited stdout without end; the child exits
      // at once. Once we drain the cap and close our read end, cat gets EPIPE.
      let args: Array[String] val =
        ["sh"; "-c"; "\"$1\" /dev/zero & exit 0"; "sh"; cat]
      let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]

      match \exhaustive\ StartProcess(
        process_auth,
        backpressure_auth,
        consume notifier,
        path,
        args,
        vars)
      | let pm: ProcessMonitor =>
        pm.done_writing()
        h.dispose_when_done(pm)
      | let err: ProcessError =>
        h.fail("StartProcess failed: " + err.string())
        h.complete(false)
      end
      h.long_test(10_000_000_000)
    end

class \nodoc\ _FailAndExitClient is ProcessNotify
  """
  Expects an exec/chdir failure: `failed` must fire with the expected error
  type, and then `dispose` must report the child's exit. Passes only if both
  happen, so it cannot be satisfied by `dispose` alone.
  """
  let _h: TestHelper
  let _expected: ProcessErrorType
  var _failed_fired: Bool = false

  new iso create(h: TestHelper, expected: ProcessErrorType) =>
    _h = h
    _expected = expected

  fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
    None

  fun ref stderr(process: ProcessMonitor ref, data: Array[U8] iso) =>
    None

  fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
    if err.error_type is _expected then
      _failed_fired = true
    else
      _h.fail("expected " + _expected.string() + ", got " +
        err.error_type.string())
      _h.complete(false)
    end

  fun ref dispose(process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    if not _failed_fired then
      _h.fail("dispose fired without a preceding failed")
      _h.complete(false)
      return
    end
    match child_exit_status
    | Exited(_EXOSERR()) => _h.complete(true)
    else
      _h.fail("expected Exited(" + _EXOSERR().string() + "), got " +
        child_exit_status.string())
      _h.complete(false)
    end

class \nodoc\ iso _TestChildDiesFromSubscribedSignal is UnitTest
  """
  A child that `StartProcess` starts gets SIG_DFL for a signal the parent
  subscribes to, when the parent had SIG_DFL before it subscribed. A SIGTERM
  then stops the child.
  """
  var _probe: (_SignalChildProbe | None) = None

  fun name(): String => "process/child-dies-from-subscribed-signal"
  fun exclusion_group(): String => "signals"

  fun ref apply(h: TestHelper) =>
    match \exhaustive\ MakeHandleableSignal(Sig.term())
    | let sig: HandleableSignal =>
      _probe = _SignalChildProbe(h, sig, _SigDfl)
      h.long_test(30_000_000_000)
    | let _: ValidationFailure =>
      h.fail("SIGTERM should be handleable")
    end

  fun timed_out(h: TestHelper) =>
    match _probe
    | let p: _SignalChildProbe => p.abandon()
    end
    h.fail("timeout")
    h.complete(false)

class \nodoc\ iso _TestChildKeepsSignalIgnoredBeforeTheRuntime is UnitTest
  """
  A signal ignored before the program subscribes to it stays ignored in a
  child that `StartProcess` starts. The child gets the disposition from before
  the runtime changed it, not SIG_DFL.
  """
  var _probe: (_SignalChildProbe | None) = None

  fun name(): String => "process/child-keeps-signal-ignored-before-the-runtime"
  fun exclusion_group(): String => "signals"

  fun ref apply(h: TestHelper) =>
    match \exhaustive\ MakeHandleableSignal(Sig.usr2())
    | let sig: HandleableSignal =>
      _probe = _SignalChildProbe(h, sig, _SigIgn)
      h.long_test(30_000_000_000)
    | let _: ValidationFailure =>
      h.fail("SIGUSR2 should be handleable")
    end

  fun timed_out(h: TestHelper) =>
    match _probe
    | let p: _SignalChildProbe => p.abandon()
    end
    h.fail("timeout")
    h.complete(false)

class \nodoc\ iso _TestChildKeepsUnsubscribedIgnoredSignal is UnitTest
  """
  A signal the program ignores without subscribing to it stays ignored in a
  child that `StartProcess` starts.
  """
  var _previous: Pointer[None] = Pointer[None]
  var _monitor: (ProcessMonitor | None) = None

  fun name(): String => "process/child-keeps-unsubscribed-ignored-signal"
  fun exclusion_group(): String => "signals"

  fun ref apply(h: TestHelper) =>
    let signum = Sig.usr1().i32()
    _previous = @signal(signum, _SigIgn())
    let path = FilePath(FileAuth(h.env.root), "/bin/sh")
    let args: Array[String] val =
      ["sh"; "-c"; "kill -" + signum.string() + " $$; echo survived"]
    let vars: Array[String] val = []
    match \exhaustive\ StartProcess(
      StartProcessAuth(h.env.root),
      ApplyReleaseBackpressureAuth(h.env.root),
      _IgnoredSignalChildNotify(h),
      path,
      args,
      vars)
    | let pm: ProcessMonitor =>
      pm.done_writing()
      _monitor = pm
      h.long_test(30_000_000_000)
    | let err: ProcessError =>
      h.fail("StartProcess failed: " + err.string())
    end

  fun ref tear_down(h: TestHelper) =>
    @signal(Sig.usr1().i32(), _previous)

  fun timed_out(h: TestHelper) =>
    match _monitor
    | let pm: ProcessMonitor => pm.dispose()
    end
    h.fail("timeout")
    h.complete(false)

class \nodoc\ _IgnoredSignalChildNotify is ProcessNotify
  let _h: TestHelper
  var _output: String = ""

  new iso create(h: TestHelper) =>
    _h = h

  fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
    _output = _output + String.from_array(consume data)

  fun ref dispose(
    process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    _h.assert_eq[ProcessExitStatus](Exited(0), child_exit_status)
    _h.assert_true(_output.contains("survived"), "child output")
    _h.complete(true)

primitive \nodoc\ _SigDfl
  fun apply(): USize => 0

primitive \nodoc\ _SigIgn
  fun apply(): USize => 1

actor \nodoc\ _SignalChildProbe
  """
  Sets a signal's disposition, subscribes to the signal and raises it. The
  handler's notification arrives only after the subscription is in place, so
  the child the probe then starts runs while the subscription is active. The
  probe puts the signal's earlier disposition back once the handler has
  unregistered. A failed subscription reaches the probe only after the raise,
  so with SIG_DFL in place that raise ends the test binary.
  """
  let _h: TestHelper
  let _auth: SignalAuth
  let _handler: SignalHandler
  let _signum: I32
  let _previous: Pointer[None]
  let _dies: Bool
  var _monitor: (ProcessMonitor | None) = None
  var _started: Bool = false
  var _abandoned: Bool = false
  var _output: String = ""

  new create(
    h: TestHelper,
    sig: HandleableSignal,
    disposition: (_SigDfl | _SigIgn))
  =>
    _h = h
    _auth = SignalAuth(h.env.root)
    _signum = sig().i32()
    _previous = @signal(_signum, disposition())
    _dies =
      match \exhaustive\ disposition
      | _SigDfl => true
      | _SigIgn => false
      end
    _handler = SignalHandler(_auth, _SignalChildNotify(this), sig)
    _handler.raise(_auth)

  be signalled() =>
    if _started then return end
    _started = true

    let file_auth = FileAuth(_h.env.root)
    let path = FilePath(file_auth, "/bin/sh")
    let args: Array[String] val =
      ["sh"; "-c"; "kill -" + _signum.string() + " $$; echo survived"]
    let vars: Array[String] val = []
    match \exhaustive\ StartProcess(
      StartProcessAuth(_h.env.root),
      ApplyReleaseBackpressureAuth(_h.env.root),
      _SignalChildProcessNotify(this),
      path,
      args,
      vars)
    | let pm: ProcessMonitor =>
      pm.done_writing()
      _monitor = pm
    | let err: ProcessError =>
      _h.fail("StartProcess failed: " + err.string())
      _handler.dispose(_auth)
    end

  be child_output(data: String) =>
    _output = _output + data

  be child_done(status: ProcessExitStatus) =>
    if _dies then
      // Some shells, such as OpenBSD's ksh, catch the fatal signal and exit
      // with 128 plus its number instead of dying from it.
      let signum = _signum.u32()
      let died =
        match \exhaustive\ status
        | let s: Signaled => s.signal() == signum
        | let e: Exited => e.exit_code() == (128 + signum.i32())
        end
      _h.assert_true(died, "child ended with " + status.string())
    else
      _h.assert_eq[ProcessExitStatus](Exited(0), status)
    end
    _h.assert_eq[Bool](not _dies, _output.contains("survived"), "child output")
    _handler.dispose(_auth)

  be registration_failed(reason: SignalRegistrationError) =>
    _h.fail("could not subscribe to the signal")

  be handler_disposed() =>
    @signal(_signum, _previous)
    if not _abandoned then
      _h.complete(_started)
    end

  be abandon() =>
    _abandoned = true
    match _monitor
    | let pm: ProcessMonitor => pm.dispose()
    end
    _handler.dispose(_auth)

class \nodoc\ _SignalChildNotify is SignalNotify
  let _probe: _SignalChildProbe

  new iso create(probe: _SignalChildProbe) =>
    _probe = probe

  fun ref apply(count: U32): Bool =>
    _probe.signalled()
    true

  fun ref registration_failed(reason: SignalRegistrationError) =>
    _probe.registration_failed(reason)

  fun ref disposed() =>
    _probe.handler_disposed()

class \nodoc\ _SignalChildProcessNotify is ProcessNotify
  let _probe: _SignalChildProbe

  new iso create(probe: _SignalChildProbe) =>
    _probe = probe

  fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
    _probe.child_output(String.from_array(consume data))

  fun ref dispose(
    process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    _probe.child_done(child_exit_status)

class \nodoc\ _FakeLinuxPidfdProbe is _LinuxPidfdProbe
  let _clone3: Bool
  let _open_fd: I32
  let _open_err: I32
  var pidfd_open_calls: USize = 0
  let closed_fds: Array[U32] = Array[U32]

  new create(clone3: Bool, open_fd: I32, open_err: I32) =>
    _clone3 = clone3
    _open_fd = open_fd
    _open_err = open_err

  fun ref clone3_supported(): Bool =>
    _clone3

  fun ref pidfd_open_self(): (I32, I32) =>
    pidfd_open_calls = pidfd_open_calls + 1
    (_open_fd, _open_err)

  fun ref close_fd(fd: U32) =>
    closed_fds.push(fd)

class \nodoc\ iso _TestLinuxPidfdProbe is UnitTest
  """
  StartProcess._check_linux_pidfd skips the pidfd_open probe when clone3 is
  supported, returns UnsupportedKernel when clone3 is unsupported and
  pidfd_open fails with ENOSYS, defers non-ENOSYS pidfd_open errors to
  pipe/child creation, closes a probed descriptor on success, and succeeds with
  the real host probe on Linux >= 5.3.
  """
  fun name(): String => "process/linux-pidfd-probe"

  fun apply(h: TestHelper) =>
    ifdef linux then
      let skip_probe = _FakeLinuxPidfdProbe(true, -1, _ENOSYS())
      h.assert_true(
        StartProcess._check_linux_pidfd(skip_probe) is None,
        "should skip pidfd_open when clone3 is supported")
      h.assert_eq[USize](0, skip_probe.pidfd_open_calls)
      h.assert_eq[USize](0, skip_probe.closed_fds.size())

      let unsupported = _FakeLinuxPidfdProbe(false, -1, _ENOSYS())
      match StartProcess._check_linux_pidfd(unsupported)
      | let err: ProcessError =>
        h.assert_true(
          err.error_type is UnsupportedKernel,
          "expected UnsupportedKernel, got " + err.string())
      else
        h.fail(
          "expected UnsupportedKernel when clone3 is unsupported and " +
            "pidfd_open returns ENOSYS")
      end
      h.assert_eq[USize](1, unsupported.pidfd_open_calls)
      h.assert_eq[USize](0, unsupported.closed_fds.size())

      // 24 is EMFILE on Linux.
      let emfile = _FakeLinuxPidfdProbe(false, -1, 24)
      h.assert_true(
        StartProcess._check_linux_pidfd(emfile) is None,
        "should defer non-ENOSYS pidfd_open failure")
      h.assert_eq[USize](1, emfile.pidfd_open_calls)
      h.assert_eq[USize](0, emfile.closed_fds.size())

      let open_ok = _FakeLinuxPidfdProbe(false, 42, _ENOSYS())
      h.assert_true(
        StartProcess._check_linux_pidfd(open_ok) is None,
        "expected None when pidfd_open succeeds")
      h.assert_eq[USize](1, open_ok.pidfd_open_calls)
      h.assert_eq[USize](1, open_ok.closed_fds.size())
      try
        h.assert_eq[U32](42, open_ok.closed_fds(0)?)
      else
        h.fail("expected closed_fds(0) to exist")
      end

      let open_zero = _FakeLinuxPidfdProbe(false, 0, _ENOSYS())
      h.assert_true(
        StartProcess._check_linux_pidfd(open_zero) is None,
        "expected None when pidfd_open returns fd 0")
      h.assert_eq[USize](1, open_zero.pidfd_open_calls)
      h.assert_eq[USize](1, open_zero.closed_fds.size())
      try
        h.assert_eq[U32](0, open_zero.closed_fds(0)?)
      else
        h.fail("expected closed_fds(0) to exist for fd 0")
      end

      h.assert_true(
        StartProcess._check_linux_pidfd() is None,
        "real Linux pidfd probe failed on Linux >= 5.3")
    end

class \nodoc\ iso _TestChildPidfdRefusesNonChild is UnitTest
  """
  ponyint_child_pidfd_open returns -1 with errno ESRCH for a pid that is not
  a child of this process, such as a pid the kernel freed after reaping a
  child. The test process's own pid exists and is not its own child.
  """
  fun name(): String => "process/child-pidfd-refuses-non-child"

  fun apply(h: TestHelper) =>
    ifdef linux then
      let pid = @getpid()
      // Control: pidfd_open accepts any process that exists, child or not.
      let any = @ponyint_pidfd_open(pid)
      h.assert_true(any >= 0, "pidfd_open on the test's own pid failed")
      if any >= 0 then @close(any.u32()) end

      let fd = @ponyint_child_pidfd_open(pid)
      let err = @pony_os_errno()
      if fd >= 0 then @close(fd.u32()) end
      h.assert_eq[I32](-1, fd)
      h.assert_eq[I32](_ESRCH(), err)
    end

class \nodoc\ iso _TestChildPidfdRefusesThread is UnitTest
  """
  A freed pid can be taken by a thread of another process. pidfd_open fails
  with EINVAL, or ENOENT on newer kernels, for a thread that isn't its
  process's leader, and
  ponyint_child_pidfd_open returns -1 with errno ESRCH because the thread is
  not a child of this process. One of the test process's own threads stands
  in for that thread.
  """
  fun name(): String => "process/child-pidfd-refuses-thread"

  fun apply(h: TestHelper) ? =>
    ifdef linux then
      let pid = @getpid()
      let tasks: Array[String] val =
        Directory(FilePath(FileAuth(h.env.root), "/proc/self/task"))?
          .entries()?
      var tid: I32 = 0
      for t in tasks.values() do
        let n = t.i32()?
        if n != pid then tid = n; break end
      end
      if tid == 0 then
        h.fail("the test process has no thread besides main")
        return
      end

      // Control: pidfd_open refuses the thread with EINVAL, or with ENOENT
      // (2) on newer kernels.
      let any = @ponyint_pidfd_open(tid)
      let any_err = @pony_os_errno()
      if any >= 0 then @close(any.u32()) end
      h.assert_eq[I32](-1, any)
      let refused = (any_err == _EINVAL()) or (any_err == 2)
      h.assert_true(refused, "pidfd_open gave errno " + any_err.string())

      let fd = @ponyint_child_pidfd_open(tid)
      let err = @pony_os_errno()
      if fd >= 0 then @close(fd.u32()) end
      h.assert_eq[I32](-1, fd)
      h.assert_eq[I32](_ESRCH(), err)
    end

class \nodoc\ iso _TestChildPidfdOpensZombieChild is UnitTest
  """
  ponyint_child_pidfd_open returns a pidfd for a child that has exited but
  that nothing has reaped yet, and leaves the child for the caller to reap.
  Once the child is reaped, a signal through its pidfd fails with ESRCH, not
  ENOSYS. The child stays a zombie only while SIGCHLD keeps its default
  disposition.
  """
  fun name(): String => "process/child-pidfd-opens-zombie-child"

  fun apply(h: TestHelper) =>
    ifdef linux then
      let pid = @ponyint_child_fork()
      if pid == 0 then @_exit(0) end
      if not h.assert_true(pid > 0, "fork failed") then return end

      // Wait until the child is a zombie, without reaping it.
      // P_PID is 1, WEXITED is 4 and WNOWAIT is 0x01000000.
      let info = Array[U8].init(0, 128)
      while @waitid(1, pid, info.cpointer(), 4 or 0x01000000) < 0 do
        if @pony_os_errno() != _EINTR() then
          h.fail("waitid failed")
          var st: I32 = 0
          @waitpid(pid, addressof st, 0)
          return
        end
      end

      let fd = @ponyint_child_pidfd_open(pid)
      h.assert_true(fd >= 0, "no pidfd for the zombie child")

      var status: I32 = 0
      h.assert_eq[I32](pid, @waitpid(pid, addressof status, _WNOHANG()))

      if fd >= 0 then
        h.assert_eq[I32](-1, @ponyint_pidfd_send_signal(fd, 0))
        h.assert_eq[I32](_ESRCH(), @pony_os_errno())
        @close(fd.u32())
      end
    end

class \nodoc\ iso _TestPidfdSignalRefusedIsNotBlocked is UnitTest
  """
  ponyint_pidfd_send_signal fails with ENOSYS only when pidfd_send_signal is
  unavailable or blocked. A process that refuses the signal gives EPERM, so
  the caller doesn't fall back to signaling by pid. An invalid signal to this
  process gives EINVAL. Signal 0 to pid 1 checks permission without sending
  anything. The test checks nothing more and logs a skip when
  pidfd_send_signal is blocked, or when this process may signal pid 1, for
  example as root or as the user that owns pid 1 in a container.
  """
  fun name(): String => "process/pidfd-signal-refused-is-not-blocked"

  fun apply(h: TestHelper) =>
    ifdef linux then
      // Skip where pidfd_send_signal really is blocked: then even signal 0 to
      // this process fails.
      let self = @ponyint_pidfd_open(@getpid())
      if not h.assert_true(self >= 0, "no pidfd for this process") then
        return
      end
      let usable = @ponyint_pidfd_send_signal(self, 0) == 0
      let bad = @ponyint_pidfd_send_signal(self, 1000)
      let bad_err = @pony_os_errno()
      @close(self.u32())
      if not usable then
        h.log("skipped: pidfd_send_signal is blocked")
        return
      end
      h.assert_eq[I32](-1, bad)
      h.assert_eq[I32](_EINVAL(), bad_err)

      let fd = @ponyint_pidfd_open(1)
      if not h.assert_true(fd >= 0, "no pidfd for pid 1") then return end
      let r = @ponyint_pidfd_send_signal(fd, 0)
      let err = @pony_os_errno()
      @close(fd.u32())
      if r < 0 then
        h.assert_eq[I32](_EPERM(), err)
      else
        h.log("skipped: this process may signal pid 1")
      end
    end

class \nodoc\ iso _TestWindowsPipeLen is UnitTest
  """
  `_WindowsPipeLen` clamps byte counts before narrowing them to `U32`, so a
  count of `2^32` or more doesn't wrap.
  """
  fun name(): String => "process/_WindowsPipeLen"

  fun apply(h: TestHelper) =>
    let u32_max = U32.max_value()
    h.assert_eq[U32](0, _WindowsPipeLen.read(0))
    h.assert_eq[U32](5, _WindowsPipeLen.read(5))
    h.assert_eq[U32](u32_max, _WindowsPipeLen.read(u32_max.usize()))
    h.assert_eq[U32](u32_max, _WindowsPipeLen.read(USize.max_value()))

    h.assert_eq[U32](5, _WindowsPipeLen.write(5))
    h.assert_eq[U32](65536, _WindowsPipeLen.write(65536))
    h.assert_eq[U32](65536, _WindowsPipeLen.write(65537))
    h.assert_eq[U32](65536, _WindowsPipeLen.write(USize.max_value()))
    ifdef ilp32 then
      None
    else
      // 2^32 is the smallest count that narrowing before clamping turns into 0.
      let two_32 = u32_max.usize() + 1
      h.assert_eq[U32](u32_max, _WindowsPipeLen.read(two_32))
      h.assert_eq[U32](65536, _WindowsPipeLen.write(two_32))
    end
