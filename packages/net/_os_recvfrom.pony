use @pony_os_recvfrom[U8](event: AsioEventID,
  buffer: Pointer[U8] tag,
  size: USize,
  from: NetAddress tag,
  count_out: Pointer[USize])

primitive _OSRecvfrom
  """
  Reads one datagram into `buffer`. Reads at most `buffer.size()` bytes and
  returns the buffer truncated to the bytes received, or empty when no
  datagram was received.
  """
  fun apply(event: AsioEventID, buffer: Array[U8] iso)
    : (SocketResult, NetAddress iso^, Array[U8] iso^)
  =>
    var count: USize = 0
    let from = recover iso NetAddress end
    let result =
      SocketResultDecoder(
        @pony_os_recvfrom(
          event,
          buffer.cpointer(),
          buffer.size(),
          from,
          addressof count))
    match result
    | SocketResultOk => buffer.truncate(count)
    else
      buffer.clear()
    end
    (result, consume from, consume buffer)
