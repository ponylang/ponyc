use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a tuple as a (Foo tag | Any iso). Only the Any iso member can
// hold a tuple, so the tuple is walked as mutable: an inline tuple's element
// and an element of a boxed tuple nested in it both end up in Main's object
// map as not immutable, and so do their fields.

class D

class Foo
  var x: U8 = 0
  var d: D = D

class Bar

actor Recv
  be take(x: (Foo tag | Any iso)) => None

actor Main
  new create(env: Env) =>
    (let x: Any iso, let f1: USize, let d1: USize, let f2: USize,
      let d2: USize) = recover
      let a: Foo ref = Foo
      let b: Foo ref = Foo
      let inner: Any ref = (b, Bar)
      let r: Any ref = ((a, Bar), inner)
      (r, digestof a, digestof a.d, digestof b, digestof b.d)
    end
    Recv.take(consume x)
    let map = @gc_local(this)

    if mutable(map, f1) and @objectmap_has_object(map, d1) and
      mutable(map, f2) and @objectmap_has_object(map, d2)
    then
      env.exitcode(1)
    end

  fun mutable(map: Pointer[None], address: USize): Bool =>
    @objectmap_has_object(map, address) and
      not @objectmap_is_immutable(map, address)
