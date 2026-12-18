use "pony_test"

class \nodoc\ iso _TestRuntimeBackendNullEvent is UnitTest
  """
  The runtime backends' socket calls return their error result for
  `AsioEvent.none()` instead of reading through the null event.
  """
  fun name(): String => "net/RuntimeBackendNullEvent"

  fun apply(h: TestHelper) =>
    let tcp = RuntimeBackend(TCPBackendAuth(h.env.root))
    let udp_auth = UDPBackendAuth(h.env.root)
    h.assert_eq[I32](-1, tcp.accept(AsioEvent.none()), "accept")

    (let received, let n, let back) =
      tcp.receive(
        AsioEvent.none(),
        recover Array[U8].init(0, 8) end,
        0)
    h.assert_is[SocketResult](SocketResultError, received, "receive")
    h.assert_eq[USize](0, n, "receive count")
    h.assert_eq[USize](8, (consume back).size(), "receive buffer size")

    try
      (let sent, let bytes) =
        tcp.sendv(AsioEvent.none(), ["hello"], 0, 1)?
      h.assert_is[SocketResult](SocketResultError, sent, "sendv")
      h.assert_eq[USize](0, bytes, "sendv count")
    else
      h.fail("sendv raised for an in-range batch")
    end

    (let udp_result, _, let udp_buffer) =
      UDPRuntimeBackend(udp_auth).recvfrom(
        AsioEvent.none(),
        recover Array[U8].init(0, 8) end)
    h.assert_is[SocketResult](SocketResultError, udp_result, "UDP recvfrom")
    h.assert_eq[USize](0, (consume udp_buffer).size(), "UDP recvfrom buffer")

    (let connected_result, _, let connected_buffer) =
      ConnectedUDPRuntimeBackend(udp_auth).recvfrom(
        AsioEvent.none(),
        recover Array[U8].init(0, 8) end)
    h.assert_is[SocketResult](
      SocketResultError,
      connected_result,
      "connected UDP recvfrom")
    h.assert_eq[USize](
      0,
      (consume connected_buffer).size(),
      "connected UDP recvfrom buffer")
