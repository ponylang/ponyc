// C's _final calls g(), which C gets from T. g's iftype branch sends a
// message, but C fills X with U8, so that branch can't run for C. Expects the
// program to compile and print "ok".
actor A
  be ping() => None

trait T[X: Any val]
  fun pinger(): A
  fun g() =>
    iftype X <: String then pinger().ping() end

actor C is T[U8]
  let _p: A
  new create(p: A) => _p = p
  fun pinger(): A => _p
  fun _final() => g()

actor Main
  new create(env: Env) =>
    C(A)
    env.out.print("ok")
