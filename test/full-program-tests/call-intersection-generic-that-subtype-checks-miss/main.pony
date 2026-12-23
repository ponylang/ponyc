// The receiver of each call satisfies the intersection. OnlyI2 implements only
// I2. But a subtype check that ponyc makes after type checking fails for the
// member whose method accepts the type argument. In Names, Constraints,
// Reversed and Members, the types with iso and iso^ as type arguments have the
// same name. In Recursive and SendRecursive, the check stops at the recursion
// guard. A check of the type argument against the constraint of the class's own
// method can fail for the same reasons.
class val Wrap[X]
  new val create() => None

interface val Named
  fun name(): String

interface val NamesTakesAny[X]
  fun k[T: Any val](t: T): U32
  fun g(): (Wrap[X] | None)

interface val NamesNeedsName
  fun k[T: Named](t: T): U32
  fun h(): U32

class val NamesBoth[X]
  fun k[T: Any val](t: T): U32 => 7
  fun g(): (Wrap[X] | None) => None
  fun h(): U32 => 8

primitive Names
  fun apply(): U32 =>
    first(None)
    second()

  fun first(x: ((NamesTakesAny[String iso] & NamesNeedsName) | None)) => None

  fun second(): U32 =>
    let i: (NamesTakesAny[String iso^] & NamesNeedsName) =
      NamesBoth[String iso^]
    i.k[U8](1)

interface val ConstraintsTakesWrap[X]
  fun k[T: Wrap[X] val](t: T): U32
  fun g(): (Wrap[X] | None)

interface val ConstraintsNeedsName
  fun k[T: Named](t: T): U32
  fun i(): U32

class val ConstraintsBoth[X]
  new val create() => None
  fun k[T: (Wrap[X] val | Named)](t: T): U32 => 8
  fun g(): (Wrap[X] | None) => None
  fun i(): U32 => 9

primitive Constraints
  fun apply(): U32 =>
    first(ConstraintsBoth[String iso])
    second()

  fun first(x: ConstraintsBoth[String iso]): U32 => x.i()

  fun second(): U32 =>
    let i: (ConstraintsTakesWrap[String iso^] & ConstraintsNeedsName) =
      ConstraintsBoth[String iso^]
    i.k[Wrap[String iso^]](Wrap[String iso^])

class val ReversedWrap[X]
  new val create() => None

interface val ReversedTakesReversedWrap[X]
  fun k[T: ReversedWrap[X] val](t: T): U32
  fun g(): (ReversedWrap[X] | None)

interface val ReversedNeedsName
  fun k[T: Named](t: T): U32
  fun i(): U32

class val ReversedBoth[X]
  new val create() => None
  fun k[T: (ReversedWrap[X] val | Named)](t: T): U32 => 8
  fun g(): (ReversedWrap[X] | None) => None
  fun i(): U32 => 9

primitive Reversed
  fun apply(): U32 =>
    first(ReversedBoth[String iso^])
    second()

  fun first(x: ReversedBoth[String iso^]): U32 => x.i()

  fun second(): U32 =>
    let i: (ReversedTakesReversedWrap[String iso] & ReversedNeedsName) =
      ReversedBoth[String iso]
    i.k[ReversedWrap[String iso]](ReversedWrap[String iso])

interface MembersSource[X]
  fun ref get(): String iso^
  fun wrap(): Wrap[X]

class MembersArgument[X]
  let _x: {(): X} val

  new create(x: {(): X} val) =>
    _x = x

  fun ref get(): X => _x()
  fun wrap(): Wrap[X] => Wrap[X]

interface val MembersTakesSource[X]
  fun k[T: MembersSource[X] ref](t: T): String
  fun g(): (Wrap[X] | None)

interface val MembersNeedsName
  fun k[T: Named](t: T): String
  fun j(): U32

class val MembersBoth[X]
  new val create() => None
  fun k[T: (MembersSource[X] ref | Named)](t: T): String => "MembersBoth"
  fun g(): (Wrap[X] | None) => None
  fun j(): U32 => 9

primitive Members
  // The constraint uses MembersSource, which has a method that returns an iso^.
  fun apply(): String =>
    first(MembersBoth[String iso])
    second()

  fun first(x: MembersBoth[String iso]): U32 => x.j()

  fun second(): String =>
    let i: (MembersTakesSource[String iso^] & MembersNeedsName) =
      MembersBoth[String iso^]
    i.k[MembersArgument[String iso^]](
      MembersArgument[String iso^]({() => recover String end }))

primitive P1
primitive P2
primitive P3
primitive P4
primitive R1
primitive R2
primitive R3

interface J1
  fun f(): J1
  fun o[T: Any val](t: T): U32

interface J2
  fun g(): J2
  fun o[T: Named](t: T): U32

interface I1[X, Y, W]
  fun f(): I1[Y, W, X]
  fun o[T: Any val](t: T): U32

interface I2
  fun g(): I2
  fun o[T: Named](t: T): U32

class OnlyI2
  fun g(): OnlyI2 => OnlyI2
  fun o[T: Named](t: T): U32 => t.name().size().u32()

class Q[A, B, C, D]
  let _n: U32

  new create(n: U32) =>
    _n = n

  fun f(): Q[B, C, D, A] => Q[B, C, D, A](_n + 1)
  fun g(): Q[B, C, D, A] => Q[B, C, D, A](_n + 2)
  fun o[T: Any val](t: T): U32 => _n

primitive Recursive
  fun apply(): U32 =>
    let only: I2 = OnlyI2
    call[Q[P1, P2, P3, P4]](Q[P1, P2, P3, P4](9))

  fun call[Z: (J1 ref & J2 ref)](z: Z): U32 =>
    let i: (I1[R1, R2, R3] & I2) = z
    i.o[U8](1)

interface val S1
  fun s(): S1

interface val S2[X, Y, W]
  fun s(): S2[Y, W, X]

class val Arg[A, B, C, D]
  new val create() => None
  fun s(): Arg[B, C, D, A] => Arg[B, C, D, A]

interface tag K1
  fun tag f(): K1
  be o[T: S2[R1, R2, R3] val](t: T)

interface tag K2
  fun tag g(): K2
  be o[T: Named](t: T)

interface tag L1[X, Y, W]
  fun tag f(): L1[Y, W, X]
  be o[T: S2[R1, R2, R3] val](t: T)

interface tag L2
  fun tag g(): L2
  be o[T: Named](t: T)

actor R[A, B, C, D]
  let _out: (OutStream | None)

  new create(out: (OutStream | None)) =>
    _out = out

  fun tag f(): R[B, C, D, A] => R[B, C, D, A](None)
  fun tag g(): R[B, C, D, A] => R[B, C, D, A](None)

  be o[T: (S2[R1, R2, R3] val | Named)](t: T) =>
    match _out
    | let out: OutStream => out.print("send recursive: received")
    end

primitive SendRecursive
  fun apply(out: OutStream) =>
    call[R[P1, P2, P3, P4], Arg[P1, P2, P3, P4]](
      R[P1, P2, P3, P4](out), Arg[P1, P2, P3, P4])

  fun call[Z: (K1 tag & K2 tag), T: S1 val](z: Z, t: T) =>
    let i: (L1[R1, R2, R3] & L2) = z
    i.o[T](t)

actor Main
  new create(env: Env) =>
    env.out.print("names: " + Names().string())
    env.out.print("constraints: " + Constraints().string())
    env.out.print("reversed: " + Reversed().string())
    env.out.print("members: " + Members())
    env.out.print("recursive: " + Recursive().string())
    SendRecursive(env.out)
