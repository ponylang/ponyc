// k() uses `this` only as the receiver of a chain on a method with type
// arguments, and nothing uses the chain's value, so struct S can take it.
// Expects "k".
trait T
  fun q[X]() => None
  fun k(): String =>
    this.>q[U8]()
    "k"

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.k())
