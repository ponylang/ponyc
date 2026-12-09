## Fix exponential compile time for a type parameter constrained by a nested generic type alias

Compiling a type parameter whose constraint is a deeply nested generic type alias took time that doubled with each level of nesting. In this example, each alias refers to two aliases of the level below:

```pony
type A0[X] is (Array[X] | None)
type B0[X] is (None | Array[X])
type A1[X] is (A0[X] | B0[X])
type B1[X] is (B0[X] | A0[X])
// A2 and B2 through A20 and B20 continue the same way

class C[T, U: A20[T]]
  fun f(u: U): U => u
```

The compile time no longer doubles with each level.
