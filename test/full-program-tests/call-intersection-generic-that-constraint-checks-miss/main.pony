// The receiver's method has to run in each call. In Recursive, the check of the
// type argument against the constraint of the receiver's own method goes
// through six pairs of types before it gets back to the first one, and that is
// too many steps. In the others, the program uses each generic type with an iso
// and with an iso^ as the type argument, and the call has to use the one that
// it names.
class val Wrap[X: #any*]
  new val create() => None

interface Named
  fun name(): String

interface Source[X: Any #any*]
  fun ref get(): X ?

class StringSource
  new create() => None
  fun ref get(): String iso ? => error

interface val ConstraintTakesSource[X: Any #any]
  fun k[T: Source[X] ref](t: T): String
  fun g(): (Wrap[X] | None)

interface val ConstraintNeedsName
  fun k[T: Named ref](t: T): String
  fun h(): U32

class val ConstraintBoth[X: Any #any*]
  new val create() => None
  fun k[T: (Source[X] ref | Named ref)](t: T): String => "ran"
  fun g(): (Wrap[X] | None) => None
  fun h(): U32 => 1

primitive Constraint
  // Only the constraint has type arguments.
  fun apply(): String =>
    first(ConstraintBoth[String iso^])
    second()

  fun first(x: ConstraintBoth[String iso^]): U32 => x.h()

  fun second(): String =>
    let i: (ConstraintTakesSource[String iso] & ConstraintNeedsName) =
      ConstraintBoth[String iso]
    i.k[StringSource](StringSource)

interface val HasWrap
  fun wrap(): Wrap[String iso^]

class val Wrapped[X: #any*]
  new val create() => None
  fun wrap(): Wrap[X] => Wrap[X]

interface val ArgumentTakesWrapped[X: #any*]
  fun k[T: Wrapped[X] val](t: T): String
  fun g(): (Wrap[X] | None)

interface val ArgumentNeedsName
  fun k[T: Named val](t: T): String
  fun i(): U32

class val ArgumentBoth
  new val create() => None
  fun k[T: (HasWrap | Named val)](t: T): String => "ran"
  fun g(): (Wrap[String iso^] | None) => None
  fun i(): U32 => 1

primitive Argument
  // The constraint of ArgumentBoth's method has no type arguments, but the type
  // argument does. The call in `first` makes ponyc reach Wrapped[String iso]
  // before Wrapped[String iso^].
  fun apply(): String =>
    first(None)
    second()

  fun first(x: ((ArgumentTakesWrapped[String iso] & ArgumentNeedsName) | None))
  =>
    match x
    | let i: (ArgumentTakesWrapped[String iso] & ArgumentNeedsName) =>
      i.k[Wrapped[String iso]](Wrapped[String iso])
    end

  fun second(): String =>
    let i: (ArgumentTakesWrapped[String iso^] & ArgumentNeedsName) =
      ArgumentBoth
    i.k[Wrapped[String iso^]](Wrapped[String iso^])

interface val CapabilityTakesTag[X: #any*]
  fun k[T: Any tag](): String
  fun g(): (Wrap[X] | None)

interface val CapabilityNeedsName
  fun k[T: Named tag](): String
  fun j(): U32

class val CapabilityBoth[X: #any*]
  new val create() => None
  fun k[T: Any tag](): String => "ran"
  fun g(): (Wrap[X] | None) => None
  fun j(): U32 => 1

primitive Capability
  // The type argument is String iso!, which is a tag.
  fun apply(): String =>
    first(CapabilityBoth[String iso])
    second[String iso]()

  fun first(x: CapabilityBoth[String iso]): U32 => x.j()

  fun second[A: Any iso](): String =>
    let i: (CapabilityTakesTag[String iso^] & CapabilityNeedsName) =
      CapabilityBoth[String iso^]
    i.k[A!]()

class Holder[A]
  new create() => None

interface val ThisTakesHolder[X: #any*]
  fun k[T: Holder[this->String ref] ref](t: T): String
  fun g(): (Wrap[X] | None)

interface val ThisNeedsName
  fun k[T: Named ref](t: T): String
  fun l(): U32

class val ThisBoth[X: #any*]
  new val create() => None
  fun k[T: (Holder[this->String ref] ref | Named ref)](t: T): String => "ran"
  fun g(): (Wrap[X] | None) => None
  fun l(): U32 => 1

primitive This
  // The constraint accepts the type argument only when the receiver is a val.
  fun apply(): String =>
    first(ThisBoth[String iso])
    second()

  fun first(x: ThisBoth[String iso]): U32 => x.l()

  fun second(): String =>
    let i: (ThisTakesHolder[String iso^] & ThisNeedsName) =
      ThisBoth[String iso^]
    i.k[Holder[String val] ref](Holder[String val])

primitive P1
primitive P2
primitive P3
primitive R1
primitive R2

interface J1
  fun f(): J1

interface I1[X, Y]
  fun f(): I1[Y, X]

class Q[A, B, C]
  new create() => None
  fun f(): Q[B, C, A] => Q[B, C, A]

interface val RecursiveTakesJ1
  fun k[T: J1 ref](t: T): String

interface val RecursiveNeedsName
  fun k[T: Named ref](t: T): String
  fun m(): U32

class val RecursiveBoth
  new val create() => None
  fun k[T: (I1[R1, R2] ref | Named ref)](t: T): String => "ran"
  fun m(): U32 => 1

primitive Recursive
  fun apply(): String =>
    let i: (RecursiveTakesJ1 & RecursiveNeedsName) = RecursiveBoth
    i.k[Q[P1, P2, P3]](Q[P1, P2, P3])

actor Main
  new create(env: Env) =>
    env.out.print("constraint: " + Constraint())
    env.out.print("argument: " + Argument())
    env.out.print("capability: " + Capability())
    env.out.print("this: " + This())
    env.out.print("recursive: " + Recursive())
