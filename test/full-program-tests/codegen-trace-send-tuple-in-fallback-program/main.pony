use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// The program uses G with type arguments that differ only in ephemerality,
// so it takes the #8005 fallback: a boxed tuple's descriptor has a trace
// function. Main sends a Hold iso whose field holds a (C ref, U8) as a
// ((Foo tag, U8) | Any box | Bar tag). Only the Any box member holds that
// tuple, and the field's trace traces the box through its descriptor as
// mutable, so Main's object map holds the C, as not immutable, and the D in
// the C's field. Main also sends a (E val, U64) as a plain Any val, whose send
// walks the box, so Main's object map holds the E as immutable.

class G[A]

class D

class Foo

class Bar

class C
  var d: D = D

class val E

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
  be take(x: Any val) => None

actor Main
  new create(env: Env) =>
    G[String iso]
    G[String iso^]
    let h: Hold iso = recover iso Hold end
    let c = h.c
    let d = h.d
    let e: E = E
    let r = Recv
    r.recv(consume h)
    r.take((e, U64(1)))
    let map = @gc_local(this)

    if @objectmap_has_object(map, c) and
      not @objectmap_is_immutable(map, c) and
      @objectmap_has_object(map, d) and
      @objectmap_has_object(map, digestof e) and
      @objectmap_is_immutable(map, digestof e)
    then
      env.exitcode(1)
    end
