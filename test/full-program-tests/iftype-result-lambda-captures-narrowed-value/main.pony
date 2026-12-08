// The lambda's class is defined outside the iftype, so its captured a is a
// Bar field, and the class is valid for any A, including a machine word.
// Expects "baz", "no" and "no".
trait val Bar
  fun bar(): String
class val Baz is Bar
  new val create() => None
  fun bar(): String => "baz"
class val C1
  new val create() => None
primitive P
  fun f[A: Any val](a: A): String =>
    let l =
      iftype A <: Bar then
        {()(a): String => a.bar()}
      else
        {(): String => "no"}
      end
    l()
actor Main
  new create(env: Env) =>
    env.out.print(P.f[Baz](Baz))
    env.out.print(P.f[C1](C1))
    env.out.print(P.f[U8](1))
