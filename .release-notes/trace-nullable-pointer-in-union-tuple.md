## Fix garbage collection of a NullablePointer element of a tuple in a union

When a union held a tuple with a `NullablePointer[S]` element, the garbage collector didn't trace the struct that the `NullablePointer` points to. It could free the struct and the objects that the struct references while the program could still reach them. A later read could then see data from other allocations that reused that memory.

```pony
struct S
  var s: String ref = String .> append("hello")

actor Main
  var _held: ((NullablePointer[S] ref, U32) | None) = None

  new create(env: Env) =>
    // The GC didn't trace the S, so it could free the S and its String.
    _held = (NullablePointer[S](S), U32(7))
```

The garbage collector now traces the struct when the `NullablePointer` isn't null.
