// C's _final calls G[String].g(). g's iftype branch calls ping() on an
// interface, which might send a message, and for G[String] the branch runs.
// Expects the error that _final can't send messages.
interface Pinger
  fun ping()

class Quiet is Pinger
  fun ping() => None

class G[A: Any val]
  new create() => None
  fun g(p: Pinger box) =>
    iftype A <: String then p.ping() end

class C
  let _p: Quiet = Quiet
  new create() => None
  fun _final() => G[String].g(_p)

actor Main
  new create(env: Env) =>
    C
    env.out.print("ok")
