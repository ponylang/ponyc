// The packages a and b each have an alias Two, and the compiler can't decide
// whether the two are the same type. Package a tests for its own S[Two], and
// the error has to show where the other one comes from.
use a = "a"
use b = "b"

actor Main
  new create(env: Env) =>
    env.out.print(a.CallA())
    env.out.print(b.CallB())
