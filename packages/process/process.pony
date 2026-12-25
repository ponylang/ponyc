"""
# Process package

The Process package provides support for handling Unix style processes.
For each external process that you want to handle, you provide a
`ProcessNotify` object and call `StartProcess`, which spawns the process and
gives you back a `ProcessMonitor` for it, or a `ProcessError` if the process
could not be started. Each `ProcessMonitor` runs as its own actor and upon
receiving data will call its corresponding `ProcessNotify`'s method.

The child's exit is detected from a native per-platform event, not from its
output pipes closing, so a child that leaves another process holding its
stdout or stderr open is still reported as exited promptly.

The child gets only its STDIN, STDOUT and STDERR. It doesn't inherit the
files, sockets or other handles that your program has open, including ones
that your program inherited itself. On a system where the runtime can neither
close descriptors by range nor list them, a descriptor numbered at or above
the soft limit on open files can still reach the child.

On POSIX systems no runtime signal handler runs in the child. SIGPIPE, and
each signal your program subscribes to with a `SignalHandler`, start with the
disposition your program had before the Pony runtime changed it. A signal
your program started with ignored stays ignored in the child.

There are two exceptions. When the runtime tracing flight recorder is on, the
child gets SIG_DFL for each signal the flight recorder handles, even if your
program started with it ignored. A child started at the same moment your
program changes its `SignalHandler`s for a signal can get the wrong
disposition for that signal. On Linux, a child started during your program's
first subscription to a signal can get SIG_DFL, or the disposition from
before an earlier subscription, in place of the right one. On macOS and the
BSDs, a child started during the first subscription or the disposal of the
last `SignalHandler` can keep the runtime's disposition: an ignore, or SIG_DFL
for SIGCHLD.

## Example program

The following program will spawn an external program and write to its
STDIN. Output received on STDOUT of the child process is forwarded to the
ProcessNotify client and printed.

```pony
use "backpressure"
use "process"
use "files"

actor Main
  new create(env: Env) =>
    // create a notifier
    let client = ProcessClient(env)
    let notifier: ProcessNotify iso = consume client
    // define the binary to run
    let path = FilePath(FileAuth(env.root), "/bin/cat")
    // define the arguments; first arg is always the binary name
    let args: Array[String] val = ["cat"]
    // define the environment variable for the execution
    let vars: Array[String] val = ["HOME=/"; "PATH=/bin"]
    // create a ProcessMonitor and spawn the child process
    let sp_auth = StartProcessAuth(env.root)
    let bp_auth = ApplyReleaseBackpressureAuth(env.root)
    // start the child process
    match StartProcess(sp_auth, bp_auth, consume notifier, path, args, vars)
    | let pm: ProcessMonitor =>
      // write to STDIN of the child process
      pm.write("one, two, three")
      pm.done_writing() // closing stdin allows cat to terminate
    | let err: ProcessError =>
      env.out.print("Could not start the process: " + err.string())
    end

// define a client that implements the ProcessNotify interface
class ProcessClient is ProcessNotify
  let _env: Env

  new iso create(env: Env) =>
    _env = env

  fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
    let out = String.from_array(consume data)
    _env.out.print("STDOUT: " + out)

  fun ref stderr(process: ProcessMonitor ref, data: Array[U8] iso) =>
    let err = String.from_array(consume data)
    _env.out.print("STDERR: " + err)

  fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
    _env.out.print(err.string())

  fun ref dispose(
    process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    match child_exit_status
    | let exited: Exited =>
      _env.out.print(
        "Child exit code: " + exited.exit_code().string())
    | let signaled: Signaled =>
      _env.out.print(
        "Child terminated by signal: "
          + signaled.signal().string())
    end
```

## Process portability

The ProcessMonitor supports spawning processes on Linux, FreeBSD, OSX and
Windows. On Linux, detecting a child's exit uses a pidfd (created with `clone3`,
falling back to `pidfd_open`), so it requires kernel 5.3 or newer; on an older
kernel, `StartProcess` returns a `ProcessError` of type `UnsupportedKernel`.
Reaping a child through its pidfd requires kernel 5.4 or newer; on Linux 5.3,
or when a seccomp profile rejects `waitid` on a pidfd with `EINVAL`, `EPERM`,
or `ENOSYS`, reaping falls back to `waitpid` on the pid.

## Shutting down ProcessMonitor and external process

When a process has been started and it is not necessary to communicate to it
any further using `stdin` and `stdout` or `stderr`, calling
[done_writing()](process-ProcessMonitor.md#done_writing) will close stdin to
the child process. Processes expecting input will be notified of an `EOF` on
their `stdin` and can terminate.

If a running program needs to be canceled and the
[ProcessMonitor](process-ProcessMonitor.md) should be shut down, calling
[dispose](process-ProcessMonitor.md#dispose) will attempt to terminate the
child process and close its pipes. How it does that, and whether the child
can ignore it, differs by platform; see `dispose`.

Once the child process exits, its exit status is retrieved and
[ProcessNotify.dispose](process-ProcessNotify.md#dispose) is called. If the
exit status can't be retrieved,
[ProcessNotify.failed](process-ProcessNotify.md#failed) is called with a
[WaitpidError](process-WaitpidError.md) instead; see
[Exit statuses and SIGCHLD](#exit-statuses-and-sigchld) below.

The process exit status can be either an instance of
[Exited](process-Exited.md) containing the process exit code in case the
program exited on its own, or (only on posix systems like linux, osx or bsd) an
instance of [Signaled](process-Signaled.md) containing the signal number that
terminated the process.

## Exit statuses and SIGCHLD

On POSIX systems, the kernel can reap a child itself, before the
`ProcessMonitor` reads the child's exit status. The kernel does this if
SIGCHLD is ignored, or its action has the `SA_NOCLDWAIT` flag set, when the
child exits. On macOS, a SIGCHLD that your program inherited as ignored when
it started is an exception: it stays ignored, but the kernel does not reap
children because of it.

When the kernel reaps the child, the `ProcessMonitor` can't read the child's
exit status. It calls [ProcessNotify.failed](process-ProcessNotify.md#failed)
with a [WaitpidError](process-WaitpidError.md) in place of
[ProcessNotify.dispose](process-ProcessNotify.md#dispose). Output that the
child wrote and the `ProcessMonitor` had not yet read can be lost. An exec or
chdir failure that the child reported as it started can also be lost.

On Linux, `StartProcess` normally creates the child and its handle (a pidfd) in
one `clone3` call. Raw `clone3` bypasses `pthread_atfork` handlers and
`LD_PRELOAD` `fork` interceptors. When the build lacks `clone3`, the system
rejects `clone3` with an error other than `EFAULT` (such as under an
errno-returning seccomp profile), or ThreadSanitizer disables `clone3`,
`StartProcess` falls back to opening the handle after `fork`. On that fallback
path, the kernel can reap the child before `StartProcess` finishes opening the
handle. `StartProcess` then returns a `ProcessError` with
[ForkError](process-ForkError.md) in place of a `ProcessMonitor`, although the
child ran. On that fallback path, if opening the handle fails for a reason
other than the child already being reaped (such as running out of file
descriptors), the child may run briefly before `StartProcess` kills and reaps
it and returns `ForkError`.

Once the kernel reaps the child, another process can take the child's pid. On
Linux, `ProcessMonitor.dispose` normally signals the child through a handle (a
pidfd) that refers only to the child, so its SIGTERM doesn't reach that other
process. It can still reach another process if a seccomp profile rejects
signaling through the handle with an error other than `EBADF`. On the fallback
path, it can also reach another child of your program that takes the pid before
`StartProcess` opens the handle. That includes an orphan that the kernel gives
to your program when it runs as PID 1 or as a child subreaper. On the fallback
path, if opening the handle fails for a reason other than the child already
being reaped (an error other than `ESRCH`, such as running out of file
descriptors), `StartProcess` sends SIGKILL and blocks in `waitpid` waiting on
the child's pid. If the kernel reaps the child first, that SIGKILL can reach
whatever process took the pid. If another child of your program took the pid,
`waitpid` can block a scheduler thread and reap that child. On macOS and the
BSDs, `dispose` signals the child by pid, so its SIGTERM can reach whatever
process took the pid.

SIGCHLD can end up ignored, or with `SA_NOCLDWAIT` set, in three ways:

* Your program, or C code that it calls, ignores SIGCHLD or sets
  `SA_NOCLDWAIT`.
* On Linux, your program starts with SIGCHLD ignored because the program that
  started it ignored SIGCHLD. FreeBSD, OpenBSD and DragonFly set SIGCHLD back
  to its default when a program starts, so this can't happen there.
* Your program disposes of its last SIGCHLD `SignalHandler`, which puts back
  the disposition from before the first subscription. If your program started
  with SIGCHLD ignored, SIGCHLD is ignored again. On macOS, this ignored
  disposition makes the kernel reap children, although the inherited one did
  not.

If a program that ignores SIGCHLD can start your program, set SIGCHLD back to
its default (`SIG_DFL`) at the start of your program. This is safe when
SIGCHLD is already at its default. Do it before you subscribe a
`SignalHandler` to SIGCHLD, so that disposing of the handler later puts back
the default. Setting the default also gives children that you start the
default disposition for SIGCHLD.

```pony
use "signals"

use @signal[Pointer[None]](sig: I32, handler: Pointer[None])

actor Main
  new create(env: Env) =>
    // SIG_DFL is the null handler.
    ifdef posix then
      @signal(Sig.chld().i32(), Pointer[None])
    end
    // Start processes and subscribe SignalHandlers after this.
```

Setting the default after a `SignalHandler` subscribes to SIGCHLD doesn't
work. On Linux, the `@signal` call replaces the runtime's handler, and that
`SignalHandler` stops getting SIGCHLD. On macOS and the BSDs, the runtime has
already set SIGCHLD to its default, so the call changes nothing: children that
`StartProcess` starts, and the later disposal of the last handler, still get
the disposition from before the first subscription.

Setting the default at startup does not help if your program, or C code that
it calls, later ignores SIGCHLD or sets `SA_NOCLDWAIT`: exit statuses are lost
while that setting is in place. The SIGCHLD disposition applies to the whole
program, so a library that starts processes needs its documentation to tell
the authors of the program that uses it to make this change.
"""
