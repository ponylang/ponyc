// In a trait's default method, a function of one object literal and a
// behaviour of another have an iftype guard on the trait's type parameter, and
// the guarded function uses the narrowed type. This checks that the methods
// compile; a guarded method of an object literal can't be called yet (#6727).
// Expects "made".
trait T[A: Any val]
  fun f(a: A): String =>
    let o = object
      fun g(x: A): String => "plain"
      fun g(x: A): String iftype A <: Stringable val => x.string()
    end
    let p = object tag
      be k[X: Any val](x: X) => None
      be k[X: Any val](x: X)
        iftype (A, X) <: (Stringable val, Stringable val)
      =>
        None
    end
    "made"

class C is T[U8]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.f(2))
