## Reject calls on an intersection with different kinds of methods

No object can have both a bare method and an ordinary method with the same name. So no object can have the type `(A & B)` in this example, and the call can never run:

```pony
interface A
  fun @m(): U32

interface B
  fun m(): U32

primitive P
  fun f(x: (A & B)): U32 => x.m()
```

`ponyc` compiled it anyway, although the same call on `(A | B)` was already an error. Now both are errors. You get the same error for a constructor and a method with the same name, for a type parameter whose constraint is such an intersection, and in a branch of an `iftype` that narrows a type parameter to one.

It's also an error if the intersection is a member of a union, as in `((A & B) | C)`. That call could run with a `C`, and it worked before. To fix it, remove the intersection from the union.

Before:

```pony
primitive P
  fun f(x: ((A & B) | C)): U32 => x.m()
```

After:

```pony
primitive P
  fun f(x: C): U32 => x.m()
```

You can still use `(A & B)` as a type argument of generic code whose constraint is only `A` or only `B`.
