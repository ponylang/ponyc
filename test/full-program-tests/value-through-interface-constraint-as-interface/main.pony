use @pony_exitcode[None](code: I32)

// The Q gets to I[R1, R2] through T, whose constraint J isn't in a provides
// list. The check goes through six pairs of types before it closes.
primitive P1
primitive P2
primitive P3
primitive R1
primitive R2

interface J
  fun f(): J
  fun o(): I32

interface I[X, Y]
  fun f(): I[Y, X]
  fun o(): I32

class Q[A, B, C]
  let _n: I32
  new create(n: I32) => _n = n
  fun f(): Q[B, C, A] => Q[B, C, A](_n + 1)
  fun o(): I32 => _n

primitive G
  fun g[T: J](t: T): I[R1, R2] => t

actor Main
  new create(env: Env) =>
    let i: I[R1, R2] = G.g[Q[P1, P2, P3]](Q[P1, P2, P3](1))
    @pony_exitcode(i.f().o())
