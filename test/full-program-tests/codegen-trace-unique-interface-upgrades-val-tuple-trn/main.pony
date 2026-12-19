use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold whose field holds (f, Bar) as a
// (Any trn | (Any val, Any val)). Both members hold it. Through the tuple
// member, f is held as Any val, so on its own it would be traced as
// immutable, and no element is held as mutable. Code that takes the whole
// value out as Any trn can write f, so every immutable leaf becomes mutable:
// the send leaves f in Main's object map as not immutable, with f's field in
// the map too.

class D

class Foo
  var d: D = D

class Bar

class Hold
  var x: (Any trn | (Any val, Any val))

  new create(x': Any trn) =>
    x = consume x'

actor Recv
  be take(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    (let x: Any iso, let f: USize, let fd: USize) = recover
      let foo: Foo ref = Foo
      let r: Any ref = (foo, Bar)
      (r, digestof foo, digestof foo.d)
    end
    let h: Hold iso = recover Hold(consume x) end
    Recv.take(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, f) and
      not @objectmap_is_immutable(map, f) and
      @objectmap_has_object(map, fd)
    then
      env.exitcode(1)
    end
