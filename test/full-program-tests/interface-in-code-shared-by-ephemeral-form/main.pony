// T[Cell[String iso] ref] and T[Cell[String iso^] ref] share the compiled code
// of a generic method. Only the first one is an I, because of a default
// argument. The code can use a K2 as an I, and a call with all the arguments
// runs its method. Nothing else calls `f` on a K2, because that could hide a
// missing vtable entry. The other classes make the compiler use the vtable.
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

class val _I1 is I
  new val create() => None
  fun f(x: U8 = 1): U8 => x + 100

class val _I2 is I
  new val create() => None
  fun f(x: U8 = 2): U8 => x + 100

class val _I3 is I
  new val create() => None
  fun f(x: U8 = 3): U8 => x + 100

class val _I4 is I
  new val create() => None
  fun f(x: U8 = 4): U8 => x + 100

class val _I5 is I
  new val create() => None
  fun f(x: U8 = 5): U8 => x + 100

class val _I6 is I
  new val create() => None
  fun f(x: U8 = 6): U8 => x + 100

interface val _Has
  fun get(): I val

trait val _HasJ
  fun get(): J val

trait val W[A: Any #any] is _HasJ
  fun get(): T[A] val

class val W1 is W[Cell[String iso] ref]
  new val create() => None
  fun get(): T[Cell[String iso] ref] val => K1

class val W2 is W[Cell[String iso^] ref]
  new val create() => None
  fun get(): T[Cell[String iso^] ref] val => K2

primitive P
  fun in_iftype[X: J val](x: X): U8 =>
    iftype X <: I val then
      let i: I val = x
      i.f(3)
    else
      0
    end

  fun guarded[X: J val](x: X): U8 => 0
  fun guarded[X: J val](x: X): U8 iftype X <: I val =>
    let i: I val = x
    i.f(4)

  // The last case of the inner match has no test at run time.
  fun matched[X: J val](x: X): USize =>
    match x
    | let i: I val =>
      let u: (I val | Array[U8] val) = i
      match u
      | let i': I val => i'.f(5).usize()
      | let a: Array[U8] val => a.size()
      end
    else
      0
    end

  // The type argument of `outer` isn't one of the two types. The one of
  // `in_iftype` is.
  fun outer[A: Any #any](x: T[A] val): U8 => in_iftype[T[A] val](x)

  // The default argument is that of a type in the result.
  fun nested[X: _HasJ val](x: X): U8 =>
    iftype X <: _Has val then
      let h: _Has val = x
      h.get().f(6)
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.in_iftype[T[Cell[String iso^] ref] val](K2).string() + " "
      + P.in_iftype[T[Cell[String iso] ref] val](K1).string())
    env.out.print(P.guarded[T[Cell[String iso^] ref] val](K2).string() + " "
      + P.guarded[T[Cell[String iso] ref] val](K1).string())
    env.out.print(P.matched[T[Cell[String iso^] ref] val](K2).string() + " "
      + P.matched[T[Cell[String iso] ref] val](K1).string())
    env.out.print(P.outer[Cell[String iso^] ref](K2).string() + " "
      + P.outer[Cell[String iso] ref](K1).string())
    env.out.print(P.nested[W[Cell[String iso^] ref] val](W2).string() + " "
      + P.nested[W[Cell[String iso] ref] val](W1).string())
    for i in [as I: _I1; _I2; _I3; _I4; _I5; _I6].values() do
      if i.f(0) != 100 then env.out.print("wrong method") end
    end
