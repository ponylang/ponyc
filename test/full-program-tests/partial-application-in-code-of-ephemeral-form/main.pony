// The two types of T each have their own code of g and of its lambda. The f of a
// K2 has no default argument, and K2 isn't an I in that code.
class Cell[A: Any #any*]

interface val I
  fun f(x: U8 = 1): U8

trait val J
  fun f(x: U8): U8

trait val T[A: Any #any] is J
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x

class val K1 is T[Cell[String iso] ref]
  new val create() => None

class val K2 is T[Cell[String iso^] ref]
  new val create() => None

primitive P
  fun g[X: Any val](x: X): U8 =>
    iftype X <: I val then
      iftype X <: J val then
        (x~f())()
      else
        0
      end
    else
      0
    end

actor Main
  new create(env: Env) =>
    let t2: T[Cell[String iso^] ref] = K2
    env.out.print(P.g[T[Cell[String iso^] ref] val](t2).string())
    env.out.print(P.g[T[Cell[String iso] ref] val](K1).string())
