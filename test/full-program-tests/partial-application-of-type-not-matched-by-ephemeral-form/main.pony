// The match doesn't accept an E, because T[Cell[String iso] ref] and
// T[Cell[String iso^] ref] are two types at run time. E's f has no default
// argument, and the lambda's call omits it.
class Cell[A: Any #any*]
interface val _J
  fun f(x: U8): U8
trait val T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x
class val E is T[Cell[String iso^] ref]
  new val create() => None
class val F is T[Cell[String iso] ref]
  new val create() => None
primitive P
  fun g[X: T[Cell[String iso] ref] val](x: X): U8 =>
    iftype X <: _J val then (x~f())() else 0 end
actor Main
  new create(env: Env) =>
    let u: T[Cell[String iso^] ref] = E
    env.out.print(u.f(1).string())
    for x in [as Any val: F; E].values() do
      match x
      | let t: T[Cell[String iso] ref] =>
        env.out.print(P.g[T[Cell[String iso] ref] val](t).string())
      end
    end
