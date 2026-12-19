## Fix GC tracing of the struct a NullablePointer points to

The garbage collector traced the struct that a non-null `NullablePointer[A]` points to as `A`, and ignored the `NullablePointer`'s own capability. A `NullablePointer[S ref] tag`, which an actor can send to another actor, had its `S` traced as `ref`, so the receiving actor's collector read the fields of a struct that another actor could be changing.

```pony
struct S
  var c: C = C
  new create() => None

class C

actor Owner
  let _s: S ref = S

  new create(main: Main) =>
    main.take(NullablePointer[S ref](_s))

actor Main
  var _np: NullablePointer[S ref] tag = NullablePointer[S ref].none()

  new create(env: Env) =>
    Owner(this)

  be take(np: NullablePointer[S ref] tag) =>
    _np = np
```

Now an actor that holds a `NullablePointer[S ref] tag` no longer reads the struct's fields during garbage collection. A `NullablePointer` that code can only read through, such as a `NullablePointer[S ref] val`, has its struct traced as immutable. One case keeps the old trace until issue #8022 is closed: a `NullablePointer` that is an element of a tuple in a union type. There, the struct is still traced as mutable when the `NullablePointer`'s own type says its struct is mutable, and when another tuple type in the union holds a non-`tag` `NullablePointer` of the same type at that position, the struct is traced through that one.
