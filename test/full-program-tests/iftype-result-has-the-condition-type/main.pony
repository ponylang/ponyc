// The iftype's type is Bar (a Baz is a Bar), so `w.bar()` works for any A.
// Expects
// "baz" for C1, which isn't a Bar, "c2" for C2, which is, and "baz" for U8, a
// machine word that isn't a Bar.
trait val Bar
  fun bar(): String

class val Baz is Bar
  new val create() => None
  fun bar(): String => "baz"

class val C1
  new val create() => None

class val C2 is Bar
  new val create() => None
  fun bar(): String => "c2"

primitive P
  fun f[A: Any val](a: A): String =>
    let w = iftype A <: Bar then a else Baz end
    w.bar()

actor Main
  new create(env: Env) =>
    env.out.print(P.f[C1](C1))
    env.out.print(P.f[C2](C2))
    env.out.print(P.f[U8](1))
