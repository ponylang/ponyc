use @widen_with_struct_i8[I32](s: OtherWhole \by_value\, value: U8)
use @widen_with_struct_u8[I32](s: OtherWhole \by_value\, value: U8)
use @narrow_with_struct_i8[U8](s: OtherWhole \by_value\, value: I32)
use @narrow_with_struct_u8[U8](s: OtherWhole \by_value\, value: I32)

struct OtherWhole
  var value: I32 = 0

primitive Other
  fun widen_i8(value: U8): I32 =>
    @widen_with_struct_i8(OtherWhole, value)

  fun widen_u8(value: U8): I32 =>
    @widen_with_struct_u8(OtherWhole, value)

  fun narrow_i8(value: I32): U8 =>
    @narrow_with_struct_i8(OtherWhole, value)

  fun narrow_u8(value: I32): U8 =>
    @narrow_with_struct_u8(OtherWhole, value)
