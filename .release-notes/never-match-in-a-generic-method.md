## Report more patterns that can never match in a method with type parameters

`ponyc` reports a pattern that can never match, but it missed some in a method with type parameters. That happened if one of the types in the `match` has that same method. In this program, a `K[X]` is never a `J[B]`. `m` needs `X` and `B` to be the same type, `b` needs `B` to be a `U8`, and `v` needs `X` to be a `String`:

```pony
class Wrap[T]

class K[C]
  fun m[Y](x: Wrap[C]) => None
  fun b(x: Wrap[U8]) => None
  fun v(): C ? => error

interface J[B]
  fun m[X](x: Wrap[B]) =>
    try
      match Make.k[X]()?
      | let j: J[B] ref => None
      end
    end
  fun b(x: Wrap[B])
  fun v(): String ?

primitive Make
  fun k[C](): K[C] ref ? => error
```

It now fails with "this pattern can never match". The case was never chosen when the program ran, so you can remove it.
