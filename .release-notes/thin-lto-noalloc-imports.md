## Fix `--thin-lto` rejecting `\noalloc\` methods that call another package

With `--thin-lto`, a `\noalloc\` method couldn't call a method in another package if that method was big or marked `\noinline\`. You got an error that said that your method performs an FFI call, even if the other method did nothing but arithmetic:

```
function 'P_box_go_WW' is marked \noalloc\ but performs an FFI call
```

These programs now compile with `--thin-lto`, as they already did without it. If the method in the other package does allocate, the error now says so.
