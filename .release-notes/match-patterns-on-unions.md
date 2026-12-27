## Fix valid `match` patterns on unions being rejected

When a pattern in a `match` is a value of a union type, the value that you match on has to fit the `eq` method of every member. `ponyc` rejected some patterns where it does. Here, an `Array[W] val` fits both methods, because `W` and `H` are equivalent interfaces:

```pony
interface val W
  fun area(width: U32, height: U32): U32

interface val H
  fun area(width: U32, height: U32): U32

interface val A
  fun box eq(that: (Array[W] val | None)): Bool
  fun a(): None

interface val B
  fun box eq(that: (Array[H] val | U8)): Bool
  fun b(): None

primitive P
  fun apply(p: (A | B), x: Array[W] val): Bool =>
    match x
    | p => true
    else false end
```

This compiles now. So does a pattern of a type like `((A & B) | C | D)`, if every value that fits the `eq` methods of `C` and `D` also fits the one of `(A & B)`.
