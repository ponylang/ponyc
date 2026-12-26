primitive _DTLSReadFailure
  fun apply(code: I32, r: I32, peer_ended: Bool, dropped: Bool)
    : (None | SSLClosed | SSLError)
  =>
    """
    What it means for a session that `SSL_read` or `SSL_peek` returned `r`,
    which isn't positive, and `SSL_get_error` returned `code`. `dropped` is
    whether the call may only have dropped a damaged record although `r` is
    negative. `None` means that there is nothing to read now.
    """
    match code
    | _SSLErrorCode.want_read() => None
    | _SSLErrorCode.zero_return() => SSLClosed
    | _SSLErrorCode.ssl() | _SSLErrorCode.syscall() =>
      // With 0, the library read a record that had no data for the application,
      // or dropped one that was damaged. If the peer ended the session, or if
      // something failed on this side, the session is over.
      if ((r == 0) or dropped) and not peer_ended then None else SSLError end
    else
      _Unreachable()
      None
    end
