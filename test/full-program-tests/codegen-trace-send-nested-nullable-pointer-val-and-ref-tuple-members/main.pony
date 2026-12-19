use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold whose field holds a tuple of a nested NullablePointer to
// p and 7. The field's tuple members hold the nested NullablePointer as val
// and as ref, and both match the tuple. The val member gives p a val trace
// capability and the ref member gives it box, and the two together give a
// mutable trace: the send leaves p in Main's object map as not immutable,
// with p's field in the map too.

class D

struct P
  var d: D = D

  new create() =>
    None

type NP is NullablePointer[NullablePointer[P box] iso]

class Hold
  var x: ((NP val, U32) | (NP ref, U32) | None) = None

actor Recv
  be take(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    (let h: Hold iso, let p: USize, let pd: USize) = recover
      (let inner: NullablePointer[P box] iso, let p': USize, let pd': USize) =
        recover
          let q: P ref = P
          (NullablePointer[P box](q), digestof q, digestof q.d)
        end
      let h': Hold ref = Hold
      h'.x = (NP(consume inner), U32(7))
      (h', p', pd')
    end
    Recv.take(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, p) and
      not @objectmap_is_immutable(map, p) and
      @objectmap_has_object(map, pd)
    then
      env.exitcode(1)
    end
