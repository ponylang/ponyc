use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold whose field holds (NullablePointer[S ref](s), 7). The
// field's tuple members hold a NullablePointer[S ref] val and a
// NullablePointer[S ref] ref, and both match the tuple. Code can write s
// through the ref member, so s is traced as mutable: the send leaves s in
// Main's object map as not immutable, with s's field in the map too.

class D

struct S
  var d: D = D

  new create() =>
    None

class Hold
  var x: ((NullablePointer[S ref] val, U32) |
    (NullablePointer[S ref] ref, U32) | None) = None

actor Recv
  be take(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    (let h: Hold iso, let s: USize, let sd: USize) = recover
      let s': S ref = S
      let h': Hold ref = Hold
      h'.x = (NullablePointer[S ref](s'), U32(7))
      (h', digestof s', digestof s'.d)
    end
    Recv.take(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, s) and
      not @objectmap_is_immutable(map, s) and
      @objectmap_has_object(map, sd)
    then
      env.exitcode(1)
    end
