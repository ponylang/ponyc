// C's _final calls G[U8].g(). g's iftype branch calls ping() on an interface,
// which might send a message, but for G[U8] the branch can't run. Expects the
// program to compile and print "ok".
interface Pinger
  fun ping()

class Quiet is Pinger
  fun ping() => None

class G[A: Any val]
  new create() => None
  fun g(p: Pinger box) =>
    iftype A <: String then p.ping() end

actor C
  let _p: Quiet = Quiet
  new create() => None
  fun _final() => G[U8].g(_p)

actor Main
  new create(env: Env) =>
    C
    env.out.print("ok")
