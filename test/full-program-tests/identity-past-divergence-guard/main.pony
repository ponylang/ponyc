// The recursion-divergence guard stops the check of Q[P1] <: I, because Q.f's
// result wraps its type argument in another W at each level. Q[P1] is a
// subtype of I and of (I | J) through A, so q, i and u can be the same
// object, and `is` must compare them.
primitive P1
class W[X]

interface I
  fun f(): I
  fun o(): U32

interface J
  fun z(): None
  fun o(): U32

trait A
  fun f(): A
  fun o(): U32

class Q[X] is A
  let _n: U32
  new create(n: U32) => _n = n
  fun f(): Q[W[X]] => Q[W[X]](_n + 1)
  fun o(): U32 => _n

actor Main
  new create(env: Env) =>
    let q = Q[P1](1)
    let a: A = q
    let i: I = a
    let u: (I | J) = a
    let b: A = Q[P1](2)
    let other: I = b

    if (q is i) and (i is q) and (q is u) and (u is q) and not (q is other)
    then
      env.exitcode(1)
    else
      env.err.print("q is i: " + (q is i).string())
    end
