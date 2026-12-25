// G is used with X iso and with X iso^, so the program takes the fallback in
// tracing (takes_fallback in gentrace.c). No match takes a V out of these types
// as val, because the T box member can hold a V too. A match can take it as
// box, so the trace has to follow its fields.

class X

class G[A]

trait T[A, B]

trait U[A, B]

class V is (T[X iso^, X iso] & U[X iso, X iso])
  let s: String
  new create(i: USize) => s = Text(i)

class Other is T[X iso^, X iso^]

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

type Plain is (V val | T[X iso^, X iso^] box)
type InTuple is ((Any val, (V val | T[X iso^, X iso^] box)) | None)

actor Main
  let _env: Env
  let _plain: Array[Plain] = _plain.create()
  let _in_tuple: Array[InTuple] = _in_tuple.create()

  new create(env: Env) =>
    _env = env
    G[X iso]
    G[X iso^]
    _plain.push(Other)
    var i: USize = 0
    while i < 100 do
      _plain.push(recover val V(i) end)
      _in_tuple.push((U8(1), recover val V(i) end))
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
    for (i, x) in _plain.pairs() do
      match x
      | let v: V box => if v.s == Text(i - 1) then good = good + 1 end
      end
    end
    _env.out.print("plain " + good.string())

    good = 0
    for (i, x) in _in_tuple.pairs() do
      match x
      | (_, let v: V box) => if v.s == Text(i) then good = good + 1 end
      end
    end
    _env.out.print("in a tuple " + good.string())
