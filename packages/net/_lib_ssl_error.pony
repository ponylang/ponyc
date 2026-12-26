primitive _LibSSLError
  fun apply(): Bool =>
    """
    Whether the call that just failed left an error of libssl on the thread's
    error queue. An error of libcrypto alone can be from a record that LibreSSL
    couldn't decrypt, and dropped.
    """
    (_ERRLibrary.of(@ERR_peek_error()) == _ERRLibrary.ssl()) or
      (_ERRLibrary.of(@ERR_peek_last_error()) == _ERRLibrary.ssl())
