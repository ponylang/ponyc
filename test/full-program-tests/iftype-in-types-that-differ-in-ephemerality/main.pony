// T[Cell[String iso] ref] and T[Cell[String iso^] ref] are different types. An
// `iftype` makes only the first one an I. So in generic code, a K1 is an I and
// a K2 isn't, and a K2 doesn't have the default argument that an I has. Each
// line of the output is one way to find out, with the K2 first and then the K1.
class Cell[A: Any #any*]

interface val I
  fun f(x: U8 = 1): U8

interface val I2
  fun f(x: U8 = 2): U8

interface val G[B: Any val]
  fun f(x: U8 = iftype B <: U8 then 1 else 2 end): U8

trait val J
  fun f(x: U8): U8

trait val T[A: Any #any*] is J
  fun f(x: U8): U8
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref

class val K1 is T[Cell[String iso] ref]
  new val create() => None
  fun f(x: U8 = 5): U8 => x + 10

class val K2 is T[Cell[String iso^] ref]
  new val create() => None
  fun f(x: U8): U8 => x + 20

type T1 is T[Cell[String iso] ref] val
type T2 is T[Cell[String iso^] ref] val

// With these, a call on an I goes through the vtable.
class val I3 is (I & J)
  new val create() => None
  fun f(x: U8 = 3): U8 => x + 100

class val I4 is (I & J)
  new val create() => None
  fun f(x: U8 = 4): U8 => x + 100

interface val Has
  fun get(): I val

trait val HasJ
  fun get(): J val

trait val W[A: Any #any*] is HasJ
  fun get(): T[A] val

class val W1 is W[Cell[String iso] ref]
  new val create() => None
  fun get(): T1 => K1

class val W2 is W[Cell[String iso^] ref]
  new val create() => None
  fun get(): T2 => K2

class Holder[A: Any #any*]
  new create() => None
  fun apply(x: T[Cell[A] ref] val): U8 => P.in_iftype[T[Cell[A] ref] val](x)

class Matcher[X: J val]
  new create() => None

  // The last case of the inner match has no test at run time.
  fun apply(x: X): U8 =>
    iftype X <: I val then
      let u: (I val | Array[U8] val) = x

      match u
      | let i: I val => i.f()
      | let a: Array[U8] val => a.size().u8()
      end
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

  fun with_argument[X: J val](x: X): U8 =>
    iftype X <: I val then
      let i: I val = x
      i.f(3)
    else
      0
    end

  fun second_interface[X: J val](x: X): U8 =>
    iftype X <: I2 val then
      let i: I2 val = x
      i.f()
    else
      0
    end

  fun generic_interface[X: J val](x: X): U8 =>
    iftype X <: G[U16] val then
      let i: G[U16] val = x
      i.f()
    else
      0
    end

  fun in_tuple[X: J val, Y: J val](x: X): U8 =>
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

  fun intersection[X: J val](x: X): U8 =>
    match x
    | let i: (J val & I val) => i.f()
    else
      0
    end

  fun type_argument[A: Any #any*](x: T[A] val): U8 =>
    iftype A <: Cell[String iso] ref then
      let i: I val = x
      i.f()
    else
      0
    end

  fun tuple_in_union[X: J val](x: ((X, U8) | (K1, K1))): U8 =>
    iftype X <: I val then
      let i: ((I val, U8) | (K1, K1)) = x
      let t: (I val, (U8 | K1)) = i
      t._1.f()
    else
      0
    end

  fun result[X: HasJ val](x: X): U8 =>
    iftype X <: Has val then
      let h: Has val = x
      h.get().f()
    else
      0
    end

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    print("iftype", P.in_iftype[T2](K2), P.in_iftype[T1](K1))
    print("argument", P.with_argument[T2](K2), P.with_argument[T1](K1))
    print("second interface", P.second_interface[T2](K2),
      P.second_interface[T1](K1))
    print("generic interface", P.generic_interface[T2](K2),
      P.generic_interface[T1](K1))
    print("tuple", P.in_tuple[T2, T2](K2), P.in_tuple[T1, T1](K1))
    print("guard", P.guarded[T2](K2), P.guarded[T1](K1))
    print("match", P.matched[T2](K2), P.matched[T1](K1))
    print("intersection", P.intersection[T2](K2), P.intersection[T1](K1))
    print("type argument", P.type_argument[Cell[String iso^] ref](K2),
      P.type_argument[Cell[String iso] ref](K1))
    print("tuple in union", P.tuple_in_union[T2]((K2, 0)),
      P.tuple_in_union[T1]((K1, 0)))
    print("result", P.result[W[Cell[String iso^] ref] val](W2),
      P.result[W[Cell[String iso] ref] val](W1))
    print("generic class", Holder[String iso^](K2), Holder[String iso](K1))
    print("last case", Matcher[T2](K2), Matcher[T1](K1))
    print("others", P.in_iftype[I3 val](I3), P.in_iftype[I4 val](I4))

  fun print(name: String, k2: U8, k1: U8) =>
    _env.out.print(name + ": " + k2.string() + " " + k1.string())
