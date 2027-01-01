## Fix valid `\noalloc\` methods rejected when they match on a new object

A release build could reject a valid `\noalloc\` method that passes a new object to a method that matches on its type. In this example, `Job` is a trait that several primitives implement, and `Box` is a class:

```pony
primitive Calls
  fun \noalloc\ go(): U64 => _pick(Box(3))

  fun _pick(k: (U32 | U64 | String box | Box box)): U64 =>
    let j: Job =
      match \exhaustive\ k
      | let u: U32 => Job2
      | let w: U64 => Job1
      | let s: String box => Job4
      | let b: Box box => Job3
      end
    j.run(Box(10))
```

`k` is always a `Box` here, so the call always runs `Job3.run`. If that method doesn't allocate or keep the box, neither `Box` needs the heap. But the compiler could report that `go` performs a heap allocation. Whether it did depended on the number and order of the cases in the match, and `--thin-lto` rejected more of these methods.

The compiler now accepts this method. It can still reject a method if each branch of an `if` makes the object that the match gets. With `--thin-lto`, it can also still reject a match that compares an object in an `embed` field with a number.
