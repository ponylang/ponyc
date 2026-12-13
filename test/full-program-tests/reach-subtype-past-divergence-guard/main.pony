// The direct check of Q[P1] <: I stops at the recursion-divergence guard,
// because Q.f's result wraps its type argument in another W at each level.
// Q[P1] is a subtype of I through A, and the program relies on that both for
// calls through I and for a match on I.
primitive P1
class W[X]

interface I
  fun f(): I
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
    let a: A = Q[P1](7)
    let i: I = a
    let any: Any ref = Q[P1](8)
    let matched =
      match any
      | let j: I => j.o()
      else 0
      end

    if (i.o() == 7) and (matched == 8) then
      env.exitcode(1)
    else
      env.err.print("o=" + i.o().string() + " matched=" + matched.string())
    end
