use "net"

primitive _Idle
primitive _AwaitingResponse

class HTTPClientConnection is
  (ClientLifecycleEventReceiver & _ResponseParserNotify)
  """
  HTTP protocol handler that manages request serialization, response parsing,
  and connection lifecycle for a single HTTP client connection.

  Stored as a field inside an `HTTPClientConnectionActor`. Handles all
  HTTP-level concerns — serializing outgoing requests, parsing incoming
  responses, idle timeout scheduling, and backpressure — and delivers
  HTTP events to the actor via `HTTPClientLifecycleEventReceiver` callbacks.

  The protocol class implements net's `ClientLifecycleEventReceiver`
  to receive TCP-level events from the connection, and
  `_ResponseParserNotify` to receive parser callbacks. It forwards
  HTTP-level events to the owning actor.

  Use `none()` as the field default so that `this` is `ref` in the
  actor constructor body, then replace with `create()` or `ssl()`:

  ```pony
  actor MyClient is HTTPClientConnectionActor
    var _http: HTTPClientConnection = HTTPClientConnection.none()

    new create(auth: TCPConnectAuth, host: String, port: String,
      config: ClientConnectionConfig)
    =>
      _http = HTTPClientConnection(auth, host, port, this, config)
  ```
  """
  var _lifecycle_event_receiver:
    (HTTPClientLifecycleEventReceiver ref | None)
  let _config: (ClientConnectionConfig | None)
  let _host: String
  let _port: String
  let _secure: Bool
  var _tcp_connection: TCPConnection = TCPConnection.none()
  var _state: _ConnectionState = _Active
  // The array is an accepted request that waits until the connection can send.
  var _request_state: (_Idle | Array[U8] val | _AwaitingResponse) = _Idle
  var _throttled: Bool = false
  // The token of the latest request, until the operating system has all of it.
  var _unsent: (SendToken | None) = None
  var _parser: (_ResponseParser | None) = None
  // Whether the connection takes no more requests. If a response is arriving
  // then, it's the last one.
  var _last_response: Bool = false
  var _timer: (_ApplicationTimer | None) = None
  // The headers of the latest request.
  var _request_headers: Headers val = recover val Headers end

  new none() =>
    """
    Create a placeholder protocol instance.

    Used as the default value for the `_http` field in
    `HTTPClientConnectionActor` implementations, allowing `this` to be `ref`
    in the actor constructor body. The placeholder is immediately replaced
    by `create()` or `ssl()` — its methods must never be called.
    """
    _lifecycle_event_receiver = None
    _config = None
    _host = ""
    _port = ""
    _secure = false

  new create(
    auth: TCPConnectAuth,
    host: String,
    port: String,
    client_actor: HTTPClientConnectionActor ref,
    config: ClientConnectionConfig)
  =>
    """
    Create the protocol handler for a plain HTTP connection.

    Called inside the `HTTPClientConnectionActor` constructor. The
    `client_actor` parameter must be the actor's `this` — it provides the
    `HTTPClientLifecycleEventReceiver ref` for synchronous HTTP callbacks.
    """
    _lifecycle_event_receiver = client_actor
    _config = config
    _host = host
    _port = port
    _secure = false
    _parser = _ResponseParser(this, config._parser_config())
    _tcp_connection =
      TCPConnection.client(
        auth,
        host,
        port,
        config.from,
        client_actor,
        this
        where read_buffer_size = config.read_buffer_size,
          connection_timeout = config.connection_timeout)

  new ssl(
    auth: TCPConnectAuth,
    ssl_ctx: SSLContext val,
    host: String,
    port: String,
    client_actor: HTTPClientConnectionActor ref,
    config: ClientConnectionConfig)
  =>
    """
    Create the protocol handler for an HTTPS connection.

    Like `create`, but wraps the TCP connection in SSL using the provided
    `SSLContext`. Called inside the `HTTPClientConnectionActor` constructor
    for HTTPS connections.
    """
    _lifecycle_event_receiver = client_actor
    _config = config
    _host = host
    _port = port
    _secure = true
    _parser = _ResponseParser(this, config._parser_config())
    _tcp_connection =
      TCPConnection.ssl_client(
        auth,
        ssl_ctx,
        host,
        port,
        config.from,
        client_actor,
        this
        where read_buffer_size = config.read_buffer_size,
          connection_timeout = config.connection_timeout)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _set_lifecycle_receiver(r: HTTPClientLifecycleEventReceiver ref) =>
    """
    Replace the lifecycle event receiver so callbacks route through a
    different object.
    """
    _lifecycle_event_receiver = r

  fun ref send_request(request: HTTPRequest val): SendRequestResult =>
    """
    Serialize and send an HTTP request.

    Returns `SendRequestOK` on success, `ConnectionClosed` if the connection
    is not open, or `ResponsePending` if a response to a previous request
    is still in progress. A response can be the last one on its connection, for
    example if it or the request has `Connection: close`. Then this returns
    `ConnectionClosed` in `on_response_complete()`, and `on_closed()` is called
    after that.

    A server can respond before it has read all of a request. If the connection
    is throttled then (`on_throttled()` was called, and `on_unthrottled()`
    wasn't yet), this returns `SendRequestQueued`, and the request is sent after
    the rest of the previous one. If the connection closes first, the request
    isn't sent and `on_closed()` is called.

    Auto-sets `Host` and `Content-Length` headers during serialization if
    they are not already present in the request. `Content-Length` is
    suppressed when `Transfer-Encoding` is set.
    """
    match _state
    | let _: _Closed => return ConnectionClosed
    end

    match _request_state
    | _Idle => None
    else
      return ResponsePending
    end

    if _last_response then return ConnectionClosed end

    _request_headers = request.headers

    match _parser
    | let p: _ResponseParser => p.expect_response(request.method)
    end

    let serialized: Array[U8] val =
      _RequestSerializer(request, _host, _port, _secure)

    if _is_sending() and not _tcp_connection.is_closed() then
      _request_state = serialized
      SendRequestQueued
    else
      _send(serialized)
    end

  fun ref _send(serialized: Array[U8] val): SendRequestResult =>
    // Sending can call on_throttled(), and the application can call
    // send_request() there, so set the state first.
    _request_state = _AwaitingResponse
    match _tcp_connection.send(serialized)
    | let _: SendError =>
      _close_connection()
      ConnectionClosed
    else
      SendRequestOK
    end

  fun ref _send_waiting() =>
    """
    Send the request that waits, if there is one, once the previous one is sent.
    Until then, nothing that arrives can be the response to it.
    """
    // net can report that a request is sent just before it reports that the
    // connection is throttled, if other data of the TLS session is behind it.
    if _is_sending() or not _tcp_connection.is_writeable() then return end

    match (_state, _request_state)
    | (let _: _Active, let serialized: Array[U8] val) => _send(serialized)
    end

  fun _is_sending(): Bool =>
    """
    Whether a part of the previous request may still be in the queue.
    """
    _throttled or (_unsent isnt None)

  fun _is_throttled(): Bool =>
    _throttled

  fun _is_reusable(): Bool =>
    """
    Whether the next request can go out on this connection right after a
    response.
    """
    not (_is_sending() or _last_response)

  fun ref close() =>
    """
    Close the connection.

    If the connection is throttled (`on_throttled()` was called, and
    `on_unthrottled()` wasn't yet), it closes at once and drops what isn't sent
    of its requests, even if the server still reads.

    Safe to call at any time; idempotent due to the `_Active` state guard
    in `_close_connection()`.
    """
    _close_connection()

  fun ref set_timer(duration: TimerDuration)
    : (TimerToken | SetTimerError)
  =>
    """
    Create a one-shot timer that fires `on_timer()` after the configured
    duration. Returns a `TimerToken` on success, or a `SetTimerError` on
    failure.

    Unlike idle timeout, this timer has no I/O-reset behavior — it fires
    unconditionally after the duration elapses, regardless of send/receive
    activity. There is no automatic re-arming; call `set_timer()` again from
    `on_timer()` for repetition.

    Only one timer can be active at a time. Setting a timer while one is
    already active returns `SetTimerAlreadyActive` — call `cancel_timer()`
    first. Requires the connection to be open; returns `SetTimerNotOpen` if
    not. Cancel the timer with `cancel_timer()` here, not with the one of the
    TCP connection. Otherwise, a `RedirectFollower` starts it again when it
    moves to a new connection.

    Use `MakeTimerDuration(milliseconds)` to create the duration value.
    `MakeTimerDuration` returns `(TimerDuration | ValidationFailure)`, so
    match on the result before passing it here.

    Arming the timer can also fail asynchronously if the runtime cannot
    register the underlying ASIO event (e.g. `ENOMEM` from `kevent` or
    `epoll_ctl`). In that case `on_timer_failure()` is delivered instead of
    `on_timer()`.
    """
    let result = _tcp_connection.set_timer(duration)
    match result
    | let token: TimerToken => _timer = _ApplicationTimer(token, duration)
    end
    result

  fun ref cancel_timer(token: TimerToken) =>
    """
    Cancel an active timer. No-op if the token doesn't match the active timer
    (already fired, already cancelled, wrong token). Safe to call with stale
    tokens.
    """
    match _timer
    | let timer: _ApplicationTimer if timer.token == token =>
      _timer = None
      timer.cancel(_tcp_connection)
    | None => _tcp_connection.cancel_timer(token)
    end

  fun ref _take_timer(): (_ApplicationTimer | None) =>
    """
    Give the timer to the connection that replaces this one.
    """
    match _timer = None
    | let timer: _ApplicationTimer => timer .> detach()
    end

  fun ref _continue_timer(timer: (_ApplicationTimer | None)) =>
    """
    Take over a timer. It runs again when this connection is open.
    """
    _timer = timer

  fun ref _on_connected() =>
    match _config
    | let c: ClientConnectionConfig =>
      _tcp_connection.idle_timeout(c.idle_timeout)
    end
    match _timer
    | let timer: _ApplicationTimer => timer.attach(_tcp_connection)
    end
    match _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref => r.on_connected()
    end

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _state = _Closed
    match _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref =>
      r.on_connection_failure(reason)
    end

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _state.on_received(this, consume data)
    KeepReading

  fun ref _on_closed() =>
    _state.on_closed(this)

  fun ref _on_throttled() =>
    _state.on_throttled(this)

  fun ref _on_unthrottled() =>
    _state.on_unthrottled(this)

  fun ref _on_send_accepted(
    token: SendToken,
    data: (ByteSeq | ByteSeqIter))
  =>
    _state.on_send_accepted(this, token)

  fun ref _on_sent(token: SendToken) =>
    _state.on_sent(this, token)

  fun ref _on_idle_timeout() =>
    _state.on_idle_timeout(this)

  fun ref _on_idle_timer_failure() =>
    _state.on_idle_timer_failure(this)

  fun ref _on_timer(token: TimerToken) =>
    _state.on_timer(this, token)

  fun ref _on_timer_failure() =>
    _state.on_timer_failure(this)

  fun ref response_received(
    status: U16,
    reason: String val,
    version: Version,
    headers: Headers val)
  =>
    _last_response = not _Persistence(_request_headers, version, headers)
    match _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref =>
      r.on_response(Response(version, status, reason, headers))
    end

  fun ref body_chunk(data: Array[U8] val) =>
    match _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref =>
      r.on_body_chunk(data)
    end

  fun ref response_complete() =>
    """
    Notify the receiver. Then close the connection if this is its last response,
    or if the server sent more than the response. What's left arrived before the
    next request, so it can't be the response to that one, and RFC 9112 section
    9.2 says to close the connection.
    """
    _request_state = _Idle

    match _parser
    | let p: _ResponseParser =>
      if p.discard_rest() then _last_response = true end
    end

    match _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref =>
      r.on_response_complete()
    end

    if _last_response then _close_connection() end

  fun ref parse_error(err: ParseError) =>
    match _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref =>
      r.on_parse_error(err)
    end
    _close_connection()

  fun ref _feed_parser(data: Array[U8] iso) =>
    match _parser
    | let p: _ResponseParser =>
      if _request_state is _AwaitingResponse then
        p.parse(consume data)
      else
        // No request is sent that this could be a response to. RFC 9112 section
        // 9.2 says to close the connection, unless it's only empty lines.
        let unrequested: Array[U8] val = consume data
        if not _BufferScan.only_empty_lines(unrequested) then
          _close_connection()
        end
      end
    end

  fun ref _handle_closed() =>
    """
    Handle remote connection close.

    For close-delimited bodies, `parser.connection_closed()` completes the
    response. For all other states, this just cleans up.
    """
    _state = _Closed
    _last_response = true
    if _request_state isnt _AwaitingResponse then _request_state = _Idle end
    match _parser
    | let p: _ResponseParser =>
      p.connection_closed()
      p.stop()
    end
    match _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref => r.on_closed()
    end

  fun ref _handle_throttled() =>
    """
    Record that the send buffer is full, and notify the receiver. Reading goes
    on, because a server can respond before it has read the whole request.
    """
    _throttled = true
    match _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref => r.on_throttled()
    end

  fun ref _handle_unthrottled() =>
    """
    Notify the receiver that the connection can send again. Until it returns,
    the connection counts as throttled: net calls this before it sends what is
    left in its queue, and a graceful close would wait for that. A request that
    waits is sent here only if no part of the previous request is left, and
    otherwise in `_handle_sent()`.
    """
    match _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref => r.on_unthrottled()
    end
    _throttled = false
    _send_waiting()

  fun ref _handle_send_accepted(token: SendToken) =>
    _unsent = token

  fun ref _handle_sent(token: SendToken) =>
    """
    The operating system has all of a request.
    """
    match _unsent
    | let unsent: SendToken if unsent == token =>
      _unsent = None
      _send_waiting()
    end

  fun ref _handle_idle_timeout() =>
    _close_connection()

  fun ref _handle_idle_timer_failure() =>
    """
    Re-arm the idle timer after an ASIO subscription failure.

    The idle timer is an internal concern — users configure it via
    `ClientConnectionConfig.idle_timeout` but never interact with it
    directly. A silent re-arm preserves idle protection without surfacing
    a failure users have no way to act on.
    """
    match \exhaustive\ _config
    | let c: ClientConnectionConfig =>
      _tcp_connection.idle_timeout(c.idle_timeout)
    | None => _Unreachable()
    end

  fun ref _handle_timer(token: TimerToken) =>
    // An actor can also set a timer on its TCP connection, without the methods
    // here. Then this doesn't have it.
    let own =
      match _timer = None
      | let timer: _ApplicationTimer if timer.runs_as(token) => timer.token
      else
        token
      end
    match \exhaustive\ _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref => r.on_timer(own)
    | None => _Unreachable()
    end

  fun ref _handle_timer_failure() =>
    _timer = None
    match \exhaustive\ _lifecycle_event_receiver
    | let r: HTTPClientLifecycleEventReceiver ref => r.on_timer_failure()
    | None => _Unreachable()
    end

  fun ref _close_connection() =>
    """
    Close the connection and clean up all resources.

    User-initiated close does NOT call `parser.connection_closed()` — the
    user knows the response is abandoned. Remote close goes through
    `_handle_closed()` which does call `parser.connection_closed()`.

    Safe to call from within parser callbacks — the `_Active` state guard
    prevents double-close.
    """
    match _state
    | let _: _Active =>
      _state = _Closed
      _request_state = _Idle
      match _parser
      | let p: _ResponseParser => p.stop()
      end
      match _lifecycle_event_receiver
      | let r: HTTPClientLifecycleEventReceiver ref => r.on_closed()
      end
      // A graceful close waits until the queued bytes are sent. If the server
      // has stopped reading, that can take forever.
      if _throttled then
        _tcp_connection.hard_close()
      else
        _tcp_connection.close()
      end
    end

  fun ref _hard_close() =>
    """
    Close the connection immediately, unsubscribing the socket event so no
    further ASIO notifications arrive. A graceful close leaves the socket
    subscribed until the peer closes; if the owning actor replaces the
    connection before that happens, late events reach the new connection.
    """
    match _state
    | let _: _Active =>
      _state = _Closed
      _request_state = _Idle
      match _parser
      | let p: _ResponseParser => p.stop()
      end
      match _lifecycle_event_receiver
      | let r: HTTPClientLifecycleEventReceiver ref => r.on_closed()
      end
    end
    // After a graceful close, the state is _Closed, but the socket is still
    // subscribed.
    _tcp_connection.hard_close()
