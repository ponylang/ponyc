use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a tuple as a (Foo tag | Any val). Only the Any val member can
// hold a tuple, so the tuple is walked as immutable: an inline tuple's
// element and an element of a boxed tuple nested in it both end up in Main's
// object map as immutable.

class Foo
  var x: U8 = 0

actor Recv
  be take(x: (Foo tag | Any val)) => None

actor Main
  new create(env: Env) =>
    let f1: Foo val = recover val Foo end
    let f2: Foo val = recover val Foo end
    let inner: Any val = (f2, U8(2))
    let t: Any val = ((f1, U8(1)), inner)
    Recv.take(t)
    let map = @gc_local(this)

    if immutable(map, digestof f1) and immutable(map, digestof f2) then
      env.exitcode(1)
    end

  fun immutable(map: Pointer[None], address: USize): Bool =>
    @objectmap_has_object(map, address) and
      @objectmap_is_immutable(map, address)
