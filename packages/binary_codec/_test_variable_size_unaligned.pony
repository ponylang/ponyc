use "pony_test"

class \nodoc\ iso _TestVariableSizeUnalignedMany is UnitTest
  """
  A body of elements that are smaller than a byte ends where its size says, also
  if that's in the middle of a byte.
  """
  fun name(): String => "binary_codec/VariableSize/unaligned_many"

  fun apply(h: TestHelper) =>
    for before in [as U8: 0; 1; 2; 3; 4; 5; 6; 7].values() do
      for size in [as USize: 0; 1; 2; 5].values() do
        _check(h, before, size)
      end
    end

  fun _check(h: TestHelper, before: U8, size: USize) =>
    let case: String =
      before.string() + " bits before " + size.string() + " bytes"
    let codec =
      Seq3[U8, Array[U8] val, U8](
        BitsU8(before),
        VariableSize[Array[U8] val, U8](U8Codec, Many[U8](BitsU8(4))),
        BitsU8(8 - before))
    let digits: Array[U8] val =
      recover
        let digits' = Array[U8]
        var i: USize = 0
        while i < (size * 2) do
          digits'.push((i + 1).u8())
          i = i + 1
        end
        digits'
      end

    match \exhaustive\ codec.encode((0, digits, 1))
    | let data: Array[U8] val =>
      match \exhaustive\ codec.decode(data, 0)
      | ((let _: U8, let digits': Array[U8] val, let last: U8), let bits: USize)
      =>
        h.assert_array_eq[U8](digits, digits', case)
        h.assert_eq[U8](1, last, case)
        h.assert_eq[USize](data.size() * 8, bits, case)
      | InsufficientData => h.fail(case + ": InsufficientData")
      | let e: MalformedData => h.fail(case + ": " + e.string())
      end
    | let e: EncodeError => h.fail(case + ": " + e.string())
    end

class \nodoc\ iso _TestVariableSizeUnalignedErrorOffset is UnitTest
  """
  The offset of an error in the body counts from the start of the data, wherever
  the body starts.
  """
  fun name(): String => "binary_codec/VariableSize/unaligned_error_offset"

  fun apply(h: TestHelper) =>
    // The body is a byte that can have any value, and then one that has to be
    // 0xFF. In the data, it's 1.
    let sized =
      VariableSize[U8, U8](
        U8Codec,
        ThenConst[U8](U8Codec, Literal([0xFF])))
    _check[U8](h, sized, [2; 1; 1], 16)
    _check[(U8, U8)](
      h,
      Seq2[U8, U8](BitsU8(4), sized),
      [0x00; 0x20; 0x10; 0x10],
      20)

  fun _check[A: Any val](
    h: TestHelper,
    codec: Codec[A],
    data: Array[U8] val,
    offset: USize)
  =>
    match \exhaustive\ codec.decode(data, 0)
    | (let _: A, _) => h.fail("decoded")
    | InsufficientData => h.fail("InsufficientData")
    | let e: MalformedData => h.assert_eq[USize](offset, e.bit_offset())
    end
