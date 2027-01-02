use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// The first elements tell the two members of a message apart, so code can read
// a G iso out of the second member although the first holds the same G as a
// tag. The receiver must then trace the G's fields. The program uses Fallback
// with types that ponyc can't compare (Two and Three below), so it takes the
// fallback in tracing.

class X
  let s: String
  new iso create(i: USize) => s = "payload " + i.string()

class G[A: #any*]
  let x: X
  new create(x': X iso) => x = consume x'

type Msg is (((U8, G[X iso] tag), U8) | ((U16, G[X iso] iso), U8))

actor Sink
  let _out: OutStream
  let _same: Array[G[X iso] iso] = []

  new create(out: OutStream) => _out = out

  be take(m: Msg) =>
    match consume m
    | ((let n: U16, let g: G[X iso] iso), let k: U8) => _same.push(consume g)
    end

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    var good: USize = 0

    for i in _same.keys() do
      try if _same(i)?.x.s == _text(i) then good = good + 1 end end
    end

    _out.print(good.string() + " good")

  fun _text(i: USize): String =>
    "payload " + i.string()

actor Main
  new create(env: Env) =>
    Fallback[Two]
    Fallback[Mid]
    Fallback[Three]
    let sink = Sink(env.out)

    var i: USize = 0

    while i < 20_000 do
      sink.take(((U16(1), recover iso G[X iso](X(i)) end), U8(2)))
      i = i + 1
    end

    sink.collect()

class Fallback[A]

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
