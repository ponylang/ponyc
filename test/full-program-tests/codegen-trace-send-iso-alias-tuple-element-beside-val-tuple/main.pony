use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a B and a C through a ((T iso!, U32) | (U val, U32)). B is a U
// and not a T, so only the U val element holds it, and the send traces it as
// immutable: Main's object map holds it as immutable. C is both a T and a U,
// and a C there can be a live iso that its owner still changes, so the send
// traces it as opaque: Main's object map holds the C, not as immutable, and
// not the D in its field.

trait T

trait U

class D

class B is U

class C is (T & U)
  var d: D = D

actor Recv
  be recv(m: ((T iso!, U32) | (U val, U32))) => None

actor Main
  new create(env: Env) =>
    let map = @gc_local(this)
    let b: B val = recover val B end
    Recv.recv((b, U32(1)))
    let b_ok = @objectmap_has_object(map, digestof b) and
      @objectmap_is_immutable(map, digestof b)

    let c: C val = recover val C end
    Recv.recv((c, U32(2)))
    let c_ok = @objectmap_has_object(map, digestof c) and
      not @objectmap_is_immutable(map, digestof c) and
      not @objectmap_has_object(map, digestof c.d)

    if b_ok and c_ok then env.exitcode(1) end
