use "constrained_types"
use "pony_test"

type _LimitListener is TCPListener[_FBAcceptOne, _HurriedAsio]
type _LimitConnection is TCPConnection[_FBAcceptOne, _HurriedAsio]
type _LimitActor is TCPConnectionActor[_FBAcceptOne, _HurriedAsio]
type _LimitChecker is _SpawnChecker[_FBAcceptOne, _HurriedAsio]
type _LimitSpawns is _Spawns[_FBAcceptOne, _HurriedAsio]

class \nodoc\ iso _TestLimitFindsReplaced is UnitTest
  """
  A full listener stops counting replaced connections and accepts again, more
  than once.
  """
  fun name(): String => "net/ListenerLimit/finds_replaced"

  fun apply(h: TestHelper) =>
    _TestLimit(
      h,
      2,
      {(t, h) =>
        t.accept_times(3)
        h.assert_eq[USize](2, t.accepted.size())
        t.when_closed(
          2,
          {(t, h) =>
            t.accept_times(3)
            t.when_closed(4, {(t, h) => h.complete(true) })
          })
      })

class \nodoc\ iso _TestLimitFindsReplacedBelowLimit is UnitTest
  """
  A listener below its limit also stops counting replaced connections. Otherwise
  their actors would stay in memory. When nothing counts any more, the checker
  stops, and the next accepted socket starts another.
  """
  fun name(): String => "net/ListenerLimit/finds_replaced_below_limit"

  fun apply(h: TestHelper) =>
    _TestLimit(
      h,
      10,
      {(t, h) =>
        t.accept_times(2)
        t.when_closed(
          2,
          {(t, h) =>
            // A full listener checks at each tick, and this one at each tenth.
            h.assert_true(t.ticks >= 10)
            t.when_ticked({(t, h) =>
              let stopped = t.last_checker()
              t.accept_times(1)
              t.when_closed(
                3,
                {(t, h) =>
                  h.assert_ne[U64](stopped, t.last_checker())
                  h.complete(true)
                })
            })
          })
      })

class \nodoc\ iso _TestLimitFindsReplacedLater is UnitTest
  """
  A full listener keeps the place of a connection that is still there at a
  check. When the actor replaces the connection after that, a later check finds
  it.
  """
  fun name(): String => "net/ListenerLimit/finds_replaced_later"

  fun apply(h: TestHelper) =>
    _TestLimit(
      h,
      1,
      {(t, h) =>
        t.checks_to_pass = 3
        t.accept_times(1)
        t.when_closed(
          1,
          {(t, h) =>
            h.assert_eq[USize](3, t.checks_passed)
            h.complete(true)
          })
      })

class \nodoc\ iso _TestLimitUsesBackendTimer is UnitTest
  """
  The timer of the checker is one of the listener's `Asio` type. With a timer of
  the runtime, the 50 checks here would take longer than the test can.
  """
  fun name(): String => "net/ListenerLimit/uses_backend_timer"

  fun apply(h: TestHelper) =>
    _TestLimit(
      h,
      1,
      {(t, h) =>
        t.checks_to_pass = 50
        t.accept_times(1)
        t.when_closed(1, {(t, h) => h.complete(true) })
      })

class \nodoc\ iso _TestLimitIgnoresOldListener is UnitTest
  """
  A connection of a listener that was replaced doesn't free a place in the new
  one.
  """
  fun name(): String => "net/ListenerLimit/ignores_old_listener"

  fun apply(h: TestHelper) =>
    _TestLimit(
      h,
      1,
      {(t, h) =>
        t.accept_times(1)
        t.when_closed(
          1,
          {(t, h) =>
            t.keep_ticks = true
            t.listener.close()
            t.listen({(t, h) =>
              t.accept_times(2)
              h.assert_eq[USize](2, t.accepted.size())
              t.repeat_last_closed()
              t.accept_times(1)
              h.assert_eq[USize](2, t.accepted.size())
              h.complete(true)
            })
          })
      })

class \nodoc\ iso _TestLimitCheckerFails is UnitTest
  """
  If the timer of the checker fails, a full listener starts the checker again
  when a client connects. The timer of an older checker can fail after that
  without an effect.
  """
  fun name(): String => "net/ListenerLimit/checker_fails"

  fun apply(h: TestHelper) =>
    _TestLimit(
      h,
      1,
      {(t, h) =>
        t.fail_next_tick = true
        t.accept_times(1)
        t.when_ticked({(t, h) =>
          t.accept_times(1)
          t.when_closed(1, {(t, h) => h.complete(true) })
        })
      })

class \nodoc\ iso _TestLimitCloseStopsChecker is UnitTest
  """
  A listener stops the checker that it had before it closed.
  """
  fun name(): String => "net/ListenerLimit/close_stops_checker"

  fun apply(h: TestHelper) =>
    _TestLimit(
      h,
      10,
      {(t, h) =>
        t.keep_ticks = true
        t.accept_times(1)
        t.when_ticked({(t, h) =>
          t.give_checker_a_spawn({(t, h) =>
            t.listener.close()
            t.expect_stopped_checker()
          })
        })
      })

class \nodoc\ iso _TestLimitStopsOldChecker is UnitTest
  """
  A listener stops the checker of a listener that it replaced, also when it
  counts sockets itself.
  """
  fun name(): String => "net/ListenerLimit/stops_old_checker"

  fun apply(h: TestHelper) =>
    _TestLimit(
      h,
      10,
      {(t, h) =>
        t.keep_ticks = true
        t.accept_times(1)
        t.when_ticked({(t, h) =>
          t.give_checker_a_spawn({(t, h) =>
            t.listener.close()
            t.listen({(t, h) =>
              t.accept_times(1)
              t.expect_stopped_checker()
            })
          })
        })
      })

actor \nodoc\ _TestReplacedServer
  is TCPConnectionActor[_FBAcceptOne, _HurriedAsio]
  """
  Has no connection, like an actor that has replaced its own with a
  placeholder.
  """
  var _tcp_connection: _LimitConnection = _LimitConnection.none()

  new create(h: TestHelper) => None

  fun ref _connection(): _LimitConnection => _tcp_connection

actor \nodoc\ _TestReplacedLaterServer
  is TCPConnectionActor[_FBAcceptOne, _HurriedAsio]
  """
  Still has its connection at the first checks, and has replaced it after those.
  """
  var _tcp_connection: _LimitConnection = _LimitConnection.none()
  let _listener: _TestLimitListener
  var _checks_to_pass: USize

  new create(listener: _TestLimitListener, checks_to_pass: USize) =>
    _listener = listener
    _checks_to_pass = checks_to_pass

  fun ref _connection(): _LimitConnection => _tcp_connection

  be _check_spawn(
    listener: TCPListenerActor[_FBAcceptOne, _HurriedAsio],
    spawn: _Spawn)
  =>
    if _checks_to_pass > 0 then
      _checks_to_pass = _checks_to_pass - 1
      _listener.passed_check()
    else
      _tcp_connection._check_spawn(listener, spawn)
    end

type _TestLimitStep is {(_TestLimitListener ref, TestHelper)} val

primitive \nodoc\ _TestLimit
  """
  Starts a listener that runs the steps of a test. The last step has to
  complete the test.
  """
  fun apply(h: TestHelper, limit: U32, first_step: _TestLimitStep) =>
    h.long_test(20_000_000_000)
    h.dispose_when_done(_TestLimitListener(h, limit, first_step))

actor \nodoc\ _TestLimitListener
  is TCPListenerActor[_FBAcceptOne, _HurriedAsio]
  """
  Runs the steps of a test with a listener that accepts one fake socket for
  each call of `_accept` below the limit.
  """
  let _h: TestHelper
  let _limit: U32
  var _listening_step: _TestLimitStep
  var listener: _LimitListener = _LimitListener.none()
  embed accepted: Array[_LimitActor] = Array[_LimitActor]
  let _server: _TestReplacedServer
  // Report that the timer failed instead of the next tick.
  var fail_next_tick: Bool = false
  // Leave the ticks without an answer.
  var keep_ticks: Bool = false
  // How many checks an accepted connection is still there for.
  var checks_to_pass: USize = 0
  var checks_passed: USize = 0
  var _last_tick: ((_LimitChecker, U64) | None) = None
  // The checker whose tick `expect_stopped_checker` answers.
  var _old_tick: ((_LimitChecker, U64) | None) = None
  var _last_closed: (_Spawn | None) = None
  var ticks: USize = 0
  // All that have ticked. Their timers would keep the program running after the
  // test.
  embed _checkers: Array[_LimitChecker] = Array[_LimitChecker]
  var _disposed: Bool = false
  // The only spawn that may come back, and the test is complete when it does.
  var _only_wanted: (_Spawn | None) = None
  // The numbers of the spawns that came back. A slow server can get a second
  // check before the listener has its first answer, and then it answers twice.
  embed _closed: Array[U64] = Array[U64]
  var _closed_wanted: USize = 0
  var _closed_step: _TestLimitStep = {(t, h) => None }
  var _ticked_step: _TestLimitStep = {(t, h) => None }

  new create(h: TestHelper, limit: U32, first_step: _TestLimitStep) =>
    _h = h
    _server = _TestReplacedServer(h)
    _limit = limit
    _listening_step = first_step
    listen(first_step)

  fun ref listen(step: _TestLimitStep) =>
    """
    Start a new listener, and run `step` when it listens.
    """
    _listening_step = step
    let limit =
      match MakeMaxSpawn(_limit)
      | let l: MaxSpawn => l
      end
    listener =
      _LimitListener(
        TCPListenAuth(_h.env.root), "fake", "0", this where limit = limit)

  be dispose() =>
    _disposed = true
    listener.close()
    for checker in _checkers.values() do checker.stop() end

  fun ref _listener(): _LimitListener => listener

  fun ref _on_accept(fd: U32): _LimitActor =>
    let server =
      if checks_to_pass > 0 then
        _TestReplacedLaterServer(this, checks_to_pass)
      else
        _TestReplacedServer(_h)
      end
    accepted.push(server)
    server

  be passed_check() => checks_passed = checks_passed + 1

  fun ref _on_listening() => _listening_step(this, _h)

  fun ref _on_listen_failure() =>
    _h.fail("could not listen")
    _h.complete(false)

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    // The fake listening socket can become readable at any time. Only the steps
    // of the test accept.
    if not AsioEvent.readable(flags) then
      listener._event_notify(event, flags)
    end

  be _spawn_checker_ticked(checker: _LimitChecker, number: U64) =>
    if _disposed then
      checker.stop()
      return
    end

    ticks = ticks + 1
    if not _checkers.contains(checker) then _checkers.push(checker) end

    if fail_next_tick then
      fail_next_tick = false
      listener._checker_failed(checker, number)
      let older =
        _LimitChecker(this, number - 1, 1, AsioBackendAuth(_h.env.root))
      older.stop()
      listener._checker_failed(older, number - 1)
    elseif not keep_ticks then
      listener._checker_ticked(checker, number)
    end
    _last_tick = (checker, number)
    (_ticked_step = {(t, h) => None })(this, _h)

  fun ref when_ticked(step: _TestLimitStep) =>
    """
    Run `step` once, after the next tick of the checker.
    """
    _ticked_step = step

  fun last_checker(): U64 =>
    """
    The number of the checker that ticked last.
    """
    match \exhaustive\ _last_tick
    | (_, let number: U64) => number
    | None => 0
    end

  fun ref give_checker_a_spawn(step: _TestLimitStep) =>
    """
    Answer the last tick with another spawn. Run `step` when the checker has it.
    """
    match _last_tick
    | (let checker: _LimitChecker, let number: U64) =>
      _old_tick = (checker, number)
      _send_spawn(checker, (0, 5, 1))
      when_closed(1, step)
    end

  fun ref expect_stopped_checker() =>
    """
    Complete the test if the answer of the listener to the old tick stops that
    checker. A stopped checker sends no `_check_spawn` for the spawn that it got
    before.
    """
    match _old_tick
    | (let checker: _LimitChecker, let number: U64) =>
      listener._checker_ticked(checker, number)
      // Another place, so that this doesn't replace the first spawn.
      let wanted: _Spawn = (1, 6, 2)
      _only_wanted = wanted
      _send_spawn(checker, wanted)
    end

  fun ref _send_spawn(checker: _LimitChecker, spawn: _Spawn) =>
    let batch = _SpawnBatch[_FBAcceptOne, _HurriedAsio]
    // The same actor for all, so that the answers come in order.
    batch.change(0, (spawn, _server))
    checker.answer_tick([batch], true, _NoTick())

  fun ref repeat_last_closed() =>
    match \exhaustive\ _last_closed
    | let spawn: _Spawn => listener._connection_closed(spawn)
    | None => _h.fail("no connection has closed")
    end

  fun ref accept_times(count: USize) =>
    var i: USize = 0
    while i < count do
      listener._accept()
      i = i + 1
    end

  fun ref when_closed(count: USize, step: _TestLimitStep) =>
    """
    Run `step` when `count` connections have told this listener that they don't
    count any more.
    """
    _closed_wanted = count
    _closed_step = step

  be _connection_closed(spawn: _Spawn) =>
    match _only_wanted
    | let wanted: _Spawn =>
      _h.assert_eq[U64](wanted._3, spawn._3)
      _h.complete(true)
      return
    end

    _last_closed = spawn
    listener._connection_closed(spawn)
    if not _closed.contains(spawn._3) then
      _closed.push(spawn._3)
      if _closed.size() == _closed_wanted then _closed_step(this, _h) end
    end

primitive \nodoc\ _NoTick
  """
  Nanoseconds that no test waits for, also with `_HurriedAsio`.
  """
  fun apply(): U64 => 3_600_000_000_000_000

primitive \nodoc\ _TestFakeFd
  fun apply(): U32 => 1_000_000
