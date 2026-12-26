// T[Cell[String iso] ref] and T[Cell[String iso^] ref] have one descriptor. So
// the match accepts an E as the first, although E provides only the second. E's
// f has no default argument, and the call in the match omits the argument.
class Cell[A: Any #any]

trait T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x

class E is T[Cell[String iso^] ref]
  new create() => None

class F is T[Cell[String iso] ref]
  new create() => None

actor Main
  new create(env: Env) =>
    let u: T[Cell[String iso^] ref] = E
    env.out.print(u.f(1).string())
    for x in [as Any ref: F; E].values() do
      match x
      | let t: T[Cell[String iso] ref] => env.out.print(t.f().string())
      else env.out.print("no match")
      end
    end
