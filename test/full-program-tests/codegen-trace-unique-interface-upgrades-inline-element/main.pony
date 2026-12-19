use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Holder whose field holds ((f, Bar), f) as a
// (Any iso | ((Foo val, Bar ref), Foo ref)). Both members hold the tuple. The
// f in the first element is held as Foo val and Any iso, which on its own
// gives an immutable trace. A send traces an object in the mode of its first
// trace that isn't opaque, and the elements are traced in order, so that
// trace would set f's mode. Code that takes the whole value out as Any iso
// can write f through the second element, so every immutable leaf becomes
// mutable: the send leaves f in Main's object map as not immutable, with f's
// field in the map too.

class D

class Foo
  var x: U8 = 0
  var d: D = D

class Bar

class Holder
  var x: (Any iso | ((Foo val, Bar ref), Foo ref))

  new create(x': Any iso) =>
    x = consume x'

actor Recv
  be take(h: Holder iso) => None

actor Main
  new create(env: Env) =>
    (let x: Any iso, let f: USize, let fd: USize) = recover
      let foo: Foo ref = Foo
      let r: Any ref = ((foo, Bar), foo)
      (r, digestof foo, digestof foo.d)
    end
    Recv.take(recover Holder(consume x) end)
    let map = @gc_local(this)

    if @objectmap_has_object(map, f) and
      not @objectmap_is_immutable(map, f) and
      @objectmap_has_object(map, fd)
    then
      env.exitcode(1)
    end
