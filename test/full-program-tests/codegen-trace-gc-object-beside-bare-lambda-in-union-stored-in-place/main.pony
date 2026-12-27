use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Most of these unions are stored in place as one tuple type. The first element
// of that has the type from one of the union's tuple types, so a tuple of the
// other type is recorded with a first element that isn't its own. Here the
// other type has a C tag, and the recorded first element is the one beside the
// C ref. Another actor could own a C tag and change it, so the garbage
// collector must not follow its fields. Main prints which objects lost their
// fields to the garbage collector while Main held them.
//
// Three objects are different. The tuple of the one "boxed as a bare type" is
// boxed before it's in the union, so its own type is recorded. The two "beside
// a pointer" are held as a C ref. An element that is recorded as a
// Pointer[None] can be a bare lambda, so the garbage collector takes the C as a
// C tag. A match can't take the C out of the union, so no code can read it.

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

class X

interface MakesIso
  fun f(): X iso

interface MakesEphemeral
  fun f(): X iso^

interface AlsoMakesEphemeral
  fun f(): X iso^

interface Holder
  fun ref apply()

type Aliased is @{(): X iso}
type Ephemeral is @{(): X iso^}
type Plain is @{(): None}

// The two bare types differ only in a ^, which doesn't count for how a union is
// stored.
type ByEphemeral is ((Ephemeral, C ref) | (Aliased, C tag))

// A bare type is a subtype of Pointer[None].
type AsPointer is ((Pointer[None] tag, C ref) | (Plain, C tag))

// MakesEphemeral and AlsoMakesEphemeral have the same method. So
// OfMakesEphemeral and OfAlsoMakesEphemeral are the same type, and OfMakesIso
// is another one. A tuple can move from a Moved to a MovedOn.
type OfMakesIso is @{(MakesIso): None}
type OfMakesEphemeral is @{(MakesEphemeral): None}
type OfAlsoMakesEphemeral is @{(AlsoMakesEphemeral): None}
type Moved is ((OfMakesIso, C ref) | (OfMakesEphemeral, C tag))
type MovedOn is ((OfMakesIso, C ref) | (OfAlsoMakesEphemeral, C tag))

// Main names this first, so the compiler sees (OfMakesIso, C ref) before it
// sees a Moved.
type StoredInPlace is ((OfMakesIso, C ref) | (OfMakesIso, C tag))

// The inner tuples have a U8, so they are no other union's tuples.
type Nested is
  ((U8, (OfMakesIso, C ref, U8)) | (U8, (OfMakesEphemeral, C tag, U8)))
type NestedMovedOn is
  ((U8, (OfMakesIso, C ref, U8)) | (U8, (OfAlsoMakesEphemeral, C tag, U8)))

actor Main
  let _env: Env
  let _stored_in_place: Array[(StoredInPlace | None)] =
    _stored_in_place.create()
  let _by_ephemeral: Array[(ByEphemeral | None)] = _by_ephemeral.create()
  let _as_pointer: Array[(AsPointer | None)] = _as_pointer.create()
  let _of_literal: Array[Holder] = _of_literal.create()
  let _moved_on: Array[(MovedOn | None)] = _moved_on.create()
  let _nested: Array[(NestedMovedOn | None)] = _nested.create()
  let _unused: Array[C] = _unused.create()

  new create(env: Env) =>
    _env = env
    @pony_exitcode(0x100000)
    let by_ephemeral: ByEphemeral =
      (@{(): X iso => recover X end}, C(1))
    _by_ephemeral.push(by_ephemeral)
    let as_pointer: AsPointer = (@{() => None}, C(2))
    _as_pointer.push(as_pointer)
    let boxed: (Plain, C tag) = (@{() => None}, C(4))
    _as_pointer.push(boxed)
    _as_pointer.push((Pointer[None], C(32)))
    let pointer_in_place: AsPointer = (Pointer[None], C(64))
    _as_pointer.push(pointer_in_place)

    let stored_in_place: StoredInPlace =
      (@{(a: MakesIso) => None}, C(512))
    _stored_in_place.push(stored_in_place)

    let of_also: OfAlsoMakesEphemeral = @{(t: AlsoMakesEphemeral) => None}
    let moved: Moved = (of_also, C(128))
    let moved_on: MovedOn = moved
    _moved_on.push(moved_on)

    let nested: Nested = (0, (of_also, C(256), 0))
    let nested_moved_on: NestedMovedOn = nested
    _nested.push(nested_moved_on)

    // The type of one tuple has the bare lambda's own type, which is a subtype
    // of Plain. The tuple with the C(8) isn't used. It only gives of_literal
    // its type.
    let plain: Plain = @{() => None}
    let as_ref: C ref = C(8)
    _unused.push(as_ref)
    let as_tag: C tag = C(16)
    let of_literal =
      if env.args.size() > 100 then
        (plain, as_ref)
      else
        (@{() => None}, as_tag)
      end
    _of_literal.push({ref()(of_literal) => (_, let c) = of_literal; c is c })
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then collect(n - 1) else check() end

  fun ref check() =>
    let freed = @pony_get_exitcode()
    @pony_exitcode(0)
    _env.out.print("each C: " +
      if (freed and 0x200000) == 0 then "kept" else "freed" end)
    print("types that differ in a ^", freed, 1)
    print("recorded as a Pointer[None]", freed, 2)
    print("boxed as a bare type", freed, 4)
    print("beside a pointer", freed, 32)
    print("beside a pointer, stored in place", freed, 64)
    print("recorded as another bare type than the lambda's own", freed, 16)
    print("moved to an equivalent union", freed, 128)
    print("the same in a nested tuple", freed, 256)
    let held = _by_ephemeral.size() + _as_pointer.size() + _of_literal.size() +
      _moved_on.size() + _nested.size() + _unused.size() +
      _stored_in_place.size()
    _env.out.print(held.string() + " held")

  fun print(name: String, freed: I32, bit: I32) =>
    _env.out.print(name + ": " +
      if (freed and bit) == 0 then "kept" else "freed" end)
