## Reject unsafe uses of `addressof` while a variable or a field is consumed

An FFI call evaluates all its arguments before C runs. `ponyc` checked each `addressof` only where it was written, so a later argument could consume what C got the address of:

```pony
use @printf[I32](fmt: Pointer[U8] tag, ...)
use @store[None](p: Pointer[String iso], s: String)
use @call[None](f: @{(Main ref): None}, m: Main ref, s: String)

actor Main
  var name: String iso = "a".clone()

  new create(env: Env) =>
    var x: String iso = "b".clone()
    // C gets the address of x, but x is consumed.
    @store(addressof x, consume x)
    // C can call print_name, which uses name, but name is consumed.
    name = (@call(addressof this.print_name, this, consume name); "c".clone())

  fun ref print_name() =>
    @printf("%s\n".cstring(), name.cstring())
```

Both calls were accepted and are now compile errors. Instead of consuming the variable or the field, give it a new value in the same argument. The argument is then the old value:

```pony
    @store(addressof x, x = "c".clone())
    @call(addressof this.print_name, this, name = "c".clone())
```

While a field is consumed, you also can't give C the address of a variable or a field that the consumed field was reached through. C could put another object there, and then the field of the first object would never get a new value. This was accepted and is now a compile error:

```pony
use @change[None](p: Pointer[Holder])

class Holder
  var r: String iso = "a".clone()

actor Main
  new create(env: Env) =>
    var h: Holder = Holder
    h.r = (consume h.r; @change(addressof h); "b".clone())
```

Make the FFI call before or after the assignment instead:

```pony
    @change(addressof h)
    h.r = (consume h.r; "b".clone())
```

`ponyc` doesn't check yet whether a method that you call while the field is consumed gives C such an address.
