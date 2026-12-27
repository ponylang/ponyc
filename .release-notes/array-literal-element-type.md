## Require one inferred element type to recover an array literal automatically

If you don't write the element type of an array literal, the compiler infers it from the type that's expected. When the array has to be `val`, `iso` or `trn`, the compiler also puts the literal in a `recover` for you. It did that even if it couldn't infer one element type, because more than one fit or none did. Now such a literal is an error. Write the element type or the `recover`.

```pony
interface val I1
  fun f(a: U8, b: U8): U8

interface val I2
  fun f(b: U8, a: U8): U8

struct val S[A: Any val]
```

`S[I1]` and `S[I2]` are equivalent, so both array types fit here.

Before:

```pony
let s: S[I1] val = S[I1]
let a: (Array[S[I1] val] val | Array[S[I2] val] val) = [s]
```

After:

```pony
let s: S[I1] val = S[I1]
let a: (Array[S[I1] val] val | Array[S[I2] val] val) = [as S[I1] val: s]
```

It's also an error now if the compiler can't tell whether two of the element types are the same. It's an error too if the choice depends on whether an element fits an element type, or on whether one element type is a subtype of another, and the compiler can't tell. This happens with recursive types that grow each time they refer to themselves. Here too, `as` with the element type fixes it.
