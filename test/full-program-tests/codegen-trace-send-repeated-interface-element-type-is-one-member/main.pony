use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold whose field holds ((f, bar), 3) as an H. The first
// element is held through the outer Any ref, through the first element of
// (Any ref, U8), which can't hold this value, and through (Foo val, Bar ref).
// The two Any ref holders are one member, live because the outer one is, so
// f is held as both Foo val and Any ref: it ends up in Main's object map as
// mutable, not immutable.

class val D

class val Foo
  let d: D = D

class Bar

type H is (Any ref | (Any ref, U8) | ((Foo val, Bar ref), U16))

class Hold
  var x: H

  new create(x': H) =>
    x = x'

actor Recv
  be take(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    let f: Foo val = Foo
    let h: Hold iso = recover
      Hold(((f, Bar), U16(3)))
    end
    Recv.take(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, digestof f) and
      not @objectmap_is_immutable(map, digestof f)
    then
      env.exitcode(1)
    end
