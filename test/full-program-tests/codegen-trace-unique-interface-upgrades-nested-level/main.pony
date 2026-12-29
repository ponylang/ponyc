use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold whose field holds ((f, Bar), 1) as a
// ((Any iso, U8) | ((Any val, Bar ref), U8)). The first element is a boxed
// (f, Bar), which both members hold: as an Any iso and as an
// (Any val, Bar ref). Through the tuple, f is held as Any val, so on its own
// it would be traced as immutable. Code can take the Bar out as a ref, and in a
// recovered tuple the Bar can reach f. So every immutable leaf of that element
// becomes mutable: the send leaves f in Main's object map as not immutable,
// with f's field in the map too.

class D

class Foo
  var d: D = D

class Bar

type H is ((Any iso, U8) | ((Any val, Bar ref), U8))

class Hold
  var x: H

  new create(x': H) =>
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
    Recv.take(recover Hold((consume x, U8(1))) end)
    let map = @gc_local(this)

    if @objectmap_has_object(map, f) and
      not @objectmap_is_immutable(map, f) and
      @objectmap_has_object(map, fd)
    then
      env.exitcode(1)
    end
