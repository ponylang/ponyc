use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends (p, 1) as an (((Foo tag, Bool), U8) | (Any val, U8)). The P val
// doesn't match the (Foo tag, Bool) element, so only the Any val element holds
// it, and the send traces it as immutable: Main's object map holds it as
// immutable.

class Foo

class P

actor Recv
  be recv(m: (((Foo tag, Bool), U8) | (Any val, U8))) => None

actor Main
  new create(env: Env) =>
    let p: P val = recover val P end
    let m: (((Foo tag, Bool), U8) | (Any val, U8)) = (p, U8(1))
    Recv.recv(m)
    let map = @gc_local(this)

    if @objectmap_has_object(map, digestof p) and
      @objectmap_is_immutable(map, digestof p)
    then
      env.exitcode(1)
    end
