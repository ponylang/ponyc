## Fix valid `\noalloc\` methods rejected when each branch of an `if` makes the matched object

A release build could reject a valid `\noalloc\` method that makes an object in each branch of an `if` and passes it to a method that matches on its type. In this example, `Box` is a class, and `Keeper` adds its argument to a list:

```pony
primitive Calls
  fun \noalloc\ go(c: Bool): U64 =>
    _pick(if c then Box(3) else Box(4) end, Box(20))

  fun _pick(k: (U32 | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let u: U32 => Keeper(arg)
    | let b: Box box => b.n + arg.n
    end
```

`k` is always a `Box` here, so `Keeper` never runs, and no object needs the heap. But the compiler reported that `go` performs a heap allocation. Without `--thin-lto`, the compiler accepted the method if `go` made only one `Box` to match on. The problem also affected objects that a loop makes, string literals, and branches that make objects of different types.

The compiler now accepts this method in the default release build. It can still reject a method if the branches make objects of different types, or an object and a number, and a case that can run for only one of them depends on its type again, for example to call a method of a trait. With `--thin-lto`, the compiler still rejects this method, because the case that never runs keeps an object. It does so even if `go` makes only one `Box` to match on.
