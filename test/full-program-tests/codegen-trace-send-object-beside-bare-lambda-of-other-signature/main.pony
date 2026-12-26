use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)

// Main sends two tuples as a U. The bare lambda tells which tuple type each one
// is. The first one holds a Foo val, which is traced as immutable, so the send
// leaves the field of the Foo in Main's object map. The second one holds a Foo
// tag, so the send doesn't trace its field.

class D

class Foo
  var d: D = D

type U is ((@{(): None}, Foo val) | (@{(U8): None}, Foo tag))

actor Recv
  be take(x: U) =>
    None

actor Main
  new create(env: Env) =>
    let as_val: Foo val = recover val Foo end
    let as_tag: Foo val = recover val Foo end
    Recv.take((@{() => None}, as_val))
    Recv.take((@{(x: U8) => None}, as_tag))

    let map = @gc_local(this)

    if not @objectmap_has_object(map, digestof as_val.d) then
      env.exitcode(2)
    elseif @objectmap_has_object(map, digestof as_tag.d) then
      env.exitcode(3)
    else
      env.exitcode(1)
    end
