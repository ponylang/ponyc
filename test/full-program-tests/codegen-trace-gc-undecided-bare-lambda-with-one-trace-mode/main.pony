use "lib:codegen-trace-gc-undecided-bare-lambda-with-one-trace-mode-additional"

use @codegentest_get_grow_fn[Two]()
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// The compiler can't decide whether @{(GrowTwo[U8]): None} and
// @{(GrowThree[U8]): None} are related. Each union here compiles, because the
// answer doesn't change how the garbage collector traces an object. Main prints
// which objects lost their fields to the garbage collector while it held them.
// The ones that are always opaque have to lose them, which shows that the
// collector ran.
//
// If everything beside the two lambda types were the same, the compiler
// couldn't tell whether the tuples are one tuple. That's an error, so one tuple
// always has a type that the other one doesn't have.
//
// The bare lambda comes from C. For a lambda in the program, the compiler
// reports an error, because it has to know whether the lambda has each type.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is @{(GrowTwo[U8]): None}
type Three is @{(GrowThree[U8]): None}

class Mark
  let _bit: I32
  new create(bit: I32) => _bit = bit
  fun _final() =>
    // Main sets this bit while it holds the objects.
    let bits = @pony_get_exitcode()
    if (bits and 0x100000) != 0 then @pony_exitcode(bits or _bit) end

class C1
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

class C2
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

class C3
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

class C4
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

class C5
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

class C6
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

class C7
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

class D3
class C8
class C9
class C10
class C12
class C13
class C14
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

class C15
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)


class K1
class K2
class K3
class K4
type Element is (K1 ref | K2 val | K3 tag | K4 iso)

// It has a String so that the elements of the two tuples have different types.
type OtherElement is (K1 ref | K2 val | K3 tag | K4 iso | String)

// Each of these classes provides a different set of the interfaces.
interface M1
  fun m1(): U8 => 1
interface M2
  fun m2(): U8 => 1
interface M3
  fun m3(): U8 => 1
interface M4
  fun m4(): U8 => 1
interface M5
  fun m5(): U8 => 1
interface M6
  fun m6(): U8 => 1
interface M7
  fun m7(): U8 => 1
interface M8
  fun m8(): U8 => 1
class Not1 is (M2 & M3 & M4 & M5 & M6 & M7 & M8)
class Not2 is (M1 & M3 & M4 & M5 & M6 & M7 & M8)
class Not3 is (M1 & M2 & M4 & M5 & M6 & M7 & M8)
class Not4 is (M1 & M2 & M3 & M5 & M6 & M7 & M8)
class Not5 is (M1 & M2 & M3 & M4 & M6 & M7 & M8)
class Not6 is (M1 & M2 & M3 & M4 & M5 & M7 & M8)
class Not7 is (M1 & M2 & M3 & M4 & M5 & M6 & M8)
class Not8 is (M1 & M2 & M3 & M4 & M5 & M6 & M7)

// A (Not8, U8) matches the first three tuples.
type Overlap is ((M1 ref, U8) | (M2 ref, U8) | (M3 ref, U8) | None)

// Each has twice as many numbers as the one before it.
type Numbers0 is ((String, U8) | (U8, U8) | None)
type Numbers1 is ((Numbers0, Numbers0) | None)
type Numbers2 is ((Numbers1, Numbers1) | None)
type Numbers3 is ((Numbers2, Numbers2) | None)
type Numbers4 is ((Numbers3, Numbers3) | None)

interface I
  fun o(): U8 => 1

interface J
  fun p(): U8 => 1

class OnlyI is I
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

// The program names this type and never makes one, so no object is both an I
// and a J.
class Both is (I & J)

type OpaqueC14 is
  ((Two, C14 ref) | (Three, (C14 tag | D3 tag)) | (Two, C14 tag) | None)

actor User
  new create(
    x: (Two, Any val, C9 val),
    y: (Any val, U8),
    z: (Two, Any val, C10 val))
  =>
    None

actor Main
  let _env: Env

  let _same_capability: ((Two, C1 ref) | (Three, (C1 ref | D3 ref)) | None)
  let _ref_and_box: ((Two, C2 ref) | (Three, C2 box) | None)

  // The second elements keep the tuples apart.
  let _other_element: ((Two, String, C3 ref) | (Three, U8, C3 tag) | None)
  let _other_class: ((Two, C4 ref) | (Three, D3 tag) | None)
  let _other_interface: ((Two, I ref) | (Three, J tag) | None)
  let _union_element:
    ((Two, (C5 ref | String)) | (Three, (D3 tag | String)) | None)

  let _no_object: ((Two, U8) | (Three, U16) | None) = None

  // The C6 is mutable with each answer.
  let _unique_interface:
    ( (Two, Any iso)
    | (Two, (C6 iso, C7 ref))
    | (Three, (Any iso | None))
    | (Three, (C6 val, C7 ref))
    | None )

  // A U8 can't be an Any ref, so only the second type holds this tuple.
  let _number_beside_ref:
    ((Three, Any ref, C15 ref) | (Two, U8, C15 tag) | None)

  // A tuple of the type (Any val, U8) can hold another one.
  let _recursive:
    ((Two, Any ref) | (Three, (Any ref | None)) | (Two, (Any val, U8)) | None)

  // A lambda that fits Two matches the first and the last tuple, and the last
  // one has a C tag. The tuple with Three has one too. So the C is always
  // opaque.
  let _always_tag:
    ( (Two, C8 ref)
    | (Three, (C8 tag | D3 tag))
    | (Two, C8 tag)
    | None ) = None

  // With a K2, the tuple of User matches both of these or neither. The first
  // elements need the same answer.
  let _same_answer:
    ( (Three, K2 val, C9 ref)
    | (Three, (K2 val | K3 tag), C9 tag)
    | None ) = None

  // The same, with the type of the first elements written out twice.
  let _written_out:
    ( (@{(GrowThree[U8]): None}, K2 val, C10 ref)
    | (@{(GrowThree[U8]): None}, (K2 val | K3 tag), C10 tag)
    | None ) = None

  // The program never makes a value of this union.
  let _unused: Array[((Two, C12 ref) | (Three, C12 tag) | None)] =
    _unused.create()

  // The type of the pointer keeps the tuples apart.
  let _other_pointer:
    ( (Two, Pointer[U8] tag, C13 ref)
    | (Three, Pointer[U16] tag, C13 tag)
    | None ) = None

  // The trace of a pointer doesn't depend on its capability.
  let _no_target:
    ( (Two, NullablePointer[Pointer[U8]] ref)
    | (Three, NullablePointer[Pointer[U8]] tag)
    | None ) = None

  // The C is always opaque in this one too. The first tuple includes the second
  // one, so the union is stored in place.
  let _in_place: ((Any tag, OpaqueC14) | (String tag, OpaqueC14))
  let _two: ((U8, (Two, C14 ref)) | None) = None

  // The time to compile must not grow with the number of combinations of types
  // for the elements.
  let _many_elements:
    ( (Two, Element, Element, Element, Element, Element, Element, Element,
        Element, Element, Element, Element, Element, Element, Element, Element)
    | (Three, OtherElement, OtherElement, OtherElement, OtherElement,
        OtherElement, OtherElement, OtherElement, OtherElement, OtherElement,
        OtherElement, OtherElement, OtherElement, OtherElement, OtherElement,
        OtherElement)
    | None ) = None

  // The same for the number of combinations of tuples that match.
  let _many_tuples:
    ( (Two, Overlap, Overlap, Overlap, Overlap, Overlap, Overlap, Overlap,
        Overlap, Overlap, Overlap, Overlap, Overlap, Overlap, Overlap,
        Overlap, Overlap, Overlap, Overlap, Overlap, Overlap, Overlap,
        Overlap, Overlap, Overlap, Overlap, Overlap, Overlap, Overlap)
    | (Three, Overlap, Overlap, Overlap, Overlap, Overlap, Overlap, Overlap,
        Overlap, Overlap, Overlap, Overlap, Overlap, Overlap, Overlap,
        Overlap, Overlap, Overlap, Overlap, Overlap, Overlap, Overlap,
        Overlap, Overlap, Overlap, Overlap, Overlap, Overlap,
        (Overlap | String))
    | None ) = None

  // The same for the order in which the elements rule out the tuples.
  let _many_orders:
    ( (Two, M1 ref, M1 ref, M1 ref, M1 ref, M1 ref, M1 ref, M1 ref, M1 ref)
    | (Three, M2 ref, M2 ref, M2 ref, M2 ref, M2 ref, M2 ref, M2 ref, M2 ref)
    | (Two, M3 ref, M3 ref, M3 ref, M3 ref, M3 ref, M3 ref, M3 ref, M3 ref)
    | (Three, M4 ref, M4 ref, M4 ref, M4 ref, M4 ref, M4 ref, M4 ref, M4 ref)
    | (Two, M5 ref, M5 ref, M5 ref, M5 ref, M5 ref, M5 ref, M5 ref, M5 ref)
    | (Three, M6 ref, M6 ref, M6 ref, M6 ref, M6 ref, M6 ref, M6 ref, M6 ref)
    | (Two, M7 ref, M7 ref, M7 ref, M7 ref, M7 ref, M7 ref, M7 ref, M7 ref)
    | (Three, M8 ref, M8 ref, M8 ref, M8 ref, M8 ref, M8 ref, M8 ref, M8 ref)
    | None ) = None
  let _nested_numbers: Numbers4

  new create(env: Env) =>
    _env = env
    let f = @codegentest_get_grow_fn()
    _same_capability = (f, C1(1))
    _ref_and_box = (f, C2(2))
    _other_element = (f, "", C3(4))
    _other_class = (f, C4(8))
    _other_interface = (f, OnlyI(16))
    _union_element = (f, C5(32))
    _unique_interface = (f, (recover C6(64) end, C7(128)))
    _number_beside_ref = (f, U8(1), C15(1024))
    _recursive = (f, C1(256))
    let opaque: (Two, C14 tag) = (f, C14(512))
    _in_place = ("", opaque)
    let n0: Numbers0 = ("", U8(1))
    let n1: Numbers1 = (n0, (U8(1), U8(1)))
    let n2: Numbers2 = (n1, n1)
    let n3: Numbers3 = (n2, n2)
    _nested_numbers = (n3, n3)
    K1
    K2
    K3
    K4
    Not1
    Not2
    Not3
    Not4
    Not5
    Not6
    Not7
    Not8
    let k2: Any val = recover val K2 end
    User(
      (f, k2, recover C9 end),
      (U8(0), 0),
      (f, k2, recover C10 end))
    Pointer[Both]
    @pony_exitcode(0x100000)
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then collect(n - 1) else check() end

  fun ref check() =>
    let freed = @pony_get_exitcode()
    @pony_exitcode(0)
    print("the same capability", freed, 1)
    print("a ref and a box", freed, 2)
    print("apart by another element", freed, 4)
    print("apart by the class", freed, 8)
    print("apart by the interface", freed, 16)
    print("apart in a union element", freed, 32)
    print("an iso below an Any iso", freed, 64)
    print("a ref below an Any iso", freed, 128)
    print("an Any ref", freed, 256)
    print("always opaque", freed, 512)
    print("opaque beside an Any ref", freed, 1024)

  fun print(name: String, freed: I32, bit: I32) =>
    _env.out.print(name + ": " +
      if (freed and bit) == 0 then "kept" else "freed" end)
