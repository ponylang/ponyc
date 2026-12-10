use "constrained_types"
use "files"
use "signals"
use "time"

use @fcntl[I32](fd: U32, cmd: I32, ...) if posix
use @pony_os_lseek[I64](fd: I32, offset: I64, base: I32) if posix
use @readlink[ISize](path: Pointer[U8] tag, buf: Pointer[U8] tag, size: USize)
  if linux
use @dlsym[Pointer[None]](handle: Pointer[None], symbol: Pointer[U8] tag)
  if linux

// Every descriptor from 3 up, the runtime's own included, must be
// close-on-exec, so a child started outside StartProcess inherits none of
// them. The program holds a file, a SIGUSR2 subscription and a periodic timer
// when it scans. On Linux the signal adds an eventfd and the timer a timerfd.
// The timer subscribes asynchronously, so the scan waits for the timerfd.
//
// A sanitizer runtime starts a symbolizer and keeps pipes to it that aren't
// close-on-exec. This program makes no pipes on Linux, so there the scan skips
// pipes when a sanitizer runtime is present.
//
// expected-stdout.txt keeps the runner from starting this test under a
// debugger (see _get_debugger_and_args in
// test/full-program-runner/_tester.pony). Under a debugger the scan also
// finds the debugger's descriptors and fails.

primitive _FGETFD
  fun apply(): I32 => 1

primitive _FDCLOEXEC
  fun apply(): I32 => 1

primitive _SEEKCUR
  fun apply(): I32 => 1

primitive _FileOffset
  """
  Where the probe leaves its file's offset, so the scan finds the file's
  descriptor by its offset.
  """
  fun apply(): USize => 7777777

actor Main
  new create(env: Env) =>
    ifdef posix then
      _Probe(env)
    else
      env.out.print("ok")
    end

actor _Probe
  let _env: Env
  let _file: File
  let _auth: SignalAuth
  let _timers: Timers = Timers
  var _handler: (SignalHandler | None) = None
  var _ticks: USize = 0
  var _done: Bool = false

  new create(env: Env) =>
    _env = env
    _file = File.open(FilePath(FileAuth(env.root), "main.pony"))
    _file.seek_start(_FileOffset())
    _auth = SignalAuth(env.root)

    ifdef posix then
      match MakeHandleableSignal(Sig.usr2())
      | let sig: HandleableSignal =>
        let handler =
          SignalHandler(_auth, _SignalNotify(this), sig where wait = true)
        _handler = handler
        handler.raise(_auth)
      | let _: ValidationFailure =>
        _finish("SIGUSR2 isn't a handleable signal")
      end
    end

  be signalled() =>
    if not _done then
      let interval: U64 = 50_000_000
      _timers(Timer(_TimerNotify(this), interval, interval))
    end

  be tick() =>
    if _done then return end
    _ticks = _ticks + 1

    ifdef linux then
      if _linked_count("anon_inode:[timerfd]") == 0 then
        if _ticks >= 20 then
          _finish("no timerfd after " + _ticks.string() + " ticks")
        end
        return
      end
    end

    _scan()

  fun ref _scan() =>
    let inherited = String
    var file_seen = false
    var fd: I32 = 3

    while fd < 1024 do
      let flags = _fd_flags(fd)

      if (flags >= 0) and not _sanitizer_pipe(fd) then
        if (flags and _FDCLOEXEC()) == 0 then
          inherited.append(" " + fd.string() + _describe(fd))
        end

        if _offset(fd) == _FileOffset().i64() then
          file_seen = true
        end
      end

      fd = fd + 1
    end

    if inherited.size() > 0 then
      _finish("descriptors without close-on-exec:" + inherited)
    elseif not file_seen then
      _finish("the scan didn't find the file's descriptor")
    else
      ifdef linux then
        let eventfds = _linked_count("anon_inode:[eventfd]")
        if eventfds < 2 then
          _finish("expected at least 2 eventfds, found " + eventfds.string())
          return
        end
      end
      _finish("")
    end

  fun _fd_flags(fd: I32): I32 =>
    ifdef posix then
      @fcntl(fd.u32(), _FGETFD())
    else
      -1
    end

  fun _offset(fd: I32): I64 =>
    ifdef posix then
      @pony_os_lseek(fd, 0, _SEEKCUR())
    else
      -1
    end

  fun _describe(fd: I32): String =>
    """
    On Linux, what `fd` refers to, so a failure tells a runtime descriptor
    from one that came from outside the program.
    """
    let target = _link(fd)
    if target.size() > 0 then "(" + target + ")" else "" end

  fun _sanitizer_pipe(fd: I32): Bool =>
    ifdef linux then
      let present =
        not @dlsym(Pointer[None], "__sanitizer_print_stack_trace".cstring())
          .is_null()
      present and _link(fd).at("pipe:")
    else
      false
    end

  fun _link(fd: I32): String ref =>
    """
    On Linux, the target of `/proc/self/fd/<fd>`; otherwise empty.
    """
    ifdef linux then
      let buf = Array[U8].init(0, 256)
      let path: String = "/proc/self/fd/" + fd.string()
      let n = @readlink(path.cstring(), buf.cpointer(), buf.size())
      let target = String(n.max(0).usize())
      var i: USize = 0
      while i < n.max(0).usize() do
        try target.push(buf(i)?) end
        i = i + 1
      end
      target
    else
      String
    end

  fun _linked_count(target: String): USize =>
    """
    How many open descriptors /proc/self/fd links to `target`.
    """
    var count: USize = 0
    ifdef linux then
      var fd: I32 = 3
      while fd < 1024 do
        if (_fd_flags(fd) >= 0) and _links_to(fd, target) then
          count = count + 1
        end
        fd = fd + 1
      end
    end
    count

  fun _links_to(fd: I32, target: String): Bool =>
    _link(fd) == target

  fun ref _finish(failure: String) =>
    _done = true
    _timers.dispose()
    match _handler
    | let h: SignalHandler => h.dispose(_auth)
    end
    _file.dispose()

    if failure.size() == 0 then
      _env.out.print("ok")
    else
      _env.out.print(failure)
      _env.exitcode(1)
    end

class _SignalNotify is SignalNotify
  let _probe: _Probe

  new iso create(probe: _Probe) =>
    _probe = probe

  fun ref apply(count: U32): Bool =>
    _probe.signalled()
    true

class _TimerNotify is TimerNotify
  let _probe: _Probe

  new iso create(probe: _Probe) =>
    _probe = probe

  fun ref apply(timer: Timer, count: U64): Bool =>
    _probe.tick()
    true
