use "pony_test"

class \nodoc\ _AsyncRoundTrip is Property[Array[U8]]
  let _reader: _DecimalReader = _DecimalReader

  fun name(): String => "async/round_trip"

  fun gen(): Generator[Array[U8]] =>
    Generators.seq_of[U8, Array[U8]](Generators.u8(), 2, 6)

  fun ref property(values: Array[U8], h: PropertyHelper) =>
    h.long_test(5_000_000_000)
    for value in values.values() do
      h.expect_action("round trip")
      _reader.check(value, value.string(), h)
    end

actor \nodoc\ _DecimalReader
  be check(value: U8, decimal: String, h: PropertyHelper) =>
    try
      if h.assert_eq[U8](value, decimal.u8()?) then
        h.complete_action("round trip")
        return
      end
    else
      h.log("Cannot read " + decimal + " as a U8")
    end
    h.fail_action("round trip")
