// A program must exit even when a signal reaches one of its pinned actors
// while the program is exiting (#7364).
//
// The program runs itself several times as a child process and fails if any
// child fails or runs past a time limit. Without the fix, one child fails only
// some of the time, so several children make the test likely to fail.
//
// Each child subscribes pinned actors to SIGWINCH and starts a shell loop that
// sends it SIGWINCH at random gaps of a few milliseconds. When the first signal
// arrives, the child passes a token around a ring of actors for a fixed number
// of hops and then has no work left. It can only exit in a gap that is longer
// than its termination check takes, and the next signal then often arrives
// while the runtime stops the ASIO thread. Shorter gaps stop the child from
// exiting until the loop ends; longer gaps let it exit with no signal in
// flight. The loop stops after a fixed number of signals, not a fixed time, so
// a slow child still gets a gap to exit in before the time limit. SIGWINCH is
// ignored by default, so a signal that arrives before a subscription is in
// place, or after the runtime has removed its handler, does nothing. Until the
// first signal arrives the child keeps itself busy, so a shell loop that sends
// nothing makes the child run past the time limit and the test fail.
//
// On Windows the program does nothing and exits 0.
use "actor_pinning"
use "random"
use "signals"
use "time"
use @getpid[I32]() if posix
use @system[I32](command: Pointer[U8] tag)
use @pony_exitcode[None](code: I32)
use @pony_asio_event_create[AsioEventID](owner: AsioEventNotify, fd: U32,
  flags: U32, nsec: U64, noisy: Bool)
use @pony_asio_event_destroy[None](event: AsioEventID)

actor _PinnedSubscriber is AsioEventNotify
  let _starter: _Starter
  var _signalled: Bool = false

  new create(auth: PinUnpinActorAuth, starter: _Starter) =>
    _starter = starter
    ActorPinning.request_pin(auth)
    ifdef posix then
      // Not noisy, so the subscription does not keep the program running.
      @pony_asio_event_create(this, 0, AsioEvent.signal(), Sig.winch().u64(),
        false)
    end

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if AsioEvent.disposable(flags) then
      @pony_asio_event_destroy(event)
    elseif (not _signalled) and (not AsioEvent.errored(flags)) then
      // Later signals do nothing, so that handling one stays cheap.
      _signalled = true
      _starter.signalled()
    end

actor _Starter
  let _spinner: _Spinner
  var _started: Bool = false

  new create(spinner: _Spinner) =>
    _spinner = spinner

  be signalled() =>
    if not _started then
      _started = true
      _spinner.stop()

      let first = _Node
      var last = first
      var i: USize = 1
      while i < 64 do
        let n = _Node
        last.set(n)
        last = n
        i = i + 1
      end
      last.set(first)
      first.pass(200_000)
    end

actor _Spinner
  var _stopped: Bool = false

  be spin() =>
    if not _stopped then
      spin()
    end

  be stop() =>
    _stopped = true

actor _Node
  var _next: (_Node | None) = None

  be set(next: _Node) =>
    _next = next

  be pass(hops: U64) =>
    if hops > 0 then
      match _next
      | let n: _Node => n.pass(hops - 1)
      end
    end

actor Main
  new create(env: Env) =>
    ifdef posix then
      if env.args.size() > 1 then
        _child(env)
      else
        _parent(env)
      end
    end

  fun _parent(env: Env) =>
    // Quote the path for sh: close the quote, add an escaped quote, reopen.
    let self = try env.args(0)? else "" end
    let quoted = recover val
      String.>append("'").>append(self.clone().>replace("'", "'\\''"))
        .>append("'")
    end
    let command = recover val
      String
        .>append("fail=0; for k in 1 2 3 4 5; do ")
        .>append(quoted)
        .>append(" child & p=$!; ")
        .>append("(sleep 15; kill -9 $p) > /dev/null 2>&1 & w=$!; ")
        .>append("wait $p; s=$?; kill $w 2> /dev/null; ")
        .>append("if [ $s -ne 0 ]; then ")
        .>append("echo \"child $k exited with status $s\" >&2; ")
        .>append("fail=1; break; fi; done; exit $fail")
    end
    if @system(command.cstring()) != 0 then
      @pony_exitcode(1)
    end

  fun _child(env: Env) =>
    ifdef posix then
      let spinner = _Spinner
      spinner.spin()
      let starter = _Starter(spinner)
      let auth = PinUnpinActorAuth(env.root)
      var i: USize = 0
      while i < 8 do
        _PinnedSubscriber(auth, starter)
        i = i + 1
      end

      let pid = @getpid()
      let rand = Rand(Time.nanos(), pid.u64())
      let gaps = recover iso String end
      i = 0
      while i < 300 do
        // A gap of 5 to 15 milliseconds.
        let ms = 5 + rand.int[U64](11)
        gaps.append(" 0.0")
        if ms < 10 then gaps.append("0") end
        gaps.append(ms.string())
        i = i + 1
      end
      let script = recover val
        String
          .>append("(for g in")
          .>append(consume gaps)
          .>append("; do kill -s WINCH ")
          .>append(pid.string())
          .>append(" 2> /dev/null || exit 0; sleep $g; done) ")
          .>append("> /dev/null 2>&1 &")
      end
      @system(script.cstring())
    end
