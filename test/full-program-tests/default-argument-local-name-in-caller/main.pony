// Each default argument declares a local named y. The caller also has a local
// named y, and that y must keep its value after the call. The program exits
// with the number of values that come out wrong.
primitive P
  fun seq(x: U64 = (let y = U64(3); y + 1)): U64 => x
  fun cond(c: Bool, x: U64 = if true then let y = U64(5); y + 1 else 0 end):
    U64 => x
  fun vr(x: U64 = (var y = U64(1); y = y + 6; y)): U64 => x
  fun mat(x: U64 = match U64(3) | let y: U64 => y + 2 end): U64 => x
  fun nested(x: U64 = (let y = U64(10); P.seq() + y)): U64 => x

actor Main
  var _wrong: I32 = 0

  new create(env: Env) =>
    let y: U64 = 100
    check(P.seq(), 4)
    check(y, 100)
    check(P.cond(true), 6)
    check(y, 100)
    check(P.seq() + P.seq(), 8)
    check(y, 100)
    check(P.vr(), 7)
    check(y, 100)
    check(P.mat(), 5)
    check(y, 100)
    check(P.nested(), 14)
    check(y, 100)
    typed()
    env.exitcode(_wrong)

  fun ref typed() =>
    // The caller's y has a different type from the default's y.
    let y = Array[U64].init(42, 8)
    check(P.seq(), 4)
    check(y.size().u64(), 8)

  fun ref check(got: U64, expected: U64) =>
    if got != expected then _wrong = _wrong + 1 end
