use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)
use @gc_foreign_has_object[Bool](target: Recv, address: USize)
use @gc_heap_next_gc[USize](target: Recv)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_exitcode[None](code: I32)

// Main sends a boxed (Foo val, U64) as a plain Any val. The box's descriptor
// has no trace function, so only a walk over its elements traces foo. The
// send walks them as immutable, so foo is in Main's object map as immutable.
// Recv's receive records foo and the D in foo's field, and Recv keeps the box
// in an Any val field across a garbage collection.

class val D

class val Foo
  let d: D = D

actor Recv
  var _held: Any val = None

  be take(x: Any val) =>
    _held = x
    @pony_triggergc(@pony_ctx())

  be check(sent: Bool, foo: USize, d: USize) =>
    // pony_triggergc sets the heap's next-GC threshold to 0, and the GC that
    // runs after the previous behaviour raises it.
    let gc_ran = @gc_heap_next_gc(this) != 0
    let kept = @gc_foreign_has_object(this, foo) and
      @gc_foreign_has_object(this, d)
    @pony_exitcode(I32(if sent and gc_ran and kept then 1 else 0 end))

actor Main
  new create(env: Env) =>
    let foo: Foo val = Foo
    let t: Any val = (foo, U64(1))
    let r = Recv
    r.take(t)
    let map = @gc_local(this)
    let sent = @objectmap_has_object(map, digestof foo) and
      @objectmap_is_immutable(map, digestof foo)
    r.check(sent, digestof foo, digestof foo.d)
