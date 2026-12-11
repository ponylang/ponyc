// C gets _final() from T, which binds me to this and calls g() on me. me has
// T's type, like a var would, so me.g() is a call through a trait, which might
// send a message. Expects the error, reported for C.
trait T
  fun tag g(): U32 => 1
  fun _final() =>
    let me = this
    me.g()

class C is T

actor Main
  new create(env: Env) =>
    C
    env.out.print("ok")
