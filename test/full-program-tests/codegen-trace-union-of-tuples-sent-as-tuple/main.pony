use "lib:codegen-trace-additional"
use @gc_local[Pointer[None]](target: Main)
use @gc_local_snapshot[Pointer[None]](target: Main)
use @gc_local_snapshot_destroy[None](obj_map: Pointer[None])
use @objectmap_has_object_rc[Bool](obj_map: Pointer[None], obj: Any tag, rc: USize)
use @pony_exitcode[None](code: I32)

class A

primitive Make
  fun apply(): ((U8, A val) | (U8, String val)) =>
    (1, recover val A end)

actor Main
  var map_before: Pointer[None] = Pointer[None]

  new create(env: Env) =>
    trace(Make())
    map_before = @gc_local_snapshot(this)

  be trace(t: (U8, Any val)) =>
    let map_after = @gc_local(this)
    let ok = @objectmap_has_object_rc(map_before, t._2, USize(1)) and
      @objectmap_has_object_rc(map_after, t._2, USize(0))
    @gc_local_snapshot_destroy(map_before)
    @pony_exitcode(I32(if ok then 1 else 0 end))
