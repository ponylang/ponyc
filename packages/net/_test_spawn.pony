use "backpressure"
use "pony_test"

class \nodoc\ iso _TestSpawns is UnitTest
  """
  `remove` frees a place only for the spawn that has it now, and only once.
  """
  fun name(): String => "net/Spawns"

  fun apply(h: TestHelper) =>
    let spawns: _LimitSpawns = _LimitSpawns
    let actor' = _TestReplacedServer(h)
    let first = spawns.add(actor', 5)
    let second = spawns.add(actor', 6)
    h.assert_eq[USize](2, spawns.size())
    h.assert_eq[U32](6, second._2)

    spawns.remove(first)
    spawns.remove(first)
    h.assert_eq[USize](1, spawns.size())

    let third = spawns.add(actor', 5)
    h.assert_eq[USize](first._1, third._1, "the place is used again")
    spawns.remove(first)
    spawns.remove((0, 5, spawns.unique_number()))
    h.assert_eq[USize](2, spawns.size())

    // The next listener of the same actor.
    let later: _LimitSpawns = _LimitSpawns
    later.add(actor', 5)
    later.remove(first)
    later.remove(third)
    later.remove(second)
    h.assert_eq[USize](1, later.size())

class \nodoc\ iso _TestSpawnsCheckInterval is UnitTest
  """
  A full listener checks at each tick, or less often if it has many spawns. One
  that isn't full waits ten times as long.
  """
  fun name(): String => "net/SpawnsCheckInterval"

  fun apply(h: TestHelper) =>
    let few = _spawns(h, 1)
    _TestTicks(h, few, true, 0)
    _TestTicks(h, few, true, 0)
    _TestTicks(h, few, false, 9)
    _TestTicks(h, few, false, 9)

    let many = _spawns(h, 3_999)
    many.tick(true)
    _TestTicks(h, many, true, 2)
    _TestTicks(h, many, true, 2)
    _TestTicks(h, many, false, 29)

  fun _spawns(h: TestHelper, count: USize): _LimitSpawns =>
    let spawns: _LimitSpawns = _LimitSpawns
    _TestAddSpawns(h, spawns, count)
    spawns

class \nodoc\ iso _TestSpawnsCheckSize is UnitTest
  """
  When the number of spawns has grown by an eighth, the next tick checks. Spawns
  that a check removes don't put that off.
  """
  fun name(): String => "net/SpawnsCheckSize"

  fun apply(h: TestHelper) =>
    let spawns: _LimitSpawns = _LimitSpawns
    _TestAddSpawns(h, spawns, 999)
    h.assert_false(spawns.tick(false)._2)
    _TestAddSpawns(h, spawns, 1)
    h.assert_true(spawns.tick(false)._2)

    let replaced = _TestAddSpawns(h, spawns, 7_000)
    h.assert_true(spawns.tick(false)._2)
    _TestAddSpawns(h, spawns, 999)
    h.assert_false(spawns.tick(false)._2)
    let last = _TestAddSpawns(h, spawns, 1)
    h.assert_true(spawns.tick(false)._2)

    for spawn in replaced.values() do spawns.remove(spawn) end
    for spawn in last.values() do spawns.remove(spawn) end
    h.assert_eq[USize](1_999, spawns.size())
    _TestAddSpawns(h, spawns, 248)
    h.assert_false(spawns.tick(false)._2)
    _TestAddSpawns(h, spawns, 1)
    h.assert_true(spawns.tick(false)._2)

class \nodoc\ iso _TestSpawnsTickInterval is UnitTest
  """
  With very many spawns the ticks are further apart, but not the one after a
  check.
  """
  fun name(): String => "net/SpawnsTickInterval"

  fun apply(h: TestHelper) =>
    let spawns: _LimitSpawns = _LimitSpawns
    h.assert_eq[U64](1_000_000_000, spawns.first_tick())
    _TestAddSpawns(h, spawns, 30_000)
    (_, let first, let after_first) = spawns.tick(false)
    h.assert_true(first)
    h.assert_eq[U64](1_000_000_000, after_first)
    (_, let second, let after_second) = spawns.tick(false)
    h.assert_false(second)
    h.assert_eq[U64](3_000_000_000, after_second)

primitive \nodoc\ _TestAddSpawns
  """
  Returns the spawns that it adds.
  """
  fun apply(h: TestHelper, spawns: _LimitSpawns, count: USize)
    : Array[_Spawn]
  =>
    let actor' = _TestReplacedServer(h)
    let added = Array[_Spawn](count)
    while added.size() < count do added.push(spawns.add(actor', 5)) end
    added

primitive \nodoc\ _TestTicks
  """
  Expects `count` ticks without a check, and then one with a check.
  """
  fun apply(h: TestHelper,
    spawns: _LimitSpawns,
    full: Bool,
    count: USize,
    loc: SourceLoc = __loc)
  =>
    var i: USize = 0
    while i < count do
      h.assert_false(spawns.tick(full)._2 where loc = loc)
      i = i + 1
    end
    h.assert_true(spawns.tick(full)._2 where loc = loc)

class \nodoc\ iso _TestSpawnsMergeChanges is UnitTest
  """
  A place has one change for each tick, also when many connections used it. So
  the actors of those that closed don't stay in memory.
  """
  fun name(): String => "net/SpawnsMergeChanges"

  fun apply(h: TestHelper) =>
    let spawns: _LimitSpawns = _LimitSpawns
    let actor' = _TestReplacedServer(h)

    _use_one_place(spawns, actor')
    (let first, _, _) = spawns.tick(false)
    h.assert_eq[USize](1, first.size())
    (let empty, _, _) = spawns.tick(false)
    h.assert_eq[USize](0, empty.size())
    _use_one_place(spawns, actor')
    (let second, _, _) = spawns.tick(false)
    h.assert_eq[USize](1, second.size())

  fun _use_one_place(spawns: _LimitSpawns, actor': _TestReplacedServer) =>
    var i: USize = 0
    while i < (2 * _SpawnsPerBatch()) do
      spawns.remove(spawns.add(actor', 5))
      i = i + 1
    end

class \nodoc\ iso _TestSpawnChecker is UnitTest
  """
  A checker sends `_check_spawn` to the actors of all current spawns, and to no
  others. The timer error here comes when the checker has no timer, so this
  doesn't cover how it stops a timer that failed.
  """
  fun name(): String => "net/SpawnChecker"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)
    h.dispose_when_done(_TestCheckerListener(h))

actor \nodoc\ _TestCheckerListener
  is TCPListenerActor[_FBAcceptOne, _HurriedAsio]
  """
  Changes its spawns, starts a check and compares the spawns in the
  `_check_spawn` messages with the ones that it expects.
  """
  let _h: TestHelper
  var _tcp_listener: _LimitListener = _LimitListener.none()
  embed _spawns: _LimitSpawns = _LimitSpawns
  embed _current: Array[_Spawn] = Array[_Spawn]
  let _checker: _LimitChecker
  let _server: _TestAskedServer
  embed _asked: Array[U64] = Array[U64]
  embed _expected: Array[U64] = Array[U64]
  var _round: USize = 0
  // Whether the next tick is the one after `_tick(false, 1)`.
  var _unchecked_tick: Bool = false

  new create(h: TestHelper) =>
    _h = h
    _checker = _LimitChecker(this, 1, 1, AsioBackendAuth(h.env.root))
    _server = _TestAskedServer(this)

  be dispose() => _checker.stop()

  fun ref _next_round() =>
    _round = _round + 1
    match _round
    | 1 =>
      // More than fit in one batch.
      _add(600)
    | 2 =>
      // Places that become free. One of them is used again.
      _remove(0)
      _remove(300)
      _remove(400)
      _add(1)
      // A spawn that is gone before the checker gets it.
      _remove(_current.size() - 1)
    | 3 =>
      // A tick without a check.
      _remove(0)
      _unchecked_tick = true
      _tick(false, 1)
      return
    | 4 =>
      while _current.size() > 0 do _remove(0) end
      _add(1)
    | 5 =>
      // The checker forgets everything when it stops.
      _checker.stop()
      _current.clear()
      _add(1)
    | 6 =>
      // It has no timer after `stop`, so this looks like an event of its timer.
      _checker.stop()
      _current.clear()
      _checker._event_notify(AsioEvent.none(), _AsioErrorFlag(), 0)
      return
    else
      _h.complete(true)
      return
    end

    _tick_with_check()

  fun ref _tick_with_check() =>
    _expected.clear()
    _asked.clear()
    for spawn in _current.values() do _expected.push(spawn._3) end
    _tick(true)

  fun ref _add(count: USize) =>
    var i: USize = 0
    while i < count do
      _current.push(_spawns.add(_server, 5))
      i = i + 1
    end

  fun ref _remove(position: USize) =>
    try
      _spawns.remove(_current.delete(position)?)
    else
      _h.fail("no spawn at " + position.string())
    end

  fun ref _tick(check: Bool, nsec: U64 = _NoTick()) =>
    (let batches, _, _) = _spawns.tick(false)
    _checker.answer_tick(batches, check, nsec)

  be asked(number: U64) =>
    _asked.push(number)
    if _asked.size() == _expected.size() then
      _h.assert_array_eq_unordered[U64](_expected, _asked)
      _next_round()
    elseif _asked.size() > _expected.size() then
      _h.fail("too many questions in round " + _round.string())
      _h.complete(false)
    end

  fun ref _listener(): _LimitListener => _tcp_listener

  fun ref _on_accept(fd: U32): _LimitActor ? => error

  be _spawn_checker_ticked(checker: _LimitChecker, number: U64) =>
    if _round == 0 then
      _next_round()
    elseif _unchecked_tick then
      _unchecked_tick = false
      _add(1)
      _tick_with_check()
    else
      _h.fail("a tick in round " + _round.string())
    end

  be _spawn_checker_failed(checker: _LimitChecker, number: U64) =>
    _h.assert_eq[U64](1, number)
    _add(1)
    _tick_with_check()

actor \nodoc\ _TestAskedServer
  is TCPConnectionActor[_FBAcceptOne, _HurriedAsio]
  var _tcp_connection: _LimitConnection = _LimitConnection.none()
  let _listener: _TestCheckerListener

  new create(listener: _TestCheckerListener) => _listener = listener

  fun ref _connection(): _LimitConnection => _tcp_connection

  be _check_spawn(
    listener: TCPListenerActor[_FBAcceptOne, _HurriedAsio],
    spawn: _Spawn)
  =>
    _listener.asked(spawn._3)

class \nodoc\ iso _TestSpawnCheckerUnderBackpressure is UnitTest
  """
  A checker sends `_check_spawn` to actors under backpressure too, in each
  round. The runtime pauses other actors that send to several of those.
  """
  fun name(): String => "net/SpawnCheckerUnderBackpressure"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)
    let listener = _TestPressureListener(h)
    h.dispose_when_done(listener)
    var i: USize = 0
    while i < 8 do
      h.dispose_when_done(_TestPressuredServer(h, listener))
      i = i + 1
    end

actor \nodoc\ _TestPressureListener
  is TCPListenerActor[_FBAcceptOne, _HurriedAsio]
  """
  Runs 20 rounds with eight servers under backpressure.
  """
  let _h: TestHelper
  var _tcp_listener: _LimitListener = _LimitListener.none()
  embed _spawns: _LimitSpawns = _LimitSpawns
  let _checker: _LimitChecker
  var _asked: USize = 0

  new create(h: TestHelper) =>
    _h = h
    _checker = _LimitChecker(this, 1, 1, AsioBackendAuth(h.env.root))

  be dispose() => _checker.stop()

  be under_pressure(server: _TestPressuredServer) =>
    _spawns.add(server, 5)
    if _spawns.size() == 8 then _tick() end

  be asked() =>
    _asked = _asked + 1
    if _asked == (20 * 8) then
      _h.complete(true)
    elseif (_asked % 8) == 0 then
      _tick()
    end

  fun ref _tick() =>
    (let batches, _, _) = _spawns.tick(true)
    _checker.answer_tick(batches, true, _NoTick())

  fun ref _listener(): _LimitListener => _tcp_listener

  fun ref _on_accept(fd: U32): _LimitActor ? => error

  // The first tick. The test doesn't need it.
  be _spawn_checker_ticked(checker: _LimitChecker, number: U64) => None

actor \nodoc\ _TestPressuredServer
  is TCPConnectionActor[_FBAcceptOne, _HurriedAsio]
  """
  Is under backpressure until it is disposed.
  """
  var _tcp_connection: _LimitConnection = _LimitConnection.none()
  let _auth: ApplyReleaseBackpressureAuth
  let _listener: _TestPressureListener

  new create(h: TestHelper, listener: _TestPressureListener) =>
    _auth = ApplyReleaseBackpressureAuth(h.env.root)
    _listener = listener
    Backpressure.apply(_auth)
    listener.under_pressure(this)

  fun ref _connection(): _LimitConnection => _tcp_connection

  be _check_spawn(
    listener: TCPListenerActor[_FBAcceptOne, _HurriedAsio],
    spawn: _Spawn)
  =>
    _listener.asked()

  be dispose() => Backpressure.release(_auth)

class \nodoc\ iso _TestSpawnOwner is UnitTest
  """
  Until the connection has closed, `_check_spawn` sends nothing for the spawn
  that was registered last. For an earlier spawn it sends `_connection_closed`,
  even if the descriptor is the same.
  """
  fun name(): String => "net/ListenerLimit/spawn_owner"

  fun apply(h: TestHelper) ? =>
    let fd = _FakeServerFd()?
    h.long_test(5_000_000_000)
    _TestSpawnTeller(h, fd)

actor \nodoc\ _TestSpawnTeller is TCPListenerActor[_FBAcceptOne, _HurriedAsio]
  """
  Sends spawns to a connection and records the ones that come back.
  """
  let _h: TestHelper
  var _tcp_listener: _LimitListener = _LimitListener.none()
  embed _told: Array[_Spawn] = Array[_Spawn]
  let _server: _TestLateServer
  let _first: _Spawn
  let _second: _Spawn
  let _third: _Spawn
  let _other: _Spawn

  new create(h: TestHelper, fd: U32) =>
    _h = h
    _server = _TestLateServer(h, fd, this)
    h.dispose_when_done(_server)
    _first = (0, fd, 1)
    _second = (0, fd, 2)
    _third = (0, fd, 4)
    _other = (0, fd + 1, 3)

    // A placeholder doesn't take the spawn, and a check gives it back.
    _server._register_spawner(this, _first)
    _server.sync(this, 0)
    _server._check_spawn(this, _first)
    _server.sync(this, 1)
    _server.open()

  be server_started() =>
    // The connection now exists. A check gives it the spawn.
    _server._check_spawn(this, _first)
    _server._check_spawn(this, _first)
    _server.sync(this, 1)

    // Another socket, and then the same descriptor again.
    _server._register_spawner(this, _other)
    _server._check_spawn(this, _first)
    _server.sync(this, 1)
    _server._register_spawner(this, _second)
    _server._check_spawn(this, _second)
    _server.sync(this, 1)
    _server._check_spawn(this, _first)
    _server.sync(this, 2)

    // The peer never closes, so the connection stays in the closing state. It
    // still counts.
    _server.close()
    _server._check_spawn(this, _second)
    _server.sync(this, 2)
    _server._register_spawner(this, _third)
    _server._check_spawn(this, _third)
    _server.sync(this, 2)

    // When the connection has closed, it gives the last spawn back, once. After
    // that, it gives back each spawn that it gets.
    _server.hard_close()
    _server.sync(this, 3)
    _server._register_spawner(this, _first)
    _server.sync(this, 4)
    _server._check_spawn(this, _second)
    _server.sync(this, 5)
    _server.finish(this)

  fun ref _listener(): _LimitListener => _tcp_listener

  fun ref _on_accept(fd: U32): _LimitActor ? => error

  be _connection_closed(spawn: _Spawn) => _told.push(spawn)

  be told(expected: USize) =>
    _h.assert_eq[USize](expected, _told.size())

  be finish() =>
    let expected = [as U64: 1; 1; 4; 1; 2]
    let numbers = Array[U64]
    for spawn in _told.values() do numbers.push(spawn._3) end
    _h.assert_array_eq[U64](expected, numbers)
    _h.complete(true)

actor \nodoc\ _TestLateServer
  is (TCPConnectionActor[_FBAcceptOne, _HurriedAsio] &
    ServerLifecycleEventReceiver[_FBAcceptOne, _HurriedAsio])
  """
  Creates its server connection when `open` arrives.
  """
  var _tcp_connection: _LimitConnection = _LimitConnection.none()
  let _h: TestHelper
  let _fd: U32
  let _teller: _TestSpawnTeller
  var _closed: Bool = false

  new create(h: TestHelper, fd: U32, teller: _TestSpawnTeller) =>
    _h = h
    _fd = fd
    _teller = teller

  be open() =>
    _tcp_connection =
      _LimitConnection.server(TCPServerAuth(_h.env.root), _fd, this, this)

  be close() => _tcp_connection.close()

  be hard_close() =>
    _h.assert_false(_closed, "the connection was no longer closing")
    _tcp_connection.hard_close()

  be sync(teller: _TestSpawnTeller, expected: USize) => teller.told(expected)

  be finish(teller: _TestSpawnTeller) => teller.finish()

  fun ref _connection(): _LimitConnection => _tcp_connection

  fun ref _on_started() => _teller.server_started()

  fun ref _on_closed() => _closed = true

  fun ref _on_start_failure(reason: StartFailureReason) => None
