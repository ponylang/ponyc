use "other"

// Calls through a vtable in \noalloc\ methods. ponyc doesn't know in advance that
// the methods for these calls don't allocate. The check finds that out.

// A default argument that isn't a literal, in a call that omits it.
trait val Sides
  fun \noalloc\ sides(scale: U64 = 1): U64

primitive Sides1 is Sides
  fun \noalloc\ sides(scale: U64 = if Platform.debug() then 2 else 2 end)
    : U64
  =>
    4 * scale

primitive Sides2 is Sides
  fun \noalloc\ sides(scale: U64 = 1): U64 => 3 * scale

primitive Sides3 is Sides
  fun \noalloc\ sides(scale: U64 = 1): U64 => 0

primitive Sides4 is Sides
  fun \noalloc\ sides(scale: U64 = 1): U64 => 0

primitive Sides5 is Sides
  fun \noalloc\ sides(scale: U64 = 1): U64 => 5 * scale

// One member of the union takes more than the call passes, and another number
// needs a box.
interface Wide
  fun box wide(a: U128, b: (String | None)): U32

trait Narrow
  fun \noalloc\ box wide(a: U128, b: String): U32

trait AlsoWide
  fun \noalloc\ box wide(a: U128, b: (String | None)): U32

class Wide1 is Narrow
  new create() => None

  fun \noalloc\ box wide(a: (U128 | None), b: (String | None)): U32 => 1

class Wide2 is AlsoWide
  new create() => None

  fun \noalloc\ box wide(a: U128, b: (String | None)): U32 => 2

class Wide3 is Narrow
  new create() => None

  fun \noalloc\ box wide(a: (U128 | None), b: (String | None)): U32 => 1

class Wide4 is AlsoWide
  new create() => None

  fun \noalloc\ box wide(a: U128, b: (String | None)): U32 => 2

class Wide5 is Narrow
  new create() => None

  fun \noalloc\ box wide(a: (U128 | None), b: (String | None)): U32 => 1

// This call isn't in a \noalloc\ method, so its method can allocate, although
// one of the members has a \noalloc\ method.
primitive Nothing

interface Recovered
  fun tag recovered(a: U128): (U128 | Nothing)

trait NoAllocRecovered
  fun \noalloc\ box recovered(a: U128): (U128 | Nothing)

class RecoveredClass is NoAllocRecovered
  new ref create() => None

  fun \noalloc\ tag recovered(a: (U128 | Nothing)): (U128 | Nothing) => a

class RecoveredClass2 is NoAllocRecovered
  new ref create() => None

  fun \noalloc\ tag recovered(a: (U128 | Nothing)): (U128 | Nothing) => Nothing

class RecoveredClass3 is NoAllocRecovered
  new ref create() => None

  fun \noalloc\ tag recovered(a: (U128 | Nothing)): (U128 | Nothing) => a

class RecoveredClass4 is NoAllocRecovered
  new ref create() => None

  fun \noalloc\ tag recovered(a: (U128 | Nothing)): (U128 | Nothing) => Nothing

class RecoveredClass5 is NoAllocRecovered
  new ref create() => None

  fun \noalloc\ tag recovered(a: (U128 | Nothing)): (U128 | Nothing) => a

primitive VirtualTargets
  fun \noalloc\ converted(c: Converted, n: U128): U64 =>
    Convert(c, n)

  fun \noalloc\ sides(s: Sides): U64 =>
    _sides(s)

  fun _sides(s: Sides): U64 =>
    s.sides()

  fun \noalloc\ wide(x: ((Wide & Narrow) | AlsoWide)): U32 =>
    x.wide(1, "")

  fun recovered(x: (Recovered ref & NoAllocRecovered ref)): (U128 | Nothing) =>
    recover val x.recovered(9) end

  fun print(out: OutStream, n: U128) =>
    var line = "converted"
    for c in
      [ as Converted:
        Converted1; Converted2; Converted3; Converted4; Converted5
      ].values()
    do
      line = line + " " + converted(c, n).string()
    end
    out.print(line)

    line = "defaults"
    for s in [as Sides: Sides1; Sides2; Sides3; Sides4; Sides5].values() do
      line = line + " " + sides(s).string()
    end
    out.print(line)

    line = "wider"
    for x in
      [ as ((Wide & Narrow) | AlsoWide):
        Wide1; Wide2; Wide3; Wide4; Wide5
      ].values()
    do
      line = line + " " + wide(x).string()
    end
    out.print(line)

    line = "recovered"
    for x in
      [ as (Recovered ref & NoAllocRecovered ref):
        RecoveredClass
        RecoveredClass2
        RecoveredClass3
        RecoveredClass4
        RecoveredClass5
      ].values()
    do
      line = line + " " +
        match recovered(x) | let r: U128 => r.string() else "nothing" end
    end
    out.print(line)
