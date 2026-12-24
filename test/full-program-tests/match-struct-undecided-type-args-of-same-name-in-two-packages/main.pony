// The packages a and b each have an alias Two, and the compiler can't decide
// whether the two are the same type. Each package tests for its own S[Two]. The
// error for the pair is the same, so there is one error.
use a = "a"
use b = "b"

actor Main
  new create(env: Env) =>
    env.out.print(a.CallA())
    env.out.print(b.CallB())
