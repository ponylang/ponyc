class D
  let _out: OutStream
  let _name: String

  new create(out: OutStream, name': String) =>
    _out = out
    _name = name'
    _out.print("make " + _name)

  fun name(): String =>
    _name

  fun dispose() =>
    _out.print("dispose " + _name)

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out

    _out.print("-- sequential --")
    let seq_res =
      with a = D(_out, "1"), b = D(_out, "2"), c = D(_out, "3") do
        let s: String = "body " + a.name() + b.name() + c.name()
        _out.print(s)
        s
      end
    _out.print("result " + seq_res)

    _out.print("-- nested tuple --")
    with
      a = D(_out, "1"),
      (b, (c, d)) = (D(_out, "2"), (D(_out, "3"), D(_out, "4"))),
      e = D(_out, "5")
    do
      _out.print(
        "body " + a.name() + b.name() + c.name() + d.name() + e.name())
    end

    _out.print("-- error in init --")
    try
      with a = D(_out, "1"), b = _fail()?, c = D(_out, "3") do
        _out.print("body")
      end
    else
      _out.print("caught")
    end

    _out.print("-- break in init --")
    var ran = false
    while not ran do
      ran = true
      with
        a = D(_out, "1"),
        b = (if ran then break end; D(_out, "2")),
        c = D(_out, "3")
      do
        _out.print("body")
      end
    end
    _out.print("after break")

    _out.print("-- continue in init --")
    var count: USize = 0
    while count < 2 do
      count = count + 1
      with
        a = D(_out, "1"),
        b = (if count == 1 then continue end; D(_out, "2")),
        c = D(_out, "3")
      do
        _out.print("body")
      end
    end
    _out.print("after continue")

    _out.print("-- return in init --")
    _return_in_init(true)
    _out.print("after return")

  fun _fail(): D ? =>
    _out.print("fail")
    error

  fun _return_in_init(stop: Bool) =>
    with
      a = D(_out, "1"),
      b = (if stop then return end; D(_out, "2")),
      c = D(_out, "3")
    do
      _out.print("body")
    end
