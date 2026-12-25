// Hold[X iso] and Hold[X iso^] share their code, and its traces have the types
// of only one of them. In a Hold[X iso], `reordered` holds an
// Array[(X iso | None)] and `borrowed` an Array[X iso!]. In a Hold[X iso^],
// they hold an Array[(None | X iso^)] and an Array[X iso]. The traces still
// have to find the tuple member that holds the value, and follow the fields of
// the Data in it.

class X

class Data
  let s: String
  new create(i: USize) => s = Text(i)

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

type InTuple[T] is ((U8, T, Data) | (U16, None, None))

class Hold[A: Any #any]
  let reordered: InTuple[Array[(A | None)]]
  let borrowed: InTuple[Array[A!]]

  new create(reordered': InTuple[Array[(A | None)]],
    borrowed': InTuple[Array[A!]])
  =>
    reordered = reordered'
    borrowed = borrowed'

  // How many of the two objects still have their string.
  fun good(i: USize): USize =>
    var n: USize = 0
    match reordered
    | (_, _, let d: this->Data) => if d.s == Text(i) then n = n + 1 end
    end
    match borrowed
    | (_, _, let d: this->Data) => if d.s == Text(i) then n = n + 1 end
    end
    n

actor Main
  let _env: Env
  let _first: Array[Hold[X iso]] = _first.create()
  let _second: Array[Hold[X iso^]] = _second.create()

  new create(env: Env) =>
    _env = env
    var i: USize = 0
    while i < 500 do
      _first.push(Hold[X iso]((U8(1), Array[(X iso | None)], Data(i)),
        (U8(1), Array[X iso!], Data(i))))
      _second.push(Hold[X iso^](
        (U8(1), Array[(None | X iso^)], Data(i)),
        (U8(1), Array[X iso], Data(i))))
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
    var first: USize = 0
    var second: USize = 0
    for (i, h) in _first.pairs() do first = first + h.good(i) end
    for (i, h) in _second.pairs() do second = second + h.good(i) end
    _env.out.print(first.string() + " " + second.string())
