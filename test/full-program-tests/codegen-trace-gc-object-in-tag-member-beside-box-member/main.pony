use "lib:codegen-trace-additional"

use @gc_foreign_has_object[Bool](target: Any tag, addr: USize)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps a C ref and sends it as a T tag to Holder, which stores it in a
// (T tag | U box | None). A C is both a T and a U, so a match can't take it out
// of that union as box, and Holder's garbage collector has to trace it as tag.
// If it traces the C through the U box member, it reaches C's field, which
// Main owns and can change.

trait T
trait U

class C is (T & U)
  var s: String ref = String

actor Holder
  var _f: (T tag | U box | None) = None

  be take(x: T tag, addr: USize) =>
    _f = x
    @pony_triggergc(@pony_ctx())
    after_gc(addr)

  be after_gc(addr: USize) =>
    @pony_exitcode(if @gc_foreign_has_object(this, addr) then 2 else 1 end)

actor Main
  let _c: C ref = C

  new create(env: Env) =>
    Holder.take(_c, digestof _c.s)
