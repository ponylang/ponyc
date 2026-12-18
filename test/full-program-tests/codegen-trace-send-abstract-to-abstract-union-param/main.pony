use "lib:codegen-trace-additional"

use @raw_cast[Any ref](obj: Any tag)
use @gc_local_snapshot[Pointer[None]](target: Main)
use @gc_local_snapshot_destroy[None](obj_map: Pointer[None])
use @objectmap_has_object[Bool](obj_map: Pointer[None], obj: Any tag)
use @objectmap_has_object_rc[Bool](obj_map: Pointer[None], obj: Any tag, rc: USize)
use @pony_exitcode[None](code: I32)

// Main sends a B and a C, each as a U val, to (T tag | U val) parameters. Code
// can match a B val out of such a parameter, because B doesn't provide T, so
// the send traces B as val, and its field too. C provides both T and U, so code
// can't match a C val out, and the send traces C as tag without its field.

class S

trait T
trait U

class B is U
  let s: S = S

class C is (T & U)
  let s: S = S

actor Main
  var map_before: Pointer[None] = Pointer[None]

  new create(env: Env) =>
    let b: U val = recover val B end
    let c: U val = recover val C end
    take(b, c)
    map_before = @gc_local_snapshot(this)

  be take(b: (T tag | U val), c: (T tag | U val)) =>
    var code: I32 = 0
    match b
    | let b': B val =>
      match @raw_cast(b')
      | let bb: B ref =>
        if @objectmap_has_object_rc(map_before, bb.s, USize(1)) then
          code = code + 1
        end
      end
    end
    match c
    | let c': C tag =>
      match @raw_cast(c')
      | let cc: C ref =>
        if not @objectmap_has_object(map_before, cc.s) then code = code + 2 end
      end
    end
    @gc_local_snapshot_destroy(map_before)
    @pony_exitcode(code)
