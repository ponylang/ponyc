use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

// Main uses Fallback with types that ponyc can't compare (Long and Short
// below), so the program takes the fallback in tracing. A Hold[X iso] holds a
// One, which is a T[X iso] and not a T[X iso^]. A Hold[X iso^] holds a Two, and
// that is the reverse. Each trace has to find the tuple member that holds the
// object, and follow its fields.

class X

trait T[A: #any*]

// The exit code is 1 in any case, because the program finalizes every object
// that is left when it stops.
class Mark
  fun _final() => @pony_exitcode(1)

class One is T[X iso]
  let mark: Mark = Mark

class Two is T[X iso^]
  let s: String
  new create(i: USize) => s = Text(i)

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

class Hold[A: #any*]
  let t: ((U8, T[A]) | (U16, None))
  new create(t': ((U8, T[A]) | (U16, None))) => t = t'

actor Main
  let _env: Env
  // These are Any, so that the compiler finds T[X iso] and T[X iso^] only
  // through the Holds.
  let _first: Any ref = Hold[X iso]((U8(1), One))
  let _holds: Array[Any ref] = _holds.create()

  new create(env: Env) =>
    Fallback[Long]
    Fallback[Mid]
    Fallback[Short]
    _env = env
    var i: USize = 0
    while i < 100 do
      _holds.push(Hold[X iso^]((U8(1), Two(i))))
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String.>append("junk in ").>append(i.string()) end)
      i = i + 1
    end
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var good: USize = 0
    for (i, hold) in _holds.pairs() do
      match try (hold as Hold[X iso^] box).t else (U16(0), None) end
      | (let _: U8, let two: Two box) =>
        if two.s == Text(i) then good = good + 1 end
      end
    end
    let one = if @pony_get_exitcode() == 0 then "kept" else "freed" end
    _env.out.print(good.string() + ", mark of One " + one)

class Fallback[A]

// The types below have guard() because TwoGuard has an iftype guard. Without
// it, ponyc can compare all of them, and this program no longer tests types
// that ponyc can't compare.
interface TwoGuard
  fun guarded[TG: Any val](): (U8 | None)
  fun guarded[TG: Any val](): U8 iftype TG <: U8

// Long and Short are one type, but comparing them takes ponyc too many steps.
// It can compare each with Mid. A generic type with all three as its type
// argument makes the program take the fallback in tracing (takes_fallback in
// gentrace.c).
interface Mid
  fun turn(): Mid
  fun swap(): Mid
  fun guard(): TwoGuard

interface R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]
  fun guard(): TwoGuard

interface R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]
  fun guard(): TwoGuard

type Long is R5[U8, U16, U32, U64, U128]
type Short is R3[U8, U16, U32]
