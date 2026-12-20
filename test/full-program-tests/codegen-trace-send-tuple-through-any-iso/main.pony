use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a boxed (Foo ref, Bar ref), recovered to iso, as a plain
// Any iso. The box's descriptor has no trace function, so only a walk over
// its elements traces foo. The send walks them as mutable, so foo is in
// Main's object map as not immutable, and so is the D in foo's field.

class D

class Foo
  var d: D = D

class Bar

actor Recv
  be take(x: Any iso) => None

actor Main
  new create(env: Env) =>
    (let x: Any iso, let foo: USize, let d: USize) = recover
      let f: Foo ref = Foo
      let t: Any ref = (f, Bar)
      (t, digestof f, digestof f.d)
    end
    Recv.take(consume x)
    let map = @gc_local(this)

    if mutable(map, foo) and mutable(map, d) then
      env.exitcode(1)
    end

  fun mutable(map: Pointer[None], address: USize): Bool =>
    @objectmap_has_object(map, address) and
      not @objectmap_is_immutable(map, address)
