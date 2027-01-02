use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing. The T tag member of _held could hold
// another actor's object, so _held's trace can't read a U box's fields in
// general. A C provides U and not T, so the match check proves that no T is a
// C, and code can match a C box out of _held. The trace finds that with the
// match check and traces a C's fields. Main garbage collects and allocates
// between reads; if the String were freed, Main would read other data in its
// place.

trait T

trait U
  fun text(): String box

class G[A]

class C is U
  var s: String ref = String
  fun text(): String box => s

actor Main
  var _held: (T tag | U box)

  new create(env: Env) =>
    G[Two]
    G[Mid]
    G[Three]
    let c: C ref = C
    c.s.append("held")
    _held = c
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    let junk = Array[String ref]
    var i: USize = 0
    while i < 1000 do
      junk.push(String.>append("xxxxx"))
      i = i + 1
    end

    let good =
      match _held
      | let c: C box => c.text() == "held"
      else
        false
      end

    if not good then
      @pony_exitcode(2)
    elseif n == 0 then
      @pony_exitcode(1)
    else
      next(n - 1)
    end

// The types below have guard() because TwoGuard has an iftype guard. Without
// it, ponyc can compare all of them, and this program no longer tests types
// that ponyc can't compare.
interface TwoGuard
  fun guarded[TG: Any val](): (U8 | None)
  fun guarded[TG: Any val](): U8 iftype TG <: U8

// Two and Three are one type, but comparing them takes ponyc too many steps. It
// can compare each with Mid. A generic type with all three as its type argument
// makes the program take the fallback in tracing (takes_fallback in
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

type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]
