use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Main sends an alias of a live C iso to a (U val | T iso!) parameter, then
// changes the C and sends the C itself. An alias of an iso is a tag, so the
// first send has to trace the C as tag even though a C is also a U. Tracing
// it as val records it as immutable, the second send then skips its field,
// and D's garbage collector releases a reference that Main never gave it.

trait T
trait U

class C is (T & U)
  var s: Array[U8] iso = recover Array[U8] end

actor B
  be take(x: (U val | T iso!)) =>
    @pony_triggergc(@pony_ctx())

actor D
  var _c: (C iso | None) = None

  be take(c: C iso) =>
    _c = consume c
    @pony_triggergc(@pony_ctx())
    drop()

  be drop() =>
    _c = None
    @pony_triggergc(@pony_ctx())
    done()

  be done() =>
    @pony_triggergc(@pony_ctx())

actor Main
  new create(env: Env) =>
    let c: C iso = C
    B.take(c)
    c.s = recover Array[U8].>push(1) end
    D.take(consume c)
    tick(0)

  be tick(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n < 50 then tick(n + 1) end
