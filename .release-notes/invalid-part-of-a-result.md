## Reject a call if a part of its result isn't valid

When you call a method on an intersection like `(A & B)`, the result has to be what both methods return. If they return unions, `ponyc` combines each part of one with each part of the other. Some parts have no combined type. No object is both an `Array[W]` and an `Array[H]`, even if `W` and `H` are equivalent interfaces. `ponyc` left such a part out if the other parts included it:

```pony
interface val W
  fun area(width: U32, height: U32): U32
interface val H
  fun area(width: U32, height: U32): U32

interface val A
  fun f(): (Array[W] val | Array[H] val | None)
interface val B
  fun f(): (Array[W] val | None)

primitive P
  fun apply(x: (A & B)) =>
    let r = x.f()
```

This compiled, and `r` was an `(Array[W] val | None)`. It's an error now: "the 'f' methods return types that can't be combined into one type".

To fix it, give the receiver one of the types first:

```pony
primitive P
  fun apply(x: (A & B)) =>
    let b: B = x
    let r = b.f()
```
