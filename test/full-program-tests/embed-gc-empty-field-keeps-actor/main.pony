// Donors send their last field, an embedded struct with no size, and nothing
// else refers to them. While the Keeper holds the fields, the Donors must not
// be collected: C code reads each Donor's other field back through the
// field's address after Fillers with the same layout have been created.
use @peek_u64_before_z[U64](p: Z tag, back: USize)

struct Z
  new val create() => None

actor Donor
  let n: U64 = 0xDEADBEEF
  embed z: Z val = Z
  new create(k: Keeper) => k.take(z)

actor Filler
  // Same layout as Donor, so the runtime can allocate a Filler in a freed
  // Donor's memory.
  let n: U64 = 0x1111
  embed z: Z val = Z
  new create() => None

actor Keeper
  let _zs: Array[Z val] = Array[Z val]
  var _bad: U64 = 0
  let _env: Env

  new create(env: Env) => _env = env

  be take(z: Z val) => _zs.push(z)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 200 do
      Filler
      k = k + 1
    end
    for z in _zs.values() do
      if @peek_u64_before_z(z, 8) != 0xDEADBEEF then _bad = _bad + 1 end
    end
    if i < 1000 then
      churn(i + 1)
    elseif _zs.size() != 10 then
      _env.err.print("only " + _zs.size().string() + " Donor fields arrived")
      _env.exitcode(1)
    elseif _bad != 0 then
      _env.err.print(_bad.string() + " reads of a Donor's field were wrong")
      _env.exitcode(1)
    end

actor Main
  new create(env: Env) =>
    let k = Keeper(env)
    var d: USize = 0
    while d < 10 do
      Donor(k)
      d = d + 1
    end
    k.churn(0)
