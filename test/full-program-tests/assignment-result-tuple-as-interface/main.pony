// The old value of a tuple field is used as an interface. The assignment goes
// through a `trn` or `iso` receiver, so the old value has other capabilities
// than a read of the field.

class _Fields
  var pair: (Array[U8] ref, U8) = ([1], 2)
  var other: (Array[U8] ref, U8) = ([3], 4)
  var nested: ((Array[U8] ref, Bool), Bool) = (([5], true), false)
  var unused: (Array[U8] ref, U16) = ([17], 18)

  fun trn replace(): Any box =>
    pair = (recover [6] end, 7)

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out

    let fields: _Fields trn = recover trn _Fields end
    let old: Any box = (fields.pair = (recover [8] end, 9))
    _show("trn", old)
    _show("new value", fields.pair)

    let both: Any box =
      ((fields.pair, fields.other) =
        ((recover [10] end, 11), (recover [12] end, 13)))
    match both
    | ((let a: Array[U8] box, let b: U8 box),
      (let c: Array[U8] box, let d: U8 box)) =>
      _print("two fields",
        _first(a) + " " + b.string() + " " + _first(c) + " " + d.string())
    else
      _print("two fields", "wrong type")
    end

    let old_nested: Any box =
      (fields.nested = ((recover [14] end, false), true))
    match old_nested
    | ((let a: Array[U8] box, let b: Bool box), let c: Bool box) =>
      _print("nested", _first(a) + " " + b.string() + " " + c.string())
    else
      _print("nested", "wrong type")
    end

    _show("returned", (recover trn _Fields end).replace())

    // Nothing uses the old value.
    fields.unused = (recover [19] end, 20)
    _print("unused", _first(fields.unused._1) + " " + fields.unused._2.string())

    let isolated: _Fields iso = recover iso _Fields end
    let opaque: Any tag = (isolated.pair = (recover [15] end, 16))
    _print("iso", if opaque is None then "none" else "tuple" end)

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
