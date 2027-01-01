## Reject a discarded `addressof` in an FFI argument

An FFI argument can be a sequence of expressions, and its value is the value of the last one. `ponyc` accepted `addressof` at any place in the sequence, even where its result was discarded and C never got the pointer:

```pony
use @use_ptr[None](p: Pointer[U32])
use @use_none[None](x: None)

actor Main
  new create(env: Env) =>
    var x: U32 = 0
    // C gets None and not the address of x. This was accepted.
    @use_none(addressof x; None)
```

This is now a compile error. `addressof` is still accepted as the last expression of the argument:

```pony
    @use_ptr(var y: U32 = 0; addressof y)
```

The error message for an `addressof` in any other wrong place, such as inside parentheses, now also says where `addressof` can be.
