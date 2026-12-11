// A partial application in the branch passes its arguments straight to the
// method, so its parameters and captured arguments have the method's
// parameter types without the narrowing. Expects "took", "1", "1", "no",
// "no" and "no".
trait val Bar
  fun bar(): String

class val Baz is Bar
  new val create() => None
  fun bar(): String => "baz"

primitive Helper
  fun take[T: Any val](t: T): String => "took"

primitive P
  fun f[A: Any val](a: A): String =>
    iftype A <: Bar val then
      let p = Helper~take(a)
      p()
    else
      "no"
    end

  fun g[A: Any val](a: A, arr: Array[A] ref): String =>
    iftype A <: Bar val then
      let p = arr~push(a)
      p()
      arr.size().string()
    else
      "no"
    end

  fun h[A: Any val](a: A, arr: Array[A] ref): String =>
    iftype A <: Bar val then
      let p = arr~push()
      p(a)
      arr.size().string()
    else
      "no"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[Baz](Baz))
    env.out.print(P.g[Baz](Baz, Array[Baz]))
    env.out.print(P.h[Baz](Baz, Array[Baz]))
    env.out.print(P.f[U8](1))
    env.out.print(P.g[U8](1, Array[U8]))
    env.out.print(P.h[U8](1, Array[U8]))
