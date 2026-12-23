// H.f sends nothing, and its argument creates an actor. Expects the _final
// error with a note at the argument.
actor A

primitive H
  fun f(a: A) => None

class C
  new create() => None
  fun _final() => H.f(A)

actor Main
  new create(env: Env) => C
