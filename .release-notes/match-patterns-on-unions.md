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

This compiles now. So does a pattern of a type like `((A & B) | C | D)`, if every value that fits the `eq` methods of both `C` and `D` also fits the ones of both `A` and `B`.

There is a limit now for calls on an intersection, such as `(A & B)`, if the methods return large unions of interfaces or traits. The compiler looks at each combination of a type from one union with a type from the others. If there are more than 1024 combinations that a value could have, the call is an error: "the 'f' methods return types that can't be combined into one type". Two unions of 32 unrelated interfaces each are still fine. If you get this error, give the value one of the types first, as in `let a: A = x`, and call the method on that.
