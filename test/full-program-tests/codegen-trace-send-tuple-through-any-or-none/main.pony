use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a boxed (Foo val, Bar val) as an (Any val | None), which traces
// as an unknown val, and a boxed (Foo ref, Bar ref), recovered to iso, as an
// (Any iso | None), which traces as an unknown mutable. The boxes'
// descriptors have no trace function, so only a walk over their elements
// traces each Foo. The sends walk them with the holder's mode, so the first
// Foo is in Main's object map as immutable, and the second Foo and the D in
// its field are in it as not immutable.

class D

class Foo
  var d: D = D

class Bar

actor Recv
  be take_val(x: (Any val | None)) => None
  be take_iso(x: (Any iso | None)) => None

actor Main
  new create(env: Env) =>
    let v: Foo val = recover val Foo end
    Recv.take_val((v, recover val Bar end))
    (let m: Any iso, let foo: USize, let d: USize) = recover
      let f: Foo ref = Foo
      let t: Any ref = (f, Bar)
      (t, digestof f, digestof f.d)
    end
    Recv.take_iso(consume m)
    let map = @gc_local(this)

    if immutable(map, digestof v) and mutable(map, foo) and mutable(map, d) then
      env.exitcode(1)
    end

  fun immutable(map: Pointer[None], address: USize): Bool =>
    @objectmap_has_object(map, address) and
      @objectmap_is_immutable(map, address)

  fun mutable(map: Pointer[None], address: USize): Bool =>
    @objectmap_has_object(map, address) and
      not @objectmap_is_immutable(map, address)
