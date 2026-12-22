// A tuple that is read from a field through a `box` or `val` receiver and then
// used as an interface keeps its elements.

class _Fields
  let pair: (Array[U8] ref, U8) = ([1], 2)
  let nested: ((Array[U8] ref, Bool), Bool) = (([3], true), false)
  let text: (String iso, U8) = (recover String .> append("4") end, 5)

  fun returned(): Any box =>
    pair

class _Generic[A: Any #read]
  let _pair: (A, U8)

  new create(a: A) =>
    _pair = (a, 6)

  fun returned(): Any box =>
    _pair

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out

    let fields: _Fields box = _Fields
    let boxed: Any box = fields.pair
    _show("box receiver", boxed)
    _show("argument", fields.pair)
    _show("returned", fields.returned())
    _show("generic", _Generic[Array[U8]]([7]).returned())

    let boxed_nested: Any box = fields.nested
    match boxed_nested
    | ((let a: Array[U8] box, let b: Bool box), let c: Bool box) =>
      _print("nested", _first(a) + " " + b.string() + " " + c.string())
    else
      _print("nested", "wrong type")
    end

    let shared: _Fields val = recover _Fields end
    _receive(shared.text)

  be _receive(a: Any val) =>
    match a
    | (let s: String val, let b: U8 val) =>
      _print("val receiver", s + " " + b.string())
    else
      _print("val receiver", "wrong type")
    end

  fun _first(a: Array[U8] box): String =>
    try a(0)?.string() else "empty" end

  fun _show(name: String, a: Any box) =>
    match a
    | (let x: Array[U8] box, let y: U8 box) =>
      _print(name, _first(x) + " " + y.string())
    else
      _print(name, "wrong type")
    end

  fun _print(name: String, value: String) =>
    _out.print(name + ": " + value)
