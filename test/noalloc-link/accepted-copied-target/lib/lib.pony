class Counted
  let n: U64

  new create(n': U64) =>
    n = n'

primitive Triple
  fun \noalloc\ apply(x: U64): U64 =>
    let counted = Counted(x)
    counted.n * 3
