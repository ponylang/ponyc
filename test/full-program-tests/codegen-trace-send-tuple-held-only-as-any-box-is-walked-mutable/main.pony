use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold iso whose field holds a (C ref, U8) as a
// ((Foo tag, U8) | Any box | Bar tag). Only the Any box member holds that
// tuple, so the send walks it as mutable: Main's object map holds the C, not
// as immutable, and the D in its field.

class D

class Foo

class Bar

class C
  var d: D = D

class Hold
  var x: ((Foo tag, U8) | Any box | Bar tag)
  let c: USize
  let d: USize

  new create() =>
    let c': C ref = C
    c = digestof c'
    d = digestof c'.d
    x = (c', U8(2))

actor Recv
  be recv(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    let h: Hold iso = recover iso Hold end
    let c = h.c
    let d = h.d
    Recv.recv(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, c) and
      not @objectmap_is_immutable(map, c) and
      @objectmap_has_object(map, d)
    then
      env.exitcode(1)
    end
