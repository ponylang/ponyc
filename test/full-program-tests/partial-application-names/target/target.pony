primitive Target
  fun three(a: U64, bB: U64, c: U64): U64 =>
    (a * 100) + (bB * 10) + c

  fun apply_first(apply: U64, bB: U64 = 7): U64 =>
    (apply * 10) + bB

  fun @bare(a: U64, bB: U64): U64 =>
    (a * 10) + bB

class val Built
  let a: U64

  new val create(bB: U64) =>
    a = bB
