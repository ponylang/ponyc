// C gets _final() from Foo, and C fills A with U8, so the iftype branch that
// sends a message runs. Expects the error that _final can't send messages.
actor Pinger
  be ping() => None

trait Foo[A: Any val]
  fun pinger(): Pinger
  fun _final() =>
    iftype A <: U8 then
      pinger().ping()
    end

class C is Foo[U8]
  let _p: Pinger
  new create(p: Pinger) => _p = p
  fun pinger(): Pinger => _p

actor Main
  new create(env: Env) => C(Pinger)
