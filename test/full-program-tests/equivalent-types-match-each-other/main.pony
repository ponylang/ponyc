// One type can be written in many ways. A Box[A] matches a Box[B] when A and B
// are the same type, however they're written, and doesn't when they're
// different. The exception is a ^: String iso and String iso^ are different
// types that match each other (#8005).

interface I1
  fun f(): U32

interface I2
  fun f(): U32

interface I3
  fun f(): U16

interface Empty

trait T1
trait T2

class C1 is T1

type Opt[X] is (X | None)
type List is (None | Array[List])
type Ignores[X] is (None | Array[Ignores[X]])
type Nest[X] is (X | Array[Nest[X]])

class Box[X]
  let n: USize = 42

primitive Same
  fun apply[A, B](): Bool =>
    let x: Any ref = Box[A]
    match x
    | let b: Box[B] => b.n == 42
    else
      false
    end

primitive Both
  fun apply[A, B](env: Env, name: String) =>
    env.out.print(name + ": " + Same.apply[A, B]().string() + " " +
      Same.apply[B, A]().string())

actor Main
  new create(env: Env) =>
    Both.apply[(U8 | None), (None | U8)](env, "union order")
    Both.apply[(T1 & T2), (T2 & T1)](env, "intersection order")
    Both.apply[((U8 | None), U8), ((None | U8), U8)](env, "union in a tuple")
    Both.apply[Box[(U8 | None)], Box[(None | U8)]](env,
      "union in a type argument")
    Both.apply[Opt[Opt[U8]], (None | U8)](env, "alias in itself")
    Both.apply[List, (None | Array[List])](env, "recursive alias")
    Both.apply[Ignores[U8], Ignores[U16]](env, "unused type argument")
    Both.apply[I1, I2](env, "interfaces")
    Both.apply[T1, (T1 & Empty)](env, "trait and empty interface")
    Both.apply[{(U8): U8}, {(U8): U8}](env, "lambda types")
    Both.apply[String iso, String iso^](env, "iso and iso^")

    Both.apply[(U8 | None), (U16 | None)](env, "different members")
    Both.apply[Nest[Nest[U8]], Nest[Nest[U16]]](env, "different nested alias")
    Both.apply[I1, I3](env, "different interfaces")
    Both.apply[T1, T2](env, "different traits")
    Both.apply[String iso, String val](env, "different capabilities")
