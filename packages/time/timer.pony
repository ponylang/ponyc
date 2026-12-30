use "collections"

class Timer
  """
  The `Timer` class represents a timer that fires after an expiration
  time, and then fires at an interval. When a `Timer` fires, it calls
  the `apply` method of the `TimerNotify` object that was passed to it
  when it was created.

  The following example waits 5 seconds and then fires every 2
  seconds, and when it fires the `TimerNotify` object prints how many
  times it has been called:

  ```pony
  use "time"

  actor Main
    new create(env: Env) =>
      let timers = Timers
      let timer = Timer(Notify(env), 5_000_000_000, 2_000_000_000)
      timers(consume timer)

  class Notify is TimerNotify
    let _env: Env
    var _counter: U32 = 0

    new iso create(env: Env) =>
      _env = env

    fun ref apply(timer: Timer, count: U64): Bool =>
      _env.out.print(_counter.string())
      _counter = _counter + 1
      true
  ```
  """
  // In nanoseconds, on the clock of `Time.nanos`. A time before that clock
  // started is negative, as an `I64`.
  var _expiration: U64
  let _interval: U64
  // The times that `_fire` and `_next` take and return are in units of
  // 2^`_slop_bits` nanoseconds.
  var _slop_bits: U64 = 0
  let _notify: TimerNotify
  embed _node: ListNode[Timer]

  new iso create(
    notify: TimerNotify iso,
    expiration: U64,
    interval: U64 = 0)
  =>
    """
    Create a new timer. The expiration time should be a nanosecond count
    until the first expiration. The interval should also be in nanoseconds.
    """
    _expiration = _from_now(expiration.i128())
    _interval = interval.min(I64.max_value().u64())
    _notify = consume notify
    _node = ListNode[Timer].empty()
    try _node()? = this end

  new abs(notify: TimerNotify, expiration: (I64, I64), interval: U64 = 0) =>
    """
    Creates a new timer with an absolute expiration time rather than a relative
    time. The expiration time is wall-clock adjusted system time.
    """
    _expiration = _abs_expiration_time(expiration)
    _interval = interval.min(I64.max_value().u64())
    _notify = notify
    _node = ListNode[Timer].empty()
    try _node()? = this end

  fun ref _cancel() =>
    """
    Remove the timer from any list.
    """
    _node.remove()
    _notify.cancel(this)

  fun ref _get_node(): ListNode[Timer] =>
    """
    Returns the list node pointing to the timer. Used to schedule the timer in
    a queue.
    """
    _node

  fun ref _slop(bits: USize) =>
    """
    Reduce the precision of the timer by the given number of bits. This rounds
    each expiration, but not the interval, because its error would add up.
    """
    _slop_bits = bits.u64()

  fun ref _fire(current: U64): Bool =>
    """
    A timer is fired if its expiration time is in the past. The notifier is
    called with a count based on the elapsed time since expiration and the
    timer interval. The expiration time is set to the next expiration. Returns
    true if the timer should be rescheduled, false otherwise.
    """
    if (current - _next()) < (1 << 63) then
      // Count all expirations up to the end of the current unit of time, so
      // that the next one is in a later unit.
      let late = ((current + 1) << _slop_bits) - _expiration
      let count =
        if _interval > 0 then ((late - 1) / _interval) + 1 else 1 end
      _expiration =
        _in_range(_expiration.i64().i128() + (count * _interval).i128())

      if not _notify(this, count) then
        _notify.cancel(this)
        return false
      end

      // Without an interval, a timer fires only once.
      _interval > 0
    else
      true
    end

  fun _next(): U64 =>
    """
    Returns the next expiration time.
    """
    (_expiration.i64() >> _slop_bits).u64()

  fun tag _abs_expiration_time(wall: (I64, I64)): U64 =>
    """
    Converts a wall-clock adjusted system time to absolute expiration time
    """
    let wall_now = Time.now()
    _from_now(
      ((wall._1.i128() - wall_now._1.i128()) * 1_000_000_000) +
        (wall._2.i128() - wall_now._2.i128()))

  fun tag _from_now(nanos: I128): U64 =>
    """
    The expiration time that is `nanos` away from now.
    """
    _in_range(Time.nanos().i128() + nanos)

  fun tag _in_range(expiration: I128): U64 =>
    """
    The expiration time, or the nearest one that a timer can have.
    """
    // `_fire` takes an expiration that is 2^63 or more behind the current time
    // for one in the future. Half of the smallest `I64` stays clear of that.
    expiration
      .max((I64.min_value() / 2).i128())
      .min(I64.max_value().i128())
      .u64()

