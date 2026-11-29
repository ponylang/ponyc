// G[A]'s g() has a default argument that calls A.f() in a branch that runs
// only when A has f(). P2 has no f(), so that branch can't run for a call on
// G[P2]. Expects 1 and no error. No trait is involved.
interface val Mk
  new val create()

interface val HasF
  new val create()
  fun f(): U8 ?

primitive P2

class G[A: Mk val]
  fun g(x: U8 = iftype A <: HasF then try A.f()? else 0 end else 1 end): U8 =>
    x

actor Main
  new create(env: Env) =>
    env.out.print(G[P2].g().string())
