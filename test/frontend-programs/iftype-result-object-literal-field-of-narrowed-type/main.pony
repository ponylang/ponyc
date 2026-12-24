// The field has the condition's type, so the class is valid for any A.
// Expects "baz" and "no".
trait val Bar
  fun bar(): String
class val Baz is Bar
  new val create() => None
  fun bar(): String => "baz"
interface val Get
  fun get(): String
primitive P
  fun f[A: Any val](a: A): String =>
    let o = iftype A <: Bar then
      object val is Get
        let x: Bar = a
        fun get(): String => x.bar()
      end
    else
      object val is Get
        fun get(): String => "no"
      end
    end
    o.get()
actor Main
  new create(env: Env) =>
    env.out.print(P.f[Baz](Baz))
    env.out.print(P.f[String]("s"))
