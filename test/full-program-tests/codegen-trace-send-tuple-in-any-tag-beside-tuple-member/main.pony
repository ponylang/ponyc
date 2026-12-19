use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends (1, foo), held as an Any tag, as a
// (Any tag | (U32, (Foo iso | NoSup iso))). A union of Any tag and a tuple
// that is a subtype of Any tag is Any tag, so the tuple member has a
// \nosupertype\ class in an element. Both members hold the value, and the
// Any tag member makes it opaque, so foo is traced as opaque: the send leaves
// foo in Main's object map as not immutable, without foo's field.

class D

class Foo
  var d: D = D

class \nosupertype\ NoSup

actor Recv
  be take(x: (Any tag | (U32, (Foo iso | NoSup iso)))) => None

actor Main
  new create(env: Env) =>
    let foo: Foo ref = Foo
    let t: Any tag = (U32(1), foo)
    Recv.take(t)
    let map = @gc_local(this)

    if @objectmap_has_object(map, digestof foo) and
      not @objectmap_is_immutable(map, digestof foo) and
      not @objectmap_has_object(map, digestof foo.d)
    then
      env.exitcode(1)
    end
