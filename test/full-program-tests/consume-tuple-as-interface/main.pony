// A tuple that is consumed to another capability and then used as an
// interface keeps its elements.

type _Pair is (Array[U8] ref, U8)

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out

    let local: (I64, U8) = (1, 2)
    let boxed: Any box = consume box local
    _show("local", boxed)

    let argument: (I64, U8) = (3, 4)
    _show("argument", consume box argument)

    _show("generic", _generic[(I64, U8)]((5, 6)))

    let nested: ((I64, U8), Bool) = ((7, 8), true)
    let boxed_nested: Any box = consume box nested
    match boxed_nested
    | ((let a: I64 box, let b: U8 box), let c: Bool box) =>
      _print("nested", a.string() + " " + b.string() + " " + c.string())
    else
      _print("nested", "wrong type")
    end

    let alias: _Pair = ([9], 10)
    _show("alias", consume box alias)

    let branch: (I64, U8) = (11, 12)
    let joined: Any box =
      if env.args.size() > 0 then consume box branch else None end
    _show("branch", joined)

    // Nothing else in the program has the type of this consume.
    let only: (U16, U32) = (15, 16)
    let boxed_only: Any box = consume box only
    match boxed_only
    | (let a: Any box, let b: Any box) =>
      _print("only", _number(a) + " " + _number(b))
    else
      _print("only", "wrong type")
    end

    let sent: (String iso, U8) = (recover String .> append("13") end, 14)
    _receive(consume val sent)

  be _receive(a: Any val) =>
    match a
    | (let s: String val, let b: U8 val) =>
      _print("sent", s + " " + b.string())
    else
      _print("sent", "wrong type")
    end

  fun _generic[A: Any #read](a: A): Any box =>
    consume box a

  fun _number(a: Any box): String =>
    match a
    | let x: U16 box => x.string()
    | let x: U32 box => x.string()
    else "wrong type" end

  fun _show(name: String, a: Any box) =>
    match a
    | (let x: I64 box, let y: U8 box) =>
      _print(name, x.string() + " " + y.string())
    | (let x: Array[U8] box, let y: U8 box) =>
      _print(name, try x(0)?.string() else "empty" end + " " + y.string())
    else
      _print(name, "wrong type")
    end

  fun _print(name: String, value: String) =>
    _out.print(name + ": " + value)
