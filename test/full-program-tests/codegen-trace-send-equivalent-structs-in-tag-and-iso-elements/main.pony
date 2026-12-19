use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)

// Main sends a Hold whose field holds (g, bar), where g is a
// G[(E2 & E1)] iso, as a
// ((G[(E1 & E2)] tag, Bar ref) | (G[(E2 & E1)] iso, Bar val) | None). The two
// G types are the same struct with equivalent type arguments, but each has a
// type of its own at run time. Both tuple members hold the value, and the
// tag member's element gives g an opaque trace: the send leaves g in Main's
// object map, without g's field.

trait E1
trait E2

class D

class Bar

struct G[A]
  var d: D = D

  new create() =>
    None

type H is ((G[(E1 & E2)] tag, Bar ref) | (G[(E2 & E1)] iso, Bar val) | None)

class Hold
  var x: H

  new create(x': H) =>
    x = consume x'

actor Recv
  be take(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    (let h: Hold iso, let g: USize, let gd: USize) = recover
      let g': G[(E2 & E1)] iso = recover iso G[(E2 & E1)] end
      let ga = digestof g'
      let gda = digestof g'.d
      (Hold((consume g', recover val Bar end)), ga, gda)
    end
    Recv.take(consume h)
    let map = @gc_local(this)

    if @objectmap_has_object(map, g) and
      not @objectmap_has_object(map, gd)
    then
      env.exitcode(1)
    end
