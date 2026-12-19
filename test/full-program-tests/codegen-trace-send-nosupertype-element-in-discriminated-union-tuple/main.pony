use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends each receiver a union of tuples. The value's first element
// matches only the tuple member that holds a NoSup iso, a \nosupertype\
// class, so each send traces the NoSup as mutable: Main's object map then
// holds the NoSup, not as immutable, and the D in its field.

trait T

class val A is T

class val B is T

class D

class \nosupertype\ NoSup
  var d: D = D

actor RecvNominal
  be recv(v: ((U32, Any tag) | (String, (U32, NoSup iso)))) => None

actor RecvUnion
  be recv(v: ((U32, Any tag) | ((String | U32), (U32, NoSup iso)))) => None

actor RecvTrait
  be recv(v: ((A val, Any tag) | (T val, (U32, NoSup iso)))) => None

actor RecvNested
  be recv(v: (((Any tag, U32), Any tag) |
    (((U32, U32), String), (U32, NoSup iso))))
  =>
    None

actor Main
  new create(env: Env) =>
    let map = @gc_local(this)
    var ok = true

    let n1: NoSup iso = recover iso NoSup end
    let n1_addr = digestof n1
    let d1_addr = digestof n1.d
    RecvNominal.recv(("a", (U32(1), consume n1)))
    ok = ok and mutable(map, n1_addr, d1_addr)

    let n2: NoSup iso = recover iso NoSup end
    let n2_addr = digestof n2
    let d2_addr = digestof n2.d
    RecvUnion.recv(("b", (U32(2), consume n2)))
    ok = ok and mutable(map, n2_addr, d2_addr)

    let n3: NoSup iso = recover iso NoSup end
    let n3_addr = digestof n3
    let d3_addr = digestof n3.d
    RecvTrait.recv((B, (U32(3), consume n3)))
    ok = ok and mutable(map, n3_addr, d3_addr)

    let n4: NoSup iso = recover iso NoSup end
    let n4_addr = digestof n4
    let d4_addr = digestof n4.d
    RecvNested.recv((((U32(1), U32(2)), "c"), (U32(4), consume n4)))
    ok = ok and mutable(map, n4_addr, d4_addr)

    if ok then env.exitcode(1) end

  fun mutable(map: Pointer[None], obj: USize, field: USize): Bool =>
    @objectmap_has_object(map, obj) and
      not @objectmap_is_immutable(map, obj) and
      @objectmap_has_object(map, field)
