use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Main uses Fallback with types that ponyc can't compare (Two and Three below),
// so the program takes the fallback in tracing. A K is an S[X iso]. Main sends
// each K as the second element of a Held, beside a B. The other tuple type in
// Held has a K tag in that place. A match on a B takes the K out as an S[X iso]
// val, so Sink's trace has to follow the K's fields.
//
// The exit code is 1 if every payload is still right, 7 if no K arrived, and 9
// if a payload is wrong or missing.

class X
  let s: String
  new iso create(i: USize) => s = "payload " + i.string()

class G[T: #any*]
interface S[T: #any*]
  fun payload(): String
  fun f(): G[T] val
class K
  let x: X
  new create(x': X iso) => x = consume x'
  fun payload(): String => x.s
  fun f(): G[X iso] val => recover G[X iso] end

trait HasA
  fun a()
trait HasB
  fun b()
class B is HasB
  fun b() => None

type Held is ((HasA val, K tag) | (HasB val, S[X iso] val))

actor Sink
  let _ks: Array[S[X iso] val] = []

  be take(h: Held) =>
    match h
    | (let b: B val, let k: S[X iso] val) => _ks.push(k)
    end

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    var good: USize = 0

    for (i, k) in _ks.pairs() do
      if k.payload() == ("payload " + i.string()) then good = good + 1 end
    end

    let code: I32 =
      if good == 20_000 then 1 elseif _ks.size() == 0 then 7 else 9 end
    @pony_exitcode(code)

actor Main
  new create(env: Env) =>
    Fallback[Two]
    Fallback[Mid]
    Fallback[Three]
    let sink = Sink
    let b: B val = recover val B end
    var i: USize = 0

    while i < 20_000 do
      let a: Any val = recover val K(X(i)) end
      match a
      | let s: S[X iso] val => sink.take((b, s))
      end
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
