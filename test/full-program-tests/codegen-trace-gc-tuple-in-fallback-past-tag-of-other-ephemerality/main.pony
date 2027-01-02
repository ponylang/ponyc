// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing. A K is an S[X iso^], so the S[X iso]
// tag member can't hold one. A match on a BD takes the K out of the second
// tuple member, because a BD is never an A1. So the trace has to follow the K's
// fields when the first element is a BD.

class X

trait A1
trait B1
class val BD is B1

trait S[A: #any*]

class val K is S[X iso^]
  let s: String
  new val create(i: USize) => s = Text(i)

class Other is S[X iso]

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

class G[A]

type Held is ((A1 val, S[X iso] tag) | (B1 val, K val))

actor Main
  let _env: Env
  let _held: Array[Held] = _held.create()
  let _other: S[X iso] tag = Other

  new create(env: Env) =>
    _env = env
    G[Two]
    G[Mid]
    G[Three]
    var i: USize = 0
    while i < 100 do
      _held.push((BD, K(i)))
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
    for (i, held) in _held.pairs() do
      match held
      | (let _: BD, let k: K) => if k.s == Text(i) then good = good + 1 end
      end
    end
    _env.out.print(good.string())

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
