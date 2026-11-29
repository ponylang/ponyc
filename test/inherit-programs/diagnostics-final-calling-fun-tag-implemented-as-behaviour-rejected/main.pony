// T's go() calls ping(), which T declares as a fun tag and B implements as a
// behaviour, so calling go() from B's _final sends a message. Expects the
// error that _final can't send messages.
trait T
  fun tag ping()
  fun tag go() => ping()

actor B is T
  be ping() => None
  fun _final() => go()

actor Main
  new create(env: Env) => B
