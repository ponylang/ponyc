use "lib:codegen-trace-additional"

use @gc_foreign_has_object[Bool](target: Main, address: USize)
use @gc_heap_next_gc[USize](target: Main)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps (c, None) in a ((T tag, None) | Any box) and sends the C iso to
// B, which sets C's field to a new D. Both members hold the tuple, and the tag
// member makes C opaque, so Main's GC doesn't record B's D. A trace through the
// box's descriptor, (C iso, None), would trace C as mutable and record it.

trait T

class D

class C is T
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
  let _held: Array[((T tag, None) | Any box)] =
    Array[((T tag, None) | Any box)]

  new create(env: Env) =>
    let c: C iso = recover C end
    _held.push((c, None))
    B.take(consume c, this)

  be check(addr: USize) =>
    @pony_triggergc(@pony_ctx())
    after_gc(addr)

  be after_gc(addr: USize) =>
    // pony_triggergc sets the heap's next-GC threshold to 0, and the GC that
    // runs after the previous behaviour raises it.
    let gc_ran = @gc_heap_next_gc(this) != 0
    @pony_exitcode(I32(
      if gc_ran and not @gc_foreign_has_object(this, addr) then 1 else 0 end))
