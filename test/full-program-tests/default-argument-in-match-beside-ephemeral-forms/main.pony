// Array[String iso] and Array[String iso^] differ only in a `^`. C, D and K2
// lack only a default argument to be an I, and the program uses no trait of
// them that can be an I. So a match doesn't accept them. I2 has another default
// argument than I.
class Cell[A: Any #any]
  new val create() => None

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

interface val I2
  fun f(x: U8 = 2): U8

class val C is J
  new val create() => None
  fun f(x: U8): U8 => x + 30

class val D[A: Any #any]
  new val create() => None
  fun f(x: U8): U8 => x + 40
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x + 40

primitive P
  fun matched(x: Any val): String =>
    match x
    | let i: I val => "I " + i.f().string()
    else
      "no I"
    end

  fun matched2(x: Any val): String =>
    match x
    | let i: I2 val => "I2 " + i.f().string()
    else
      "no I2"
    end

actor Main
  new create(env: Env) =>
    let a = Array[String iso]
    let b = Array[String iso^]
    env.out.print((a.size() + b.size()).string())
    for x in [as Any val: K1; K2; C; D[Cell[String iso^] ref]].values() do
      env.out.print(P.matched(x) + ", " + P.matched2(x))
    end
    let j: J = C
    env.out.print(j.f(1).string())
