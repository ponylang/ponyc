use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// Main sends tuples whose first element, held as an Any val, is a boxed tuple
// or a machine word, to holders whose first member has a tuple type as its
// first element:
// - (inner, 2), where inner is a boxed (f1, 1), to RecvU8. The boxed tuple
//   matches (Foo tag, U8), so f1 is held as Foo tag and Any val and is traced
//   as opaque: the send leaves f1 in Main's object map as not immutable,
//   without f1's field.
// - (inner, bar), where inner is a boxed (f2, 1, 1), to RecvBar. A tuple of
//   three elements doesn't match (Foo tag, U8), so only the second member
//   holds the value, and bar is held only as Bar val and is traced as
//   immutable: the send leaves bar and its field in Main's object map, bar as
//   immutable.
// - (5, 2), whose first element is a U8, to RecvU8. On a 64-bit platform, the
//   U8 is a tagged word, not a pointer to a box, and the send must not read
//   it as one.

class D

class Foo
  var d: D = D

class Bar
  var d: D = D

actor RecvU8
  be take(x: (((Foo tag, U8), U8) | (Any val, U8))) => None

actor RecvBar
  be take(x: (((Foo tag, U8), Bar tag) | (Any val, Bar val))) => None

actor Main
  new create(env: Env) =>
    let map = @gc_local(this)
    var ok = true

    let f1: Foo val = recover val Foo end
    let inner1: Any val = (f1, U8(1))
    RecvU8.take((inner1, U8(2)))
    ok = ok and @objectmap_has_object(map, digestof f1) and
      not @objectmap_is_immutable(map, digestof f1) and
      not @objectmap_has_object(map, digestof f1.d)

    let f2: Foo val = recover val Foo end
    let bar: Bar val = recover val Bar end
    let inner2: Any val = (f2, U8(1), U8(1))
    RecvBar.take((inner2, bar))
    ok = ok and @objectmap_has_object(map, digestof bar) and
      @objectmap_is_immutable(map, digestof bar) and
      @objectmap_has_object(map, digestof bar.d)

    let word: Any val = U8(5)
    RecvU8.take((word, U8(2)))

    if ok then env.exitcode(1) end
