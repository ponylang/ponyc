use "net"
use uri = "uri"

primitive _Suppressing

class RedirectFollower is HTTPClientLifecycleEventReceiver
  """
  Follows HTTP redirects transparently by sitting in the callback path
  between an HTTPClientConnection and the user's receiver.

  The connection delivers callbacks to the follower; the follower handles
  redirects internally and forwards only non-redirect events to the user.
  The user's callback code sees only the final non-redirect response.

  Same-origin redirects reuse the existing TCP connection. Cross-origin
  redirects hard-close the old connection and use a
  RedirectConnectionFactory to create a new one. So do same-origin redirects
  that arrive while the connection is throttled, because the server may never
  read the rest of the request, and those whose response is the last one on the
  connection.

  A timer that you set with `set_timer()` goes on when a redirect needs a new
  connection, and its token stays valid. It can't fire while the new connection
  is being opened. If its time is over by then, it fires when the connection is
  open. To limit how long opening it can take, set `connection_timeout` in the
  `ClientConnectionConfig`. Don't use the token again when the timer has fired:
  a timer that you set on the new connection later can have an equal one. If the
  factory returns `HTTPClientConnection.none()`, the timer never fires.

  Use `none()` as the field default so that `this` is `ref` in the actor
  constructor body, then replace with `create()`:

  ```pony
  actor MyClient is (HTTPClientConnectionActor & RedirectFollowerNotify)
    var _http: RedirectFollower = RedirectFollower.none()

    new create(auth: TCPConnectAuth, ssl_ctx: SSLContext val,
      host: String, port: String)
    =>
      let config = ClientConnectionConfig
      let conn = HTTPClientConnection.ssl(
        auth, ssl_ctx, host, port, this, config)
      let factory =
        {ref(target: uri.URI val)
          (auth, ssl_ctx, config, client = this)
          : HTTPClientConnection
        =>
          let o = Origin.from_uri(target)
          if o.host.size() == 0 then
            return HTTPClientConnection.none()
          end
          if o.secure then
            HTTPClientConnection.ssl(
              auth, ssl_ctx, o.host, o.port, client, config)
          else
            HTTPClientConnection(
              auth, o.host, o.port, client, config)
          end
        }
      _http = RedirectFollower(conn, this, factory, 5,
        Origin(true, host, port))

    fun ref _http_client_connection(): HTTPClientConnection =>
      _http.connection()
  ```
  """
  var _conn: HTTPClientConnection
  let _receiver: RedirectFollowerNotify ref
  let _factory: RedirectConnectionFactory
  var _remaining: USize
  var _origin: Origin
  var _last_request: (HTTPRequest val | None) = None
  // What the response that is arriving is: a redirect to follow, one that was
  // refused, or a response for the receiver.
  var _pending: (Redirect | _Suppressing | None) = None
  // The redirect to follow when the new connection is ready.
  var _next: (Redirect | None) = None
  var _receiver_throttled: Bool = false

  new create(
    conn: HTTPClientConnection,
    receiver: RedirectFollowerNotify ref,
    factory: RedirectConnectionFactory,
    max_redirects: USize,
    origin: Origin)
  =>
    """
    Create a redirect follower that wraps `conn`.

    Inserts itself into the connection's callback path so redirect responses
    are handled internally. Non-redirect responses forward to `receiver`.
    Redirects that need a new connection use `factory` to create it.
    `max_redirects` is how many hops to follow before refusing with
    TooManyRedirects. `origin` is the scheme, host, and port of the initial
    connection — used to detect cross-origin hops.
    """
    _conn = conn
    _receiver = receiver
    _factory = factory
    _remaining = max_redirects
    _origin = origin
    conn._set_lifecycle_receiver(this)

  new _for_test(
    conn': HTTPClientConnection,
    receiver': RedirectFollowerNotify ref,
    factory': RedirectConnectionFactory,
    max_redirects': USize,
    origin': Origin,
    last_request': (HTTPRequest val | None) = None)
  =>
    """
    Test constructor that accepts pre-set state without installing the
    follower into a live connection.
    """
    _conn = conn'
    _receiver = receiver'
    _factory = factory'
    _remaining = max_redirects'
    _origin = origin'
    _last_request = last_request'

  new none() =>
    """
    Placeholder for the actor field default, replaced in the actor
    constructor body where `this` is available as `ref`.
    """
    _conn = HTTPClientConnection.none()
    _receiver = object ref is RedirectFollowerNotify end
    _factory =
      object ref is RedirectConnectionFactory
        fun ref apply(target: uri.URI val): HTTPClientConnection =>
          HTTPClientConnection.none()
      end
    _remaining = 0
    _origin = Origin(false, "", "")

  fun ref connection(): HTTPClientConnection =>
    """
    The current underlying connection, which changes after a redirect that
    needs a new one.
    """
    _conn

  fun ref send_request(request: HTTPRequest val): SendRequestResult =>
    """
    Send a request and remember it for redirect decisions. While the follower
    opens a new connection for a redirect, this returns `ResponsePending`.
    """
    if _next isnt None then return ResponsePending end

    let previous = _last_request = request
    let result = _conn.send_request(request)
    if result is ResponsePending then _last_request = previous end
    result

  fun ref on_connected() =>
    match _next = None
    | let r: Redirect =>
      _last_request = r.request()
      match \exhaustive\ _conn.send_request(r.request())
      | SendRequestOK | SendRequestQueued =>
        // The connection that this one replaced can have been throttled.
        if not _conn._is_throttled() then on_unthrottled() end
      | ResponsePending => _Unreachable()
      | ConnectionClosed => None // on_closed() reports it
      end
    else
      _receiver.on_connected()
    end

  fun ref on_response(response: Response val) =>
    match _last_request
    | let sent: HTTPRequest val =>
      match \exhaustive\ _RedirectDecision(
        sent, _origin, response, _remaining)
      | let r: Redirect =>
        _pending = r
        return
      | let err: RedirectError =>
        _pending = _Suppressing
        _receiver.on_redirect_error(err)
        return
      | _NotARedirect => None
      end
    end
    _receiver.on_response(response)

  fun ref on_body_chunk(data: Array[U8] val) =>
    if _pending is None then
      _receiver.on_body_chunk(data)
    end

  fun ref on_response_complete() =>
    match _pending = None
    | _Suppressing => return
    | let r: Redirect =>
      let target_origin = Origin.from_uri(r.target())
      if (_origin == target_origin) and _conn._is_reusable() then
        _remaining = r.remaining()
        _last_request = r.request()
        match _conn.send_request(r.request())
        | ResponsePending => _Unreachable()
        | ConnectionClosed => None // on_closed() reports it
        end
      else
        _next = r
        _origin = target_origin
        _remaining = r.remaining()
        // The factory can still use the old connection, for example to cancel
        // the timer.
        let replacement = _factory(r.target())
        let timer = _conn._take_timer()
        _conn._hard_close()
        _conn = replacement
        _conn._set_lifecycle_receiver(this)
        _conn._continue_timer(timer)
      end
    else
      _receiver.on_response_complete()
    end

  fun ref on_closed() =>
    // While `_next` is set, this is the connection that the new one replaces.
    if _next is None then
      _pending = None
      _receiver_throttled = false
      _receiver.on_closed()
    end

  fun ref on_connection_failure(reason: ConnectionFailureReason) =>
    _next = None
    _receiver.on_connection_failure(reason)

  fun ref on_parse_error(err: ParseError) =>
    _receiver.on_parse_error(err)

  fun ref on_throttled() =>
    if not _receiver_throttled then
      _receiver_throttled = true
      _receiver.on_throttled()
    end

  fun ref on_unthrottled() =>
    if _receiver_throttled then
      _receiver_throttled = false
      _receiver.on_unthrottled()
    end

  fun ref on_timer(token: TimerToken) =>
    _receiver.on_timer(token)

  fun ref on_timer_failure() =>
    _receiver.on_timer_failure()
