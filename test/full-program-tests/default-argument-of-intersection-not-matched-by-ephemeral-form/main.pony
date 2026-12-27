// The match doesn't accept an E, because T[Cell[String iso] ref] and
// T[Cell[String iso^] ref] are two types at run time. E's f has no default
// argument, and the call omits it.
class Cell[A: Any #any*]
trait T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x
trait U
class E is (T[Cell[String iso^] ref] & U)
  new create() => None
class F is (T[Cell[String iso] ref] & U)
  new create() => None
actor Main
  new create(env: Env) =>
    let u: (T[Cell[String iso^] ref] & U) = E
    env.out.print(u.f(1).string())
    for x in [as Any ref: F; E].values() do
      match x
      | let t: (T[Cell[String iso] ref] & U) => env.out.print(t.f().string())
      else env.out.print("no match")
      end
    end
