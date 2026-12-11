// C gets _final() from Foo, and C fills A with U8, so the iftype branch that
// calls ping() runs. C implements ping() as a behaviour, so the call sends a
// message. Expects the error that _final can't send messages.
trait Foo[A: Any val]
  fun tag ping()

  fun _final() =>
    iftype A <: U8 then
      ping()
    end

actor C is Foo[U8]
  be ping() => None

actor Main
  new create(env: Env) => C
