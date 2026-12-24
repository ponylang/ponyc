// A union of tuples that is stored in place, inside a tuple that is itself a
// member of a union, so it's in a box. Tracing the box has to find out which
// tuple of the inner union the value is: only the None says that the program
// can read the C.

class C
  let s: String
  new create(i: USize) => s = Text(i)

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

primitive Garbage
  fun apply() =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String.>append("junk in ").>append(i.string()) end)
      i = i + 1
    end

type Ref is (((U8 | None), C ref) | (U8, C tag))
type Val is (((U8 | None), C val) | (U8, C tag))

// Code can't read the C in the second one, so the two must not share a trace
// function.
type Readable is ((Ref, USize) | None)
type Opaque is ((((U8 | None), C tag), USize) | None)

type Deep is (((Ref, U8), USize) | None)

actor Keeper
  let _out: OutStream
  let _vals: Array[((Val, USize) | None)] = _vals.create()

  new create(out: OutStream) => _out = out

  be take(t: ((Val, USize) | None)) => _vals.push(t)

  be churn(n: USize) =>
    Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var good: USize = 0
    for t in _vals.values() do
      match t
      | ((None, let c: C val), let i: USize) =>
        if c.s == Text(i) then good = good + 1 end
      end
    end
    _out.print("sent " + good.string())

actor Main
  let _env: Env
  let _opaque: Array[Opaque] = _opaque.create()
  let _refs: Array[Readable] = _refs.create()
  let _deep: Array[Deep] = _deep.create()
  var _field: Readable = None

  new create(env: Env) =>
    _env = env
    var i: USize = 0
    while i < 500 do
      _opaque.push(((None, C(i)), i))
      _refs.push(((None, C(i)), i))
      _deep.push((((None, C(i)), 1), i))
      i = i + 1
    end
    _field = ((None, C(i)), i)
    churn(20)

  be churn(n: USize) =>
    Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun good(t: this->Readable): USize =>
    match t
    | ((None, let c: C box), let i: USize) =>
      if c.s == Text(i) then 1 else 0 end
    else 0
    end

  fun check() =>
    var refs: USize = 0
    for t in _refs.values() do refs = refs + good(t) end
    _env.out.print("array " + refs.string())
    _env.out.print("field " + good(_field).string())

    var deep: USize = 0
    for t in _deep.values() do
      match t
      | (((None, let c: C box), _), let i: USize) =>
        if c.s == Text(i) then deep = deep + 1 end
      end
    end
    _env.out.print("deep " + deep.string())
    _env.out.print("opaque " + _opaque.size().string())

    let keeper = Keeper(_env.out)
    var i: USize = 0
    while i < 500 do
      keeper.take(((None, recover val C(i) end), i))
      i = i + 1
    end
    keeper.churn(20)
