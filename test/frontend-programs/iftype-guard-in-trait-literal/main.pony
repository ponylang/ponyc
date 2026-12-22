// In a trait's default method, a function of one object literal and a
// behaviour of another have an iftype guard on the trait's type parameter, and
// the guarded function uses the narrowed type. Expects "2".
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
    p.k[U8](1)
    o.g(a)

class C is T[U8]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.f(2))
