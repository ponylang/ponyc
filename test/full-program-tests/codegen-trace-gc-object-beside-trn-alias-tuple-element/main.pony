use "lib:codegen-trace-additional"

use @gc_foreign_has_object[Bool](target: Any tag, addr: USize)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps an alias of a C iso as (c, 0) in a ((T trn!, U32) | (U tag, U32))
// and sends the C iso to B, which gives the C a field that B allocates. A C
// there can be another actor's object held as the U tag element, so a match
// can't take it out as box, and Main's garbage collector has to trace it as
// tag. If it traces the C as mutable through the T trn! element, it reaches
// the field that B owns.

trait T
trait U

class D

class C is (T & U)
  var f: Any ref = D

actor B
  var _c: (C ref | None) = None

  be take(c: C iso, main: Main) =>
    let d: D ref = D
    let c': C ref = consume c
    c'.f = d
    _c = c'
    main.check(digestof d)

actor Main
  let _held: Array[((T trn!, U32) | (U tag, U32))] =
    Array[((T trn!, U32) | (U tag, U32))]

  new create(env: Env) =>
    let c: C iso = recover C end
    _held.push((c, 0))
    B.take(consume c, this)

  be check(addr: USize) =>
    @pony_triggergc(@pony_ctx())
    after_gc(addr)

  be after_gc(addr: USize) =>
    @pony_exitcode(if @gc_foreign_has_object(this, addr) then 2 else 1 end)
