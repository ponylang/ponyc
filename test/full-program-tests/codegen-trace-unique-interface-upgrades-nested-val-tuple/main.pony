use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends three Holds, each with a recovered ((f, Bar), Qux). The tuple type
// holds f as Foo val, so on its own it would be traced as immutable. Code can
// take the Qux out as a ref, and in a recovered tuple the Qux can reach f. So
// f is mutable, although no type for the inner tuple of the Iso and the Trn
// hold has a mutable element. In the Union hold, one has, but it can't hold a
// Bar. Each send leaves f in Main's object map as not immutable, with f's field
// in the map too.

class D

class Foo
  var d: D = D

class Bar

class Baz

class Qux

class IsoHold
  var x: (Any iso | ((Foo val, Bar val), Qux ref))

  new create(x': Any iso) =>
    x = consume x'

class TrnHold
  var x: (Any trn | ((Foo val, Bar val), Qux ref))

  new create(x': Any iso) =>
    x = consume x'

class UnionHold
  var x: (Any iso | (((Foo val, Bar val) | (Foo val, Baz ref)), Qux ref))

  new create(x': Any iso) =>
    x = consume x'

actor Recv
  be take_iso(h: IsoHold iso) => None
  be take_trn(h: TrnHold iso) => None
  be take_union(h: UnionHold iso) => None

actor Main
  new create(env: Env) =>
    // Makes the type reachable.
    Baz

    let recv = Recv
    (let x: Any iso, let f: USize, let fd: USize) = tuple()
    recv.take_iso(recover IsoHold(consume x) end)

    (let y: Any iso, let g: USize, let gd: USize) = tuple()
    recv.take_trn(recover TrnHold(consume y) end)

    (let z: Any iso, let h: USize, let hd: USize) = tuple()
    recv.take_union(recover UnionHold(consume z) end)

    let map = @gc_local(this)

    if mutable(map, f, fd) and mutable(map, g, gd) and mutable(map, h, hd) then
      env.exitcode(1)
    end

  fun tag tuple(): (Any iso^, USize, USize) =>
    recover
      let foo: Foo ref = Foo
      let r: Any ref = ((foo, Bar), Qux)
      (r, digestof foo, digestof foo.d)
    end

  fun mutable(map: Pointer[None], address: USize, field: USize): Bool =>
    @objectmap_has_object(map, address) and
      not @objectmap_is_immutable(map, address) and
      @objectmap_has_object(map, field)
