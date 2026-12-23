// A member of each intersection is an alias for another intersection, and the
// methods of both of its members reject the type argument. ponyc records the
// receiver as a subtype of only one type, HasName, SendHasName or
// RecursiveHasName, which is in the inner intersection. In Names and Send, the
// types with iso and iso^ as type arguments have the same name. In Recursive,
// the check stops at the recursion guard. The receiver's method has to run.
class val Wrap[X]
  new val create() => None

interface val Named
  fun name(): String

interface val HasName
  fun k[T: Named](t: T): String
  fun g(): U32

interface val HasNameAndWrap[X]
  fun k[T: Named](t: T): String
  fun h(): (Wrap[X] | None)

interface val TakesAny[X]
  fun k[T: Any val](t: T): String
  fun i(): (Wrap[X] | None)

type NeedsName[X] is (HasName & HasNameAndWrap[X])

class val Receiver[X]
  new val create() => None
  fun k[T: Any val](t: T): String => "ran"
  fun g(): U32 => 1
  fun h(): (Wrap[X] | None) => None
  fun i(): (Wrap[X] | None) => None

primitive Names
  fun apply(): String =>
    first(Receiver[String iso])
    second()

  fun first(x: Receiver[String iso]): U32 => x.g()

  fun second(): String =>
    let i: (TakesAny[String iso^] & NeedsName[String iso^]) =
      Receiver[String iso^]
    i.k[U8](1)

interface tag SendHasName
  be k[T: Named](t: T)
  fun tag g(): U32

interface tag SendHasNameAndWrap[X]
  be k[T: Named](t: T)
  fun tag h(): (Wrap[X] | None)

interface tag SendTakesAny[X]
  be k[T: Any val](t: T)
  fun tag i(): (Wrap[X] | None)

type SendNeedsName[X] is (SendHasName & SendHasNameAndWrap[X])

actor SendReceiver[X]
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be k[T: Any val](t: T) => _out.print("send: ran")
  fun tag g(): U32 => 1
  fun tag h(): (Wrap[X] | None) => None
  fun tag i(): (Wrap[X] | None) => None

primitive Send
  fun apply(out: OutStream) =>
    first(SendReceiver[String iso](out))
    second(out)

  fun first(x: SendReceiver[String iso]): U32 => x.g()

  fun second(out: OutStream) =>
    let i: (SendTakesAny[String iso^] & SendNeedsName[String iso^]) =
      SendReceiver[String iso^](out)
    i.k[U8](1)

primitive P1
primitive P2
primitive P3
primitive P4
primitive R1
primitive R2
primitive R3

interface RecursiveHasName
  fun g(): U32
  fun k[T: Named](t: T): String

interface J1
  fun h(): J1
  fun k[T: Named](t: T): String

interface J2
  fun i(): J2
  fun k[T: Any val](t: T): String

interface I1[X, Y, W]
  fun h(): I1[Y, W, X]
  fun k[T: Named](t: T): String

interface I2[X, Y, W]
  fun i(): I2[Y, W, X]
  fun k[T: Any val](t: T): String

type RecursiveNeedsName is (RecursiveHasName & I1[R1, R2, R3])

class Q[A, B, C, D]
  new create() => None
  fun g(): U32 => 1
  fun h(): Q[B, C, D, A] => Q[B, C, D, A]
  fun i(): Q[B, C, D, A] => Q[B, C, D, A]
  fun k[T: Any val](t: T): String => "ran"

primitive Recursive
  fun apply(): String =>
    call[Q[P1, P2, P3, P4]](Q[P1, P2, P3, P4])

  fun call[Z: (RecursiveHasName ref & J1 ref & J2 ref)](z: Z): String =>
    let i: (I2[R1, R2, R3] & RecursiveNeedsName) = z
    i.k[U8](1)

actor Main
  new create(env: Env) =>
    env.out.print("names: " + Names())
    env.out.print("recursive: " + Recursive())
    Send(env.out)
