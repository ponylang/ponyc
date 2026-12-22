## Fix `is` and `isnt` on a tuple with a type alias

`is` could give the wrong answer when it compared two tuples and only one of them had a type alias for its type. `isnt` was wrong in the same way.

```pony
type Point is (U64, U64)

actor Main
  new create(env: Env) =>
    let a: Point = (1, 2)
    let b: (U64, U64) = (1, 2)
    env.out.print((a is b).string())
```

This printed `false`. It now prints `true`. The result could also be wrong when the alias was the type of an element in a larger tuple.

If the two tuples had different sizes, the compiler could crash instead. For example, it crashed when it compared a `Point` with a `(U64, U64, U64, U64)`, or two aliases for tuples of different sizes. These programs now compile, and `is` gives `false`.
