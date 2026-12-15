// A struct can be provided a method that applies `digestof` to `this`, but
// not to an expression that holds `this` as a value: in_tuple() puts `this`
// in a tuple and in_branch() gives it as the value of an `if`. Expects one
// error in each method, at the first such `this`, naming S.
trait T
  fun in_tuple(): USize => digestof (this, U8(1))
  fun in_branch(): USize => digestof if true then this else this end

struct S is T
  new create() => None

actor Main
  new create(env: Env) =>
    let s = S
    env.out.print((s.in_tuple() == s.in_branch()).string())
