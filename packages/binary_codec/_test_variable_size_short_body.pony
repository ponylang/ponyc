use "pony_test"

class \nodoc\ iso _TestVariableSizeShortBody is UnitTest
  """
  If the body codec needs more bytes than the size field says, the data is
  malformed. That's also the case if more data follows.
  """
  fun name(): String => "binary_codec/VariableSize/short_body"

  fun apply(h: TestHelper) =>
    let flat = VariableSize[U32, U8](U8Codec, U32BE)
    _check[U32](h, "nothing follows", flat, [2; 0; 0])
    _check[U32](h, "more follows", flat, [2; 0; 0; 0; 7; 0; 0])
    _check[U32](h, "no body", flat, [0; 0; 0; 0; 7])

    let nested =
      VariableSize[U32, U8](U8Codec, VariableSize[U32, U8](U8Codec, U32BE))
    _check[U32](h, "nested", nested, [3; 4; 0; 0; 0; 7])

  fun _check[A: Any val](
    h: TestHelper,
    case: String,
    codec: Codec[A],
    data: Array[U8] val)
  =>
    match \exhaustive\ codec.decode(data, 0)
    | (let _: A, _) => h.fail(case + ": decoded")
    | InsufficientData => h.fail(case + ": InsufficientData")
    | let e: MalformedData => h.assert_eq[USize](8, e.bit_offset(), case)
    end

class \nodoc\ iso _TestVariableSizeShortBodyFrames is UnitTest
  """
  A frame whose size is too small for its body is an error. Frames that arrive
  later are decoded.
  """
  fun name(): String => "binary_codec/VariableSize/short_body_frames"

  fun apply(h: TestHelper) =>
    let decoder =
      FrameDecoder[U32](VariableSize[U32, U8](U8Codec, U32BE))
    let notify: _TestShortBodyNotify ref = _TestShortBodyNotify

    decoder.received(recover [2; 0; 0] end, notify)
    h.assert_eq[USize](1, notify.errors)
    h.assert_array_eq[U32]([], notify.frames)

    decoder.received(recover [4; 0; 0; 0; 7] end, notify)
    h.assert_eq[USize](1, notify.errors)
    h.assert_array_eq[U32]([7], notify.frames)

class \nodoc\ _TestShortBodyNotify is FrameNotify[U32]
  embed frames: Array[U32] = Array[U32]
  var errors: USize = 0

  fun ref frame_received(value: U32) =>
    frames.push(value)

  fun ref frame_error(err: MalformedData) =>
    errors = errors + 1
