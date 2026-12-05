use "lib:codegen-trace-additional"
use @gc_local[Pointer[None]](target: Main)
use @gc_local_snapshot[Pointer[None]](target: Main)
use @gc_local_snapshot_destroy[None](obj_map: Pointer[None])
use @objectmap_has_object_rc[Bool](obj_map: Pointer[None], obj: Any tag, rc: USize)
use @objectmap_is_immutable[Bool](obj_map: Pointer[None], obj: Any tag)
use @pony_exitcode[None](code: I32)

class B

class A
  let b: B = B

primitive Make
  fun apply(): ((U8, A iso^) | (U8, String val)) =>
    (1, recover iso A end)

actor Main
  var map_before: Pointer[None] = Pointer[None]

  new create(env: Env) =>
    trace((U8(9), Make()))
    map_before = @gc_local_snapshot(this)

  be trace(t: (U8, (U8, Any val))) =>
    let map_after = @gc_local(this)
    // The parameter's innermost element is Any val, so the send traces the A
    // object as immutable and also traces its field b.
    let ok = @objectmap_has_object_rc(map_before, t._2._2, USize(1)) and
      @objectmap_is_immutable(map_before, t._2._2) and
      @objectmap_has_object_rc(map_after, t._2._2, USize(0)) and
      match t._2._2
      | let a: A val =>
        @objectmap_has_object_rc(map_before, a.b, USize(1)) and
          @objectmap_has_object_rc(map_after, a.b, USize(0))
      else
        false
      end
    @gc_local_snapshot_destroy(map_before)
    @pony_exitcode(I32(if ok then 1 else 0 end))
