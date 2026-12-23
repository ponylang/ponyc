## Fix wrong numbers passed to C after `...`

An `F32` that you passed after `...` in an FFI call reached C as a different number. On x86-64 Linux, this example printed `0.000000` instead of `1.500000`:

```pony
use @printf[I32](format: Pointer[U8] tag, ...)

actor Main
  new create(env: Env) =>
    @printf("%f\n".cstring(), F32(1.5))
```

C reads a `double` there and never a `float`, so `ponyc` now converts an `F32` after `...` to a `double`. This was wrong on every platform except macOS on Arm.

If a C function isn't variadic and takes a `float`, but you declare it with `...`, declare the parameter now. Passing an `F32` to it worked on some platforms, and now the C function gets a wrong number:

```pony
// For the C function `float scale(float x)`.

// Before
use @scale[F32](...)

// After
use @scale[F32](x: F32)
```
