// The recursion-divergence guard stops Q[P1] <: (I & J) and Q[P1] <: (I2 & J).
// Q[P1] is a subtype of both, but no type that it provides is: f comes from A,
// and p from Q's own methods. The compiler still has to give Q the methods that
// the calls through x and y use.
primitive P1
class W[X]

interface I
  fun f(): I
  fun o(): U32

interface J
  fun p(): U32

interface I2
  fun f(): I
  fun p(): U32

trait A
  fun f(): A
  fun o(): U32

trait T[X] is A
  fun f(): (T[W[X]] & J)
  fun o(): U32

class Q[X] is T[X]
  let _n: U32
  new create(n: U32) => _n = n
  fun f(): (T[W[X]] & J) => Q[W[X]](_n + 1)
  fun o(): U32 => _n
  fun p(): U32 => _n * 2

actor Main
  new create(env: Env) =>
    (let o, let p, let p2) = call[Q[P1]](Q[P1](7))

    if (o == 7) and (p == 14) and (p2 == 14) then
      env.exitcode(1)
    else
      env.err.print(o.string() + " " + p.string() + " " + p2.string())
    end

  fun call[B: (A & J)](b: B): (U32, U32, U32) =>
    let x: (I box & J box) = b
    let y: (I2 box & J box) = b
    (x.o(), x.p(), y.p())
