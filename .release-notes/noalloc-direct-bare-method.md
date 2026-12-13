## Allow calling a bare method directly from a `\noalloc\` method

A `\noalloc\` method rejected a call to a bare method (`fun @`) with `a 'noalloc' method cannot call a bare lambda`, even when the call went to that method on a receiver that isn't a bare lambda:

```pony
primitive P
  fun @add(a: U64, b: U64): U64 => a + b
  fun \noalloc\ f(): U64 => P.add(1, 2)
```

This now compiles. A call through a bare lambda value, such as `f(42)` with `f: @{(U32): U32}`, is still rejected, because the compiler can't check the code that such a call runs. A bare method called through a trait receiver now gets the same check as any other trait call: it compiles when the trait declares the method `\noalloc\`.
