// Foo's _final() calls ping() on this in an iftype branch. C fills A with U8,
// so the branch runs, and C implements ping() as a behaviour. Expects the error
// that _final can't send messages, reported in Foo.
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
