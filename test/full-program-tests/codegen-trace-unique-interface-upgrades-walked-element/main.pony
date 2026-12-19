use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends ((f, Bar), (f, Bar)) as a (Any iso | (Any val, Any iso)). Both
// members hold it. Through the tuple member, the first element is held as
// Any val, so on its own it would be walked as immutable, and the second as
// Any iso, so it's walked as mutable. Code that takes the whole value out as
// Any iso can write f through the second element, so every immutable leaf
// becomes mutable: the send leaves f in Main's object map as not immutable,
// with f's field in the map too.

class D

class Foo
  var x: U8 = 0
  var d: D = D

class Bar

actor Recv
  be take(x: (Any iso | (Any val, Any iso))) => None

actor Main
  new create(env: Env) =>
    (let x: Any iso, let f: USize, let fd: USize) = recover
      let foo: Foo ref = Foo
      let r: Any ref = ((foo, Bar), (foo, Bar))
      (r, digestof foo, digestof foo.d)
    end
    Recv.take(consume x)
    let map = @gc_local(this)

    if @objectmap_has_object(map, f) and
      not @objectmap_is_immutable(map, f) and
      @objectmap_has_object(map, fd)
    then
      env.exitcode(1)
    end
