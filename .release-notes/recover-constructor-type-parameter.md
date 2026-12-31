## Recover more constructor calls when the declared type is a type parameter

When you assign, pass or return the result of a constructor call, you don't have to write `recover` if the declared type is a type parameter that can only be an `iso`, only a `trn` or only a `val`. `ponyc` recovers the new object to that capability. It didn't do that for some type parameters whose capability follows from the constraints of other type parameters:

```pony
class Impl
  new ref create() => None

class Box[T]

primitive P
  fun f[D: Impl #read, A: D, B: (Box[D] & Box[Impl val])](): A =>
    A.create()
```

`Box[D]` and `Box[Impl val]` are only the same type if `D` is `Impl val`, so `A` is always a `val`. This was an error, because `A.create()` returns an `A ref` and `ponyc` didn't recover it. It compiles now.
