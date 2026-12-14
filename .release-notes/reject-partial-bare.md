## Reject partial bare functions, bare lambdas, bare lambda types, and `addressof` of a partial method

A bare function (`fun @f()`), a bare lambda (`@{() => ...}`) and a bare lambda type (`@{()}`) use the C calling convention. That calling convention has no way to return a Pony error, so none of them can be partial. The compiler accepted `?` on all three. A program that used one could crash the compiler. If it compiled, an error that left the bare function aborted the program, even when the call was inside a `try`:

```pony
primitive P
  fun @f(): U8 ? => error

actor Main
  new create(env: Env) =>
    try
      P.f()?
    else
      env.out.print("caught")
    end
```

This program compiled, then aborted instead of printing `caught`. It is now a compile error: "a bare method cannot be partial". A partial bare lambda and a partial bare lambda type get the errors "a bare lambda cannot be partial" and "a bare lambda type cannot be partial".

A bare function or bare lambda must handle every error inside its body. When it doesn't, the error is now "a bare method must handle any potential error". To report a failure to the caller, return a value that stands for it.

Before:

```pony
primitive P
  fun @digit(n: U8): U8 ? =>
    if n > 9 then error end
    n
```

After:

```pony
primitive P
  fun @digit(n: U8): I32 =>
    if n > 9 then -1 else n.i32() end
```

`addressof` of a method gives a C function pointer, so it has the same limit. The compiler accepted `addressof` of a partial method and gave the pointer a type that isn't partial. The C code that calls the pointer can't receive a Pony error. This is now a compile error: "can't take the address of a partial method". Take the address of a method that handles the error instead.

Before:

```pony
use @take_callback[None](f: @{(P)})

primitive P
  fun f() ? => error

actor Main
  new create(env: Env) =>
    @take_callback(addressof P.f)
```

After:

```pony
use @take_callback[None](f: @{(P)})

primitive P
  fun f() ? => error
  fun f_or_ignore() => try f()? end

actor Main
  new create(env: Env) =>
    @take_callback(addressof P.f_or_ignore)
```

`addressof` checks the same method signature that a call checks. When a method has an `iftype` specialization that is not decided where `addressof` is written, that signature is the default method's. If the default method is partial, `addressof` is rejected even when the specialization is not partial.
