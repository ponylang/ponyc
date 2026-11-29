// T.f matches this against class D. The match is checked once in T, where
// this can be a D, so the program must compile and print "other" for C even
// though C's this can never be a D.
actor Main
  new create(env: Env) =>
    env.out.print(C.f())

trait T
  fun f(): String =>
    match this
    | let d: D box => "D"
    else "other" end

class D is T
class C is T
