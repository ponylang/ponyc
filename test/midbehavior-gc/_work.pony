trait \nodoc\ _Work
  fun count(kept: _Triple, n: U64, step: U64 = 1000): U64

  fun last(kept: _Triple, n: U64, step: U64 = 1000): (U64 | None)

  fun keep(
    n: U64,
    a: Array[U64] = Array[U64],
    b: Array[U64] = Array[U64])
    : Bool
