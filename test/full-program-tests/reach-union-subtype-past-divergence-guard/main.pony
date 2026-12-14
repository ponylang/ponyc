// The recursion-divergence guard stops Q[P1] <: I, and Q[P1] <: J fails,
// because Q has no z. Q[P1] is a subtype of the union through A, and calls
// through the union must run Q's methods. K is the union's other subtype: if
// the compiler leaves Q[P1] out of the union, the call through x can run K's
// o.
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

class K
  fun z(): None => None
  fun o(): U32 => 99

actor Main
  new create(env: Env) =>
    let a: A = Q[P1](7)
    let x: (I | J) = a
    let k: (I | J) = K

    if (x.o() == 7) and (k.o() == 99) then
      env.exitcode(1)
    else
      env.err.print("x=" + x.o().string() + " k=" + k.o().string())
    end
