## Fix release builds rejecting some valid `\noalloc\` methods

`DoNotOptimise.apply` and `DoNotOptimise.observe` don't allocate, but release builds rejected a `\noalloc\` method that called one of them:

```pony
primitive P
  fun \noalloc\ keep(x: U64): U64 =>
    DoNotOptimise[U64](x)
    x
```

The error at link time said `performs an indirect call (bare lambda)`, or `performs an FFI call` with `--thin-lto`.

With `--thin-lto`, a `\noalloc\` method that called another one through a trait could fail with `performs an FFI call` too. That happened when the compiler could tell which type the call was for, that type was in another package, and its method called another method there.

All of these programs now compile.
