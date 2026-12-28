use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Each union has a tuple type with a C ref and one with a C tag. The bare type
// or the pointer beside the C tells which one a tuple holds. The garbage
// collector has to keep the fields of a C ref, and it doesn't follow those of a
// C tag. Main prints which objects lost their fields to the garbage collector
// while Main held them.

class Mark
  let _bit: I32
  new create(bit: I32) => _bit = bit
  fun _final() =>
    // Main sets this bit while it holds the objects.
    let bits = @pony_get_exitcode()
    if (bits and 0x100000) != 0 then @pony_exitcode(bits or _bit) end

class C
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)
  fun _final() =>
    // Main holds each C, so none can be freed while the bit is set.
    let bits = @pony_get_exitcode()
    if (bits and 0x100000) != 0 then @pony_exitcode(bits or 0x200000) end

type Plain is @{(): None}
type WithParam is @{(U8): None}
type WithResult is @{(): U8}
type WithIso is @{(String iso): None}
type WithRef is @{(String ref): None}

type ByParam is ((Plain, C ref) | (WithParam, C tag))
type ByResult is ((WithResult, C tag) | (Plain, C ref))
type ByCapability is ((WithIso, C ref) | (WithRef, C tag))
type InSecond is ((C ref, Plain) | (C tag, WithParam))
type InNested is ((U8, (Plain, C ref)) | (U8, (WithParam, C tag)))
type ByEither is
  ( (Plain, C ref, Plain)
  | (Plain, C tag, WithParam)
  | (WithParam, C tag, Plain) )
type BesidePointer is ((Plain, C ref) | (Pointer[U8] tag, C tag))
type BesideRefPointer is ((Plain, C tag) | (Pointer[U8] tag, C ref))
type BesideNone is ((Plain, C ref) | (Pointer[None] tag, C tag))
type BesideRefNone is ((Plain, C tag) | (Pointer[None] tag, C ref))

actor Main
  let _env: Env
  let _by_param: Array[(ByParam | None)] = _by_param.create()
  let _by_result: Array[(ByResult | None)] = _by_result.create()
  let _by_capability: Array[(ByCapability | None)] = _by_capability.create()
  let _in_second: Array[(InSecond | None)] = _in_second.create()
  let _in_nested: Array[(InNested | None)] = _in_nested.create()
  let _by_either: Array[(ByEither | None)] = _by_either.create()
  let _beside_pointer: Array[(BesidePointer | None)] = _beside_pointer.create()
  let _beside_ref_pointer: Array[(BesideRefPointer | None)] =
    _beside_ref_pointer.create()
  let _beside_none: Array[(BesideNone | None)] = _beside_none.create()
  let _beside_ref_none: Array[(BesideRefNone | None)] =
    _beside_ref_none.create()

  new create(env: Env) =>
    _env = env
    @pony_exitcode(0x100000)
    _by_param.push((@{() => None}, C(1)))
    _by_param.push((@{(x: U8) => None}, C(2)))
    _by_result.push((@{(): None => None}, C(4)))
    _by_result.push((@{(): U8 => 1}, C(8)))
    _by_capability.push((@{(s: String iso) => None}, C(16)))
    _by_capability.push((@{(s: String ref) => None}, C(32)))
    _in_second.push((C(64), @{() => None}))
    _in_second.push((C(128), @{(x: U8) => None}))
    _in_nested.push((0, (@{() => None}, C(256))))
    _in_nested.push((0, (@{(x: U8) => None}, C(512))))
    _by_either.push((@{() => None}, C(1024), @{() => None}))
    _by_either.push((@{() => None}, C(2048), @{(x: U8) => None}))
    _by_either.push((@{(x: U8) => None}, C(4096), @{() => None}))
    _beside_pointer.push((@{() => None}, C(8192)))
    _beside_pointer.push((Pointer[U8], C(16384)))
    _beside_ref_pointer.push((Pointer[U8], C(32768)))
    _beside_ref_pointer.push((@{() => None}, C(65536)))
    _beside_none.push((@{() => None}, C(0x20000)))
    _beside_none.push((Pointer[None], C(0x40000)))
    _beside_ref_none.push((Pointer[None], C(0x80000)))
    _beside_ref_none.push((@{() => None}, C(0x400000)))
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then collect(n - 1) else check() end

  fun ref check() =>
    let freed = @pony_get_exitcode()
    @pony_exitcode(0)
    _env.out.print("each C: " +
      if (freed and 0x200000) == 0 then "kept" else "freed" end)
    print("by parameter", freed, 1, 2)
    print("by result", freed, 4, 8)
    print("by capability of a parameter", freed, 16, 32)
    print("in the second element", freed, 64, 128)
    print("in a nested tuple", freed, 256, 512)
    print("by the third element", freed, 1024, 2048)
    print("by the first element", freed, 1024, 4096)
    print("beside a Pointer[U8]", freed, 8192, 16384)
    print("a ref beside a Pointer[U8]", freed, 32768, 65536)
    print("beside a Pointer[None]", freed, 0x20000, 0x40000)
    print("a ref beside a Pointer[None]", freed, 0x80000, 0x400000)
    let held = _by_param.size() + _by_result.size() + _by_capability.size() +
      _in_second.size() + _in_nested.size() + _by_either.size() +
      _beside_pointer.size() + _beside_ref_pointer.size() +
      _beside_none.size() + _beside_ref_none.size()
    _env.out.print(held.string() + " held")

  fun print(name: String, freed: I32, as_ref: I32, as_tag: I32) =>
    _env.out.print(name + ": ref " + state(freed, as_ref) + ", tag " +
      state(freed, as_tag))

  fun state(freed: I32, bit: I32): String =>
    if (freed and bit) == 0 then "kept" else "freed" end
