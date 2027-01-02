## Recover constructor calls when unions in several constraints decide the capability

If the declared type is a type parameter that can only be an `iso`, only a `trn` or only a `val`, you don't have to write `recover` around a constructor call. `ponyc` now also finds out if that follows from unions in the constraints of several type parameters:

```pony
class Impl
  new ref create() => None

class Box[T]

class Pair[T, U]

primitive P
  fun f[A: Impl #read, K: Impl #read,
    B: (Pair[A, K] & (Pair[Impl val, Impl val] | Pair[Impl ref, Impl box])),
    C: (Box[K] & (Box[Impl val] | Box[Impl ref]))](): A
  =>
    A.create()
```

`B` lets `K` be a `val` or a `box`, and `C` lets it be a `val` or a `ref`. So `K` is a `val`, and then `A` is one too. This was an error. It compiles now.

With many unions like that, `ponyc` can still report an error. Then write `recover A.create() end`.
