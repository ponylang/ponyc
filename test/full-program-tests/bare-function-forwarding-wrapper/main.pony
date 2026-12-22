use "lib:bare-function-forwarding-wrapper-additional"

use @forwarding_wrapper_sum[U64](cb: @{(U8, U16): U64}, x: U8, y: U16)
use @forwarding_wrapper_object[(U64 | None)](cb: @{(): (U64 | None)})
use @forwarding_wrapper_void[None](cb: @{(U8, U16): None}, x: U8, y: U16)
use @forwarding_wrapper_note[None](x: U64)
use @forwarding_wrapper_noted[U64]()

// Calls to bare functions through traits, an intersection and a union. The
// function that runs can have wider parameter types or a narrower result than
// the caller's type declares. Some calls pass such functions to C.

type Nothing is None

trait One
  fun @f(x: U8): U64

class OneAny is One
  fun @f(x: Any val): U64 =>
    match x
    | let u: U8 => u.u64() + 100
    else 0
    end

trait Middle
  fun @f(a: U64, x: U8, b: U32): U64

class MiddleAny is Middle
  fun @f(a: U64, x: Any val, b: U32): U64 =>
    a + b.u64() + match x
    | let u: U8 => u.u64()
    else 0
    end

trait Mixed
  fun @f(x: U8, y: (U8, U16), z: Bool): (U64 | None)

class MixedNumber is Mixed
  fun @f(x: (U8 | None), y: ((U8, U16) | None), z: Any val): U64 =>
    let a: U64 = match x | let u: U8 => u.u64() | None => 0 end
    let b: U64 =
      match y
      | (let u: U8, let v: U16) => u.u64() + v.u64()
      | None => 0
      end
    let c: U64 =
      match z
      | let q: Bool => if q then 1000 else 2000 end
      else 0
      end
    a + b + c

class MixedNone is Mixed
  fun @f(x: Any val, y: (Any val, U16), z: (Bool | None)): None => None

trait BoxedResult
  fun @f(): Any val

class NumberResult is BoxedResult
  fun @f(): U64 => 7

// Two classes, so the trait doesn't tell the compiler which function runs.
trait Several
  fun @f(): (U64 | None)

class SeveralNone is Several
  fun @f(): None => None

class SeveralNumber is Several
  fun @f(): U64 => 3

// One class, so the compiler can tell which function runs. That function
// returns void and the trait's returns a value.
trait Single
  fun @f(): (U64 | None)

class SingleNone is Single
  fun @f(): Nothing => None

// `Both` has two traits that declare different results for the same function.
trait ReturnsUnion
  fun @f(x: U8): (U64 | None)

trait ReturnsNone
  fun @f(x: U8): None

class Both is (ReturnsUnion & ReturnsNone)
  fun @f(x: Any val): None => None

class OnlyUnion is ReturnsUnion
  fun @f(x: Any val): U64 => 9

// The call through the intersection passes a pointer. NumberOnly's function
// takes a number, and no value of the intersection is a NumberOnly.
trait val TakesNumber
  fun @f(x: U8): U8

trait val TakesUnion
  fun @f(x: (U8 | None)): U8

class val TakesEither is (TakesNumber & TakesUnion)
  fun @f(x: (U8 | None)): U8 => 3

class val NumberOnly is TakesNumber
  fun @f(x: U8): U8 => x

trait Generic[A]
  fun @f(x: U8): A
  fun @g(): (A | None)

class GenericNone is Generic[None]
  fun @f(x: Any val): None => None
  fun @g(): None => None

class GenericUnion is Generic[(U64 | None)]
  fun @f(x: Any val): None => None
  fun @g(): None => None

trait OwnTypeParameter
  fun @f[A: Any val](x: U8, y: A): (A | None)

class OwnNone is OwnTypeParameter
  fun @f[A: Any val](x: Any val, y: A): None => None

class OwnValue is OwnTypeParameter
  fun @f[A: Any val](x: Any val, y: A): A => y

class MemberUnion
  fun @f(): (U64 | None) => 5

class MemberNone
  fun @f(): None => None

trait Sum
  fun @f(x: U8, y: U16): U64

class SumAny is Sum
  fun @f(x: Any val, y: Any val): U64 =>
    match (x, y)
    | (let u: U8, let v: U16) => u.u64() + v.u64()
    else 0
    end

// A call to a function that returns void has the value None whatever the
// function does, so these functions store what they get in C.
trait Note
  fun @f(x: U8, y: U16): None

class NoteAny is Note
  fun @f(x: Any val, y: Any val): None =>
    match (x, y)
    | (let u: U8, let v: U16) =>
      @forwarding_wrapper_note(u.u64() + v.u64())
    end

trait FloatResult
  fun @f(x: U8): F64

primitive FloatAny is FloatResult
  fun @f(x: Any val): F64 =>
    match x
    | let u: U8 => u.f64() + 0.5
    else 0
    end

// The class has the trait's own signatures, so no call needs a wrapper.
trait SameOneClass
  fun @value(x: U8): U64
  fun @none(x: U8): None

class SameOnly is SameOneClass
  fun @value(x: U8): U64 => x.u64() + 1
  fun @none(x: U8): None => @forwarding_wrapper_note(x.u64() + 2)

trait SameTwoClasses
  fun @value(x: U8): U64
  fun @none(x: U8): None

class SameFirst is SameTwoClasses
  fun @value(x: U8): U64 => x.u64() + 3
  fun @none(x: U8): None => @forwarding_wrapper_note(x.u64() + 4)

class SameSecond is SameTwoClasses
  fun @value(x: U8): U64 => x.u64() + 5
  fun @none(x: U8): None => @forwarding_wrapper_note(x.u64() + 6)

trait PairOrNumber
  fun @f(a: U8, b: String): Any val

class val TupleResult is PairOrNumber
  fun @f(a: U8, b: String): (TupleResult val, U8) =>
    (TupleResult, a + b.size().u8())

class val NumberForPair is PairOrNumber
  fun @f(a: U8, b: String): U64 => 3

actor Main
  new create(env: Env) =>
    let one: One val = OneAny
    env.out.print("one: " + one.f(42).string())

    let middle: Middle val = MiddleAny
    env.out.print("middle: " + middle.f(1000, 42, 20000).string())

    for m in [as Mixed val: MixedNumber; MixedNone].values() do
      env.out.print("mixed: " + show(m.f(1, (2, 300), true)))
    end

    let boxed: BoxedResult val = NumberResult
    env.out.print("boxed result: " + show(boxed.f()))

    for s in [as Several val: SeveralNone; SeveralNumber].values() do
      env.out.print("several: " + show(s.f()))
    end

    let single: Single val = SingleNone
    env.out.print("single: " + show(single.f()))

    for r in [as ReturnsUnion val: Both; OnlyUnion].values() do
      env.out.print("returns union: " + show(r.f(1)))
    end
    let returns_none: ReturnsNone val = Both
    env.out.print("returns none: " + show(returns_none.f(1)))
    let returns_both: (ReturnsUnion val & ReturnsNone val) = Both
    env.out.print("returns both: " + show(returns_both.f(1)))

    let either: (TakesUnion & TakesNumber) = TakesEither
    let number_only: TakesNumber = NumberOnly
    env.out.print("one member: " + either.f(None).string() + " " +
      number_only.f(4).string())

    let generic_none: Generic[None] val = GenericNone
    env.out.print("generic none: " + show(generic_none.f(1)) + " " +
      show(generic_none.g()))
    let generic_union: Generic[(U64 | None)] val = GenericUnion
    env.out.print("generic union: " + show(generic_union.f(1)) + " " +
      show(generic_union.g()))

    for o in [as OwnTypeParameter val: OwnNone; OwnValue].values() do
      env.out.print("own type parameter: " + show(o.f[U64](1, 8)) + " " +
        show(o.f[None](1, None)))
    end

    for u in [as (MemberUnion val | MemberNone val): MemberUnion; MemberNone]
      .values()
    do
      env.out.print("union: " + show(u.f()))
    end

    for p in [as PairOrNumber val: TupleResult; NumberForPair].values() do
      match p.f(1, "x")
      | (let t: TupleResult, let n: U8) =>
        env.out.print("pair result: " + n.string())
      | let n: U64 => env.out.print("pair result: " + n.string())
      else
        env.out.print("pair result: wrong")
      end
    end

    let sum: Sum val = SumAny
    env.out.print("sum from C: " +
      @forwarding_wrapper_sum(addressof sum.f, 4, 500).string())

    for s in [as Several val: SeveralNone; SeveralNumber].values() do
      env.out.print("several from C: " +
        show(@forwarding_wrapper_object(addressof s.f)))
    end

    let note: Note val = NoteAny
    note.f(1, 600)
    env.out.print("note: " + @forwarding_wrapper_noted().string())
    @forwarding_wrapper_void(addressof note.f, 2, 700)
    env.out.print("note from C: " + @forwarding_wrapper_noted().string())

    let float: FloatResult val = FloatAny
    env.out.print("float: " + float.f(3).string())

    let only: SameOneClass val = SameOnly
    let only_value = only.value(10)
    only.none(10)
    env.out.print("same signature: " + only_value.string() + " " +
      @forwarding_wrapper_noted().string())

    for s in [as SameTwoClasses val: SameFirst; SameSecond].values() do
      let value = s.value(10)
      s.none(10)
      env.out.print("same signature: " + value.string() + " " +
        @forwarding_wrapper_noted().string())
    end

  fun show(x: Any val): String =>
    match x
    | let u: U64 => u.string()
    | None => "none"
    else "wrong"
    end
