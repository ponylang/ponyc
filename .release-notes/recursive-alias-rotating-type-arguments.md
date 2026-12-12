## Fix recursive types whose type arguments rotate through an invariant type argument

Two recursive type aliases that stand for the same type weren't subtypes of each other when their recursion swapped or rotated the type arguments inside an invariant type argument such as `Array`'s, as here:

```pony
type A[X1, X2] is (X1 | Array[A[X2, X1]])
type A2[X1, X2] is (X1 | Array[A2[X2, X1]])

actor Main
  new create(env: Env) =>
    let a: A[U8, U16] = U8(1)
    let b: A2[U8, U16] = a
```

The compiler rejected the assignment with "right side must be a subtype of left side". The same happened for two interfaces whose methods return each other through `Array` with the type arguments rotated. Because `Array`'s type argument is invariant, the compiler checks each level in both directions, and it counted each direction against its limit of four nested checks.

These programs now compile when the recursion goes through one `Array` and rotates up to four type arguments, as a rotation through a class or a trait does. A rotation of five or more is still rejected, and so is a recursion through more than one nested `Array` at each level.
