// In a trait's default method, a method of an object literal, and a lambda,
// each have an iftype whose subject is a tuple of the trait's type parameter
// and their own, and both type parameters are narrowed in the then branch.
// Expects "both 2 1", "lboth 2 1", "no" and "lno".
trait T[A: Any val]
  fun f(a: A): String =>
    let o = object
      fun k[X: Any val](x: X): String =>
        iftype (A, X) <: (Stringable val, Stringable val) then
          "both " + a.string() + " " + x.string()
        else
          "no"
        end
    end
    o.k[U8](1)

  fun h(a: A): String =>
    let l =
      {[X: Any val](x: X): String =>
        iftype (A, X) <: (Stringable val, Stringable val) then
          "lboth " + a.string() + " " + x.string()
        else
          "lno"
        end
      } val
    l[U8](1)

class C is T[U8]
  new create() => None

class val Q
  new val create() => None

class D is T[Q]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.f(2))
    env.out.print(C.h(2))
    env.out.print(D.f(Q))
    env.out.print(D.h(Q))
