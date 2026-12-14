## Fix `is` returning true for values of two different integer types

`is` on values of two different integer types of the same size returned `true` when the bits were equal. This happened in generic code, and for tuples that hold such integers in any code. Values of different types never have the same identity, and the same comparison on boxed values already returned `false`.

```pony
primitive P
  fun same[A: Any val, B: Any val](a: A, b: B): Bool => a is b

actor Main
  new create(env: Env) =>
    env.out.print(P.same[I64, U64](0, 0).string())

    let a: Any val = I64(0)
    let b: Any val = U64(0)
    env.out.print((a is b).string())
```

This printed `true` then `false`. It now prints `false` twice. `isnt` had the matching error and returned `false`. The fix covers every pair of integer types of the same size, such as `I32` and `U32` or `I8` and `U8`.

A tuple comparison needed no generic code. This also returned `true` and now returns `false`:

```pony
let a: (I64, U8) = (0, 1)
let b: (U64, U8) = (0, 1)
a is b
```
