use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)

// Main sends (f, foo), where f is a bare lambda, as a
// ((Pointer[U8] tag, Foo tag) | (@{(U8): U8} val, Foo val)). A bare lambda is
// a Pointer[None] but not a Pointer[U8], so only the second member holds the
// value, and foo is traced as immutable: the send leaves foo's field in
// Main's object map.

class D

class Foo
  var d: D = D

actor Recv
  be take(x: ((Pointer[U8] tag, Foo tag) | (@{(U8): U8} val, Foo val))) =>
    None

actor Main
  new create(env: Env) =>
    let foo: Foo val = recover val Foo end
    let f: @{(U8): U8} val = @{(x: U8): U8 => x}
    Recv.take((f, foo))

    if @objectmap_has_object(@gc_local(this), digestof foo.d) then
      env.exitcode(1)
    end
