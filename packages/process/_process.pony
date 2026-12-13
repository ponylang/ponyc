use "signals"
use "files"
use @pony_os_errno[I32]()
use @ponyint_wnohang[I32]() if posix
use @ponyint_pidfd_open[I32](pid: I32) if linux
use @ponyint_child_pidfd_open[I32](pid: I32) if linux
use @ponyint_pidfd_send_signal[I32](pidfd: I32, sig: U32) if linux
use @ponyint_pidfd_wait[I32](pidfd: I32, pid: I32, wstatus: Pointer[I32] tag)
  if linux
use @ponyint_child_fd_limit[I32]()
use @ponyint_child_close_fds[I32](err_fd: U32, fd_limit: I32)
use @ponyint_child_dup_std_fds[I32](in_fd: U32, out_fd: U32, err_out_fd: U32,
  err_pipe: U32)
use @ponyint_win_process_create[USize](appname: Pointer[U8] tag,
  cmdline: Pointer[U8] tag, environ: Pointer[U8] tag, wdir: Pointer[U8] tag,
  stdin_fd: U32, stdout_fd: U32, stderr_fd: U32,
  error_code: Pointer[U32], error_msg: Pointer[Pointer[U8]] tag)
use @ponyint_win_process_wait[I32](h_proc: USize, code: Pointer[I32])
use @ponyint_win_process_kill[I32](h_proc: USize)
use @execve[I32](path: Pointer[U8] tag, argp: Pointer[Pointer[U8] tag] tag,
  envp: Pointer[Pointer[U8] tag] tag)
use @ponyint_child_fork[I32]()
use @chdir[I32](path: Pointer[U8] tag)
use @write[ISize](fd: U32, buf: Pointer[U8] tag, size: USize)
use @kill[I32](pid_t: I32, sig: U32)
use @waitpid[I32](pid: I32, stat_loc: Pointer[I32] tag, opts: I32)
use @_exit[None](status: I32)

// for Windows System Error Codes see:
// https://docs.microsoft.com/de-de/windows/desktop/Debug/system-error-codes
primitive _ERRORBADEXEFORMAT
  fun apply(): U32 =>
    """
    ERROR_BAD_EXE_FORMAT
    %1 is not a valid Win32 application.
    """
    193 // 0xC1

primitive _ERRORDIRECTORY
  fun apply(): U32 =>
    """
    The directory name is invalid.
    """
    267 // 0x10B

// Operation not permitted
primitive _EPERM
  fun apply(): I32 => 1

// No such process
primitive _ESRCH
  fun apply(): I32 => 3

// Interrupted function
primitive _EINTR
  fun apply(): I32 => 4

// Try again
primitive _EAGAIN
  fun apply(): I32 =>
    ifdef bsd or osx then 35
    elseif linux then 11
    elseif windows then 22
    else compile_error "no EAGAIN" end

// Invalid argument
primitive _EINVAL
  fun apply(): I32 => 22

// Function not implemented
primitive _ENOSYS
  fun apply(): I32 =>
    ifdef linux then 38
    else compile_error "no ENOSYS" end

primitive _EXOSERR
  fun apply(): I32 => 71

// For handling errors between the fork and @execve
primitive _StepChdir
  fun apply(): U8 => 1

primitive _StepExecve
  fun apply(): U8 => 2

primitive _WNOHANG
  fun apply(): I32 =>
    ifdef posix then
      @ponyint_wnohang()
    else
      compile_error "no clue what WNOHANG is on this platform."
    end

class val Exited is (Stringable & Equatable[ProcessExitStatus])
  """
  Process exit status: Process exited with an exit code.
  """
  let _exit_code: I32

  new val create(code: I32) =>
    _exit_code = code

  fun exit_code(): I32 =>
    """
    Retrieve the exit code of the exited process.
    """
    _exit_code

  fun string(): String =>
    recover val
      String(10)
        .> append("Exited(")
        .> append(_exit_code.string())
        .> append(")")
    end

  fun eq(other: ProcessExitStatus): Bool =>
    match other
    | let e: Exited =>
      e._exit_code == _exit_code
    else
      false
    end

class val Signaled is (Stringable & Equatable[ProcessExitStatus])
  """
  Process exit status: Process was terminated by a signal.
  """
  let _signal: U32

  new val create(sig: U32) =>
    _signal = sig

  fun signal(): U32 =>
    """
    Retrieve the signal number that exited the process.
    """
    _signal

  fun string(): String =>
    recover val
      String(12)
        .> append("Signaled(")
        .> append(_signal.string())
        .> append(")")
    end

  fun eq(other: ProcessExitStatus): Bool =>
    match other
    | let s: Signaled =>
      s._signal == _signal
    else
      false
    end

type ProcessExitStatus is (Exited | Signaled)
  """
  Representing possible exit states of processes.
  A process either exited with an exit code or, only on posix systems,
  has been terminated by a signal.
  """

primitive _StillRunning
  """
  The result of a non-blocking reap that found no exit to collect. From the
  start-up probe this means the child is still running. After an exit signal it
  means the reap has not yet caught up to the OS's exit notification. What each
  caller does with it — wait, retry, or report failure — is the caller's own.
  """

type _WaitResult is (ProcessExitStatus | WaitpidError | _StillRunning)

interface _Process
  fun box kill()

  fun ref wait(): _WaitResult
    """
    Non-blocking reap of the child. Collects the exit status if the child has
    exited; does not block a scheduler thread.
    """

  fun ref arm_exit_event(owner: AsioEventNotify): AsioEventID
    """
    Register the child's native exit event with the asio backend and return its
    id. The event fires when the child exits.
    """

  fun ref close_exit_source(event: AsioEventID)
    """
    Unsubscribe the exit event and release the native exit source (the pidfd on
    Linux). Idempotent.
    """

class _ProcessPosix is _Process
  let pid: I32
  // Linux: a pidfd for the child, the exit source. BSD/macOS: -1, because
  // kqueue keys its EVFILT_PROC exit filter on the pid, not on an fd.
  var _exit_fd: I32 = -1

  new create(
    path: String,
    args: Array[String] val,
    vars: Array[String] val,
    wdir: (String val | None),
    err_far_fd: U32,
    stdin_far_fd: U32,
    stdout_far_fd: U32,
    stderr_far_fd: U32) ?
  =>
    // Prepare the C strings, argp, envp and fd_limit ahead of fork(): after
    // fork() the child may only make async-signal-safe calls, so it can't
    // allocate or call getrlimit.
    let path_c = path.cstring()
    let wdir_c: Pointer[U8] tag =
      match \exhaustive\ wdir
      | let d: String => d.cstring()
      | None => Pointer[U8]
      end
    let argp = _make_argv(args)
    let envp = _make_argv(vars)
    let fd_limit = @ponyint_child_fd_limit()
    // Fork the child process, handling errors and the child fork case.
    pid = @ponyint_child_fork()
    match pid
    | -1 => error
    | 0 =>
      _child_fork(
        path_c,
        argp,
        envp,
        wdir_c,
        err_far_fd,
        stdin_far_fd,
        stdout_far_fd,
        stderr_far_fd,
        fd_limit)
    end

    // Parent. Open the child's exit source: a pidfd on Linux.
    ifdef linux then
      let fd = @ponyint_child_pidfd_open(pid)
      if fd < 0 then
        // ESRCH: the pid is no longer our child; the kernel reaped it (SIGCHLD
        // ignored or SA_NOCLDWAIT). Nothing is left to signal or reap.
        if @pony_os_errno() == _ESRCH() then error end
        // Any other failure (e.g. out of file descriptors): force-kill and
        // reap the child we cannot monitor. SIGKILL, not SIGTERM: an exec'd
        // child can ignore SIGTERM, and the reap below blocks. If the kernel
        // reaps the child after ponyint_child_pidfd_open returns, this kill
        // reaches whatever process has taken the pid.
        @kill(pid, Sig.kill())
        var wstatus: I32 = 0
        while
          (@waitpid(pid, addressof wstatus, 0) < 0) and
            (@pony_os_errno() == _EINTR())
        do
          None
        end
        error
      end
      _exit_fd = fd
    end

  fun tag _make_argv(args: Array[String] box): Array[Pointer[U8] tag] =>
    """
    Convert an array of String parameters into an array of
    C pointers to same strings.
    """
    let argv = Array[Pointer[U8] tag](args.size() + 1)
    for s in args.values() do
      argv.push(s.cstring())
    end
    argv.push(Pointer[U8]) // nullpointer to terminate list of args
    argv

  fun _child_fork(
    path: Pointer[U8] tag,
    argp: Array[Pointer[U8] tag],
    envp: Array[Pointer[U8] tag],
    wdir: Pointer[U8] tag,
    err_far_fd: U32,
    stdin_far_fd: U32,
    stdout_far_fd: U32,
    stderr_far_fd: U32,
    fd_limit: I32)
  =>
    """
    We are now in the child process. We redirect STDIN, STDOUT and STDERR
    to their pipes and execute the command. The command is executed via
    execve which does not return on success, and the text, data, bss, and
    stack of the calling process are overwritten by that of the program
    loaded. The program inherits only STDIN, STDOUT and STDERR.
    """
    let err_fd =
      @ponyint_child_dup_std_fds(
        stdin_far_fd,
        stdout_far_fd,
        stderr_far_fd,
        err_far_fd)
    if err_fd < 0 then
      @_exit(I32(-1))
    end

    if @ponyint_child_close_fds(err_fd.u32(), fd_limit) < 0 then
      @_exit(I32(-1))
    end

    var step: U8 = _StepChdir()

    if (not wdir.is_null()) and (0 > @chdir(wdir)) then
      @write(err_fd.u32(), addressof step, USize(1))
      @_exit(_EXOSERR())
    end

    step = _StepExecve()
    if 0 > @execve(
      path,
      argp.cpointer(),
      envp.cpointer())
    then
      @write(err_fd.u32(), addressof step, USize(1))
      @_exit(_EXOSERR())
    end

  fun box kill() =>
    """
    Terminate the process with SIGTERM, or with SIGKILL if sending SIGTERM
    fails. On Linux the signal reaches only the process the pidfd was opened
    for, which is the child unless another child of this process took its pid
    first. If a seccomp profile blocks pidfd_send_signal, and on other
    platforms, the signal goes to the pid, and reaches whatever process has
    that pid if the kernel already reaped the child.
    """
    if pid > 0 then
      // Try a graceful termination
      if _signal(Sig.term()) < 0 then
        match @pony_os_errno()
        | _EINVAL() => None // Invalid argument, shouldn't happen but
                            // trying SIGKILL isn't likely to help.
        | _ESRCH() => None  // No such process, child has terminated
        else
          // Couldn't SIGTERM, as a last resort SIGKILL
          _signal(Sig.kill())
        end
      end
    end

  fun box _signal(sig: U32): I32 =>
    ifdef linux then
      let r = @ponyint_pidfd_send_signal(_exit_fd, sig)
      // ENOSYS: pidfd_send_signal is unavailable or blocked.
      if (r < 0) and (@pony_os_errno() == _ENOSYS()) then
        @kill(pid, sig)
      else
        r
      end
    else
      @kill(pid, sig)
    end

  fun ref arm_exit_event(owner: AsioEventNotify): AsioEventID =>
    ifdef linux then
      // The pidfd goes readable when the child exits; register it as a plain
      // read event. epoll delivers it like any other fd.
      @pony_asio_event_create(owner, _exit_fd.u32(), AsioEvent.read(), 0, true)
    elseif bsd or osx then
      // kqueue's EVFILT_PROC keys on the pid; the backend reads ASIO_PROC and
      // registers NOTE_EXIT.
      @pony_asio_event_create(owner, pid.u32(), AsioEvent.proc(), 0, true)
    else
      compile_error "unsupported posix platform for process exit event"
    end

  fun ref close_exit_source(event: AsioEventID) =>
    // Unsubscribe before closing the fd, the same discipline _Pipe.close_near
    // uses: closing first would let another thread reuse the fd number before
    // we unsubscribe it here.
    if event isnt AsioEvent.none() then
      @pony_asio_event_unsubscribe(event)
    end
    ifdef linux then
      if _exit_fd != -1 then
        @close(_exit_fd.u32())
        _exit_fd = -1
      end
    end
    // BSD/macOS: no fd to close; the EVFILT_PROC knote is removed by the
    // unsubscribe above.

  fun ref wait(): _WaitResult =>
    """
    Non-blocking reap; retries on EINTR. Returns `_StillRunning` for a stop,
    which the reap reports only for a child this process traces.
    """
    if pid > 0 then
      (var r: I32, var wstatus: I32) = _reap()
      while (r < 0) and (@pony_os_errno() == _EINTR()) do
        (r, wstatus) = _reap()
      end
      match \exhaustive\ r
      | let err: I32 if err < 0 =>
        WaitpidError
      | let exited_pid: I32 if exited_pid == pid => // our process changed state
        if _WaitPidStatus.exited(wstatus) then
          Exited(_WaitPidStatus.exit_code(wstatus))
        elseif _WaitPidStatus.signaled(wstatus) then
          Signaled(_WaitPidStatus.termsig(wstatus).u32())
        elseif _WaitPidStatus.stopped(wstatus) then
          // A stopped (not exited) child. Without WUNTRACED the reap reports a
          // stop only for a child this process traces. Treat a stop as still
          // running, never as an exit.
          _StillRunning
        elseif _WaitPidStatus.continued(wstatus) then
          _StillRunning
        else
          // An unrecognized wait status; report it as an error rather than
          // guess at an exit code.
          WaitpidError
        end
      | 0 => _StillRunning
      else
        WaitpidError
      end
    else
      WaitpidError
    end

  fun _reap(): (I32, I32) =>
    """
    One non-blocking reap attempt. Returns the child's pid and its wait status
    when the child changed state, 0 if it hasn't, or -1 with errno set.
    """
    var wstatus: I32 = 0
    // On Linux, reap through the pidfd: if other code reaps the child, another
    // child of this program can take its pid, and a reap by pid would collect
    // that child.
    let r =
      ifdef linux then
        @ponyint_pidfd_wait(_exit_fd, pid, addressof wstatus)
      else
        @waitpid(pid, addressof wstatus, _WNOHANG())
      end
    (r, wstatus)

primitive _WaitPidStatus
  """
  Pure Pony implementation of C macros for investigating
  the status returned by `waitpid()`.
  """

  fun exited(wstatus: I32): Bool =>
    termsig(wstatus) == 0

  fun exit_code(wstatus: I32): I32 =>
    (wstatus and 0xff00) >> 8

  fun signaled(wstatus: I32): Bool =>
    // Matches C's WIFSIGNALED: cast (termsig + 1) to a signed 8-bit value
    // before shifting, so the 0x7f (stopped/continued) forms overflow to a
    // negative value and are not counted as a terminating signal.
    ((termsig(wstatus) + 1).i8() >> 1) > 0

  fun termsig(wstatus: I32): I32 =>
    (wstatus and 0x7f)

  fun stopped(wstatus: I32): Bool =>
    (wstatus and 0xff) == 0x7f

  fun stopsig(wstatus: I32): I32 =>
    exit_code(wstatus)

  fun coredumped(wstatus: I32): Bool =>
    (wstatus and 0x80) != 0

  fun continued(wstatus: I32): Bool =>
    wstatus == 0xffff

class _ProcessWindows is _Process
  let h_process: USize
  let process_error: (ProcessError | None)
  var final_wait_result: (_WaitResult | None) = None

  new create(
    path: String,
    args: Array[String] val,
    vars: Array[String] val,
    wdir: (String val | None),
    stdin_far_fd: U32,
    stdout_far_fd: U32,
    stderr_far_fd: U32)
  =>
    ifdef windows then
      let wdir_ptr =
        match \exhaustive\ wdir
        | let wdir_str: String => wdir_str.cstring()
        | None => Pointer[U8] // NULL -> use parent directory
        end
      var error_code: U32 = 0
      var error_message = Pointer[U8]
      h_process =
        @ponyint_win_process_create(
          path.cstring(),
          _make_cmdline(args).cstring(),
          _make_environ(vars).cpointer(),
          wdir_ptr,
          stdin_far_fd,
          stdout_far_fd,
          stderr_far_fd,
          addressof error_code,
          addressof error_message)
      process_error =
        if h_process == 0 then
          match error_code
          | _ERRORBADEXEFORMAT() => ProcessError(ExecveError)
          | _ERRORDIRECTORY() =>
            let wdirpath =
              match \exhaustive\ wdir
              | let wdir_str: String => wdir_str
              | None => "?"
              end
            ProcessError(
              ChdirError,
              "Failed to change directory to " + wdirpath)
          else
            let message = String.from_cstring(error_message)
            ProcessError(ForkError, recover message.clone() end)
          end
        end
    else
      compile_error "unsupported platform"
    end

  fun tag _make_cmdline(args: Array[String] val): String =>
    var cmdline: String = ""
    for arg in args.values() do
      // quote args with spaces on Windows
      var next = arg
      ifdef windows then
        try
          if arg.contains(" ") and (arg(0)? != '"') then
            next = "\"" + arg + "\""
          end
        end
      end
      cmdline = cmdline + next + " "
    end
    cmdline

  fun tag _make_environ(vars: Array[String] val): Array[U8] =>
    """
    Build the ANSI environment block for CreateProcess: each `name=value`
    string terminated by a null, then a final null ending the block. An empty
    environment is two nulls -- CreateProcess rejects a block that is a lone
    null.
    """
    var size: USize = if vars.size() == 0 then 2 else 1 end
    for varr in vars.values() do
      size = size + varr.size() + 1 // name=value\0
    end
    var environ = Array[U8](size)
    for varr in vars.values() do
      environ.append(varr)
      environ.push(0)
    end
    if vars.size() == 0 then
      environ.push(0)
    end
    environ.push(0)
    environ

  fun box kill() =>
    if h_process != 0 then
      @ponyint_win_process_kill(h_process)
    end

  fun ref arm_exit_event(owner: AsioEventNotify): AsioEventID =>
    ifdef windows then
      // Register a wait on the child's process handle. The handle rides in the
      // event's nsec slot; the readiness backend registers a wait on it and
      // fires ASIO_READ when the child exits. Arming the event hands the
      // handle's close to the backend (see close_exit_source and
      // ponyint_win_process_wait).
      @pony_asio_event_create(owner, 0, AsioEvent.proc(), h_process.u64(), true)
    else
      compile_error "unsupported platform"
    end

  fun ref close_exit_source(event: AsioEventID) =>
    ifdef windows then
      // Unsubscribe the exit event. The backend unregisters the wait and closes
      // the process handle, so there is nothing to close here. Idempotent:
      // unsubscribe is a no-op on an already-disposed event.
      if event isnt AsioEvent.none() then
        @pony_asio_event_unsubscribe(event)
      end
    else
      compile_error "unsupported platform"
    end

  fun ref wait(): _WaitResult =>
    match final_wait_result
    | let wr: _WaitResult =>
      wr
    else
      var wr: _WaitResult = WaitpidError
      if h_process != 0 then
        var exit_code: I32 = 0
        match \exhaustive\
          @ponyint_win_process_wait(h_process, addressof exit_code)
        | 0 =>
          wr = Exited(exit_code)
          final_wait_result = wr
          wr
        | 1 => _StillRunning
        else
          // A wait error (the fixed -1 sentinel). We report WaitpidError,
          // matching the posix path.
          final_wait_result = wr
          wr
        end
      else
        final_wait_result = wr
        wr
      end
    end
