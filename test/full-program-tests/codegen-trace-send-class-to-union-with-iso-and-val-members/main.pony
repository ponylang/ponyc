use "lib:codegen-trace-additional"

use @gc_local_snapshot[Pointer[None]](target: Main)
use @gc_local_snapshot_destroy[None](obj_map: Pointer[None])
use @objectmap_has_object_rc[Bool](obj_map: Pointer[None], obj: Any tag, rc: USize)
use @pony_exitcode[None](code: I32)

// Main sends a CU val, with its own type, to a (U iso | U val | None)
// parameter. Receiver can match a CU val out of that parameter and read its
// field, so Receiver traces the CU as val. Main's send has to trace the CU as
// val too, and Main's object map then holds the field's String with a
// reference count of 1.

trait U

class CU is U
  let s: String = recover val String .> append("payload") end

actor Receiver
  be take(main: Main, x: (U iso | U val | None)) =>
    match consume x
    | let c: CU val => main.check(c.s)
    end

actor Main
  var map_before: Pointer[None] = Pointer[None]

  new create(env: Env) =>
    let c: CU val = recover val CU end
    Receiver.take(this, c)
    map_before = @gc_local_snapshot(this)

  be check(s: String val) =>
    let sent = @objectmap_has_object_rc(map_before, s, USize(1))
    @gc_local_snapshot_destroy(map_before)
    @pony_exitcode(if sent then 1 else 2 end)
