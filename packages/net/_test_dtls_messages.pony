use "collections"
use "files"
use "pony_test"

class \nodoc\ iso _TestDTLSReadFailure is UnitTest
  """
  A failed read ends the session, unless it only means that there is nothing to
  read.
  """
  fun name(): String => "net/dtls/read_failure"

  fun apply(h: TestHelper) =>
    let ssl = _SSLErrorCode.ssl()
    let syscall = _SSLErrorCode.syscall()
    for (code, r, peer_ended, dropped, expected) in
      [ as (I32, I32, Bool, Bool, (None | SSLClosed | SSLError)):
        (_SSLErrorCode.want_read(), -1, false, false, None)
        (_SSLErrorCode.zero_return(), 0, true, false, SSLClosed)
        (ssl, 0, false, false, None)
        (ssl, 0, true, false, SSLError)
        (ssl, -1, false, false, SSLError)
        (ssl, -1, true, false, SSLError)
        (ssl, -1, false, true, None)
        (ssl, -1, true, true, SSLError)
        (syscall, 0, false, false, None)
        (syscall, 0, true, false, SSLError)
        (syscall, -1, false, false, SSLError)
        (syscall, -1, true, false, SSLError)
        (syscall, -1, false, true, None)
        (syscall, -1, true, true, SSLError)
      ].values()
    do
      h.assert_true(
        _DTLSReadFailure(code, r, peer_ended, dropped) is expected,
        "code " + code.string() + ", result " + r.string() +
          ", peer ended " + peer_ended.string() +
          ", dropped " + dropped.string())
    end

class \nodoc\ iso _TestDTLSRecordSize is UnitTest
  """
  A record ends where its header says, in the format of DTLS 1.2 and in the one
  of DTLS 1.3. What isn't a complete record goes to the end of the data.
  """
  fun name(): String => "net/dtls/record_size"

  fun apply(h: TestHelper) =>
    // Application data in DTLS 1.2, with 2 bytes and then with 256.
    let small = [as U8: 23; 254; 253; 0; 1; 0; 0; 0; 0; 0; 1; 0; 2; 9; 9; 7]
    _check(h, 15, small)
    let large = [as U8: 23; 254; 253; 0; 1; 0; 0; 0; 0; 0; 1; 1; 0]
    _check(h, 269, large .> concat(Array[U8].init(9, 300).values()))
    // DTLS 1.3 with a sequence number of two bytes, and with one of one byte.
    _check(h, 8, [as U8: 0x2F; 0; 1; 0; 3; 9; 9; 9; 7])
    _check(h, 6, [as U8: 0x26; 1; 0; 2; 9; 9; 7])
    // Without a length, and with a connection ID.
    _check(h, 7, [as U8: 0x2B; 0; 1; 0; 1; 9; 7])
    _check(h, 7, [as U8: 0x3F; 0; 1; 0; 1; 9; 7])
    // Too short for its length, too short for a header, and not a record.
    _check(h, 14, [as U8: 23; 254; 253; 0; 1; 0; 0; 0; 0; 0; 1; 0; 2; 9])
    _check(h, 2, [as U8: 23; 254])
    _check(h, 4, [as U8: 0x2F; 0; 1; 0])
    _check(h, 1, [as U8: 0x2F])
    _check(h, 3, [as U8: 1; 2; 3])

  fun _check(h: TestHelper, expected: USize, record: Array[U8]) =>
    // The record starts in the middle of the data.
    let data = recover iso [as U8: 5; 5; 5] end
    for byte in record.values() do data.push(byte) end
    h.assert_eq[USize](
      expected,
      _DTLSRecord.size(consume data, 3),
      "a record of " + expected.string())

primitive \nodoc\ _TestDTLSMessages
  """
  Writes messages, passes all of them to the other side at once, and expects to
  read the same messages.
  """
  fun apply(h: TestHelper, client: DTLS, server: DTLS) =>
    for sizes in
      [ as Array[USize]:
        [1]
        [1023; 1024; 1025]
        [1400; 100; 1400]
        [16000]
        [9000; 9000; 9000]
        [4000; 1; 4000; 2; 4000; 3; 4000; 4; 4000]
      ].values()
    do
      let wire = recover iso Array[U8] end
      for (i, size) in sizes.pairs() do
        try
          client.write(recover val Array[U8].init(i.u8(), size) end)?
        else
          h.fail("couldn't write " + size.string() + " bytes")
        end
        while true do
          match \exhaustive\ client.send()
          | let data: Array[U8] iso => wire.append(consume data)
          | None => break
          end
        end
      end
      server.receive(consume wire)

      for (i, size) in sizes.pairs() do
        match server.read()
        | let data: Array[U8] iso =>
          let message: Array[U8] val = consume data
          h.assert_array_eq[U8](Array[U8].init(i.u8(), size), message)
        else
          h.fail("a message of " + size.string() + " bytes is missing")
        end
      end
      h.assert_true(server.read() is None, "there is more to read")
    end

class \nodoc\ iso _TestDTLSMessageBoundaries is UnitTest
  """
  Each `read` returns one message, whatever its size, and none gets lost if the
  records of many arrive together.
  """
  fun name(): String => "net/dtls/message_boundaries"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair(h)?
    _TestDTLSMessages(h, client, server)
    client.dispose()
    server.dispose()

class \nodoc\ iso _TestDTLSMessageBoundaries1u2 is UnitTest
  """
  The same with DTLS 1.2, which has another record format than DTLS 1.3.
  """
  fun name(): String => "net/dtls/message_boundaries_1.2"

  fun apply(h: TestHelper) ? =>
    let ctx =
      recover val
        DTLSContext
          .> set_cert(
            FilePath(FileAuth(h.env.root), "assets/cert.pem"),
            FilePath(FileAuth(h.env.root), "assets/key.pem"))?
          .> set_client_verify(false)
          .> set_server_verify(false)
          .> set_max_proto_version(DTLS1u2Version())?
      end
    (let client, let server, _, _) =
      _TestDTLSSessionPair.attempt(h, ctx, ctx)?
    _TestDTLSMessages(h, client, server)
    client.dispose()
    server.dispose()

class \nodoc\ iso _TestDTLSReadExpectAcrossMessages is UnitTest
  """
  With `expect`, `read` collects bytes from more than one message.
  """
  fun name(): String => "net/dtls/read_expect_across_messages"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair(h)?
    client
      .> write("abc")?
      .> write("de")?
      .> write("fghi")?
    _TestDTLSTransfer(client, server)
    for expected in ["abcd"; "efgh"].values() do
      match server.read(4)
      | let data: Array[U8] iso =>
        h.assert_eq[String](expected, String.from_iso_array(consume data))
      else
        h.fail("no data for " + expected)
      end
    end
    h.assert_true(server.read(4) is None)

    // What is left comes with the next message.
    client.write("jk")?
    _TestDTLSTransfer(client, server)
    match server.read()
    | let data: Array[U8] iso =>
      h.assert_eq[String]("ijk", String.from_iso_array(consume data))
    else
      h.fail("no data for the rest")
    end
    client.dispose()
    server.dispose()

class \nodoc\ iso _TestDTLSMessageAfterGarbage is UnitTest
  """
  A datagram that isn't a DTLS record is ignored, and so is the end of one that
  is cut off. The next message arrives.
  """
  fun name(): String => "net/dtls/message_after_garbage"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair(h)?
    client.write("lost")?
    match client.send()
    | let data: Array[U8] iso =>
      data.truncate(data.size() - 3)
      server.receive(consume data)
    else
      h.fail("nothing to send")
    end
    server.receive("not a record")
    client.write("hello")?
    _TestDTLSTransfer(client, server)
    match server.read()
    | let data: Array[U8] iso =>
      h.assert_eq[String]("hello", String.from_iso_array(consume data))
    else
      h.fail("the message is missing")
    end
    client.dispose()
    server.dispose()

class \nodoc\ iso _TestDTLSMessageAfterDamagedOne is UnitTest
  """
  A record that was changed on its way is dropped, also if it's the first one
  after the handshake. The next message arrives.
  """
  let _which: String

  new iso create(which: String) =>
    _which = which

  fun name(): String => "net/dtls/message_after_damaged_one/" + _which

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair(h)?
    _check(h, client, server)?
    _check(h, server, client)?
    client.dispose()
    server.dispose()

  fun _check(h: TestHelper, sender: DTLS, receiver: DTLS) ? =>
    if _which == "later" then
      sender.write("good")?
      _TestDTLSTransfer(sender, receiver)
      h.assert_false(receiver.read() is None, "the first message is missing")
    end

    for i in Range[USize].till(0, 3) do
      sender.write("damaged")?
      match sender.send()
      | let data: Array[U8] iso =>
        let last = data.size() - 1
        data(last)? = not data(last)?
        receiver.receive(consume data)
      else
        h.fail("nothing to send")
      end
      h.assert_true(receiver.read() is None, "the damaged message was read")
    end

    sender.write("hello")?
    _TestDTLSTransfer(sender, receiver)
    match receiver.read()
    | let data: Array[U8] iso =>
      h.assert_eq[String]("hello", String.from_iso_array(consume data))
    else
      h.fail("the message is missing")
    end

class \nodoc\ iso _TestDTLSHandshakeWithForgedRecords is UnitTest
  """
  A handshake completes if a forged record arrives before each encrypted one.
  """
  fun name(): String => "net/dtls/handshake_with_forged_records"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair.fresh(h)?
    var client_ready = false
    var server_ready = false
    var forged: USize = 0
    var rounds: USize = 0
    while not (client_ready and server_ready) and (rounds < 20) do
      rounds = rounds + 1
      (let s, let from_client) = _pieces(h, client, server)?
      (let c, let from_server) = _pieces(h, server, client)?
      server_ready = server_ready or s
      client_ready = client_ready or c
      forged = forged + from_client + from_server
    end
    h.assert_true(client_ready and server_ready, "the handshake didn't finish")
    h.assert_true(forged >= 2, "nothing was forged")
    client.dispose()
    server.dispose()

  fun _pieces(h: TestHelper, sender: DTLS, receiver: DTLS): (Bool, USize) ? =>
    """
    Whether the receiver is ready, and how many forged records it got.
    """
    var ready = false
    var forged: USize = 0
    while true do
      match \exhaustive\ sender.send()
      | let sent: Array[U8] iso =>
        let data: Array[U8] val = consume sent
        var from: USize = 0
        while from < data.size() do
          let record = data.trim(from, from + _DTLSRecord.size(data, from))
          if _is_encrypted(record)? then
            forged = forged + 1
            h.assert_false(
              receiver.receive(_forge(record)?) is SSLError,
              "a forged record ended the handshake")
          end
          if receiver.receive(record) is SSLReady then ready = true end
          from = from + record.size()
        end
      | None => break
      end
    end
    (ready, forged)

  fun _forge(record: Array[U8] val): Array[U8] iso^ ? =>
    let copy = record.clone()
    let last = copy.size() - 1
    copy(last)? = not copy(last)?

    // Give it another sequence number. LibreSSL ignores a second record with
    // the same one, even if it couldn't decrypt the first. In DTLS 1.3, the
    // sequence number is encrypted.
    if record(0)? < 0x20 then copy(10)? = copy(10)? + 9 end
    copy

  fun _is_encrypted(record: Array[U8] val): Bool ? =>
    // DTLS 1.3 has another kind of header for encrypted records. In DTLS 1.2,
    // they have an epoch that isn't 0.
    ((record(0)? >= 0x20) and (record(0)? < 0x40)) or (record(4)? != 0)

class \nodoc\ iso _TestDTLSBrokenHandshakeMessage is UnitTest
  """
  A handshake message that ends too early ends the session. LibreSSL reports no
  error for this one, and it can't go on after it: with the message after it,
  the program would crash.
  """
  fun name(): String => "net/dtls/broken_handshake_message"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair.fresh(h)?
    client.send()
    // Two records of the handshake in DTLS 1.2. The first one has a
    // HelloVerifyRequest and the second one a Certificate, each with one byte.
    let request: Array[U8] val =
      [ as U8: 22; 0xFE; 0xFD; 0; 0; 0; 0; 0; 0; 0; 1; 0; 13
        3; 0; 0; 1; 0; 0; 0; 0; 0; 0; 0; 1; 0xFE ]
    let certificate: Array[U8] val =
      [ as U8: 22; 0xFE; 0xFD; 0; 0; 0; 0; 0; 0; 0; 2; 0; 13
        11; 0; 0; 1; 0; 1; 0; 0; 0; 0; 0; 1; 0 ]
    h.assert_true(client.receive(request) is SSLError)
    h.assert_true(client.receive(certificate) is SSLError)
    client.dispose()
    server.dispose()

class \nodoc\ iso _TestDTLSMessageAfterTinyRecords is UnitTest
  """
  Many records without any data are ignored. The next message arrives.
  """
  fun name(): String => "net/dtls/message_after_tiny_records"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair(h)?
    // The header of a DTLS 1.3 record with a length of 0.
    server.receive("$\0\0\0" * 16_000)
    client.write("hello")?
    _TestDTLSTransfer(client, server)
    match server.read()
    | let data: Array[U8] iso =>
      h.assert_eq[String]("hello", String.from_iso_array(consume data))
    else
      h.fail("the message is missing")
    end
    client.dispose()
    server.dispose()

class \nodoc\ iso _TestDTLSHandshakeInPieces is UnitTest
  """
  A handshake completes if each record arrives alone, and twice. A message that
  the client sends as soon as it's ready arrives.
  """
  fun name(): String => "net/dtls/handshake_in_pieces"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair.fresh(h)?
    var client_ready = false
    var server_ready = false
    var rounds: USize = 0
    while not (client_ready and server_ready) and (rounds < 20) do
      rounds = rounds + 1
      server_ready = _pieces(client, server) or server_ready
      if _pieces(server, client) and not client_ready then
        client_ready = true
        client.write("hello")?
      end
    end
    h.assert_true(client_ready and server_ready, "the handshake didn't finish")

    _TestDTLSTransfer(client, server)
    match server.read()
    | let data: Array[U8] iso =>
      h.assert_eq[String]("hello", String.from_iso_array(consume data))
    else
      h.fail("the message is missing")
    end
    client.dispose()
    server.dispose()

  fun _pieces(sender: DTLS, receiver: DTLS): Bool =>
    var ready = false
    while true do
      match \exhaustive\ sender.send()
      | let sent: Array[U8] iso =>
        let data: Array[U8] val = consume sent
        var from: USize = 0
        while from < data.size() do
          let next = from + _DTLSRecord.size(data, from)
          if receiver.receive(data.trim(from, next)) is SSLReady then
            ready = true
          end
          receiver.receive(data.trim(from, next))
          from = next
        end
      | None => break
      end
    end
    ready

class \nodoc\ iso _TestDTLSMessageWithCloseNotify is UnitTest
  """
  A message that arrives together with the `close_notify` after it can be read.
  """
  fun name(): String => "net/dtls/message_with_close_notify"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair(h)?
    client.write("bye")?
    client.close()
    _TestDTLSTransfer(client, server)
    match server.read()
    | let data: Array[U8] iso =>
      h.assert_eq[String]("bye", String.from_iso_array(consume data))
    else
      h.fail("the message is missing")
    end
    h.assert_true(server.read() is SSLClosed, "the session isn't closed")
    h.assert_true(server.read() is SSLClosed, "it didn't stay closed")
    client.dispose()
    server.dispose()

class \nodoc\ iso _TestDTLSMessageAfterClose is UnitTest
  """
  A message that was on its way when this side closed can still be read.
  """
  fun name(): String => "net/dtls/message_after_close"

  fun apply(h: TestHelper) ? =>
    (let client, let server) = _TestDTLSSessionPair(h)?
    // With DTLS 1.3, the client now acknowledges what the server sent last.
    // That record comes before the message, and has no data to read.
    _TestDTLSTransfer(server, client)
    h.assert_true(client.read() is None)
    client.write("on its way")?
    server.close()
    _TestDTLSTransfer(client, server)
    match server.read()
    | let data: Array[U8] iso =>
      h.assert_eq[String]("on its way", String.from_iso_array(consume data))
    else
      h.fail("the message is missing")
    end
    h.assert_true(server.read() is SSLClosed, "the session isn't closed")
    client.dispose()
    server.dispose()
