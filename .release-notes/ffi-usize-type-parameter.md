## Accept `USize` type parameters for `Pointer[None]` in FFI calls

You can pass a `USize` to a C function that takes a `Pointer[None]`, for an address that you have as a number. `ponyc` gave an error if the type of the argument was a type parameter, even if it could only be `USize`:

```pony
use @take[None](p: Pointer[None] tag)

primitive P
  fun direct[A: USize](a: A) =>
    @take(a)

  fun narrowed[A: Any val](a: A) =>
    iftype A <: USize then @take(a) end

  fun either[A: Any val](a: A) =>
    @take(iftype A <: USize then a else Pointer[U8] end)
```

These compile now.
