use "pony_test"

class \nodoc\ iso _TestDTLSWriteTooLong is UnitTest
  """
  A message above the limit is refused, and the session can still be used.
  """
  fun name(): String => "net/dtls/DTLS.write/too_long"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair(h)?
    try
      client.write(recover val Array[U8].init('x', 16385) end)?
      h.fail("a message of 16,385 bytes was accepted")
    end
    h.assert_true(client.send() is None, "part of it was sent")
    h.assert_true(client.read() is None, "the session is broken")

    client.write("hello")?
    _TestDTLSTransfer(client, server)
    match server.read()
    | let data: Array[U8] iso =>
      h.assert_eq[String]("hello", String.from_iso_array(consume data))
    else
      h.fail("the next message didn't arrive")
    end
    client.dispose()
    server.dispose()
