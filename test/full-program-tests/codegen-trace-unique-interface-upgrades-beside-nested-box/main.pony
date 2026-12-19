use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends ((f, Bar), inner) as a (Any iso | (Any val, Any iso)), where
// inner is a boxed (f, o). Both members hold the value. Through the tuple
// member, the first element is held as Any val, so on its own it would be
// walked as immutable, and the boxed second element as Any iso, so it's
// walked as mutable. Code that takes the whole value out as Any iso can write
// f through the second element, so every immutable leaf becomes mutable. The
// send leaves f and o in Main's object map as not immutable, with their
// fields in the map too.

class D

class Foo
  var x: U8 = 0
  var d: D = D

class Bar

actor Recv
  be take(x: (Any iso | (Any val, Any iso))) => None

actor Main
  new create(env: Env) =>
    (let x: Any iso, let f: USize, let fd: USize, let o: USize,
      let od: USize) = recover
      let foo: Foo ref = Foo
      let other: Foo ref = Foo
      let inner: Any ref = (foo, other)
      let r: Any ref = ((foo, Bar), inner)
      (r, digestof foo, digestof foo.d, digestof other, digestof other.d)
    end
    Recv.take(consume x)
    let map = @gc_local(this)

    if mutable(map, f, fd) and mutable(map, o, od) then
      env.exitcode(1)
    end

  fun mutable(map: Pointer[None], address: USize, field: USize): Bool =>
    @objectmap_has_object(map, address) and
      not @objectmap_is_immutable(map, address) and
      @objectmap_has_object(map, field)
