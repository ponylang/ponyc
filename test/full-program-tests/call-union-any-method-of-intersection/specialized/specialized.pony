interface Specialization[X: Any val]
  fun box f[A: Any val](x: U8 = 1): U8 iftype X <: U8
  fun box f[A: Any val](x: U8 = _Private.seven()): (U8 | None)
  fun box two() => None

primitive _Private
  fun seven(): U8 => 7
