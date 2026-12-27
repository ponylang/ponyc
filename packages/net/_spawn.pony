use "time"
use @pony_apply_backpressure[None]()
use @pony_release_backpressure[None]()

type _Spawn is (USize, U32, U64)
  """
  One accepted socket: the index of its place in the listener, its descriptor,
  and a number that no other socket accepted by the same listener actor has. The
  number is never 0.
  """

type _SpawnEntry[TCP: TCPBackend ref, Asio: AsioBackend ref] is
  (_Spawn, (TCPConnectionActor[TCP, Asio] | None))
  """
  A spawn and its connection actor, or `None` if the spawn no longer counts.
  """

class _Spawns[TCP: TCPBackend ref, Asio: AsioBackend ref]
  """
  The accepted sockets that a listener counts for its limit. Also decides what
  the checker has to do at each tick.
  """
  // The number of the spawn at each index, or 0.
  embed _numbers: Array[U64] = Array[U64]
  embed _free: Array[USize] = Array[USize]
  // What changed since the last tick, with one entry at most for each index.
  // The batches have the connection actors, so that the listener doesn't.
  // Creating an actor counts as memory use, so a listener collects garbage
  // often. Each collection goes through every actor that it has a reference to.
  var _batches: Array[_SpawnBatch[TCP, Asio]] iso =
    recover Array[_SpawnBatch[TCP, Asio]] end
  // For each index, the number of its last change. The number is lower than
  // `_first_change` if that change came before the last tick. A busy listener
  // can have more than 2^32 changes, so these aren't `USize`.
  embed _change_numbers: Array[U64] = Array[U64]
  var _first_change: U64 = 1
  var _next_change: U64 = 1
  // A listener can get a message about an earlier `_Spawns`, its own or that of
  // a listener that it replaced, so their numbers must differ. Accepting a
  // socket takes more than a nanosecond, so the clock is ahead of the numbers
  // that the earlier one gave out.
  var _next_number: U64 = Time.nanos()
  // The nanoseconds since the last check, up to the last tick.
  var _since_check: U64 = 0
  var _tick_interval: U64 = _SpawnTickInterval(0)
  // At this size, the next tick checks without waiting for the check interval.
  var _check_size: USize = _MinSpawnsToCheck()

  fun size(): USize => _numbers.size() - _free.size()

  fun ref add(connection: TCPConnectionActor[TCP, Asio], fd: U32): _Spawn =>
    let index =
      try
        _free.pop()?
      else
        _numbers.push(0)
        _change_numbers.push(0)
        _numbers.size() - 1
      end
    let number = unique_number()
    try
      _numbers(index)? = number
    else
      _InvariantViolation()
    end
    let spawn = (index, fd, number)
    _change(spawn, connection)
    spawn

  fun first_tick(): U64 =>
    """
    The nanoseconds until the first tick of a new checker.
    """
    _tick_interval

  fun ref unique_number(): U64 =>
    """
    A number that no spawn and no checker of this listener actor has.
    """
    _next_number = _next_number + 1

  fun ref remove(spawn: _Spawn) =>
    """
    Does nothing if `spawn` isn't here.
    """
    (let index, _, let number) = spawn
    if (try _numbers(index)? else 0 end) != number then
      return
    end

    try
      _numbers(index)? = 0
    else
      _InvariantViolation()
    end
    _free.push(index)
    _change(spawn, None)

    // `tick` sets `_check_size` before the check removes any spawns. Without
    // this line, replaced connections would raise `_check_size` at each check.
    _check_size = _check_size.min(_next_check_size())

  fun ref _change(spawn: _Spawn,
    connection: (TCPConnectionActor[TCP, Asio] | None))
  =>
    """
    An index has at most one change since the last tick, so this replaces an
    earlier one. If a connection opens and closes between two ticks, its actor
    doesn't stay in memory until the second tick.
    """
    try
      let number =
        if _change_numbers(spawn._1)? >= _first_change then
          _change_numbers(spawn._1)?
        else
          _next_change = _next_change + 1
        end
      _change_numbers(spawn._1)? = number

      let position = (number - _first_change).usize()
      if position == (_batches.size() * _SpawnsPerBatch()) then
        _batches.push(_SpawnBatch[TCP, Asio])
      end
      _batches(position / _SpawnsPerBatch())?
        .change(position % _SpawnsPerBatch(), (spawn, connection))
    else
      _InvariantViolation()
    end

  fun ref _take_batches(): Array[_SpawnBatch[TCP, Asio]] val =>
    _first_change = _next_change
    _batches = recover Array[_SpawnBatch[TCP, Asio]] end

  fun ref tick(full: Bool)
    : (Array[_SpawnBatch[TCP, Asio]] val, Bool, U64)
  =>
    """
    What the checker has to do now: the batches to get the changes from,
    whether to check, and the nanoseconds to the next tick. `full` says whether
    the listener is at its limit.

    A full listener accepts no clients until a connection closes or a check
    frees a place. Below the limit, the listener still accepts clients, so the
    check can wait for longer. It is still necessary there, because the checker
    keeps the actors of replaced connections in memory until a check.
    """
    _since_check = _since_check + _tick_interval
    let interval = _SpawnCheckInterval(size()) * if full then 1 else 10 end
    let check = (_since_check >= interval) or (size() >= _check_size)
    if check then
      _since_check = 0
      _check_size = _next_check_size()
      // The check can free most of the places, and then a full listener fills
      // up again. The next tick has to come soon enough for that.
      _tick_interval = _SpawnTickInterval(0)
    else
      _tick_interval = _SpawnTickInterval(size())
    end
    (_take_batches(), check, _tick_interval)

  fun _next_check_size(): USize =>
    """
    An eighth more than now, and at least `_MinSpawnsToCheck`. The checks that
    this causes send about nine messages at most for each new spawn. They remove
    many replaced connections before the listener is full.
    """
    _MinSpawnsToCheck().max(size() + (size() / 8))

primitive _MinSpawnsToCheck
  fun apply(): USize => 1_000

primitive _SpawnCheckInterval
  """
  The nanoseconds between two checks of `size` spawns by a full listener: a
  second for each full 1,000, and at least one second. A check sends a message
  to each connection actor, so checks at this interval send fewer than 2,000 a
  second. `_Spawns.tick` checks sooner when the number of spawns has grown by an
  eighth. An idle actor that gets the message also collects its garbage.
  """
  fun apply(size: USize): U64 =>
    1_000_000_000 * (size.u64() / 1_000).max(1)

primitive _SpawnTickInterval
  """
  The nanoseconds from a tick without a check to the next tick: a second for
  each full 10,000 spawns, and at least one second. After a check it is always
  one second. A longer interval keeps the actors of closed connections in memory
  for longer. A shorter one costs more CPU, because the runtime goes through all
  the connection actors of the checker after each tick.
  """
  fun apply(size: USize): U64 =>
    1_000_000_000 * (size.u64() / 10_000).max(1)

primitive _SpawnsPerBatch
  """
  Limits how many actors one garbage collection of a batch goes through.
  """
  fun apply(): USize => 256

actor _SpawnBatch[TCP: TCPBackend ref, Asio: AsioBackend ref]
  """
  Up to `_SpawnsPerBatch` changes that a checker doesn't have yet.
  """
  var _entries: Array[_SpawnEntry[TCP, Asio]] iso =
    recover Array[_SpawnEntry[TCP, Asio]] end

  be change(position: USize, entry: _SpawnEntry[TCP, Asio]) =>
    if position == _entries.size() then
      _entries.push(entry)
    else
      try _entries(position)? = entry else _InvariantViolation() end
    end

  be send_to(checker: _SpawnChecker[TCP, Asio]) =>
    checker.changed(_entries = recover Array[_SpawnEntry[TCP, Asio]] end)

actor _SpawnChecker[TCP: TCPBackend ref, Asio: AsioBackend ref]
  is AsioEventNotify
  """
  Has the connection actors that a listener counts, and sends `_check_spawn` to
  them. Each one that no longer has the connection sends `_connection_closed` to
  the listener.

  Only the listener can keep a reference to a checker, and only after the timer
  of the checker has failed. The cycle detector follows references from each
  actor that becomes idle. If a connection actor could reach a running checker
  through its listener, the detector would go through all the connections of
  the listener each time that one of them gets a message.
  """
  let _listener: TCPListenerActor[TCP, Asio]
  // The listener's number for this checker.
  let _number: U64
  let _asio: Asio
  // At the index of each spawn, its last change.
  embed _connections: Array[_SpawnEntry[TCP, Asio]] =
    Array[_SpawnEntry[TCP, Asio]]
  var _timer: AsioEventID = AsioEvent.none()
  // The answer to the last tick, while batches are still missing.
  var _missing_batches: USize = 0
  var _check_wanted: Bool = false
  var _next_tick: U64 = 0

  new create(listener: TCPListenerActor[TCP, Asio],
    number: U64,
    first_tick: U64,
    auth: AsioBackendAuth)
  =>
    _listener = listener
    _number = number
    _asio = Asio(auth)
    _start_timer(first_tick)

  fun ref _start_timer(nsec: U64) =>
    // The timer of the runtime must not keep the program running after the
    // listener has closed. `AsioBackend` has no way to say that.
    _timer =
      iftype Asio <: RuntimeAsio then
        _PonyAsio.create_timer_event(nsec where noisy = false)
      else
        _asio.create_timer_event(nsec)
      end

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if AsioEvent.disposable(flags) then
      _asio.destroy(event)
    elseif event is _timer then
      if AsioEvent.errored(flags) then
        _stop_timer()
        _listener._spawn_checker_failed(this, _number)
      else
        _listener._spawn_checker_ticked(this, _number)
      end
    end

  be answer_tick(batches: Array[_SpawnBatch[TCP, Asio]] val,
    check: Bool,
    nsec: U64)
  =>
    """
    The listener's answer to a tick.
    """
    _missing_batches = batches.size()
    _check_wanted = check
    _next_tick = nsec
    for batch in batches.values() do
      batch.send_to(this)
    end
    _finish_tick()

  be changed(entries: Array[_SpawnEntry[TCP, Asio]] val) =>
    for entry in entries.values() do
      try
        // Every index below this one is in a batch of this tick or an earlier
        // one.
        let index = entry._1._1
        while _connections.size() <= index do
          _connections.push(((0, 0, 0), None))
        end
        _connections(index)? = entry
      else
        _InvariantViolation()
      end
    end
    _missing_batches = _missing_batches - 1
    _finish_tick()

  fun ref _finish_tick() =>
    """
    The next tick has to wait for all the batches of this one. Otherwise an old
    change could replace a newer one.
    """
    if _missing_batches > 0 then
      return
    end

    if _check_wanted then _check() end

    if _timer.is_null() then
      _start_timer(_next_tick)
    else
      _asio.set_timer(_timer, _next_tick)
    end

  fun _check() =>
    // The runtime pauses an actor that sends to several actors under
    // backpressure, until their backpressure ends. It doesn't pause a sender
    // that is under backpressure itself.
    @pony_apply_backpressure()
    for (spawn, connection) in _connections.values() do
      match connection
      | let c: TCPConnectionActor[TCP, Asio] => c._check_spawn(_listener, spawn)
      end
    end
    @pony_release_backpressure()

  be stop() =>
    _connections.clear()
    _stop_timer()

  fun ref _stop_timer() =>
    if not _timer.is_null() then
      _asio.unsubscribe(_timer)
      _timer = AsioEvent.none()
    end
