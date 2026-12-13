use "lib:codegen-trace-additional"
use @raw_cast[B ref](obj: Any tag)
use @gc_local[Pointer[None]](target: Main)
use @gc_local_snapshot[Pointer[None]](target: Main)
use @gc_local_snapshot_destroy[None](obj_map: Pointer[None])
use @objectmap_has_object[Bool](obj_map: Pointer[None], obj: Any tag)
use @objectmap_has_object_rc[Bool](obj_map: Pointer[None], obj: Any tag, rc: USize)
use @pony_exitcode[None](code: I32)

// trace[B iso, Any tag] takes (B iso | Any tag). Main sends a B through the
// Any tag member, so the send and the receive trace the B as opaque, and they
// don't trace the A that its field holds, though the union's B iso member
// could hold a B too. A value of a union has only one member's type, so a
// member that denies extracting B iso denies it for the union; tracing a union
// the strongest way any member allows would trace into the B.

class A

class B
  let a: A = A

actor Main
  var map_before: Pointer[None] = Pointer[None]

  new create(env: Env) =>
    let b: B tag = B
    trace[B iso, Any tag](b)
    map_before = @gc_local_snapshot(this)

  be trace[X: Any iso, Y: Any tag](x: (X | Y)) =>
    let b' = @raw_cast(x)
    let map_after = @gc_local(this)
    let ok = @objectmap_has_object_rc(map_before, b', USize(1)) and
      not @objectmap_has_object(map_before, b'.a) and
      @objectmap_has_object_rc(map_after, b', USize(0)) and
      not @objectmap_has_object(map_after, b'.a)
    @gc_local_snapshot_destroy(map_before)
    @pony_exitcode(I32(if ok then 1 else 0 end))
