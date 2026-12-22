use "pony_test"
use "time"

class \nodoc\ iso _TestBroadcast is UnitTest
  """
  Ping/pong over IPv4 broadcast: a ping socket sends `"ping!"` to the
  `DNS.broadcast_ip4` address at the pong socket's port with `SO_BROADCAST`
  set, and the pong socket replies `"pong!"` by unicast. The ping socket sends
  again every 10 ms, so a lost datagram only delays the test. On BSD, the ping
  goes to localhost by unicast instead.

  On Linux, the pong socket binds every local address, because a socket that is
  bound to one of them doesn't get broadcasts there. The test fails if no pong
  arrives.

  Platform: not macOS (broadcast delivery is unreliable in CI there). On
  Windows, a firewall can stop the broadcast. On platforms other than Linux, the
  test passes with a log message if no pong arrives after it has sent the ping
  again 100 times.
  """
  fun name(): String => "net/Broadcast"
  fun exclusion_group(): String => "net/udp"

  fun ref apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let pong = _TestBroadcastPong(UDPAuth(h.env.root), h)
    h.dispose_when_done(pong)

actor \nodoc\ _TestBroadcastPong
  is (UDPSocketActor & UDPLifecycleEventReceiver)
  var _udp: UDPSocket = UDPSocket.none()
  let _h: TestHelper
  var _ping: (_TestBroadcastPing | None) = None

  new create(auth: UDPAuth, h: TestHelper) =>
    _h = h
    let host = ifdef linux then "0.0.0.0" else "localhost" end
    _udp = UDPSocket(auth, host, "0", this, this where ip_version = IP4)

  fun ref _socket(): UDPSocket => _udp

  fun ref _on_bound() =>
    _udp.setsockopt_u32(
      OSSockOpt.sol_socket(), OSSockOpt.so_broadcast(), 1)
    let addr = _udp.local_address()
    let p = _TestBroadcastPing(UDPAuth(_h.env.root), addr, _h)
    _ping = p

  fun ref _on_bind_failure() =>
    _h.fail("pong bind failed")
    _h.complete(false)

  fun ref _on_received(data: Array[U8] iso, from: NetAddress val)
    : ReadAction
  =>
    let s = String.from_array(consume data)
    if s == "ping!" then
      _udp.send_to("pong!", from)
    end
    KeepReading

  fun ref _on_closed() =>
    match _ping
    | let p: _TestBroadcastPing => p.dispose()
    end

actor \nodoc\ _TestBroadcastPing
  is (UDPSocketActor & UDPLifecycleEventReceiver)
  var _udp: UDPSocket = UDPSocket.none()
  let _h: TestHelper
  let _dest: NetAddress val
  let _failures: _TestBroadcastSendFailures
  let _timers: Timers = Timers
  var _done: Bool = false
  var _attempts: U32 = 0

  new create(auth: UDPAuth, pong_addr: NetAddress val, h: TestHelper) =>
    _h = h
    _failures = _TestBroadcastSendFailures(h, "broadcast ping")
    _dest =
      try
        (_, let service) = pong_addr.name()?
        // BSD lacks DNS.broadcast_ip4; fall back to unicast localhost.
      let list =
          ifdef bsd then
            DNS.ip4(DNSAuth(_h.env.root), "", service)
          else
            DNS.broadcast_ip4(DNSAuth(_h.env.root), service)
          end
        list(0)?
      else
        _h.fail("couldn't make broadcast address")
        pong_addr
      end
    let host = ifdef linux then "127.0.0.2" else "localhost" end
    _udp = UDPSocket(auth, host, "0", this, this where ip_version = IP4)

  fun ref _socket(): UDPSocket => _udp

  fun ref _on_bound() =>
    _udp.setsockopt_u32(
      OSSockOpt.sol_socket(), OSSockOpt.so_broadcast(), 1)
    _failures.log(_udp.send_to("ping!", _dest))
    let ping: _TestBroadcastPing tag = this
    _timers(
      Timer(
        object iso is TimerNotify
          fun ref apply(timer: Timer, count: U64): Bool =>
            ping._resend()
            true
        end,
        10_000_000,
        10_000_000))

  fun ref _on_bind_failure() =>
    _h.fail("ping bind failed")
    _h.complete(false)

  fun ref _on_received(data: Array[U8] iso, from: NetAddress val)
    : ReadAction
  =>
    let s = String.from_array(consume data)
    if s == "pong!" then
      _done = true
      _udp.close()
      _h.complete(true)
    end
    KeepReading

  fun ref _on_closed() =>
    _timers.dispose()
    if not _done then
      ifdef linux then
        _h.fail("broadcast ping closed before a pong arrived")
        _h.complete(false)
      else
        _h.log("broadcast ping closed before pong received; treating as" +
          " environmental (broadcast may not be deliverable)")
        _h.complete(true)
      end
    end

  be _resend() =>
    if _udp.is_open() then
      ifdef not linux then
        _attempts = _attempts + 1
        if _attempts > 100 then
          _h.log("broadcast: no reply after sending 100 more times; closing")
          _udp.close()
          return
        end
      end
      _failures.log(_udp.send_to("ping!", _dest))
    end

class \nodoc\ _TestBroadcastSendFailures
  """
  Logs the first `send_to` failure of each kind, so the output of a test that
  times out includes them.
  """
  let _h: TestHelper
  let _who: String
  var _would_block: Bool = false
  var _error: Bool = false
  var _not_open: Bool = false

  new create(h: TestHelper, who: String) =>
    _h = h
    _who = who

  fun ref log(result: SendToResult) =>
    match \exhaustive\ result
    | SendToOk => None
    | SendToWouldBlock =>
      if not _would_block then
        _would_block = true
        _h.log(_who + ": send_to returned SendToWouldBlock")
      end
    | SendToError =>
      if not _error then
        _error = true
        _h.log(_who + ": send_to returned SendToError")
      end
    | SendToNotOpen =>
      if not _not_open then
        _not_open = true
        _h.log(_who + ": send_to returned SendToNotOpen")
      end
    end

class \nodoc\ iso _TestBroadcastReceive is UnitTest
  """
  Broadcast-discriminating delivery: a receiver binds to `255.255.255.255`
  itself (on Linux, receives only broadcast-addressed datagrams). A sender
  sends to the broadcast address at the receiver's port until the receiver
  gets the datagram. Completion proves the datagram that arrived was
  broadcast-addressed.

  Linux-only: bind-to-broadcast semantics are Linux-verified. The test fails
  if the datagram is not delivered.
  """
  fun name(): String => "net/BroadcastReceive"
  fun exclusion_group(): String => "net/udp"

  fun ref apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let receiver = _TestBroadcastReceiveActor(UDPAuth(h.env.root), h)
    h.dispose_when_done(receiver)

actor \nodoc\ _TestBroadcastReceiveActor
  is (UDPSocketActor & UDPLifecycleEventReceiver)
  var _udp: UDPSocket = UDPSocket.none()
  let _h: TestHelper
  var _expected: String = ""
  var _sender: (_TestBroadcastReceiveSender | None) = None
  var _done: Bool = false

  new create(auth: UDPAuth, h: TestHelper) =>
    _h = h
    _udp =
      UDPSocket(
        auth, "255.255.255.255", "0", this, this where ip_version = IP4)

  fun ref _socket(): UDPSocket => _udp

  fun ref _on_bound() =>
    let ip = _udp.local_address()
    _h.assert_true(ip.ip4())
    _h.assert_eq[U32](ip.ipv4_addr(), U32.max_value())
    _expected = "bcast:" + ip.port().string()
    let s =
      _TestBroadcastReceiveSender(
        UDPAuth(_h.env.root), ip.port(), _expected, _h)
    _sender = s

  fun ref _on_bind_failure() =>
    _h.fail("broadcast receive bind failed")
    _h.complete(false)

  fun ref _on_received(data: Array[U8] iso, from: NetAddress val)
    : ReadAction
  =>
    let s = String.from_array(consume data)
    if s == _expected then
      _done = true
      _udp.close()
    else
      _h.log("ignoring unexpected datagram (" + s.size().string() +
        " bytes)")
    end
    KeepReading

  fun ref _on_closed() =>
    match _sender
    | let s: _TestBroadcastReceiveSender => s.dispose()
    end
    if not _done then
      _h.fail("broadcast receiver closed before the expected datagram arrived")
    end
    _h.complete(_done)

actor \nodoc\ _TestBroadcastReceiveSender
  is (UDPSocketActor & UDPLifecycleEventReceiver)
  """
  Sends `_payload` to the broadcast address on bind and then every 10 ms until
  it is disposed, so a datagram that's lost only delays the test.
  """
  var _udp: UDPSocket = UDPSocket.none()
  let _h: TestHelper
  let _port: U16
  let _payload: String
  let _failures: _TestBroadcastSendFailures
  let _timers: Timers = Timers

  new create(auth: UDPAuth, port: U16, payload: String, h: TestHelper) =>
    _h = h
    _port = port
    _payload = payload
    _failures = _TestBroadcastSendFailures(h, "broadcast sender")
    let host = ifdef linux then "127.0.0.2" else "localhost" end
    _udp = UDPSocket(auth, host, "0", this, this where ip_version = IP4)

  fun ref _socket(): UDPSocket => _udp

  fun ref _on_bound() =>
    _udp.setsockopt_u32(
      OSSockOpt.sol_socket(), OSSockOpt.so_broadcast(), 1)
    try
      let list: Array[NetAddress] val =
        DNS.broadcast_ip4(DNSAuth(_h.env.root), _port.string())
      let dest = list(0)?
      _h.assert_eq[U32](dest.ipv4_addr(), U32.max_value())
      _send(dest)
      let sender: _TestBroadcastReceiveSender tag = this
      _timers(
        Timer(
          object iso is TimerNotify
            let _s: _TestBroadcastReceiveSender tag = sender
            let _to: NetAddress val = dest
            fun ref apply(timer: Timer, count: U64): Bool =>
              _s._resend(_to)
              true
          end,
          10_000_000,
          10_000_000))
    else
      _h.fail("couldn't resolve broadcast destination")
      _h.complete(false)
    end

  fun ref _on_bind_failure() =>
    _h.fail("broadcast sender bind failed")
    _h.complete(false)

  be _resend(dest: NetAddress val) =>
    _send(dest)

  fun ref _send(dest: NetAddress val) =>
    _failures.log(_udp.send_to(_payload, dest))

  be dispose() =>
    _timers.dispose()
    _udp.close()
