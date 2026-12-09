"""
Measures round trips between a pinned actor and an unpinned one. Each round
trip moves work from the pinned actor thread to the scheduler threads and
back, so the time per round trip includes how quickly each side picks up the
other's message.
"""
use "actor_pinning"
use "cli"
use "time"

actor Main
  let _env: Env
  let _auth: PinUnpinActorAuth
  let _round_trips: U64
  let _peer: Peer
  var _start: U64 = 0
  var _count: U64 = 0

  new create(env: Env) =>
    _env = env
    _auth = PinUnpinActorAuth(env.root)
    _round_trips =
      try
        _Args(env)?
      else
        env.exitcode(1)
        0
      end
    _peer = Peer(this)
    if _round_trips > 0 then
      ActorPinning.request_pin(_auth)
      _wait_for_pin()
    end

  be _wait_for_pin() =>
    if ActorPinning.is_successfully_pinned(_auth) then
      _start = Time.nanos()
      _peer.ping()
    else
      _wait_for_pin()
    end

  be pong() =>
    _count = _count + 1
    if _count < _round_trips then
      _peer.ping()
    else
      let elapsed = Time.nanos() - _start
      _env.out.print("round-trips," + _round_trips.string() + ",ns," +
        elapsed.string() + ",ns-per-round-trip," +
        (elapsed / _round_trips).string())
      ActorPinning.request_unpin(_auth)
    end

actor Peer
  """
  The unpinned side: answers each ping with a pong.
  """
  let _main: Main

  new create(main: Main) =>
    _main = main

  be ping() =>
    _main.pong()

primitive _Args
  fun apply(env: Env): U64 ? =>
    let cs =
      CommandSpec.leaf(
        "pinned-pingpong",
        "Round trips between a pinned actor and an unpinned one",
        [
          OptionSpec.u64(
            "round-trips",
            "Number of round trips"
            where default' = 100_000)?
        ])? .> add_help()?
    match \exhaustive\ CommandParser(cs).parse(env.args, env.vars)
    | let c: Command => c.option("round-trips").u64()
    | let ch: CommandHelp =>
      ch.print_help(env.out)
      error
    | let se: SyntaxError =>
      env.out.print(se.string())
      error
    end
