// These unions of tuples are stored in place. The None beside an object tells
// that code can read the object, so tracing has to follow its fields, although
// the other tuple holds an object as tag. Main keeps some in arrays, and Keeper
// gets some in messages.

class C
  let s: String
  new create(i: USize) => s = Text(i)

struct S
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
type StructRef is (((U8 | None), S ref) | (U8, S tag))
type StructVal is (((U8 | None), S val) | (U8, S tag))

actor Keeper
  let _out: OutStream
  let _vals: Array[Val] = _vals.create()

  new create(out: OutStream) => _out = out

  be take(t: Val) => _vals.push(t)

  be churn(n: USize) =>
    Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var good: USize = 0
    for (i, t) in _vals.pairs() do
      match t
      | (None, let c: C val) => if c.s == Text(i) then good = good + 1 end
      end
    end
    _out.print("sent " + good.string())

actor Main
  let _env: Env
  let _refs: Array[Ref] = _refs.create()
  let _struct_refs: Array[StructRef] = _struct_refs.create()
  let _struct_vals: Array[StructVal] = _struct_vals.create()

  new create(env: Env) =>
    _env = env
    var i: USize = 0
    while i < 500 do
      _refs.push((None, C(i)))
      _struct_refs.push((None, S(i)))
      _struct_vals.push((None, recover val S(i) end))
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var good: USize = 0
    for (i, t) in _refs.pairs() do
      match t
      | (None, let c: C box) => if c.s == Text(i) then good = good + 1 end
      end
    end
    _env.out.print("class ref " + good.string())

    good = 0
    for (i, t) in _struct_refs.pairs() do
      match t
      | (None, let c: S box) => if c.s == Text(i) then good = good + 1 end
      end
    end
    _env.out.print("struct ref " + good.string())

    good = 0
    for (i, t) in _struct_vals.pairs() do
      match t
      | (None, let c: S box) => if c.s == Text(i) then good = good + 1 end
      end
    end
    _env.out.print("struct val " + good.string())

    let keeper = Keeper(_env.out)
    var i: USize = 0
    while i < 500 do
      keeper.take((None, recover val C(i) end))
      i = i + 1
    end
    keeper.churn(20)
