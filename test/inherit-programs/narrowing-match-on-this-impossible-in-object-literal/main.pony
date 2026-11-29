// T.f matches this against class D. The match is checked once in T, where
// this can be a D, so the program must compile and print "other" for the
// object literal, whose this can never be a D, instead of reporting a pattern
// that can never match.
actor Main
  new create(env: Env) =>
    env.out.print(Make().f())

primitive Make
  fun apply(): T val => object val is T end

trait T
  fun f(): String =>
    match this
    | let d: D box => "D"
    else "other" end

class D is T
