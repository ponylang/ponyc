## Reject a union of one type with itself as the receiver of a constructor or a function

You can't call a constructor on a union type, because it doesn't say which type to construct. A type alias that stands for a union of one type with itself, like `(C | C)`, got around that. The compiler used `C` instead of reporting an error. The same was true for functions that you call on a type, and for bare methods with `.`, `~` and `addressof`.

All of these are now errors:

```pony
class val C
  new val create() => None

type Same is (C | C)
type Either[X: Any val, Y: Any val] is (X | Y)

actor Main
  new create(env: Env) =>
    let a = Same.create()
    let b = Either[C, C].create()
```

To fix your code, use the type itself:

```pony
actor Main
  new create(env: Env) =>
    let a = C.create()
    let b = C.create()
```

A generic type or method can still have a type like `Same` as its type argument, and call a constructor on its type parameter.
