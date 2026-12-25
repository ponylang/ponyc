// G is used with X iso and with X iso^, so the program takes the fallback in
// tracing (takes_fallback in gentrace.c). A K is an S[X iso^], and an S[X iso]
// tag member can hold one at run time. A match on a BD takes the K out of the
// second tuple member, because a BD is never an A1. So the trace has to follow
// the K's fields when the first element is a BD.

class X

trait A1
trait B1
class val BD is B1

trait S[A]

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
    G[X iso]
    G[X iso^]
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
