// The classes satisfy the intersections. In Recursive, a subtype check that
// ponyc makes after type checking doesn't show it, because it goes through six
// pairs of types before it gets back to the first one. In Tuples and Arguments,
// the program uses each generic type with an iso and with an iso^ as the type
// argument, and the call has to use the one that it names.
class val Wrap[X: #any*]

interface val TupleA
  fun o(x: (U8, U8)): U32

interface val TupleB[X: #any*]
  fun o(x: ((U8, U8) | (U8, U16))): U32
  fun g(): (Wrap[X] | None)

class val TupleC[X: #any*]
  fun o(x: (U8, (U8 | U16))): U32 => x._1.u32() + 6
  fun g(): (Wrap[X] | None) => None

primitive Tuples
  fun apply(): U32 =>
    first(None)
    second()

  fun first(x: ((TupleB[String iso] & TupleA) | None)) => None

  fun second(): U32 =>
    let i: (TupleB[String iso^] & TupleA) = TupleC[String iso^]
    i.o((U8(1), U8(2)))

interface val ArgumentA[X: #any*]
  fun f(): I32
  fun k(x: U8, y: (U8 | None), z: U8): U8
  fun g(): (Wrap[X] | None)

interface val ArgumentB
  fun h(): I32
  fun k(x: (U8 | None), y: U8, z: U8): U8

class val ArgumentC[X: #any*]
  fun f(): I32 => 7
  fun g(): (Wrap[X] | None) => None
  fun h(): I32 => 8

  // This signature isn't the one of either interface, or their combination.
  fun k(x: (U8 | None), y: (U8 | None), z: (U8 | None)): U8 =>
    match (x, y, z)
    | (let x': U8, let y': U8, let z': U8) => (((x' * 10) + y') * 10) + z'
    else
      0
    end

primitive Arguments
  fun apply(): String =>
    first()
    second()
    third()

  fun first() =>
    let i: ArgumentA[String iso^] = ArgumentC[String iso^]

  fun second() =>
    let i: (ArgumentA[String iso] & ArgumentB) = ArgumentC[String iso]

  fun third(): String =>
    let i: (ArgumentA[String iso^] & ArgumentB) = ArgumentC[String iso^]
    i.f().string() + " " + i.k(1, 2, 3).string()

primitive P1
primitive P2
primitive P3
primitive R1
primitive R2

interface J1
  fun f(): J1
  fun o(): U32

interface J2
  fun g(): J2

interface I1[X, Y]
  fun f(): I1[Y, X]
  fun o(): U32

interface I2[X, Y]
  fun g(): I2[Y, X]

class Q[A, B, C]
  let _n: U32

  new create(n: U32) =>
    _n = n

  fun f(): Q[B, C, A] => Q[B, C, A](_n + 1)
  fun g(): Q[B, C, A] => Q[B, C, A](_n + 2)
  fun o(): U32 => _n

primitive Recursive
  fun apply(): U32 =>
    let q = Q[P1, P2, P3](7)
    reach_j1(q)
    both[Q[P1, P2, P3]](q)

  fun reach_j1(j1: J1) => None

  fun both[Z: (J1 ref & J2 ref)](z: Z): U32 =>
    let i: (I1[R1, R2] & I2[R1, R2]) = z
    i.o()

actor Main
  new create(env: Env) =>
    env.out.print("tuples " + Tuples().string())
    env.out.print("arguments " + Arguments())
    env.out.print("recursive " + Recursive().string())
