use @pony_exitcode[None](code: I32)

// Each value pattern has a type whose eq is a bare function. A bare eq has no
// receiver, so the capability of the pattern doesn't matter.

class Point
  let x: U32
  new create(x': U32) => x = x'
  fun @eq(that: Point box): Bool => that.x == 1

class IsoResult
  new iso create() => None
  fun @eq(that: IsoResult box): Bool => true

class TrnResult
  new trn create() => None
  fun @eq(that: TrnResult box): Bool => true

primitive TwoHundred
  fun @eq(that: U8): Bool => that == 200

primitive IsTrue
  fun @eq(that: Bool): Bool => that

primitive IsNone
  fun @eq(that: None): Bool => true

primitive MinusFive
  fun @eq(that: I8): Bool => that == -5

primitive MinusSeven
  fun @eq(that: I128): Bool => that == -7

primitive OneAndAHalf
  fun @eq(that: F32): Bool => that == 1.5

primitive ATuple
  fun @eq(that: (U8, Bool, U64)): Bool =>
    (that._1 == 200) and that._2 and (that._3 == 9)

struct Three
  var n: U8 = 3
  fun @eq(that: Three box): Bool => that.n == 3

actor AnActor
  fun @eq(that: Any tag): Bool => true

class Generic[A: Any #read]
  let a: A
  new create(a': A) => a = a'
  fun @eq(that: A): Bool => true

// The body of run is copied to both classes. Each copy calls its own eq.
trait MatchesThis
  fun @eq(that: U32): Bool
  fun ref run(x: U32): Bool => match x | this => true else false end

// The parameter of this eq has a wider type than the one in the trait.
class Wider is MatchesThis
  fun @eq(that: (U32 | None)): Bool =>
    match that
    | let u: U32 => u == 9
    | None => false
    end

class One is MatchesThis
  fun @eq(that: U32): Bool => that == 1

class Two is MatchesThis
  fun @eq(that: U32): Bool => that == 2

// The members of these intersections have different parameter types.
interface TakesU8
  fun @eq(that: U8): Bool

trait TakesU8OrNone
  fun @eq(that: (U8 | None)): Bool

class Seven is TakesU8OrNone
  fun @eq(that: (U8 | None)): Bool =>
    match that
    | let u: U8 => u == 7
    | None => true
    end

class Eight
  fun @eq(that: U8): Bool => that == 8

class Nothing is TakesU8OrNone
  fun @eq(that: (U8 | None)): Bool => false

primitive Make
  fun apply(): (TakesAny iso^ & AlsoTakesAny iso^) => Both

interface TakesAny
  fun @eq(that: Any box): Bool

trait AlsoTakesAny
  fun @eq(that: Any box): Bool

class Both is AlsoTakesAny
  new iso create() => None
  fun @eq(that: Any box): Bool => true

actor Main
  var _failed: Bool = false

  new create(env: Env) =>
    let one: Point ref = Point(1)
    check(true, match one | one => true else false end)
    check(false, match Point(2) | one => true else false end)

    let result: IsoResult ref = IsoResult
    check(true, match result | IsoResult => true else false end)

    let trn_result: TrnResult ref = TrnResult
    check(true, match trn_result | TrnResult => true else false end)

    check(true, match U8(200) | TwoHundred => true else false end)
    check(false, match U8(100) | TwoHundred => true else false end)

    check(true, match true | IsTrue => true else false end)
    check(false, match false | IsTrue => true else false end)
    check(true, match one_or_none(false) | IsNone => true else false end)
    check(false, match one_or_none(true) | IsNone => true else false end)
    check(true, match I8(-5) | MinusFive => true else false end)
    check(true, match I128(-7) | MinusSeven => true else false end)
    check(false, match I128(7) | MinusSeven => true else false end)
    check(true, match F32(1.5) | OneAndAHalf => true else false end)
    check(true, match (U8(200), true, U64(9)) | ATuple => true else false end)
    check(false, match (U8(200), true, U64(8)) | ATuple => true else false end)
    let boxed: Any val = (U8(200), true, U64(9))
    check(true, match boxed | ATuple => true else false end)

    let three: Three ref = Three
    check(true, match three | three => true else false end)

    let an_actor = AnActor
    check(true, match "x" | an_actor => true else false end)

    let generic: Generic[U32] ref = Generic[U32](3)
    check(true, match U32(1) | generic => true else false end)

    let as_iso: One iso = recover One end
    check(true, match U32(1) | as_iso => true else false end)
    let as_tag: One tag = One
    check(true, match U32(1) | as_tag => true else false end)

    check(true, One.run(1))
    check(false, One.run(2))
    check(false, Two.run(1))
    check(true, Two.run(2))
    check(true, Wider.run(9))
    check(false, Wider.run(8))
    check(true, in_generic[One](One, 1))
    check(false, in_generic[Two](Two, 1))

    check(true, match (U32(1), U32(2)) | (One, Two) => true else false end)
    check(false, match (U32(1), U32(1)) | (One, Two) => true else false end)

    let as_interface: TakesAny ref = Both
    check(true, match one | as_interface => true else false end)

    let both: (TakesAny ref & AlsoTakesAny ref) = Both
    check(true, match both | Make() => true else false end)

    let seven: (TakesU8 ref & TakesU8OrNone ref) = Seven
    let nothing: (TakesU8OrNone ref & TakesU8 ref) = Nothing
    check(true, match U8(7) | seven => true else false end)
    check(false, match U8(8) | seven => true else false end)
    check(false, match U8(7) | nothing => true else false end)
    let none: (U8 | None | String) = None
    check(true, match none | seven => true else false end)

    // One member of the union is an intersection.
    let members: Array[(Eight | (TakesU8 & TakesU8OrNone))] =
      [as (Eight | (TakesU8 & TakesU8OrNone)): Eight; Seven]
    for (i, member) in members.pairs() do
      check(i == 0, match U8(8) | member => true else false end)
      check(i == 1, match U8(7) | member => true else false end)
    end

    if not _failed then
      @pony_exitcode(1)
    end

  fun one_or_none(one: Bool): (U8 | None) =>
    if one then U8(1) else None end

  fun in_generic[A: MatchesThis ref](a: A, x: U32): Bool =>
    match x | a => true else false end

  fun ref check(expected: Bool, actual: Bool) =>
    if expected != actual then
      _failed = true
    end
