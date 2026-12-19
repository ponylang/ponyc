use "lib:codegen-trace-additional"

use @gc_foreign_has_object[Bool](target: Recv, address: USize)
use @gc_heap_next_gc[USize](target: Recv)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_exitcode[None](code: I32)

// Main sends (U8(1), foo), boxed as (Any val, Foo val), so on a 64-bit target
// the U8 is a tagged pointer at an abstract position. It matches the
// (Any val, Foo val) member but not (String, Foo tag), so Recv traces foo as
// immutable and records the D in its field. Matching the tagged U8 against
// String would add a tag holder and make foo opaque; matching it against
// nothing would leave the box held by no member.

class val D

class val Foo
  let d: D = D

actor Recv
  var _held: ((Any val, Foo val) | (String, Foo tag) | None) = None

  be take(x: ((Any val, Foo val) | (String, Foo tag)), d: USize) =>
    _held = x
    @pony_triggergc(@pony_ctx())
    check(d)

  be check(d: USize) =>
    // pony_triggergc sets the heap's next-GC threshold to 0, and the GC that
    // runs after the previous behaviour raises it.
    let gc_ran = @gc_heap_next_gc(this) != 0
    @pony_exitcode(I32(
      if gc_ran and @gc_foreign_has_object(this, d) then 1 else 0 end))

actor Main
  new create(env: Env) =>
    let foo: Foo val = Foo
    let t: (Any val, Foo val) = (U8(1), foo)
    Recv.take(t, digestof foo.d)
