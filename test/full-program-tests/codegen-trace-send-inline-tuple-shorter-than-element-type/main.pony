use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold whose field holds ((foo, 1), 2) as a
// (((Foo ref, U8, U8), U8) | (Any val, U8)). The first element is an inline
// tuple of two elements, so the first member, whose first element is a tuple
// of three, doesn't hold the value. Only the Any val member holds it, so the
// send leaves foo in Main's object map as immutable.

class Foo
  var x: U8 = 0

type H is (((Foo ref, U8, U8), U8) | (Any val, U8))

class Hold
  var x: H

  new create(x': H) =>
    x = consume x'

actor Recv
  be take(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    let foo: Foo val = recover val Foo end
    let h: Hold iso = recover
      let v: ((Any val, U8), U8) = ((foo, U8(1)), U8(2))
      Hold(v)
    end
    Recv.take(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, digestof foo) and
      @objectmap_is_immutable(map, digestof foo)
    then
      env.exitcode(1)
    end
