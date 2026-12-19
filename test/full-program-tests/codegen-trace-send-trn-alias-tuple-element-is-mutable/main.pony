use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends Holds whose fields hold (b, 7) and (c, 8) as a
// ((U trn!, U32) | (T tag, U32)):
// - b is a B, which is a U and not a T, so only the first member holds the
//   value. A trn! element holds b as box, so b is traced as mutable: the send
//   leaves b in Main's object map as not immutable, with b's field in the map
//   too.
// - c is a C, which is a T and a U, so both members hold the value, and the
//   T tag element makes c opaque: the send leaves c in Main's object map as
//   not immutable, without c's field.

trait U
trait T

class D

class B is U
  var d: D = D

class C is (T & U)
  var d: D = D

class Hold
  var x: ((U trn!, U32) | (T tag, U32))

  new create(x': (B ref, U32)) =>
    x = x'

  new from_c(x': (C ref, U32)) =>
    x = x'

actor Recv
  be take(h: Hold iso) => None

actor Main
  new create(env: Env) =>
    (let h: Hold iso, let b: USize, let bd: USize) = recover
      let b': B ref = B
      (Hold((b', U32(7))), digestof b', digestof b'.d)
    end
    Recv.take(consume h)
    let map = @gc_local(this)
    let b_mutable = @objectmap_has_object(map, b) and
      not @objectmap_is_immutable(map, b) and
      @objectmap_has_object(map, bd)

    (let h2: Hold iso, let c: USize, let cd: USize) = recover
      let c': C ref = C
      (Hold.from_c((c', U32(8))), digestof c', digestof c'.d)
    end
    Recv.take(consume h2)
    let c_opaque = @objectmap_has_object(map, c) and
      not @objectmap_is_immutable(map, c) and
      not @objectmap_has_object(map, cd)

    if b_mutable and c_opaque then
      env.exitcode(1)
    end
