// D's _final calls g(), which D gets from T and which sends a message.
// Expects the error that _final can't send messages.
actor A
  be ping() => None

trait T
  fun g(a: A) => a.ping()

actor D is T
  let _a: A
  new create(a: A) => _a = a
  fun _final() => g(_a)

actor Main
  new create(env: Env) => D(A)
