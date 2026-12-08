// x.bar() needs x's type, ((Bar val & Qux val) | A), to be a subtype of
// ((Bar box & Qux box) | A box). (Bar val & Qux val) is a subtype of that
// union's first member. Expects "bar" and "q".
trait val Bar
  fun bar(): String

trait val Qux

class val Baz is (Bar & Qux)
  new val create() => None
  fun bar(): String => "bar"

class val Q is Bar
  new val create() => None
  fun bar(): String => "q"

primitive P
  fun f[A: Bar val](a: A, c: Bool): String =>
    let x: ((Bar val & Qux val) | A) = if c then Baz else a end
    x.bar()

actor Main
  new create(env: Env) =>
    env.out.print(P.f[Baz](Baz, true))
    env.out.print(P.f[Q](Q, false))
