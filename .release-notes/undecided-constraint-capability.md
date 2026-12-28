## Reject a capability on a type parameter when ponyc can't tell what its constraint allows

`ponyc` can't always tell which types fit the constraint of a type parameter. It gives up when the constraint is very large, or when it has to compare interfaces whose method types never repeat. Here, it can't tell whether `Impl` is a `GrowTwo[U8]`, so it can't tell whether any type fits `A`:

```pony
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]] ?

interface GrowThree[A]
  fun f(): GrowThree[W[A]] ?

class Impl
  fun f(): GrowThree[W[U8]] ? => error

class C[A: (Impl val & GrowTwo[U8] val)]
  fun f(x: A val): A val => x
```

This used to compile. It's now an error to give such a type parameter a capability, as in `A val`, `consume val x` or `recover val x end`. If the constraint already gives the type parameter that capability, leave the capability out:

```pony
class C[A: (Impl val & GrowTwo[U8] val)]
  fun f(x: A): A => x
```
