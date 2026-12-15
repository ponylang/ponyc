// A Donor sends only the last field of a holder on its heap, an embedded
// struct with no size, and drops the holder. While the Keeper holds the field,
// the Donor's GC must keep the holder alive: C code reads the holder's last
// three U32 fields back through the field's address after the Donor has
// allocated many more holders. A class's object header and six U32 fields fill
// a 32-byte heap slot on a 64-bit target, and an object header and seven do on
// a 32-bit target, so the holder comes in both sizes.
use @peek_u32_before_z[U32](p: Z tag, back: USize)

struct Z
  new val create() => None

class Holder6
  let f0: U32 = 0
  let f1: U32 = 0
  let f2: U32 = 0
  let a: U32
  let b: U32
  let c: U32
  embed z: Z val = Z
  new val create(n: U32) => (a, b, c) = (0xA0 + n, 0xB0 + n, 0xC0 + n)

class Holder7
  let f0: U32 = 0
  let f1: U32 = 0
  let f2: U32 = 0
  let f3: U32 = 0
  let a: U32
  let b: U32
  let c: U32
  embed z: Z val = Z
  new val create(n: U32) => (a, b, c) = (0xA0 + n, 0xB0 + n, 0xC0 + n)

actor Donor
  var _garbage: Array[(Holder6 val | Holder7 val)] =
    Array[(Holder6 val | Holder7 val)]

  let _keeper: Keeper

  new create(k: Keeper, n: U32) =>
    _keeper = k
    k.take(Holder6(n).z, n)
    k.take(Holder7(n).z, n)
    churn(0)

  be churn(i: USize) =>
    // Kept until the next round, so the optimizer can't remove them.
    _garbage = Array[(Holder6 val | Holder7 val)](200)
    var k: USize = 0
    while k < 100 do
      _garbage.push(Holder6(0x1000))
      _garbage.push(Holder7(0x1000))
      k = k + 1
    end
    if i < 2 then churn(i + 1) else _keeper.donor_done() end

actor Keeper
  let _zs: Array[(Z val, U32)] = Array[(Z val, U32)]
  var _done: USize = 0
  let _env: Env

  new create(env: Env) => _env = env

  be take(z: Z val, n: U32) => _zs.push((z, n))

  be donor_done() =>
    // Each Donor sends its fields before it reports, so every field is here
    // when the last Donor has finished allocating.
    _done = _done + 1
    if _done == 20 then _check() end

  fun _check() =>
    var bad: USize = 0
    for (z, n) in _zs.values() do
      if (@peek_u32_before_z(z, 12) != (0xA0 + n)) or
        (@peek_u32_before_z(z, 8) != (0xB0 + n)) or
        (@peek_u32_before_z(z, 4) != (0xC0 + n))
      then
        bad = bad + 1
      end
    end
    if bad != 0 then
      _env.err.print(bad.string() + " holders read back wrong")
      _env.exitcode(1)
    end

actor Main
  new create(env: Env) =>
    let k = Keeper(env)
    var n: U32 = 0
    while n < 20 do
      Donor(k, n)
      n = n + 1
    end
