## Fix valid `\noalloc\` methods rejected when they match an object against a number

A release build could reject a valid `\noalloc\` method that passes a new object to a method that also takes a number. In this example, `Box` is a class:

```pony
primitive Calls
  fun \noalloc\ go(): U64 => _pick(Box(3), Box(20))

  fun _pick(k: (U32 | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let u: U32 => u.u64()
    | let b: Box box => b.n + arg.n
    end
```

`k` is always a `Box` here, and nothing keeps it after the call, so it doesn't need the heap. But with `--thin-lto`, the compiler reported that `go` performs a heap allocation. Without `--thin-lto`, it did that only if `_pick` was a method that the compiler doesn't inline, such as one that calls itself twice.

The compiler now accepts this method, with and without `--thin-lto`. Release builds also put more of these objects on the stack in methods that aren't `\noalloc\`.
