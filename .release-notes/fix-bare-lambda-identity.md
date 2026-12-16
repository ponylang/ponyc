## Fix `is` and `isnt` on bare lambda values

`is` gave `false` for two bare lambda values when the program had no bare lambda literal of their type, even when both were the same value. `isnt` gave `true`. A program gets such values without a literal when an FFI call returns a function pointer:

```pony
use @get_callback[@{(U32): U32}]()

actor Main
  new create(env: Env) =>
    let f: @{(U32): U32} = @get_callback()
    env.out.print((f is f).string())
```

This program printed `false`. It now prints `true`. The same error affected tuples with a bare lambda element, and code that compares such values with `is` for you, like `Array.contains` and `Array.find`.

`is` on two bare lambda values now always compares the function addresses, also when the two values have different bare lambda types.

Comparing a tuple with a value of a bare lambda type crashed the program:

```pony
let f: @{(): I32} = @{(): I32 => 1}
let pair: (U8, U8) = (1, 2)
f is pair
```

The comparison now gives `false`.
