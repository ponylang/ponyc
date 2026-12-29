use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends two boxed (Foo ref, Bar ref), each recovered to iso. Both members
// of each parameter type hold the tuple, and the tuple member holds the Foo as
// Any val.
//
// In `take`, the tuple member holds the Bar as Any iso, so code can take the
// Bar out as mutable. In a recovered tuple, the Bar can reach the Foo. So the
// Foo is mutable: the Foo and the D in its field are in Main's object map as
// not immutable.
//
// In `keep`, the tuple member holds both elements as Any val. A match can't
// take the tuple out through the intersection, so the Foo is immutable.

interface Marker

class D

class Foo
  var d: D = D

class Bar

actor Recv
  be take(x: ((Any iso & Marker iso) | (Any val, Any iso))) => None
  be keep(x: ((Any iso & Marker iso) | (Any val, Any val))) => None

actor Main
  new create(env: Env) =>
    (let x: Any iso, let foo: USize, let d: USize) = tuple()
    (let y: Any iso, let foo2: USize, _) = tuple()
    let recv = Recv
    recv.take(consume x)
    recv.keep(consume y)
    let map = @gc_local(this)

    if mutable(map, foo) and mutable(map, d) and
      @objectmap_has_object(map, foo2) and @objectmap_is_immutable(map, foo2)
    then
      env.exitcode(1)
    end

  fun tag tuple(): (Any iso^, USize, USize) =>
    recover
      let f: Foo ref = Foo
      let t: Any ref = (f, Bar)
      (t, digestof f, digestof f.d)
    end

  fun mutable(map: Pointer[None], address: USize): Bool =>
    @objectmap_has_object(map, address) and
      not @objectmap_is_immutable(map, address)
