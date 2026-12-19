use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a tuple whose second element is an inline (Foo val, Foo val).
// The holder can hold that element as Empty val, or as a
// (PairStruct val, Foo tag) or a (Foo tag, NoSup val). Each of those tuples
// has an element that doesn't match the value's, so it doesn't hold the
// value, and each send traces both Foos as immutable: Main's object map holds
// them as immutable. Through either tuple, a Foo would be held as Foo tag and
// traced as opaque.

class \nosupertype\ NoSup
  var v: U32 = 1

struct PairStruct
  var n: U32 = 42

class Foo

interface val Empty

type TupAlias is (Foo tag, NoSup val)

type MsgStruct is
  (Any val | (U32, (Empty val | (PairStruct val, Foo tag)), NoSup val))

type MsgAlias is (Any val | (U32, (Empty val | TupAlias), NoSup val))

actor RecvStruct
  be recv(m: MsgStruct) => None

actor RecvAlias
  be recv(m: MsgAlias) => None

actor Main
  new create(env: Env) =>
    let map = @gc_local(this)
    var ok = true

    let f1: Foo val = recover val Foo end
    let f2: Foo val = recover val Foo end
    let m1: (U32, (Foo val, Foo val), NoSup val) =
      (U32(1), (f1, f2), recover val NoSup end)
    RecvStruct.recv(m1)
    ok = ok and immutable(map, digestof f1) and immutable(map, digestof f2)

    let f3: Foo val = recover val Foo end
    let f4: Foo val = recover val Foo end
    let m2: (U32, (Foo val, Foo val), NoSup val) =
      (U32(2), (f3, f4), recover val NoSup end)
    RecvAlias.recv(m2)
    ok = ok and immutable(map, digestof f3) and immutable(map, digestof f4)

    if ok then env.exitcode(1) end

  fun immutable(map: Pointer[None], address: USize): Bool =>
    @objectmap_has_object(map, address) and
      @objectmap_is_immutable(map, address)
