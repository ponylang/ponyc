// A default argument can use its own method where that needs no default
// argument: a match supplies the argument of `eq`, and `addressof` doesn't call
// the method.
use @memcmp[I32](a: Pointer[None] tag, b: Pointer[None] tag, n: USize)

class D
  let n: U8

  new create(n': U8 = 0) =>
    n = n'

  fun eq(that: D box = match D(1) | D(2) => D(5) else D(6) end): Bool =>
    that.n == 6

primitive P
  fun @f(x: I32 = @memcmp(addressof P.f, addressof P.f, 0)): I32 =>
    x + 1

actor Main
  new create(env: Env) =>
    env.out.print("match " + D.eq().string())
    env.out.print("addressof " + P.f().string())
