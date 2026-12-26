use "constrained_types"
use "net"
use "time"

class _ApplicationTimer
  """
  A timer of the application. It can move to another connection, where `net` has
  another token for it. The application keeps the first one.
  """
  let token: TimerToken
  let _deadline: U64
  var _connection_token: (TimerToken | None)

  new create(token': TimerToken, duration: TimerDuration) =>
    token = token'
    // The longest durations end after the clock does.
    (let deadline, let overflow) = Time.nanos().addc(duration() * 1_000_000)
    _deadline = if overflow then U64.max_value() else deadline end
    _connection_token = token'

  fun ref detach() =>
    """
    Forget the connection that the timer runs on.
    """
    _connection_token = None

  fun ref attach(connection: TCPConnection ref) =>
    """
    Run for the time that's left on `connection`, which has to be open. If
    there's no time left, the timer fires as soon as possible.
    """
    let now = Time.nanos()
    let left = if _deadline > now then _deadline - now else 0 end

    // Round up, so that it doesn't fire too early, but not above the longest
    // duration.
    let millis =
      ((left / 1_000_000) + if (left % 1_000_000) > 0 then 1 else 0 end)
        .min(U64.max_value() / 1_000_000)
        .max(1)

    match \exhaustive\ MakeTimerDuration(millis)
    | let duration: TimerDuration =>
      match \exhaustive\ connection.set_timer(duration)
      | let t: TimerToken => _connection_token = t
      | let _: SetTimerError => _Unreachable()
      end
    | let _: ValidationFailure => _Unreachable()
    end

  fun runs_as(token': TimerToken): Bool =>
    """
    Whether the connection has this timer under `token'`.
    """
    match \exhaustive\ _connection_token
    | let t: TimerToken => t == token'
    | None => false
    end

  fun ref cancel(connection: TCPConnection ref) =>
    match _connection_token
    | let t: TimerToken => connection.cancel_timer(t)
    end
