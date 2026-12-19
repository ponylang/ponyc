use "lib:codegen-trace-additional"

use @gc_foreign_has_object[Bool](target: Main, address: USize)
use @gc_heap_next_gc[USize](target: Main)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_exitcode[None](code: I32)

// Owner sends Main a NullablePointer[S ref] tag. A tag NullablePointer's
// target is traced opaquely, so Main's GC records a reference to S but not to
// the C that S's field holds. A trace that isn't opaque, immutable or
// mutable, would trace S's fields and record C.

class C

struct S
  var c: C = C
  new create() => None

actor Owner
  let _s: S ref

  new create(main: Main) =>
    _s = S
    let np: NullablePointer[S ref] tag = NullablePointer[S ref](_s)
    main.take(np, digestof _s, digestof _s.c)

actor Main
  var _np: NullablePointer[S ref] tag = NullablePointer[S ref].none()

  new create(env: Env) =>
    Owner(this)

  be take(np: NullablePointer[S ref] tag, s: USize, c: USize) =>
    _np = np
    @pony_triggergc(@pony_ctx())
    check(s, c)

  be check(s: USize, c: USize) =>
    // pony_triggergc sets the heap's next-GC threshold to 0, and the GC that
    // runs after the previous behaviour raises it.
    let gc_ran = @gc_heap_next_gc(this) != 0
    let s_referenced = @gc_foreign_has_object(this, s)
    let c_referenced = @gc_foreign_has_object(this, c)
    @pony_exitcode(I32(
      if gc_ran and s_referenced and not c_referenced then 1 else 0 end))
