class val ProcessError
  """
  Why a process could not be started, or why monitoring one failed.
  `StartProcess` returns a `ProcessError` when it cannot start a process, and
  `ProcessNotify.failed` receives one for errors that arise while a process
  runs. `error_type` is the category of the error; `message` is optional
  human-readable detail.
  """
  let error_type: ProcessErrorType
  let message: (String | None)

  new val create(error_type': ProcessErrorType,
    message': (String | None) = None)
  =>
    error_type = error_type'
    message = message'

  fun string(): String =>
    match message
    | let m: String =>
      recover val
        let etc = error_type.string()
        let len = etc.size() + 2 + m.size()
        String(len)
          .> append(etc)
          .> append(": ")
          .> append(m)
      end
    else
      error_type.string()
    end

type ProcessErrorType is
  ( ExecveError
  | ExecutableNotFound
  | UnsupportedKernel
  | PipeError
  | ForkError
  | WaitpidError
  | WriteError
  | KillError
  | CapError
  | ChdirError
  | UnknownError
  )
  """
  The category of a `ProcessError`.
  """

primitive ExecveError
  """
  `execve` failed in the child after the process was started, so the program
  never ran. Arrives through `ProcessNotify.failed`. For a path that does not
  name a runnable file in the first place, see `ExecutableNotFound`.
  """
  fun string(): String => "ExecveError"

primitive ExecutableNotFound
  """
  The path given to start a process does not name an existing file we can try
  to execute; it is missing or is a directory. Distinct from `ExecveError`,
  which is `execve` failing in the child after the process was started.
  """
  fun string(): String => "ExecutableNotFound"

primitive UnsupportedKernel
  """
  The platform cannot report a child's exit. On Linux, `StartProcess` returns
  this when `pidfd_open` fails with `ENOSYS` (as on kernels older than 5.3) and
  `clone3` is unavailable, disabled under ThreadSanitizer, or rejected with an
  error other than `EFAULT`.
  """
  fun string(): String => "UnsupportedKernel"

primitive PipeError
  """
  A pipe to communicate with the child could not be opened. Returned by
  `StartProcess`.
  """
  fun string(): String => "PipeError"

primitive ForkError
  """
  The child process could not be created (`clone3` or `fork` on Linux, `fork`
  on macOS and the BSDs, `CreateProcess` on Windows). Returned by
  `StartProcess`.

  On Linux, `StartProcess` also returns `ForkError` on the fallback path (when
  the build lacks `clone3`, the system rejects `clone3` with an error other
  than `EFAULT`, or ThreadSanitizer disables `clone3`) if the kernel reaps the
  child before `StartProcess` opens its handle (a pidfd), if `pidfd_open`
  itself returns `ESRCH` (leaving the child running), or if opening the handle
  fails with another error and `StartProcess` kills and reaps the child. In
  those cases, the child may have run before the kernel or `StartProcess`
  reaped it, or may still be running. See
  [Exit statuses and SIGCHLD](process--index.md#exit-statuses-and-sigchld).
  """
  fun string(): String => "ForkError"

primitive WaitpidError
  """
  The child's exit status could not be read. Arrives through
  `ProcessNotify.failed` as a terminal error in place of `dispose`.

  On POSIX systems, one cause is that the kernel reaped the child because
  SIGCHLD was ignored, or its action had the `SA_NOCLDWAIT` flag set, when the
  child exited. See
  [Exit statuses and SIGCHLD](process--index.md#exit-statuses-and-sigchld) for
  the output and exec or chdir failures that can also be lost, and for how to
  keep exit statuses.
  """
  fun string(): String => "WaitpidError"

primitive WriteError
  """
  Writing to the child's STDIN failed. Arrives through `ProcessNotify.failed`.
  """
  fun string(): String => "WriteError"

primitive KillError
  """
  Currently unused.
  """
  fun string(): String => "KillError"

primitive CapError
  """
  The path does not have the `FileExec` capability, so we are not permitted to
  execute it. Returned by `StartProcess`.
  """
  fun string(): String => "CapError"

primitive ChdirError
  """
  The child could not change to the requested working directory. Arrives
  through `ProcessNotify.failed`.
  """
  fun string(): String => "ChdirError"

primitive UnknownError
  """
  The child reported a startup failure we could not classify. Arrives through
  `ProcessNotify.failed`.
  """
  fun string(): String => "UnknownError"
