use "pony_test"

class \nodoc\ iso _TestRuntimeBackendSendvRangePastEnd is UnitTest
  """
  `sendv` raises when `from` and `count` reach past the end of `data`,
  including when `from + count` is too large for a `USize`. It raises before
  any system call, so no socket is needed. If `sendv` stops raising, the test
  fails or the test binary exits.
  """
  fun name(): String => "net/RuntimeBackendSendvRangePastEnd"

  fun apply(h: TestHelper) =>
    let tcp = RuntimeBackend(TCPBackendAuth(h.env.root))
    let data: Array[ByteSeq] val = ["ab"; "cd"]

    try
      tcp.sendv(AsioEvent.none(), data, USize.max_value(), 1)?
      h.fail("sendv didn't raise for from = USize.max_value(), count = 1")
    end

    try
      tcp.sendv(AsioEvent.none(), data, 3, 0)?
      h.fail("sendv didn't raise for from past the end, count = 0")
    end

    try
      tcp.sendv(AsioEvent.none(), data, 1, 2)?
      h.fail("sendv didn't raise for from = 1, count = 2")
    end

    try
      tcp.sendv(AsioEvent.none(), data, 1, USize.max_value())?
      h.fail("sendv didn't raise for from = 1, count = USize.max_value()")
    end

    try
      tcp.sendv(AsioEvent.none(), data, 2, USize.max_value() - 1)?
      h.fail("sendv didn't raise for from = 2, count = USize.max_value() - 1")
    end
