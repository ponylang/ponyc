## Apply `!` and `^` on a tuple type alias to each element

A `!` or `^` on a type alias had no effect on a tuple written in the alias's body, including a tuple inside a union or intersection. For example, with `type IsoPair is (String iso, U8)`, `IsoPair!` stayed `(String iso, U8 val)`, and aliasing an `IsoPair` value as `IsoPair!` was rejected. The modifier now applies to each element of the tuple, the same as writing it on each element: `IsoPair!` is `(String iso!, U8 val!)` and `IsoPair^` is `(String iso^, U8 val^)`.

```pony
type IsoPair is (String iso, U8)

primitive P
  fun f(x: IsoPair) =>
    let a: IsoPair! = x
```

Code that relied on the modifier being dropped can now fail to compile, the same as it would with the modifier written on each element. For example, consuming an `IsoPair!` to return an `IsoPair^` is now rejected, because an aliased `String iso!` can't become a `String iso^`. Use `IsoPair` where the code needs to keep the `iso` element.

```pony
// Now rejected
fun f(x: IsoPair!): IsoPair^ => consume x

// Use this instead
fun f(x: IsoPair): IsoPair^ => consume x
```
