## Reject a bare lambda where a `Pointer[None]` is expected

A bare lambda, a bare function and the result of `addressof` on a method are C function pointers. `ponyc` treated each of them as a `Pointer[None]`, with any capability. That wasn't safe. A program could crash in a `match` on a tuple with a `Pointer[None]` element, and `is` could give `false` when it compared a tuple with itself. You could also get a `Pointer[None] iso` from a bare lambda that other code still held.

`ponyc` now gives an error when a C function pointer goes to a `Pointer[None]`. Give the C function's parameter the type of the function pointer instead.

Before:

```pony
use @on_event[None](callback: Pointer[None])

primitive Handler
  fun @handle(code: I32): None => None

actor Main
  new create(env: Env) =>
    @on_event(addressof Handler.handle)
    @on_event(@{(code: I32): None => None})
```

After:

```pony
use @on_event[None](callback: @{(I32): None})

primitive Handler
  fun @handle(code: I32): None => None

actor Main
  new create(env: Env) =>
    @on_event(addressof Handler.handle)
    @on_event(@{(code: I32): None => None})
```

The same goes for a variable, a field, a parameter or a result. Where you had `let callback: Pointer[None] = @{(code: I32): None => None}`, write `let callback: @{(I32): None} = @{(code: I32): None => None}`.

If you pass the address of a method that isn't bare, the receiver is the first parameter, as in `@{(Counter ref, I32): None}`. The error message shows the type of the function pointer.

In a `box` method, the type in the error message can have a `this->`, which you can't write in a `use`. That happens for `addressof this.on_event`, or if you go through a field. Assign the object to a local first, as in `let me: Counter box = this`, and use `addressof me.on_event`. The type of the function pointer is then `@{(Counter box, I32): None}`.

A `use` gives a C function one type in its package. If you pass function pointers of different types to the same C function, or sometimes a null pointer, write a small C function for each of those cases. It calls the original one.

A bare lambda type has no null value. If a field of a `struct` can be a function pointer or null, keep it a `Pointer[None]` and set it in C.

A C function with variable arguments, such as `printf`, still takes any function pointer after its fixed parameters. Write `...` in the `use` only if the C function has variable arguments, because some platforms pass those in another way.

A `Pointer[None]` parameter of a C function still takes any `Pointer[A]`, `NullablePointer[A]` or `USize`.
