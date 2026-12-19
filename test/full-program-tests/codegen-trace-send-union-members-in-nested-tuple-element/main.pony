use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends tuples with an element held through a union of two tuples, or of
// a NoSup iso, a \nosupertype\ class, and another class. A Foo val sent
// through the (U32, Foo val) member is traced as immutable: Main's object map
// holds it as immutable. The other tuple member, (PairStruct val, Foo tag) or
// (Bar iso, Foo tag), has a first element that doesn't match the U32, so it
// doesn't hold the value. Through it, the Foo would be traced as opaque. A
// NoSup iso is traced as mutable: Main's object map holds it, not as
// immutable, and the D in its field.

class D

class \nosupertype\ NoSup
  var d: D = D

struct PairStruct
  var n: U32 = 42

class Foo

class Bar

type MsgStructTuple is
  (Any val |
    (U32, ((PairStruct val, Foo tag) | (U32, Foo val)), NoSup val))

type MsgCapTuple is
  (Any val | (U32, ((Bar iso, Foo tag) | (U32, Foo val)), NoSup val))

type MsgDynVal is ((U32, Any tag) | (String, (U32, (NoSup iso | Foo val))))

type MsgDynTag is ((U32, Any tag) | (String, (U32, (NoSup iso | Foo tag))))

type MsgInlineNosup is
  ((U32, Any tag) | (String, (U32, ((U32, NoSup iso) | (U32, Foo val)))))

actor RecvStructTuple
  be recv(m: MsgStructTuple) => None

actor RecvCapTuple
  be recv(m: MsgCapTuple) => None

actor RecvDynVal
  be recv(m: MsgDynVal) => None

actor RecvDynTag
  be recv(m: MsgDynTag) => None

actor RecvInlineNosup
  be recv(m: MsgInlineNosup) => None

actor Main
  new create(env: Env) =>
    let map = @gc_local(this)
    var ok = true

    let f1: Foo val = recover val Foo end
    let m1: MsgStructTuple = (U32(1), (U32(2), f1), recover val NoSup end)
    RecvStructTuple.recv(m1)
    ok = ok and immutable(map, digestof f1)

    let f2: Foo val = recover val Foo end
    let m2: (U32, (U32, Foo val), NoSup val) =
      (U32(1), (U32(2), f2), recover val NoSup end)
    send_cap(m2)
    ok = ok and immutable(map, digestof f2)

    let n3: NoSup iso = recover iso NoSup end
    let n3_addr = digestof n3
    let d3_addr = digestof n3.d
    let m3: MsgDynVal = ("a", (U32(1), consume n3))
    RecvDynVal.recv(consume m3)
    ok = ok and mutable(map, n3_addr, d3_addr)

    let n4: NoSup iso = recover iso NoSup end
    let n4_addr = digestof n4
    let d4_addr = digestof n4.d
    let m4: MsgDynTag = ("b", (U32(2), consume n4))
    RecvDynTag.recv(consume m4)
    ok = ok and mutable(map, n4_addr, d4_addr)

    let n5: NoSup iso = recover iso NoSup end
    let n5_addr = digestof n5
    let d5_addr = digestof n5.d
    let m5: MsgInlineNosup = ("c", (U32(3), (U32(4), consume n5)))
    RecvInlineNosup.recv(consume m5)
    ok = ok and mutable(map, n5_addr, d5_addr)

    if ok then env.exitcode(1) end

  fun send_cap(m: MsgCapTuple) =>
    RecvCapTuple.recv(consume m)

  fun immutable(map: Pointer[None], address: USize): Bool =>
    @objectmap_has_object(map, address) and
      @objectmap_is_immutable(map, address)

  fun mutable(map: Pointer[None], obj: USize, field: USize): Bool =>
    @objectmap_has_object(map, obj) and
      not @objectmap_is_immutable(map, obj) and
      @objectmap_has_object(map, field)
