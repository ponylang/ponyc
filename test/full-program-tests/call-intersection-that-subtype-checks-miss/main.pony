// The classes satisfy the intersections, but a subtype check that ponyc makes
// after type checking doesn't show it. In Tuples and Arguments, the types with
// iso and iso^ as type arguments have the same name. In Recursive, the check of
// Q stops at the recursion guard.
class val Wrap[X]

interface val TupleA
  fun o(x: (U8, U8)): U32

interface val TupleB[X]
  fun o(x: ((U8, U8) | (U8, U16))): U32
  fun g(): (Wrap[X] | None)

class val TupleC[X]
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

interface val ArgumentA[X]
  fun f(): I32
  fun k(x: U8, y: (U8 | None), z: U8): U8
  fun g(): (Wrap[X] | None)

interface val ArgumentB
  fun h(): I32
  fun k(x: (U8 | None), y: U8, z: U8): U8

class val ArgumentC[X]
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
primitive P4
primitive R1
primitive R2
primitive R3

interface J1
  fun f(): J1
  fun o(): U32

interface J2
  fun g(): J2

interface I1[X, Y, W]
  fun f(): I1[Y, W, X]
  fun o(): U32

interface I2[X, Y, W]
  fun g(): I2[Y, W, X]

class Q[A, B, C, D]
  let _n: U32

  new create(n: U32) =>
    _n = n

  fun f(): Q[B, C, D, A] => Q[B, C, D, A](_n + 1)
  fun g(): Q[B, C, D, A] => Q[B, C, D, A](_n + 2)
  fun o(): U32 => _n

primitive Recursive
  fun apply(): U32 =>
    let q = Q[P1, P2, P3, P4](7)
    reach_j1(q)
    both[Q[P1, P2, P3, P4]](q)

  fun reach_j1(j1: J1) => None

  fun both[Z: (J1 ref & J2 ref)](z: Z): U32 =>
    let i: (I1[R1, R2, R3] & I2[R1, R2, R3]) = z
    i.o()

actor Main
  new create(env: Env) =>
    env.out.print("tuples " + Tuples().string())
    env.out.print("arguments " + Arguments())
    env.out.print("recursive " + Recursive().string())
