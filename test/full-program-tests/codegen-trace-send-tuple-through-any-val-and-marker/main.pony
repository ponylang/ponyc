use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a boxed (Foo val, U64) as an (Any val & Marker val), where
// Marker is an empty interface. The box's descriptor has no trace function,
// so only a walk over its elements traces foo. The send walks them as
// immutable, so foo is in Main's object map as immutable.

interface Marker

class val Foo
  let x: U8 = 0

actor Recv
  be take(x: (Any val & Marker val)) => None

actor Main
  new create(env: Env) =>
    let foo: Foo val = Foo
    let t: (Any val & Marker val) = (foo, U64(1))
    Recv.take(t)
    let map = @gc_local(this)

    if @objectmap_has_object(map, digestof foo) and
      @objectmap_is_immutable(map, digestof foo)
    then
      env.exitcode(1)
    end
