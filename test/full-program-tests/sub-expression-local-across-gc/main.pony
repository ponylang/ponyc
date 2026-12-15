use @pony_exitcode[None](code: I32)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

actor Main
  var _wrong: Bool = false

  new create(env: Env) =>
    after()
    after_two()
    inside()
    report()

  be report() =>
    if not _wrong then
      @pony_exitcode(1)
    end

  fun ref check(a: Array[U64] box, value: U64) =>
    try
      if (a(0)? != value) or (a(7)? != value) or (a.size() != 8) then
        _wrong = true
      end
    else
      _wrong = true
    end

  fun id(a: Array[U64]): Array[U64] => a

  fun collect() =>
    @pony_triggergc(@pony_ctx())
    let fill = Array[Array[U64]]
    var i: USize = 0
    while i < 1000 do
      fill.push(Array[U64].init(0, 8))
      i = i + 1
    end

  // The collection runs after a sub-expression whose local ended. The value
  // that the sub-expression gave to a local of the behaviour is still
  // reachable.
  be after() =>
    let a = (let z = Array[U64].init(43, 8); z)
    collect()
    check(a, 43)

  be after_two() =>
    let b = (let z = Array[U64].init(60, 8); z)
    let c = (let z = Array[U64].init(61, 8); z)
    collect()
    check(b, 60)
    check(c, 61)

  // The collection runs inside a sub-expression, while its local is the only
  // reference to the object.
  be inside() =>
    let r = id((let z = Array[U64].init(45, 8); collect(); z))
    check(r, 45)
