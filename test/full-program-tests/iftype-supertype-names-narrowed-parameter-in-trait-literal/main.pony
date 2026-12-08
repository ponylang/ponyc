// In a trait's default method, a method of an object literal has an iftype
// whose subject names the trait's type parameter and its own, and whose
// supertype names the trait's type parameter, as an F-bounded condition. The
// condition names the narrowing, as it does in a class. Expects "w 1" and
// "no".
trait val TT[Y: TT[Y] val]
  fun val name(): String

class val W is TT[W]
  new val create() => None
  fun val name(): String => "w"

trait T[A: Any val]
  fun f(a: A): String =>
    let o = object
      fun k[X: Any val](x: X): String =>
        iftype (A, X) <: (TT[A] val, Stringable val) then
          let y: A = a
          y.name() + " " + x.string()
        else
          "no"
        end
    end
    o.k[U8](1)

class C is T[W]
  new create() => None

class val Q
  new val create() => None

class D is T[Q]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.f(W))
    env.out.print(D.f(Q))
