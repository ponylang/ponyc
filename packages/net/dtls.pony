use "collections"

class DTLS
  """
  A DTLS session manages handshakes, encryption and decryption. It is not tied
  to any transport layer.

  DTLS is the datagram variant of TLS. It provides the same authentication and
  encryption guarantees over unreliable transports like UDP. This type is
  separate from `SSL` because DTLS and TLS sessions are not interchangeable:
  a TLS context cannot create a DTLS session and vice versa.
  """
  let _hostname: String
  let _verify: Bool
  // Nothing reads this. `SSL_new` takes a reference on the `SSL_CTX`, so the
  // `SSL_CTX` outlives a `DTLSContext` the caller drops while this session is
  // alive. Holding the context here keeps it, and the ALPN resolver it handed
  // to OpenSSL, alive for as long as the session can drive a handshake.
  let _context: DTLSContext
  var _ssl: Pointer[_SSL] = Pointer[_SSL]
  var _input: Pointer[_BIO] tag = Pointer[_BIO]
  var _output: Pointer[_BIO] tag = Pointer[_BIO]
  var _state: _DTLSSessionState = _DTLSHandshaking
  var _read_buf: Array[U8] iso = []
  // What was received and isn't in `_input` yet, and where the next record
  // starts in the first of these. OpenSSL takes what is in `_input` for one
  // datagram. If that doesn't fit in its buffer, it goes on in the middle of a
  // record. So `_input` never has more than one record.
  embed _received: List[Array[U8] val] = List[Array[U8] val]
  var _next_record: USize = 0

  new _create(
    context: DTLSContext val,
    server: Bool,
    verify: Bool,
    hostname: String = "")
    ?
  =>
    """
    Create a client or server DTLS session from a context.
    """
    let ctx = context._ssl_ctx()
    if ctx.is_null() then error end
    _context = context
    _hostname = hostname
    _verify = verify

    _ssl = @SSL_new(ctx)
    if _ssl.is_null() then error end

    let mode = if verify then I32(3) else I32(0) end
    @SSL_set_verify(_ssl, mode, Pointer[None])

    // `_final` doesn't run after this constructor raises an error, so each
    // error below frees what the constructor has allocated.
    _input = @BIO_new(@BIO_s_mem())
    if _input.is_null() then
      @SSL_free(_ssl)
      error
    end

    _output = @BIO_new(@BIO_s_mem())
    if _output.is_null() then
      // `SSL_set_bio` below is what hands the BIOs to the session, and it has
      // not run, so `SSL_free` doesn't free `_input`.
      @BIO_free(_input)
      @SSL_free(_ssl)
      error
    end

    @SSL_set_bio(_ssl, _input, _output)

    if
      (_hostname.size() > 0) and
        not DNS.is_ip4(_hostname) and
        not DNS.is_ip6(_hostname)
    then
      // SSL_set_tlsext_host_name
      @SSL_ctrl(_ssl, 55, 0, _hostname.cstring())
    end

    if server then
      @SSL_set_accept_state(_ssl)
    else
      @SSL_set_connect_state(_ssl)
      _kick_handshake()
    end

  fun box alpn_selected(): (ALPNProtocolName | None) =>
    """
    The protocol identifier negotiated via ALPN, or `None` when no protocol
    has been selected.
    """
    _state.alpn_selected(this)

  fun ref close() =>
    """
    Send `close_notify` to the peer, initiating an orderly shutdown.
    After calling this, drain `send` to deliver the encrypted `close_notify`
    bytes to the transport.
    """
    _state.close(this)

  fun ref read(expect: USize = 0): SSLReadResult =>
    """
    Returns unencrypted bytes to be passed to the application, `None` when
    no data is available yet, `SSLClosed` when the peer sent `close_notify`,
    or `SSLError` on a protocol or I/O error.

    When `expect` is zero, the bytes are one message, as the peer wrote it. Call
    `read` until it returns something else, because one call of `receive` can
    bring more than one message.

    When `expect` is non-zero, buffers internally until at least `expect`
    bytes are available, then returns everything it holds. That ignores where
    messages end. A later `read` without `expect` starts with what is still
    buffered.
    """
    _state.read(this, expect)

  fun ref write(data: ByteSeq) ? =>
    """
    Encrypt application data for sending, as one message. Raises an error when
    the session is not ready for application data, when `data` has more than
    16,384 bytes, or when encryption fails.

    A message that is too long doesn't change the session.
    """
    _state.write(this, data)?

  fun ref receive(data: ByteSeq): SSLReceiveResult =>
    """
    Feed encrypted data from the transport into the session.

    Returns what happened: `SSLAccepted` when data was accepted with nothing
    else to report, `SSLReady` when the handshake completed, `SSLAuthFail`
    when the peer's certificate was rejected, `SSLError` on failure, or
    `InvalidOperation` when the session is no longer operational.
    """
    _state.receive(this, data)

  fun ref send(): (Array[U8] iso^ | None) =>
    """
    Returns encrypted bytes to be passed to the destination, or `None` when
    there is nothing to send. The bytes can be more than one record, for example
    after several writes.
    """
    _state.send(this)

  fun ref dispose() =>
    """
    Dispose of the session.
    """
    _state.dispose(this)

  fun _final() =>
    if not _ssl.is_null() then
      @SSL_free(_ssl)
    end

  fun ref _set_state(new_state: _DTLSSessionState) =>
    _state = new_state

  fun ref _fail(failed: _DTLSFailedState) =>
    """
    The session can't continue. Nothing reads what is left.
    """
    _state = failed
    _drop_received()

  fun ref _drop_received() =>
    _received.clear()
    _next_record = 0

  fun ref _drain_read_buf(expect: USize): (Array[U8] iso^ | None) =>
    if (expect > 0) and (_read_buf.size() >= expect) then
      return _read_buf = []
    end
    None

  fun ref _do_receive(data: ByteSeq) =>
    """
    Keep `data` until the session has read what came before it.
    """
    let bytes =
      match \exhaustive\ data
      | let array: Array[U8] val => array
      | let string: String => string.array()
      end
    if bytes.size() > 0 then _received.push(bytes) end

  fun ref _feed_record(): Bool =>
    """
    Give the session the next record that waits, if it has read everything that
    it got before. Returns whether it did.
    """
    if @BIO_ctrl_pending(_input) > 0 then return false end
    try
      let bytes = _received(0)?
      let size = _DTLSRecord.size(bytes, _next_record)
      @BIO_write(_input, bytes.cpointer_at(_next_record)?, size.i32())
      _next_record = _next_record + size
      if _next_record >= bytes.size() then
        _received.shift()?
        _next_record = 0
      end
      true
    else
      false
    end

  fun ref _kick_handshake(): SSLReceiveResult =>
    """
    Continue the handshake with all records that wait.
    """
    var result = _handshake_step()
    while (result is SSLAccepted) and _feed_record() do
      result = _handshake_step()
    end
    result

  fun ref _handshake_step(): SSLReceiveResult =>
    @ERR_clear_error()
    let r = @SSL_do_handshake(_ssl)

    if r > 0 then
      _verify_hostname()
    else
      ifdef "libressl" then
        // LibreSSL drops a record that it can't decrypt and waits for the next
        // one, but libcrypto's error stays on the queue. SSL_get_error would
        // report that. A real failure is still one without it.
        if not _LibSSLError() then @ERR_clear_error() end
      end

      match @SSL_get_error(_ssl, r)
      | _SSLErrorCode.ssl() | _SSLErrorCode.syscall() =>
        if _peer_auth_failed() then
          _fail(_DTLSAuthFailed)
          SSLAuthFail
        else
          _fail(_DTLSErrored)
          SSLError
        end
      | _SSLErrorCode.zero_return() =>
        _fail(_DTLSErrored)
        SSLError
      | _SSLErrorCode.want_read() =>
        SSLAccepted
      else
        _Unreachable()
        SSLError
      end
    end

  fun ref _do_read(expect: USize): SSLReadResult =>
    """
    Read from what the session has, and then from the records that wait.
    """
    while true do
      match \exhaustive\ _read_step(expect)
      | let data: Array[U8] iso => return consume data
      | None => if not _feed_record() then return None end
      | let other: (SSLClosed | SSLError | InvalidOperation) => return other
      end
    end
    _Unreachable()
    None

  fun ref _read_step(expect: USize): SSLReadResult =>
    let offset = _read_buf.size()

    if (expect > 0) and (offset >= expect) then
      return _read_buf = []
    end

    var pending = @SSL_pending(_ssl).usize()

    if (expect == 0) and (pending == 0) then
      // Decrypt the next message without taking it. Then its size is known, and
      // the read below gets all of it and nothing else.
      let peeked = _fill_read_buf(1 where peek = true)
      if peeked <= 0 then return _read_failed(peeked) end
      pending = @SSL_pending(_ssl).usize()
    end

    let len =
      if expect == 0 then
        pending
      elseif pending > 0 then
        (expect - offset).min(pending)
      else
        expect - offset
      end

    let r = _fill_read_buf(len.min(I32.max_value().usize()))
    if r <= 0 then return _read_failed(r) end

    let ready =
      if expect == 0 then
        _read_buf.size() > 0
      else
        _read_buf.size() == expect
      end

    if ready then
      _read_buf = []
    else
      ifdef "openssl_1.1.x" or "openssl_3.0.x" or "openssl_4.0.x" then
        if @BIO_ctrl_pending(_input) > 0 then
          _read_step(expect)
        elseif @SSL_has_pending(_ssl) == 1 then
          _read_step(expect)
        end
      elseif "libressl" then
        if @BIO_ctrl_pending(_input) > 0 then
          _read_step(expect)
        end
      else
        compile_error "You must select an SSL version to use."
      end
    end

  fun ref _fill_read_buf(len: USize, peek: Bool = false): I32 =>
    """
    Read up to `len` bytes to the end of `_read_buf`, or, with `peek`, only
    check that there are some. Returns what OpenSSL returned.
    """
    let offset = _read_buf.size()
    _read_buf.undefined(offset + len)
    @ERR_clear_error()
    let ptr =
      try
        _read_buf.cpointer_at(offset)?
      else
        _InvariantViolation()
        return -1
      end
    let r =
      if peek then
        @SSL_peek(_ssl, ptr, len.i32())
      else
        @SSL_read(_ssl, ptr, len.i32())
      end
    let filled = if (r > 0) and not peek then r.usize() else 0 end
    _read_buf.truncate(offset + filled)
    r

  fun ref _read_failed(r: I32): SSLReadResult =>
    """
    The result of a read for which OpenSSL returned `r`, which isn't positive.
    """
    // SSL_RECEIVED_SHUTDOWN: the peer sent `close_notify` or an alert that ends
    // the session.
    let peer_ended = (@SSL_get_shutdown(_ssl) and 2) != 0
    let code = @SSL_get_error(_ssl, r)

    match \exhaustive\ _DTLSReadFailure(code, r, peer_ended, _dropped_record())
    | None => None
    | SSLClosed =>
      _state = _DTLSClosing
      _drop_received()
      if _read_buf.size() > 0 then _read_buf = [] else SSLClosed end
    | SSLError =>
      _fail(_DTLSErrored)
      SSLError
    end

  fun ref _dropped_record(): Bool =>
    """
    Whether a read that failed only dropped a damaged record. LibreSSL then goes
    on with the type of the record before it. If that was the last one of the
    handshake, it takes the dropped record for an empty handshake message.

    A read can also fail without an error of libssl if a handshake message is
    broken. LibreSSL keeps that message, so the next read doesn't take the next
    record, and that ends the session. A new handshake can fail in more ways.
    """
    ifdef "libressl" then
      let ssl_st_ok: I32 = 3
      (not _LibSSLError()) and (@BIO_ctrl_pending(_input) == 0) and
        (@SSL_state(_ssl) == ssl_st_ok)
    else
      false
    end

  fun ref _do_write(data: ByteSeq) ? =>
    let total = data.size()
    // The most that a record can hold. OpenSSL refuses a longer message too,
    // but with the same kind of error as for a session that is broken.
    if total > 16384 then error end

    if total > 0 then
      let max_chunk = I32.max_value().usize()
      var offset: USize = 0
      while offset < total do
        let chunk = (total - offset).min(max_chunk)
        @ERR_clear_error()
        let ptr =
          try data.cpointer_at(offset)? else _InvariantViolation(); return end
        let r = @SSL_write(_ssl, ptr, chunk.i32())
        if r <= 0 then
          match @SSL_get_error(_ssl, r)
          | _SSLErrorCode.ssl()
          | _SSLErrorCode.syscall() =>
            _fail(_DTLSErrored)
          | _SSLErrorCode.zero_return() =>
            _state = _DTLSClosing
          | _SSLErrorCode.want_read() =>
            None
          else
            _Unreachable()
          end
          error
        end
        offset = offset + chunk
      end
    end

  fun ref _do_close_notify() =>
    @ERR_clear_error()
    let r = @SSL_shutdown(_ssl)
    if r < 0 then
      let err = @SSL_get_error(_ssl, r)
      if (err == _SSLErrorCode.ssl()) or (err == _SSLErrorCode.syscall()) then
        _fail(_DTLSErrored)
        return
      else
        _Unreachable()
      end
    end
    _state = _DTLSClosed

  fun ref _do_send(): (Array[U8] iso^ | None) =>
    let pending = @BIO_ctrl_pending(_output)
    if pending == 0 then return None end

    let len = pending.min(I32.max_value().usize())
    let buf = recover Array[U8] .> undefined(len) end
    let r = @BIO_read(_output, buf.cpointer(), len.i32())
    if r <= 0 then return None end
    buf.truncate(r.usize())
    buf

  fun box _do_alpn_selected(): (ALPNProtocolName | None) =>
    var ptr: Pointer[U8] iso = recover Pointer[U8] end
    var len = U32(0)
    ifdef
      "openssl_1.1.x" or "openssl_3.0.x" or "openssl_4.0.x" or "libressl"
    then
      @SSL_get0_alpn_selected(_ssl, addressof ptr, addressof len)
    else
      compile_error "You must select an SSL version to use."
    end

    if ptr.is_null() then None
    else
      recover val String.copy_cpointer(consume ptr, USize.from[U32](len)) end
    end

  fun ref _do_dispose() =>
    _drop_received()
    if not _ssl.is_null() then
      @SSL_free(_ssl)
      _ssl = Pointer[_SSL]
      _input = Pointer[_BIO]
      _output = Pointer[_BIO]
    end

  fun ref _peer_auth_failed(): Bool =>
    """
    Whether the handshake failure the caller just got from `SSL_do_handshake`
    was this session rejecting its peer's certificate.

    True for a chain that did not verify, for a peer that sent no certificate
    when one was required, and for a peer that presented a certificate but
    could not prove it holds the matching key. False for a peer whose
    certificate would not parse: the failure happens before chain verification,
    so it is not distinguishable from one that had nothing to do with a
    certificate.

    Called for both `SSL_ERROR_SSL` and `SSL_ERROR_SYSCALL`. A callback that
    runs inside `SSL_do_handshake` can push an entry onto the thread's error
    queue, changing `SSL_get_error` from one to the other without changing what
    actually failed. Routing both through this method keeps the reported state
    consistent.

    Callers must have checked that `_ssl` is not null, and must arrive with the
    thread's error queue as `SSL_do_handshake` left it. A peer that sent no
    certificate leaves its reason only on that queue, so an OpenSSL call that
    clears the queue in between loses it and this returns false.
    """
    if not _verify then return false end

    if @SSL_get_verify_result(_ssl) != _X509VerifyResult.ok() then
      return true
    end

    var code = @ERR_get_error()
    while code != 0 do
      if
        (_ERRLibrary.of(code) == _ERRLibrary.ssl()) and
          (_ERRReason.of(code) ==
            _ERRReason.peer_did_not_return_a_certificate())
      then
        return true
      end
      code = @ERR_get_error()
    end

    let cert =
      ifdef "openssl_3.0.x" or "openssl_4.0.x" then
        @SSL_get1_peer_certificate(_ssl)
      elseif "openssl_1.1.x" or "libressl" then
        @SSL_get_peer_certificate(_ssl)
      else
        compile_error "You must select an SSL version to use."
      end

    if not cert.is_null() then
      @X509_free(cert)
      return true
    end

    false

  fun ref _verify_hostname(): SSLReceiveResult =>
    if _verify and (_hostname.size() > 0) then
      let cert =
        ifdef "openssl_3.0.x" or "openssl_4.0.x" then
          @SSL_get1_peer_certificate(_ssl)
        elseif "openssl_1.1.x" or "libressl" then
          @SSL_get_peer_certificate(_ssl)
        else
          compile_error "You must select an SSL version to use."
        end
      let ok = X509.valid_for_host(cert, _hostname)

      if not cert.is_null() then
        @X509_free(cert)
      end

      if not ok then
        _fail(_DTLSAuthFailed)
        return SSLAuthFail
      end
    end

    _state = _DTLSReady
    SSLReady

  fun ref _restore_closed_unless_errored(closed: _DTLSClosed) =>
    match _state
    | let _: _DTLSErrored => None
    else _state = closed
    end
