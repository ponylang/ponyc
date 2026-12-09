// An embedded struct with no size has the address C gives it: the holder's
// address plus the field's offset. Each struct here has a C declaration in
// shim.c, and the field's offset in Pony must match offsetof in C. Classes and
// actors have no C declaration, so for them the field must have the address
// of the field with a size that starts at the same offset.
use @c_offset[USize](which: I32)

struct Z
  new create() => None

// No size either, though it has a field.
struct B
  embed z: Z = Z
  new create() => None

struct S
  var y: U64 = 0
  embed z: Z = Z
  new create() => None

struct AtStart
  embed z: Z = Z
  var x: U64 = 0
  new create() => None

struct InMiddle
  var a: U32 = 0
  embed z: Z = Z
  var x: U64 = 0
  new create() => None

struct TwoAtOneOffset
  var a: U64 = 0
  embed y: Z = Z
  embed z: Z = Z
  var b: U64 = 0
  new create() => None

struct AtEnd
  var x: U64 = 0
  var y: U8 = 0
  embed z: Z = Z
  new create() => None

struct \packed\ Packed
  var x: U8 = 0
  embed z: Z = Z
  new create() => None

struct NestedNoSize
  var x: U64 = 0
  embed b: B = B
  new create() => None

struct NestedSized
  var x: U64 = 0
  embed s: S = S
  new create() => None

struct T
  var v: U64 = 0
  new create() => None

// T starts where S ends, so S's size must stay its C size.
struct AfterEndsInZ
  embed s: S = S
  embed t: T = T
  new create() => None

class E
  var x: U64 = 0

class BeforeE
  var x: U64 = 0
  embed z: Z = Z
  embed e: E = E

class AfterS
  embed s: S = S
  embed e: E = E

actor Main
  embed _z: Z = Z
  embed _t: T = T

  new create(env: Env) =>
    let at_start = AtStart
    let in_middle = InMiddle
    let two = TwoAtOneOffset
    let at_end = AtEnd
    let packed = Packed
    let nested_no_size = NestedNoSize
    let nested_sized = NestedSized
    let after_ends_in_z = AfterEndsInZ

    let offsets: Array[(String, USize)] = [
      ("at start", (digestof at_start.z) - (digestof at_start))
      ("in the middle", (digestof in_middle.z) - (digestof in_middle))
      ("first of two at one offset", (digestof two.y) - (digestof two))
      ("second of two at one offset", (digestof two.z) - (digestof two))
      ("at the end", (digestof at_end.z) - (digestof at_end))
      ("packed", (digestof packed.z) - (digestof packed))
      ("nested with no size",
        (digestof nested_no_size.b.z) - (digestof nested_no_size))
      ("nested in a struct with a size",
        (digestof nested_sized.s.z) - (digestof nested_sized))
      ("struct after a struct that ends in one",
        (digestof after_ends_in_z.t) - (digestof after_ends_in_z))
    ]

    var which: I32 = 0
    for (name, offset) in offsets.values() do
      let expected = @c_offset(which)
      if offset != expected then
        env.err.print(name + ": offset " + offset.string() + ", C offset "
          + expected.string())
        env.exitcode(1)
      end
      which = which + 1
    end

    let before_e = BeforeE
    if (digestof before_e.z) != (digestof before_e.e) then
      env.err.print("in a class: not at the next field's address")
      env.exitcode(1)
    end

    let after_s = AfterS
    if (digestof after_s.s.z) != (digestof after_s.e) then
      env.err.print("at the end of an embedded struct: not at the next "
        + "field's address")
      env.exitcode(1)
    end

    if (digestof _z) != (digestof _t) then
      env.err.print("in an actor: not at the next field's address")
      env.exitcode(1)
    end
