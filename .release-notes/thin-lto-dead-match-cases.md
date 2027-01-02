## Fix `--thin-lto` rejecting `\noalloc\` methods because of a match case that can't run

With `--thin-lto`, a release build rejected a valid `\noalloc\` method if a match had a case that can't run and that case kept an object. In this example, `Box` is a class, and `Keeper` adds its argument to a list:

```pony
primitive Calls
  fun \noalloc\ go(): U64 => _pick(Box(3), Box(20))

  fun _pick(k: (U32 | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let u: U32 => Keeper(arg)
    | let b: Box box => b.n + arg.n
    end
```

`k` is always a `Box` here, so `Keeper` never runs, and neither `Box` needs the heap. But the compiler reported that `go` performs a heap allocation.

The compiler now accepts this method with `--thin-lto`, even if the types in the match come from another package. With `--thin-lto`, release builds also put more objects on the stack in methods that aren't `\noalloc\`.
