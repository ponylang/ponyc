use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold iso whose field holds a (U8, Foo val) as a
// ((Any val & Marker val) | Bar ref). Only the intersection member holds the
// tuple, so the send walks it as immutable, and Main's object map holds the
// Foo as immutable.

interface Marker

class Foo

class Bar

class Hold
  var x: ((Any val & Marker val) | Bar ref)
  let foo: USize

  new create() =>
    let f: Foo val = recover val Foo end
    foo = digestof f
    x = (U8(1), f)

actor Recv
  be recv(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    let h: Hold iso = recover iso Hold end
    let foo = h.foo
    Recv.recv(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, foo) and
      @objectmap_is_immutable(map, foo)
    then
      env.exitcode(1)
    end
