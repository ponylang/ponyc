// The two Holder types share their code, which uses a K2 as an I. The last case
// of the match has no test at run time, so a K2 must not get there.
class Cell[A: Any #any]

interface val I
  fun f(x: U8 = 1): U8

trait val J
  fun f(x: U8): U8

trait val T[A: Any #any] is J
  fun f(x: U8): U8
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref

class val K1 is T[Cell[String iso] ref]
  new val create() => None
  fun f(x: U8 = 5): U8 => x + 10

class val K2 is T[Cell[String iso^] ref]
  new val create() => None
  fun f(x: U8): U8 => x + 20

class Holder[X: J val]
  new create() => None
  fun apply(x: X): USize =>
    iftype X <: I val then
      let u: (I val | Array[U8] val) = x
      match u
      | let i: I val => i.f(5).usize()
      | let a: Array[U8] val => a.size()
      end
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(Holder[T[Cell[String iso^] ref] val].apply(K2).string())
    env.out.print(Holder[T[Cell[String iso] ref] val].apply(K1).string())
