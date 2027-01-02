## Reject `addressof` for a field that is ephemeral

A field that you read through an ephemeral object, such as the result of a constructor or a `consume`, can be ephemeral too. The type argument of `Pointer` can't be ephemeral, and `ponyc` checks that where you write a `Pointer` type. `ponyc` didn't check `addressof`, so C could get a `Pointer[String iso^]`:

```pony
use @use_ptr[None](...)

class Slot
  var s: String ref = String
  var n: U8 = 1
  new iso create() => None

actor Main
  new create(env: Env) =>
    // This was accepted.
    @use_ptr(addressof Slot.s)
```

This is now a compile error. Assign the object to a local first, and take the address of the local's field:

```pony
actor Main
  new create(env: Env) =>
    let slot: Slot iso = Slot
    @use_ptr(addressof slot.s)
```

`ponyc` still accepts `addressof` for a field that isn't ephemeral when you read it, such as `addressof Slot.n`.
