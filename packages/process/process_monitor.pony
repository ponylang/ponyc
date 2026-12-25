use "backpressure"
use "collections"
use "files"
use "promises"

primitive StartProcess
  """
  Fork+exec (posix) or create (windows) a child process and return a live
  `ProcessMonitor` for it, or a `ProcessError` if the process could not be
  started. Every fallible step of starting the process happens here, before the
  monitor exists, so a returned `ProcessMonitor` is always monitoring a running
  child. Use it in place of a constructor:

  ```pony
  match StartProcess(sp_auth, bp_auth, consume notifier, path, args, vars)
  | let pm: ProcessMonitor => // a live child is running
  | let err: ProcessError  => // never started; err says why
  end
  ```

  On a `ProcessError` return, no process was started and none of the notifier's
  callbacks will fire. One exception is a `ForkError` on Linux on the fallback
  path (when the build lacks `clone3`, the system rejects `clone3` with an
  error other than `EFAULT`, or ThreadSanitizer disables `clone3`). On that
  path, the child may have run before the kernel reaped it, may still be
  running if `pidfd_open` itself returned `ESRCH`, or may have run before
  `StartProcess` killed and reaped it after failing to open its handle (a
  pidfd). See
  [Exit statuses and SIGCHLD](process--index.md#exit-statuses-and-sigchld).

  On Linux, starting a process requires kernel 5.3 or newer; on an older
  kernel, `StartProcess` returns an `UnsupportedKernel` error.
  """
  fun _check_linux_pidfd(probe: _LinuxPidfdProbe = _RealLinuxPidfdProbe)
    : (ProcessError | None)
  =>
    // Ignore non-ENOSYS errors here so pipe or child creation surfaces them.
    ifdef linux then
      if not probe.clone3_supported() then
        (let fd, let err) = probe.pidfd_open_self()
        if fd < 0 then
          if err == _ENOSYS() then
            return ProcessError(
              UnsupportedKernel,
              "pidfd support is unavailable (needs Linux >= 5.3 with " +
                "clone3 or pidfd_open).")
          end
        else
          probe.close_fd(fd.u32())
        end
      end
    end
    None

  fun apply(
    auth: StartProcessAuth,
    backpressure_auth: ApplyReleaseBackpressureAuth,
    notifier: ProcessNotify iso,
    path: FilePath,
    args: Array[String] val,
    vars: Array[String] val,
    wdir: (FilePath | None) = None)
    : (ProcessMonitor | ProcessError)
  =>
    """
    Start a child process running the executable at `path`.
    """
    // We need permission to execute and the file itself needs to be an
    // executable.
    if not path.caps(FileExec) then
      return ProcessError(
        CapError,
        path.path +
          " is not an executable or we do not have execute capability.")
    end

    let is_file = try FileInfo(path)?.file else false end
    if not is_file then
      // Unable to stat the path given, so it may not exist or may be a
      // directory.
      return ProcessError(
        ExecutableNotFound,
        path.path + " does not exist or is a directory.")
    end

    ifdef linux then
      match _check_linux_pidfd()
      | let err: ProcessError => return err
      end
    end

    // Create the four pipes as iso so they can cross into the actor. On any
    // failure, close the ones already opened.
    let stdin_pipe: _Pipe iso =
      try recover iso _Pipe.outgoing()? end
      else
        return ProcessError(PipeError, "Failed to open pipe for stdin.")
      end
    let stdout_pipe: _Pipe iso =
      try recover iso _Pipe.incoming()? end
      else
        stdin_pipe.close()
        return ProcessError(PipeError, "Failed to open pipe for stdout.")
      end
    let stderr_pipe: _Pipe iso =
      try recover iso _Pipe.incoming()? end
      else
        stdin_pipe.close()
        stdout_pipe.close()
        return ProcessError(PipeError, "Failed to open pipe for stderr.")
      end
    let err_pipe: _Pipe iso =
      try recover iso _Pipe.incoming()? end
      else
        stdin_pipe.close()
        stdout_pipe.close()
        stderr_pipe.close()
        return ProcessError(PipeError, "Failed to open auxiliary error pipe.")
      end

    // Read the far-end fds off the iso pipes (reading a val field off an iso
    // neither aliases nor consumes it) so the child creation takes plain fds
    // and the pipes stay whole to hand to the monitor.
    let in_far = stdin_pipe.far_fd
    let out_far = stdout_pipe.far_fd
    let err2_far = stderr_pipe.far_fd
    let err_far = err_pipe.far_fd

    // Extract the executable path and working directory as sendable values so
    // they can be used inside the `recover` that builds the child.
    let exec_path: String val = path.path.clone()
    let wdir_str: (String val | None) =
      match \exhaustive\ wdir
      | let d: FilePath => d.path.clone()
      | None => None
      end

    ifdef posix then
      let child: _Process iso =
        try
          recover iso
            _ProcessPosix(
              exec_path,
              args,
              vars,
              wdir_str,
              err_far,
              in_far,
              out_far,
              err2_far)?
          end
        else
          stdin_pipe.close()
          stdout_pipe.close()
          stderr_pipe.close()
          err_pipe.close()
          return ProcessError(ForkError)
        end
      ProcessMonitor._create(
        backpressure_auth,
        consume notifier,
        consume child,
        consume stdin_pipe,
        consume stdout_pipe,
        consume stderr_pipe,
        consume err_pipe)
    elseif windows then
      let windows_child: _ProcessWindows iso =
        recover iso
          _ProcessWindows(
            exec_path,
            args,
            vars,
            wdir_str,
            in_far,
            out_far,
            err2_far)
        end
      // Reading the sendable `process_error` field off the iso neither aliases
      // nor consumes it.
      match windows_child.process_error
      | let pe: ProcessError =>
        stdin_pipe.close()
        stdout_pipe.close()
        stderr_pipe.close()
        err_pipe.close()
        return pe
      end
      ProcessMonitor._create(
        backpressure_auth,
        consume notifier,
        consume windows_child,
        consume stdin_pipe,
        consume stdout_pipe,
        consume stderr_pipe,
        consume err_pipe)
    else
      compile_error "unsupported platform"
    end

primitive _Running
primitive _Disposing
primitive _Reaped

type _Lifecycle is (_Running | _Disposing | _Reaped)
  """
  The monitor's lifecycle. A monitor exists only around a running child, so
  there is no "not started" state.

  - `_Running`: child alive, being monitored.
  - `_Disposing`: the client called `dispose()`; termination was requested
    and the pipes closed, and we are awaiting the exit event.
  - `_Reaped`: the child exited and we collected its status (or a reap error);
    absorbing and inert.
  """

actor ProcessMonitor is AsioEventNotify
  """
  Monitors a running child process: forwards its STDOUT/STDERR to a
  `ProcessNotify`, writes to its STDIN, and reports its exit status once it
  exits. Create one with `StartProcess`.

  Exit is detected from a native per-platform event (a pidfd on Linux), not
  from the child's pipes reaching end-of-file, so a child that leaves a
  grandchild holding its stdout/stderr open is still reported as exited
  promptly.
  """
  let _notifier: ProcessNotify
  let _backpressure_auth: ApplyReleaseBackpressureAuth
  let _child: _Process
  var _stdin: _Pipe
  var _stdout: _Pipe
  var _stderr: _Pipe
  var _err: _Pipe
  var _exit_event: AsioEventID = AsioEvent.none()
  let _max_size: USize = 4096
  // Per-pipe bound on the reap-edge drain. A fixed constant of at least one
  // default pipe capacity, so all of a well-behaved child's own output is
  // delivered, while a descendant flooding the pipe the instant the child dies
  // cannot stall teardown. Not a function of the pipe's buffer size, which the
  // child can grow (F_SETPIPE_SZ). This is a security bound.
  let _drain_cap: USize = 1 << 20
  var _read_buf: Array[U8] iso = recover Array[U8] .> undefined(_max_size) end
  var _read_len: USize = 0
  var _expect: USize = 0
  var _in_stdout_read: Bool = false
  var _other_read_buf: Array[U8] iso =
    recover Array[U8] .> undefined(_max_size) end
  // Backstop for the exit-signal reap retry. Once the OS signals that the child
  // exited, the child is a zombie we own, so the reap will collect it and the
  // retry converges. The window between the exit notification and the point
  // where the reap can collect the child varies by platform — on FreeBSD it can
  // span tens of thousands of actor behavior turns. The cap is set high enough
  // to accommodate the widest observed window with ample margin, while still
  // bounding a genuine non-convergence (a kernel that signals exit but never
  // lets the reap collect it).
  let _reap_retry_cap: U32 = 10_000_000
  embed _pending: List[(ByteSeq, USize)] = _pending.create()
  var _done_writing: Bool = false
  var _backpressure_applied: Bool = false
  var _state: _Lifecycle = _Running

  new _create(
    backpressure_auth: ApplyReleaseBackpressureAuth,
    notifier: ProcessNotify iso,
    child: _Process iso,
    stdin: _Pipe iso,
    stdout: _Pipe iso,
    stderr: _Pipe iso,
    err: _Pipe iso)
  =>
    """
    Build a monitor around an already-running child and its pipes. Called by
    `StartProcess` (and by the in-module test factory). Not public: a monitor
    is only ever created around a live child.
    """
    _backpressure_auth = backpressure_auth
    _notifier = consume notifier
    _child = consume child
    _stdin = consume stdin
    _stdout = consume stdout
    _stderr = consume stderr
    _err = consume err

    // Register each pipe's asio event and close its far end.
    _stdin.begin()
    _stdout.begin()
    _stderr.begin()
    _err.begin()

    // Arm the native exit event.
    _exit_event = _child.arm_exit_event()

    _notifier.created(this)

    // The child may have exited before we armed the exit event; under
    // edge-triggered notification that readable edge can be missed, so probe
    // once now. A duplicate real event later lands in `_Reaped` and is a no-op.
    _reap_if_exited()

  be print(data: ByteSeq) =>
    """
    Print some bytes and append a newline.
    """
    if _state is _Running then
      _write_final(data)
      _write_final("\n")
    end

  be write(data: ByteSeq) =>
    """
    Write to STDIN of the child process.
    """
    if _state is _Running then
      _write_final(data)
    end

  be printv(data: ByteSeqIter) =>
    """
    Print an iterable collection of ByteSeqs.
    """
    if _state is _Running then
      for bytes in data.values() do
        _write_final(bytes)
        _write_final("\n")
      end
    end

  be writev(data: ByteSeqIter) =>
    """
    Write an iterable collection of ByteSeqs.
    """
    if _state is _Running then
      for bytes in data.values() do
        _write_final(bytes)
      end
    end

  be done_writing() =>
    """
    Signal that we are finished writing to STDIN. Once any pending writes have
    drained, STDIN is closed so a child waiting on EOF can proceed. Writes
    arriving after this call are silently dropped.
    """
    if _state is _Running then
      _done_writing = true
      if _pending.size() == 0 then
        _close_stdin()
      end
    end

  be dispose() =>
    """
    Attempt to terminate the child, and close its pipes. On POSIX systems this
    sends the child SIGTERM: a child that SIGTERM ends reports `Signaled(15)`,
    and a child that ignores or handles SIGTERM can keep running. On Windows
    this calls `TerminateProcess`: a child that it ends reports `Exited(0)`.
    The child's exit status is reported through `ProcessNotify.dispose` once
    the child exits.
    """
    match \exhaustive\ _state
    | _Running =>
      _state = _Disposing
      _child.kill()
      // Close the pipes (releasing any backpressure). The exit event stays
      // armed so the reap still fires and reports the status.
      _close_stdin()
      _close_stdout()
      _stderr.close()
      _err.close()
    | _Disposing => None // already disposing; do not kill again
    | _Reaped => None    // already reaped; never kill a reaped pid
    end

  fun ref expect(qty: USize = 0) =>
    """
    A `stdout` call on the notifier must contain exactly `qty` bytes. If
    `qty` is zero, the call can contain any amount of data.
    """
    _expect = _notifier.expect(this, qty)
    if (_state is _Running) and (not _in_stdout_read) and
      (not _stdout.is_closed()) and _has_stdout_to_deliver()
    then
      _read_again(_stdout.near_fd)
    end

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    """
    Handle an asio event from one of the pipes or from the exit source.
    """
    if (_exit_event isnt AsioEvent.none()) and (event is _exit_event) then
      if AsioEvent.disposable(flags) then
        @pony_asio_event_destroy(_exit_event)
        _exit_event = AsioEvent.none()
      elseif AsioEvent.errored(flags) then
        _on_exit_event_error()
      else
        _reap_on_exit_signal(0)
      end
      return
    end

    match event
    | _stdin.event =>
      if AsioEvent.writeable(flags) then
        _pending_writes()
      elseif AsioEvent.errored(flags) then
        _close_stdin()
      elseif AsioEvent.disposable(flags) then
        _stdin.dispose()
      end
    | _stdout.event =>
      if AsioEvent.readable(flags) then
        _read_stdout(false)
      elseif AsioEvent.errored(flags) then
        _close_stdout()
      elseif AsioEvent.disposable(flags) then
        _stdout.dispose()
      end
    | _stderr.event =>
      if AsioEvent.readable(flags) then
        _read_other(_stderr, false)
      elseif AsioEvent.errored(flags) then
        _stderr.close()
      elseif AsioEvent.disposable(flags) then
        _stderr.dispose()
      end
    | _err.event =>
      if AsioEvent.readable(flags) then
        _read_other(_err, false)
      elseif AsioEvent.errored(flags) then
        _err.close()
      elseif AsioEvent.disposable(flags) then
        _err.dispose()
      end
    end

  fun ref _reap_if_exited() =>
    """
    Proactive start-up reap: the child may have exited before the exit event was
    armed. Gated on state so it runs at most once. If the child has not exited,
    do nothing — the exit signal will arrive and drive the reap through
    `_reap_on_exit_signal`.
    """
    if _state is _Reaped then
      return
    end

    match \exhaustive\ _child.wait()
    | let status: ProcessExitStatus =>
      _do_reap(status)
    | WaitpidError =>
      _do_reap_error()
    | _StillRunning =>
      None // child still running; the exit signal will drive the reap
    end

  fun ref _reap_on_exit_signal(attempt: U32) =>
    """
    Reap after the OS signalled that the child exited (a real exit event, or the
    ESRCH-synthesized one on kqueue). Gated on state so it runs at most once.
    The reap can briefly still report the child as running, because the OS exit
    notification arrives ahead of it; on `_StillRunning` retry through a
    self-message, so the reap never blocks a scheduler thread, bounded by
    `_reap_retry_cap`.
    """
    if _state is _Reaped then
      return
    end

    match \exhaustive\ _child.wait()
    | let status: ProcessExitStatus =>
      _do_reap(status)
    | WaitpidError =>
      _do_reap_error()
    | _StillRunning =>
      if attempt < _reap_retry_cap then
        _reap_again(attempt + 1)
      else
        _do_reap_error()
      end
    end

  be _reap_again(attempt: U32) =>
    """
    One yielding hop of the exit-signal reap retry (see `_reap_on_exit_signal`).
    """
    _reap_on_exit_signal(attempt)

  fun ref _do_reap(status: ProcessExitStatus) =>
    """
    The reap edge. One behavior turn, no yield. On a natural exit (`_Running`),
    drain the child's last output before reporting; on a disposed exit
    (`_Disposing`), the client cancelled, so skip the drain.
    """
    let was_running = _state is _Running
    _state = _Reaped
    if was_running then
      _drain()
    end
    _close_all()
    _notifier.dispose(this, status)

  fun ref _do_reap_error() =>
    """
    The reap returned an error rather than a status. Report `failed`; there is
    no exit status to `dispose` with.
    """
    _state = _Reaped
    _close_all()
    _notifier.failed(this, ProcessError(WaitpidError))

  fun ref _on_exit_event_error() =>
    """
    The exit event's subscription errored, so we have lost exit detection. Try
    a last reap; otherwise report failure and stop, without killing the child —
    a monitor-side fault must not change the child's fate.
    """
    if _state is _Reaped then
      return
    end

    match _child.wait()
    | let status: ProcessExitStatus =>
      _do_reap(status)
    else
      _state = _Reaped
      _close_all()
      _notifier.failed(this, ProcessError(WaitpidError))
    end

  fun ref _drain() =>
    """
    Read whatever the child left in its pipes before it exited, so its last
    output is delivered before `dispose`. Draining `_err` is required: an
    exec/chdir failure writes one byte there, and we must report it before
    closing the pipe. Bounded per pipe by `_drain_cap`.
    """
    _read_stdout(true)
    _read_other(_stderr, true)
    _read_other(_err, true)
    if (not _stdout.is_closed()) and _has_stdout_to_deliver() then
      _in_stdout_read = true
      _deliver_stdout()
      _in_stdout_read = false
    end

  fun ref _close_all() =>
    """
    Close all four pipes (both ends) and the exit source. Idempotent.
    """
    _close_stdin()
    _close_stdout()
    _stderr.close()
    _err.close()
    _close_exit_source()

  fun ref _close_stdin() =>
    """
    Close STDIN, release any applied backpressure, and drop pending writes.
    Every running-state stdin close routes through here so backpressure can
    never be stranded.
    """
    _stdin.close()
    _release_backpressure()
    _pending.clear()

  fun ref _close_stdout() =>
    """
    Close STDOUT and discard any buffered bytes.
    """
    _stdout.close()
    _read_len = 0
    _read_buf = recover Array[U8] end

  fun ref _close_exit_source() =>
    if _exit_event isnt AsioEvent.none() then
      _child.close_exit_source(_exit_event)
      // Leave `_exit_event` set: it is destroyed on its `disposable` callback.
    end

  fun ref _apply_backpressure() =>
    if not _backpressure_applied then
      _backpressure_applied = true
      Backpressure.apply(_backpressure_auth)
    end

  fun ref _release_backpressure() =>
    if _backpressure_applied then
      _backpressure_applied = false
      Backpressure.release(_backpressure_auth)
    end

  fun _has_stdout_to_deliver(): Bool =>
    if _expect > 0 then
      _read_len >= _expect
    else
      _read_len > 0
    end

  fun ref _ensure_stdout_buf() =>
    let target = _max_size.max(_expect)
    if (_read_len == 0) and (_read_buf.size() > target) then
      _read_buf = recover Array[U8] .> undefined(target) end
      return
    end
    if (_read_buf.size() > _read_len) and (_read_buf.size() >= _expect) then
      return
    end
    if _read_len == 0 then
      _read_buf = recover Array[U8] .> undefined(target) end
    else
      _read_buf.truncate(_read_len)
      _read_buf.undefined(target)
    end

  fun ref _deliver_stdout() =>
    """
    Deliver complete buffered stdout chunks to the notifier.
    """
    while _has_stdout_to_deliver() do
      let qty = if _expect > 0 then _expect else _read_len end
      let buf = _read_buf = recover Array[U8] end
      (let data, _read_buf) = (consume buf).chop(qty)
      _read_len = _read_len - qty
      _notifier.stdout(this, consume data)
    end

  fun ref _read_budget_reached(
    pipe: _Pipe,
    sum: USize,
    draining: Bool)
    : Bool
  =>
    if draining then
      sum >= _drain_cap
    elseif sum > (1 << 12) then
      _read_again(pipe.near_fd)
      true
    else
      false
    end

  fun ref _read_stdout(draining: Bool) =>
    """
    Read from stdout while data is available, accumulating partial reads when
    `_expect > 0`. Running (`draining = false`): yield after 4 kb via a
    self-message to avoid starving other actors. Draining (`draining = true`):
    no yield, capped at `_drain_cap`, for the reap edge which must stay one
    atomic behavior turn.
    """
    if _stdout.is_closed() then return end
    _in_stdout_read = true
    _deliver_stdout()

    var sum: USize = 0
    while not _stdout.is_closed() do
      _ensure_stdout_buf()
      (_read_buf, let len, let errno) =
        _stdout.read(_read_buf = recover Array[U8] end, _read_len)

      if len < 0 then
        if errno != _EAGAIN() then
          _close_stdout()
        end
        break
      elseif len == 0 then
        _close_stdout()
        break
      end

      _read_len = _read_len + len.usize()
      _deliver_stdout()

      sum = sum + len.usize()
      if _read_budget_reached(_stdout, sum, draining) then
        break
      end
    end
    _in_stdout_read = false

  fun ref _read_other(pipe: _Pipe, draining: Bool) =>
    """
    Read from stderr or the auxiliary error pipe while data is available.
    Uses a separate buffer from `_read_buf` so stderr and error-pipe reads do
    not overwrite or mix with partial stdout reads buffered for `expect`.
    """
    if pipe.is_closed() then return end
    var sum: USize = 0
    while not pipe.is_closed() do
      (_other_read_buf, let len, let errno) =
        pipe.read(_other_read_buf = recover Array[U8] end, 0)

      if len < 0 then
        if errno != _EAGAIN() then
          pipe.close()
        end
        return
      elseif len == 0 then
        pipe.close()
        return
      end

      let data =
        _other_read_buf = recover Array[U8] .> undefined(_max_size) end
      data.truncate(len.usize())

      if pipe is _stderr then
        _notifier.stderr(this, consume data)
      elseif pipe is _err then
        let step: U8 = try data.read_u8(0)? else -1 end
        match step
        | _StepChdir() =>
          _notifier.failed(this, ProcessError(ChdirError))
        | _StepExecve() =>
          _notifier.failed(this, ProcessError(ExecveError))
        else
          _notifier.failed(this, ProcessError(UnknownError))
        end
      end

      sum = sum + len.usize()
      if _read_budget_reached(pipe, sum, draining) then
        return
      end
    end

  be _read_again(near_fd: U32) =>
    """
    Deliver any ready buffered stdout chunks and resume reading on a file
    descriptor.
    """
    if (_state is _Running) and (near_fd != -1) then
      match near_fd
      | _stdout.near_fd => _read_stdout(false)
      | _stderr.near_fd => _read_other(_stderr, false)
      | _err.near_fd => _read_other(_err, false)
      end
    end

  fun ref _write_final(data: ByteSeq) =>
    """
    Write as much as possible to STDIN if it is open and there are no pending
    writes. Queue everything unwritten and apply backpressure. Drop the write
    if STDIN is already closed — nothing would drain the queue or release the
    backpressure — or if `done_writing()` has been called, so the pending
    queue can drain and STDIN can close as promised.
    """
    if _stdin.is_closed() or _done_writing then
      return
    end

    if _pending.size() == 0 then
      // Send as much data as possible.
      (let len, let errno) = _stdin.write(data, 0)

      if len == -1 then // write error
        if errno == _EAGAIN() then
          // Resource temporarily unavailable, send data later.
          _pending.push((data, 0))
          _apply_backpressure()
        else
          // Notify caller of error, close fd and done.
          _notifier.failed(this, ProcessError(WriteError))
          _close_stdin()
        end
      elseif len.usize() < data.size() then
        // Send any remaining data later.
        _pending.push((data, len.usize()))
        _apply_backpressure()
      end
    else
      // Send later, when the pipe is available for writing.
      _pending.push((data, 0))
      _apply_backpressure()
    end

  fun ref _pending_writes() =>
    """
    Send any pending data. If any data can't be sent, keep it in _pending.
    Once _pending is non-empty, direct writes get queued there, and they can
    only be written here. If _done_writing is set, close STDIN once the queue
    drains.
    """
    while (not _stdin.is_closed()) and (_pending.size() > 0) do
      try
        let node = _pending.head()?
        (let data, let offset) = node()?

        // Write as much data as possible.
        (let len, let errno) = _stdin.write(data, offset)

        if len == -1 then // OS signals write error
          if errno == _EAGAIN() then
            // Resource temporarily unavailable, send data later.
            return
          else
            // Close pipe and bail out.
            _notifier.failed(this, ProcessError(WriteError))
            _close_stdin()
            return
          end
        elseif (len.usize() + offset) < data.size() then
          // Send remaining data later.
          node()? = (data, offset + len.usize())
          return
        else
          // This pending chunk has been fully sent.
          _pending.shift()?
          if _pending.size() == 0 then
            _release_backpressure()
            // Close STDIN if the client is done writing.
            if _done_writing then
              _close_stdin()
            end
          end
        end
      else
        // handle error
        _notifier.failed(this, ProcessError(WriteError))
        return
      end
    end

  // --- test seam (module-private) ---------------------------------------
  // These exist so a module-private test factory can drive the state machine
  // with a spy `_Process` and placeholder pipes. They have no public surface.
  be _test_trigger_exit() =>
    """
    Simulate the native exit event firing. The spy `_Process.wait()` returns
    the chosen status, driving the reap through the same gated path the real
    event uses.
    """
    _reap_on_exit_signal(0)

  be _test_query_backpressure(p: Promise[Bool]) =>
    """
    Report whether backpressure is currently applied, so a test can assert it
    was released after a terminal edge.
    """
    p(_backpressure_applied)
