use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold whose field holds ((foo, 1), 2) as an H. Both tuple
// members of H have (Foo ref, U8) as their first element, so the trace of
// that element has one tuple member, live when either tuple member of H is.
// Only the second one is live here, so the first element is still traced
// through (Foo ref, U8): foo ends up in Main's object map as mutable, with
// its field.

class D

class Foo
  var d: D = D

type H is (((Foo ref, U8), U8) | ((Foo ref, U8), U16))

class Hold
  var x: H

  new create(x': H) =>
    x = x'

actor Recv
  be take(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    (let h: Hold iso, let foo: USize, let d: USize) = recover
      let f: Foo ref = Foo
      (Hold(((f, U8(1)), U16(2))), digestof f, digestof f.d)
    end
    Recv.take(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, foo) and
      not @objectmap_is_immutable(map, foo) and
      @objectmap_has_object(map, d)
    then
      env.exitcode(1)
    end
