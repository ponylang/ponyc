// The object that has the eq isn't known where the match is.
interface val SameAs
  fun eq(that: C box): Bool

class val C
  let n: U8
  new val create(n': U8) => n = n'
  fun eq(that: C box, add: U8 = 1): Bool => n == (that.n + add)

primitive P
  fun v(p: SameAs, c: C): String =>
    match c
    | p => "yes"
    else "no"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.v(C(3), C(2)) + P.v(C(2), C(2)))
