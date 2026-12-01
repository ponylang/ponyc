// The caller has an array named y that it uses after the call: a local in
// one behavior and a parameter in the other. The default argument declares a
// local y of another type, calls pony_triggergc, then allocates arrays in a
// loop and keeps them. The collection runs at the loop's poll. If the
// collection does not keep the caller's y, the new arrays can reuse its
// memory and change its contents. The program exits with the number of
// checks that fail.
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

primitive P
  fun churn(x: USize = (
    let y = USize(7)
    @pony_triggergc(@pony_ctx())
    let keep = Array[Array[U64]]
    var i: USize = 0
    while i < 1000 do
      keep.push(Array[U64].init(0, 8))
      i = i + 1
    end
    y + keep.size())): USize
  =>
    x

actor Main
  let _env: Env
  var _wrong: I32 = 0

  new create(env: Env) =>
    _env = env
    local()
    param(recover Array[U64].init(42, 8) end)

  be local() =>
    let y = Array[U64].init(42, 8)
    let r = P.churn()
    check(y, r)

  be param(y: Array[U64] iso) =>
    let r = P.churn()
    check(consume y, r)
    _env.exitcode(_wrong)

  fun ref check(y: Array[U64] box, r: USize) =>
    try
      if (y(0)? != 42) or (y(7)? != 42) or (r != 1007) then
        _wrong = _wrong + 1
      end
    else
      _wrong = _wrong + 1
    end
