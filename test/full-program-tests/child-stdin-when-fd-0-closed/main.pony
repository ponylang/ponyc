// A program that closed its own stdin must still give a child started with
// StartProcess the stdin pipe that the program writes to (issue #6873). Without stdin, the
// child's `read` fails and the shell exits 1.
use "backpressure"
use "files"
use "process"
use @close[I32](fd: I32) if posix
use @pony_exitcode[None](code: I32)

actor Main
  new create(env: Env) =>
    @pony_exitcode(1)
    ifdef posix then
      // The test runner must start this program with fd 0 open. If fd 0
      // started closed, the runtime would hold fd 0, and close(0) would close
      // the runtime's descriptor.
      @close(0)
      let path = FilePath(FileAuth(env.root), "/bin/sh")
      let args: Array[String] val =
        ["sh"; "-c"; "read x && [ \"$x\" = hello ]"]
      match StartProcess(StartProcessAuth(env.root),
        ApplyReleaseBackpressureAuth(env.root), _Notify, path, args, [])
      | let pm: ProcessMonitor =>
        pm.write("hello\n")
        pm.done_writing()
      | let err: ProcessError =>
        env.err.print("StartProcess failed: " + err.string())
      end
    else
      @pony_exitcode(0)
    end

class _Notify is ProcessNotify
  fun ref dispose(process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    match child_exit_status
    | Exited(0) => @pony_exitcode(0)
    end
