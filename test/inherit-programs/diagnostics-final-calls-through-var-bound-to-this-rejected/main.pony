// C gets _final() from T, which binds var me to this and calls g() on me. me
// can hold any T, so it keeps T's type, and the call through it might send a
// message. Expects the _final error, with a note naming C.
trait T
  fun tag g(): U32 => 1
  fun _final() =>
    var me = this
    me.g()

class C is T

actor Main
  new create(env: Env) =>
    C
    env.out.print("ok")
