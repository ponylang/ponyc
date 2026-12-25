// Hold[X iso] and Hold[X iso^] share their code. R is recursive and holds an
// iso, so the compiler can't list all forms of a T[A, R]. The call of name
// still has to run the method of a V, and the trace of a Hold has to follow the
// fields of a V and of the Data next to it.

class X
type R is (X iso | Array[R])

trait T[A, B]
  fun name(): String

class V is T[X iso^, R]
  let s: String
  new create(i: USize) => s = Text(i)
  fun name(): String => "V " + s

class K is T[X iso, R]
  let s: String
  new create(i: USize) => s = Text(i)
  fun name(): String => "K " + s

class Data
  let s: String
  new create(i: USize) => s = Text(i)

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

class Hold[A]
  let t: ((U8, T[A, R], Data) | (U16, None, None))
  let plain: T[A, R]

  new create(in_tuple: T[A, R], plain': T[A, R], i: USize) =>
    t = (U8(1), in_tuple, Data(i))
    plain = plain'

  fun good(name: String, i: USize): Bool =>
    (let in_tuple, let beside) =
      match t
      | (_, let k: K box, let d: this->Data) => (k.name(), d.s)
      | (_, let v: V box, let d: this->Data) => (v.name(), d.s)
      else
        ("none", "none")
      end
    let expected: String = name + " " + Text(i)
    (in_tuple == expected) and (beside == Text(i)) and
      (plain.name() == expected)

actor Main
  let _env: Env
  let _ks: Array[Hold[X iso]] = _ks.create()
  let _vs: Array[Hold[X iso^]] = _vs.create()

  new create(env: Env) =>
    _env = env
    var i: USize = 0
    while i < 100 do
      _ks.push(Hold[X iso](K(i), K(i), i))
      _vs.push(Hold[X iso^](V(i), V(i), i))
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
    var ks: USize = 0
    var vs: USize = 0
    for (i, h) in _ks.pairs() do if h.good("K", i) then ks = ks + 1 end end
    for (i, h) in _vs.pairs() do if h.good("V", i) then vs = vs + 1 end end
    _env.out.print("K " + ks.string() + " V " + vs.string())
