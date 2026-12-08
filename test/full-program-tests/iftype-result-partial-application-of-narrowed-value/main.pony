// The partial application's receiver is a Bar in the lambda's class.
// Expects "baz" and "no".
trait val Bar
  fun bar(): String
class val Baz is Bar
  new val create() => None
  fun bar(): String => "baz"
primitive P
  fun f[A: Any val](a: A): String =>
    let g =
      iftype A <: Bar then a~bar() else {(): String => "no"} end
    g()
actor Main
  new create(env: Env) =>
    env.out.print(P.f[Baz](Baz))
    env.out.print(P.f[String]("s"))
