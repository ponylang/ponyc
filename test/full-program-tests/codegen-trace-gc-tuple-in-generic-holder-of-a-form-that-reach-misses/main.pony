// f[X iso] and f[X iso^] share their code, and so do W[X iso] and W[X iso^]. The
// code has only one of T[X iso, X iso] and T[X iso^, X iso]. The traces have to
// find the member that holds the object of the other form, and follow its
// fields.

class X

trait T[A, B]

class One is T[X iso, X iso]
  let s: String
  new create(i: USize) => s = Text(i)

class Two is T[X iso^, X iso]
  let s: String
  new create(i: USize) => s = Text(i)

class Other

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

interface Get
  fun tuple(): String
  fun plain(): String

class W[A: Any #any]
  let _tuple: ((U8, T[A, X iso]) | (U16, None))
  let _plain: (T[A, X iso] | Other tag)

  new create(in_tuple: T[A, X iso], in_plain: T[A, X iso]) =>
    _tuple = (U8(1), in_tuple)
    _plain = in_plain

  fun tuple(): String =>
    match _tuple
    | (let _: U8, let t: One box) => t.s
    | (let _: U8, let t: Two box) => t.s
    else
      "none"
    end

  fun plain(): String =>
    match _plain
    | let t: One box => t.s
    | let t: Two box => t.s
    else
      "none"
    end

actor Main
  let _env: Env
  let _list: Array[Get] = _list.create()

  new create(env: Env) =>
    _env = env
    Other
    var i: USize = 0
    while i < 100 do
      f[X iso](One(i), One(i))
      f[X iso^](Two(i), Two(i))
      i = i + 1
    end
    churn(20)

  fun ref f[A: Any #any](in_tuple: T[A, X iso], in_plain: T[A, X iso]) =>
    _list.push(W[A](in_tuple, in_plain))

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
    for (i, g) in _list.pairs() do
      if g.tuple() == Text(i / 2) then tuples = tuples + 1 end
      if g.plain() == Text(i / 2) then plains = plains + 1 end
    end
    _env.out.print("tuple " + tuples.string() + " plain " + plains.string())
