use "pony_test"

class \nodoc\ iso _TestRuntimeBackendSendvOffsetPastEnd is UnitTest
  """
  `sendv` raises when `first_buffer_byte_offset` is past the end of the
  first buffer's bytes, even when the offset is still inside the buffer's
  allocation. It raises before any system call, so no socket is needed. If
  `sendv` stops raising, `pony_os_sendv` reads the socket from the null
  event, and the test binary crashes with a segfault instead of failing.
  """
  fun name(): String => "net/RuntimeBackendSendvOffsetPastEnd"

  fun apply(h: TestHelper) =>
    // 3 bytes in an allocation of at least 17, so offset 4 is inside the
    // allocation but past the bytes.
    let spare: String val = recover val String(16) .> append("abc") end
    h.assert_true(spare.space() > 4)
    let data: Array[ByteSeq] val = [spare]
    try
      RuntimeBackend.sendv(AsioEvent.none(), data, 0, 1, 4)?
      h.fail("sendv didn't raise for an offset past the end of the bytes")
    end
