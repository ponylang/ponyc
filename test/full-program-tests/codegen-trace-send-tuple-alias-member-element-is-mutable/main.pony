use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold iso whose field holds a (Foo ref, U8) as a (P | Bar val),
// where P names (Foo ref, U8). The send traces the Foo as mutable: Main's
// object map holds the Foo, not as immutable, and the D in its field.

class D

class Foo
  var d: D = D

class Bar

type P is (Foo ref, U8)

class Hold
  var x: (P | Bar val)
  let foo: USize
  let d: USize

  new create() =>
    let f: Foo ref = Foo
    foo = digestof f
    d = digestof f.d
    x = (f, U8(1))

actor Recv
  be recv(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    let h: Hold iso = recover iso Hold end
    let foo = h.foo
    let d = h.d
    Recv.recv(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, foo) and
      not @objectmap_is_immutable(map, foo) and
      @objectmap_has_object(map, d)
    then
      env.exitcode(1)
    end
