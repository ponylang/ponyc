use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Box is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing. Box[A!] is another type in G[X iso]
// than in G[X iso^]: A! is X tag in the first and X iso in the second. The
// garbage collector has to find the member that a tuple with a bare lambda is
// held as, keep the fields of a C ref, and not follow those of a C tag. Main
// prints which objects lost their fields to the garbage collector while Main
// held them.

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

class Box[A: #any*]
  var a: (A! | None) = None

type Bare[A: #any*] is @{(Box[A!]): None}
type AsRef[A: #any*] is ((Bare[A], C ref) | (@{(U8, U8): None}, C tag))
type AsTag[A: #any*] is
  ((@{(Box[A!]): None}, C tag) | (@{(U8, U8): None}, C ref))

// The types of an AsRef[X iso] and an AsRef[X iso^], written outside of generic
// code.
type OfIso is ((@{(Box[X tag]): None}, C ref) | (@{(U8, U8): None}, C tag))
type OfEphemeral is
  ((@{(Box[X iso]): None}, C ref) | (@{(U8, U8): None}, C tag))

// These aren't from generic code, so their capabilities tell them apart.
type ByCapability is
  ((@{(X iso): None}, C ref) | (@{(X ref): None}, C tag))

class G[A: #any*]
  var held: (AsRef[A] | None) = None

  fun as_ref(bit: I32): AsRef[A] => (@{(x: Box[A!]) => None}, C(bit))
  fun as_tag(bit: I32): AsTag[A] => (@{(x: Box[A!]) => None}, C(bit))

actor Main
  let _env: Env
  var _ref_iso: (AsRef[X iso] | None) = None
  var _ref_ephemeral: (AsRef[X iso^] | None) = None
  var _tag_iso: (AsTag[X iso] | None) = None
  var _tag_ephemeral: (AsTag[X iso^] | None) = None
  var _by_capability: (ByCapability | None) = None
  var _of_iso: (OfIso | None) = None
  var _of_ephemeral: (OfEphemeral | None) = None
  let _g_iso: G[X iso] = G[X iso]
  let _g_ephemeral: G[X iso^] = G[X iso^]

  new create(env: Env) =>
    _env = env
    Box[Two]
    Box[Mid]
    Box[Three]
    @pony_exitcode(0x100000)
    _ref_iso = G[X iso].as_ref(1)
    _ref_ephemeral = G[X iso^].as_ref(2)
    _tag_iso = G[X iso].as_tag(4)
    _tag_ephemeral = G[X iso^].as_tag(8)
    _by_capability = (@{(x: X iso) => None}, C(16))
    _of_iso = G[X iso].as_ref(32)
    _of_ephemeral = G[X iso^].as_ref(64)
    _g_iso.held = (@{(x: Box[X tag]) => None}, C(128))
    _g_ephemeral.held = (@{(x: Box[X iso]) => None}, C(256))
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then collect(n - 1) else check() end

  fun ref check() =>
    let freed = @pony_get_exitcode()
    @pony_exitcode(0)
    _env.out.print("each C: " +
      if (freed and 0x200000) == 0 then "kept" else "freed" end)
    print("ref, X iso", freed, 1)
    print("ref, X iso^", freed, 2)
    print("tag, X iso", freed, 4)
    print("tag, X iso^", freed, 8)
    print("ref, by capability", freed, 16)
    print("ref, X iso, from generic code", freed, 32)
    print("ref, X iso^, from generic code", freed, 64)
    print("ref, X iso, to generic code", freed, 128)
    print("ref, X iso^, to generic code", freed, 256)
    _ref_iso = None
    _ref_ephemeral = None
    _tag_iso = None
    _tag_ephemeral = None
    _by_capability = None
    _of_iso = None
    _of_ephemeral = None
    _g_iso.held = None
    _g_ephemeral.held = None

  fun print(name: String, freed: I32, bit: I32) =>
    _env.out.print(name + ": " +
      if (freed and bit) == 0 then "kept" else "freed" end)

// The types below have guard() because TwoGuard has an iftype guard. Without
// it, ponyc can compare all of them, and this program no longer tests types
// that ponyc can't compare.
interface TwoGuard
  fun guarded[TG: Any val](): (U8 | None)
  fun guarded[TG: Any val](): U8 iftype TG <: U8

// Two and Three are one type, but comparing them takes ponyc too many steps. It
// can compare each with Mid. A generic type with all three as its type argument
// makes the program take the fallback in tracing (takes_fallback in
// gentrace.c).
interface Mid
  fun turn(): Mid
  fun swap(): Mid
  fun guard(): TwoGuard

interface R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]
  fun guard(): TwoGuard

interface R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]
  fun guard(): TwoGuard

type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]
