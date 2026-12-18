use "lib:codegen-trace-additional"

use @gc_foreign_has_object[Bool](target: Any tag, addr: USize)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps an alias of a C iso in a (T iso! | U box) and in a
// (U box | T iso!), and sends the C iso to B, which gives the C a field that B
// allocates. An alias of an iso is a tag, so a match can't take the C out as
// box, and Main's garbage collector has to trace it as tag. If it traces the C
// through the U box member, it reaches the field that B owns.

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
  let _held: Array[(T iso! | U box)] = Array[(T iso! | U box)]
  let _held_box_first: Array[(U box | T iso!)] = Array[(U box | T iso!)]

  new create(env: Env) =>
    let c: C iso = recover C end
    _held.push(c)
    _held_box_first.push(c)
    B.take(consume c, this)

  be check(addr: USize) =>
    @pony_triggergc(@pony_ctx())
    after_gc(addr)

  be after_gc(addr: USize) =>
    @pony_exitcode(if @gc_foreign_has_object(this, addr) then 2 else 1 end)
