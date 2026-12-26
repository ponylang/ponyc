// The ^ that E2 has and A2 doesn't is inside three type aliases, and
// Keep[A2, A2] and Keep[A2, E2] are different types. The traces of tuple and
// plain in a Keep[A2, E2] have to find a Two, which provides only T1[A2, E2],
// and follow its fields.

class X
type A0 is (X iso, None)
type E0 is (X iso^, None)
type A1 is (A0, None)
type E1 is (E0, None)
type A2 is (A1, None)
type E2 is (E1, None)

trait T2[A, B: #any*]
trait T1[A, B: #any*] is T2[A, B]

class One is T1[A2, A2]

class Two is T1[A2, E2]
  let s: String
  new create(i: USize) => s = Text(i)

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

class Keep[A, B: #any*]
  var tuple: ((U8, T2[A, B]) | (U16, None)) = (U16(1), None)
  var plain: (T2[A, B] | String val | None) = None

  new create() => None
  fun ref set_tuple(x: T1[A, B]) => tuple = (U8(1), x)
  fun ref set_plain(x: T1[A, B]) => plain = x

  fun hit_tuple(i: USize): Bool =>
    match tuple
    | (let _: U8, let two: Two box) => two.s == Text(i)
    else
      false
    end

  fun hit_plain(i: USize): Bool =>
    match plain
    | let two: Two box => two.s == Text(i)
    else
      false
    end

actor Main
  let _env: Env
  let _first: Keep[A2, A2] = Keep[A2, A2]
  let _holds: Array[Keep[A2, E2]] = _holds.create()
  new create(env: Env) =>
    _env = env
    _first.set_tuple(One)
    _first.set_plain(One)
    _first.hit_tuple(0)
    _first.hit_plain(0)
    var i: USize = 0
    while i < 100 do
      let k = Keep[A2, E2]
      k.set_tuple(Two(i))
      k.set_plain(Two(i))
      _holds.push(k)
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
    var tuples: USize = 0
    var plains: USize = 0
    for (i, hold) in _holds.pairs() do
      if hold.hit_tuple(i) then tuples = tuples + 1 end
      if hold.hit_plain(i) then plains = plains + 1 end
    end
    _env.out.print("tuple " + tuples.string() + " plain " + plains.string())
