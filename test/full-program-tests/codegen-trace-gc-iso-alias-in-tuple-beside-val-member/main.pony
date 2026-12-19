use "lib:codegen-trace-additional"

use @gc_foreign_has_object[Bool](target: B, address: USize)
use @gc_heap_next_gc[USize](target: B)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_exitcode[None](code: I32)

// Main keeps a C iso and sends B the tuple (c, None), which holds an alias of
// it. In ((T tag, None) | Any val), both members hold that tuple, and the tag
// member makes C opaque: B's GC records C but not the D in C's field, which
// Main can still change. A trace through the box's descriptor, (C iso, None),
// would trace C as mutable and record D.

trait T

class D

class C is T
  var d: D = D

actor B
  var _held: ((T tag, None) | Any val) = None

  be take(x: ((T tag, None) | Any val), c: USize, d: USize) =>
    _held = x
    @pony_triggergc(@pony_ctx())
    check(c, d)

  be check(c: USize, d: USize) =>
    // pony_triggergc sets the heap's next-GC threshold to 0, and the GC that
    // runs after the previous behaviour raises it.
    let gc_ran = @gc_heap_next_gc(this) != 0
    let c_referenced = @gc_foreign_has_object(this, c)
    let d_referenced = @gc_foreign_has_object(this, d)
    @pony_exitcode(I32(
      if gc_ran and c_referenced and not d_referenced then 1 else 0 end))

actor Main
  var _c: C iso = C

  new create(env: Env) =>
    B.take((_c, None), digestof _c, digestof _c.d)
