use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing. The struct in Holder's tuple has no
// type descriptor in its memory. Its trace must keep the String alive.

class G[A]

struct S
  let s: String
  new create(i: USize) => s = "payload " + i.string()

class Holder
  let h: ((S ref, U8) | None)
  new create(i: USize) => h = (S(i), 1)

actor Sink
  let _out: OutStream
  let _kept: Array[Holder] = []

  new create(out: OutStream) => _out = out

  be take(h: Holder iso) => _kept.push(consume h)

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    var good: USize = 0

    for (i, k) in _kept.pairs() do
      match k.h
      | (let s: S ref, let n: U8) =>
        if s.s == ("payload " + i.string()) then good = good + 1 end
      end
    end

    _out.print(good.string() + " good")

actor Main
  new create(env: Env) =>
    G[Two]
    G[Mid]
    G[Three]
    let sink = Sink(env.out)

    var i: USize = 0

    while i < 20_000 do
      sink.take(recover Holder(i) end)
      i = i + 1
    end

    sink.collect()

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
