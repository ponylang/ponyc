// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing. No match takes a V out of these types
// as val, because the T box member differs from one of V's types only in a ^,
// and the compiler doesn't tell those apart in a match (ponylang/ponyc#8005). A
// match can take it as box, so the trace has to follow its fields.

class X

class G[A]

trait T[A: #any*, B: #any*]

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
    G[Two]
    G[Mid]
    G[Three]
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

// Two and Three are one type, but comparing them takes ponyc too many steps. It
// can compare each with Mid. A generic type with all three as its type argument
// makes the program take the fallback in tracing (takes_fallback in
// gentrace.c).
interface Mid
  fun turn(): Mid
  fun swap(): Mid

interface R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]

interface R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]

type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]
