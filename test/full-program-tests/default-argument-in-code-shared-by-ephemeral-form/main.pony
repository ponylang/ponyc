// T[Cell[String iso] ref] and T[Cell[String iso^] ref] share the compiled code
// of a generic method. Only the first one is an I, because of a default
// argument. The code can use a K2 as an I, and a K2 has no default argument for
// a call that omits the argument. Then the one of I runs. A K1 has its own.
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

interface val _Generic[B: Any #any]
  fun g(c: Cell[B] val, x: U8 = 2): U8

trait val _GenericJ
  fun g(c: Cell[String iso^] val, x: U8): U8

trait val S[A: Any #any] is _GenericJ
  fun g(c: Cell[String iso^] val, x: U8): U8
  fun g(c: Cell[String iso^] val, x: U8 = 7): U8
    iftype A <: Cell[String iso] ref

class val L1 is S[Cell[String iso] ref]
  new val create() => None
  fun g(c: Cell[String iso^] val, x: U8 = 6): U8 => x + 30

class val L2 is S[Cell[String iso^] ref]
  new val create() => None
  fun g(c: Cell[String iso^] val, x: U8): U8 => x + 40

class val _Other
  new val create() => None
  fun g(c: Cell[String iso] val, x: U8 = 9): U8 => x + 50

primitive P
  fun in_iftype[X: J val](x: X): U8 =>
    iftype X <: I val then
      let i: I val = x
      i.f()
    else
      0
    end

  fun in_tuple[X: J val](x: X): U8 => _in_tuple[X, X](x)
  fun _in_tuple[X: J val, Y: J val](x: X): U8 =>
    iftype (X, Y) <: (I val, J val) then
      let i: I val = x
      i.f()
    else
      0
    end

  fun guarded[X: J val](x: X): U8 => 0
  fun guarded[X: J val](x: X): U8 iftype X <: I val =>
    let i: I val = x
    i.f()

  fun matched[X: J val](x: X): U8 =>
    match x
    | let i: I val => i.f()
    else
      0
    end

  // The condition is on the type argument of the value's type.
  fun type_argument[A: Any #any](x: T[A] val): U8 =>
    iftype A <: Cell[String iso] ref then
      let i: I val = x
      i.f()
    else
      0
    end

  // The program uses _Generic[String iso] too, which is the same type at run
  // time.
  fun other_form[X: _GenericJ val](x: X): U8 =>
    iftype X <: _Generic[String iso^] val then
      let i: _Generic[String iso^] val = x
      i.g(Cell[String iso^])
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.in_iftype[T[Cell[String iso^] ref] val](K2).string() + " "
      + P.in_iftype[T[Cell[String iso] ref] val](K1).string())
    env.out.print(P.in_tuple[T[Cell[String iso^] ref] val](K2).string() + " "
      + P.in_tuple[T[Cell[String iso] ref] val](K1).string())
    env.out.print(P.guarded[T[Cell[String iso^] ref] val](K2).string() + " "
      + P.guarded[T[Cell[String iso] ref] val](K1).string())
    env.out.print(P.matched[T[Cell[String iso^] ref] val](K2).string() + " "
      + P.matched[T[Cell[String iso] ref] val](K1).string())
    env.out.print(P.type_argument[Cell[String iso^] ref](K2).string() + " "
      + P.type_argument[Cell[String iso] ref](K1).string())
    env.out.print(P.other_form[S[Cell[String iso^] ref] val](L2).string() + " "
      + P.other_form[S[Cell[String iso] ref] val](L1).string())
    let other: _Generic[String iso] val = _Other
    env.out.print(other.g(Cell[String iso]).string())
    for i in [as I: _I1; _I2; _I3; _I4; _I5; _I6].values() do
      env.out.write(i.f().string() + " ")
    end
    env.out.print("")
