use "lib:codegen-trace-additional"

use @gc_foreign_has_object[Bool](target: Recv, address: USize)
use @gc_heap_next_gc[USize](target: Recv)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_exitcode[None](code: I32)

// Main sends ((foo, 1), "s"), built as ((Any val, U8), String). The first
// member's first element is a union, ((Foo tag, U8) | None), and the inline
// tuple (foo, 1) matches its tuple member, so both members hold the value
// and foo is held as both Foo tag and Any val: Recv traces it as opaque and
// doesn't record the D in its field.

class val D

class val Foo
  let d: D = D

actor Recv
  var _held: ((((Foo tag, U8) | None), String) | ((Any val, U8), String) |
    None) = None

  be take(x: ((((Foo tag, U8) | None), String) | ((Any val, U8), String)),
    foo: USize, d: USize)
  =>
    _held = x
    @pony_triggergc(@pony_ctx())
    check(foo, d)

  be check(foo: USize, d: USize) =>
    // pony_triggergc sets the heap's next-GC threshold to 0, and the GC that
    // runs after the previous behaviour raises it.
    let gc_ran = @gc_heap_next_gc(this) != 0
    let foo_referenced = @gc_foreign_has_object(this, foo)
    let d_referenced = @gc_foreign_has_object(this, d)
    @pony_exitcode(I32(
      if gc_ran and foo_referenced and not d_referenced then 1 else 0 end))

actor Main
  new create(env: Env) =>
    let foo: Foo val = Foo
    let t: ((Any val, U8), String) = ((foo, U8(1)), "s")
    Recv.take(t, digestof foo, digestof foo.d)
