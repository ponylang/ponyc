// As default-argument-in-code-shared-by-ephemeral-form, for a class that is
// written in two ways, an intersection, a generic class, a \noalloc\ method, a
// boxed parameter, a type parameter in the default argument, and a tuple.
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

// K2[(U8 | U16)] and K2[(U16 | U8)] are the same type at run time.
class val K2[B: Any #any] is T[Cell[String iso^] ref]
  new val create() => None
  fun f(x: U8): U8 => x + 20

class val Quiet is T[Cell[String iso^] ref]
  new val create() => None
  fun \noalloc\ f(x: U8): U8 => x + 40

interface val _Generic[B: Any val]
  fun f(x: U8 = iftype B <: U8 then 1 else 2 end): U8

trait val _BoxedJ
  fun g(x: (U8 | None)): U8

interface val _BoxedI
  fun g(x: U8 = 3): U8

trait val _Boxed[A: Any #any] is _BoxedJ
  fun g(x: (U8 | None)): U8
  fun g(x: (U8 | None) = 7): U8 iftype A <: Cell[String iso] ref

class val B1 is _Boxed[Cell[String iso] ref]
  new val create() => None
  fun g(x: (U8 | None) = 5): U8 =>
    match x | let n: U8 => n + 10 else 0 end

class val B2 is _Boxed[Cell[String iso^] ref]
  new val create() => None
  fun g(x: (U8 | None)): U8 =>
    match x | let n: U8 => n + 20 else 0 end

class Holder[X: J val]
  new create() => None

  fun apply(x: X): U8 =>
    iftype X <: I val then
      let i: I val = x
      i.f()
    else
      0
    end

primitive P
  fun in_iftype[X: J val](x: X): U8 =>
    iftype X <: I val then
      let i: I val = x
      i.f()
    else
      0
    end

  fun first[X: J val](x: X): U8 =>
    match x
    | let i: (I val & J val) => i.f()
    else
      0
    end

  fun last[X: J val](x: X): U8 =>
    match x
    | let i: (J val & I val) => i.f()
    else
      0
    end

  fun boxed[X: _BoxedJ val](x: X): U8 =>
    iftype X <: _BoxedI val then
      let i: _BoxedI val = x
      i.g()
    else
      0
    end

  fun pair[X: J val](u: ((X, U8) | (K1, K1))): U8 =>
    iftype X <: I val then
      let v: ((I val, U8) | (K1, K1)) = u
      let t: (I val, (U8 | K1)) = v
      t._1.f(3)
    else
      0
    end

actor Main
  new create(env: Env) =>
    let a = K2[(U8 | U16)]
    let b = K2[(U16 | U8)]
    let k = K1
    env.out.print(P.in_iftype[T[Cell[String iso^] ref] val](a).string() + " "
      + P.in_iftype[T[Cell[String iso^] ref] val](b).string() + " "
      + P.in_iftype[T[Cell[String iso^] ref] val](Quiet).string() + " "
      + P.in_iftype[T[Cell[String iso] ref] val](k).string())
    env.out.print(P.first[T[Cell[String iso^] ref] val](a).string() + " "
      + P.first[T[Cell[String iso] ref] val](k).string())
    env.out.print(P.last[T[Cell[String iso^] ref] val](a).string() + " "
      + P.last[T[Cell[String iso] ref] val](k).string())
    env.out.print(Holder[T[Cell[String iso^] ref] val].apply(a).string() + " "
      + Holder[T[Cell[String iso] ref] val].apply(k).string())
    env.out.print(
      P.boxed[_Boxed[Cell[String iso^] ref] val](B2).string() + " "
      + P.boxed[_Boxed[Cell[String iso] ref] val](B1).string())
    env.out.print(
      P.pair[T[Cell[String iso^] ref] val]((a, U8(1))).string() + " "
      + P.pair[T[Cell[String iso] ref] val]((k, U8(1))).string())
