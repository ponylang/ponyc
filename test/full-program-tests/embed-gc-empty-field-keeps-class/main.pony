// Each holder here ends in an embedded struct with no size: directly, as the
// field of an embedded struct with no size, or as the last field of an
// embedded struct with a size. A class's object header and six U32 fields fill
// a 32-byte heap slot on a 64-bit target, and an object header and seven do on
// a 32-bit target, so each holder class comes in both sizes. A struct has no
// object header, so eight U32 fields fill a slot on both targets. The program
// keeps only those fields, never the holders. The GC must keep each holder
// alive through its field: C code reads the holder's last three U32 fields
// back through the field's address after many allocations of the same sizes.
use @peek_u32_before_z[U32](p: Z tag, back: USize)
use @peek_u32_before_b[U32](p: B tag, back: USize)

struct Z
  new val create() => None

struct B
  embed z: Z val = Z
  new val create() => None

struct S
  let y: U32
  embed z: Z val = Z
  new val create(y': U32) => y = y'

class Direct6
  let f0: U32
  let f1: U32
  let f2: U32
  let f3: U32
  let f4: U32
  let f5: U32
  embed z: Z val = Z
  new create(n: U32) =>
    f0 = 0
    f1 = 0
    f2 = 0
    f3 = 0xA0 + n
    f4 = 0xB0 + n
    f5 = 0xC0 + n

class Direct7
  let f0: U32
  let f1: U32
  let f2: U32
  let f3: U32
  let f4: U32
  let f5: U32
  let f6: U32
  embed z: Z val = Z
  new create(n: U32) =>
    f0 = 0
    f1 = 0
    f2 = 0
    f3 = 0
    f4 = 0xA0 + n
    f5 = 0xB0 + n
    f6 = 0xC0 + n

class NestedNoSize6
  let f0: U32
  let f1: U32
  let f2: U32
  let f3: U32
  let f4: U32
  let f5: U32
  embed e: B val = B
  new create(n: U32) =>
    f0 = 0
    f1 = 0
    f2 = 0
    f3 = 0xA0 + n
    f4 = 0xB0 + n
    f5 = 0xC0 + n

class NestedNoSize7
  let f0: U32
  let f1: U32
  let f2: U32
  let f3: U32
  let f4: U32
  let f5: U32
  let f6: U32
  embed e: B val = B
  new create(n: U32) =>
    f0 = 0
    f1 = 0
    f2 = 0
    f3 = 0
    f4 = 0xA0 + n
    f5 = 0xB0 + n
    f6 = 0xC0 + n

class NestedSized6
  let f0: U32
  let f1: U32
  let f2: U32
  let f3: U32
  let f4: U32
  embed s: S val
  new create(n: U32) =>
    f0 = 0
    f1 = 0
    f2 = 0
    f3 = 0xA0 + n
    f4 = 0xB0 + n
    s = S(0xC0 + n)

class NestedSized7
  let f0: U32
  let f1: U32
  let f2: U32
  let f3: U32
  let f4: U32
  let f5: U32
  embed s: S val
  new create(n: U32) =>
    f0 = 0
    f1 = 0
    f2 = 0
    f3 = 0
    f4 = 0xA0 + n
    f5 = 0xB0 + n
    s = S(0xC0 + n)

struct StructHolder
  let f0: U32
  let f1: U32
  let f2: U32
  let f3: U32
  let f4: U32
  let f5: U32
  let f6: U32
  let f7: U32
  embed z: Z val = Z
  new create(n: U32) =>
    f0 = 0
    f1 = 0
    f2 = 0
    f3 = 0
    f4 = 0
    f5 = 0xA0 + n
    f6 = 0xB0 + n
    f7 = 0xC0 + n

actor Main
  let _env: Env
  let _zs: Array[(Z val, U32)] = Array[(Z val, U32)]
  let _bs: Array[(B val, U32)] = Array[(B val, U32)]
  var _garbage: Array[Any ref] = Array[Any ref]
  var _struct_garbage: Array[StructHolder] = Array[StructHolder]
  var _spacers: Array[Any ref] = Array[Any ref]
  var _struct_spacers: Array[StructHolder] = Array[StructHolder]
  var _round: USize = 0

  new create(env: Env) =>
    _env = env
    var n: U32 = 0
    while n < 50 do
      // After each kept holder, a spacer of the same size takes the next heap
      // slot and is dropped, so no holder's field has the address of another
      // kept holder.
      _zs.push((Direct6(n).z, n))
      _spacers.push(Direct6(0x2000))
      _zs.push((Direct7(n).z, n))
      _spacers.push(Direct7(0x2000))
      _bs.push((NestedNoSize6(n).e, n))
      _spacers.push(NestedNoSize6(0x2000))
      _bs.push((NestedNoSize7(n).e, n))
      _spacers.push(NestedNoSize7(0x2000))
      _zs.push((NestedSized6(n).s.z, n))
      _spacers.push(NestedSized6(0x2000))
      _zs.push((NestedSized7(n).s.z, n))
      _spacers.push(NestedSized7(0x2000))
      _zs.push((StructHolder(n).z, n))
      _struct_spacers.push(StructHolder(0x2000))
      n = n + 1
    end
    _spacers = Array[Any ref]
    _struct_spacers = Array[StructHolder]
    _churn()

  be _churn() =>
    // Kept until the next round, so the optimizer can't remove them.
    _garbage = Array[Any ref](6000)
    _struct_garbage = Array[StructHolder](1000)
    var i: USize = 0
    while i < 1000 do
      _garbage.push(Direct6(0x1000))
      _garbage.push(Direct7(0x1000))
      _garbage.push(NestedNoSize6(0x1000))
      _garbage.push(NestedNoSize7(0x1000))
      _garbage.push(NestedSized6(0x1000))
      _garbage.push(NestedSized7(0x1000))
      _struct_garbage.push(StructHolder(0x1000))
      i = i + 1
    end
    _round = _round + 1
    if _round < 50 then _churn() else _check() end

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
    for (b, n) in _bs.values() do
      if (@peek_u32_before_b(b, 12) != (0xA0 + n)) or
        (@peek_u32_before_b(b, 8) != (0xB0 + n)) or
        (@peek_u32_before_b(b, 4) != (0xC0 + n))
      then
        bad = bad + 1
      end
    end
    if bad != 0 then
      _env.err.print(bad.string() + " holders read back wrong")
      _env.exitcode(1)
    end
