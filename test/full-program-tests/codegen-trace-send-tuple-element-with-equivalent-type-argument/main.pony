use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends a Hold whose field holds (p, 1), where p is a
// Pair[(E2 & E1)] iso, as a ((Pair[(E1 & E2)] iso, U8) | (K val, U8)). The
// two Pair types are the same type with equivalent type arguments, but each
// has a type of its own at run time. p is held through the
// Pair[(E1 & E2)] iso element, so it's traced as mutable: the send leaves p in
// Main's object map as not immutable, with p's field in the map too.

trait E1
trait E2

class D

class Pair[A]
  var d: D = D

class K

type H is ((Pair[(E1 & E2)] iso, U8) | (K val, U8))

class Hold
  var x: H

  new create(x': H) =>
    x = consume x'

actor Recv
  be take(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    (let h: Hold iso, let p: USize, let d: USize) = recover
      let p': Pair[(E2 & E1)] iso = recover iso Pair[(E2 & E1)] end
      let pa = digestof p'
      let pd = digestof p'.d
      (Hold((consume p', U8(1))), pa, pd)
    end
    Recv.take(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, p) and
      not @objectmap_is_immutable(map, p) and
      @objectmap_has_object(map, d)
    then
      env.exitcode(1)
    end
