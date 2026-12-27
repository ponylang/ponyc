## Fix slow compiles when a type parameter's constraint repeats a type

`ponyc` could take twice as long with each level when the constraint of a type parameter used the same type more than once, through type aliases or through other type parameters:

```pony
class C
class D

type X0 is (C val | C iso)
type X1 is (X0 & (X0 | D val))
type X2 is (X1 & (X1 | D val))
// and so on, up to X18

primitive P
  fun f[A: X18](): A => recover iso C end
```

With 18 levels, this took several seconds and more than 1 GB of memory. Comparing two `ref` or `val` values of such a type with `==`, passing one as an argument, and inheriting a method with an `iftype` guard that names such an alias were slow too. These programs now compile about as fast as they do without the aliases. Some programs are still slow, such as one that consumes a value whose type can be `iso` or `trn`.

Some error messages are also shorter. Where a message about such a type parameter wrote out the whole type behind an alias, it now has the alias's name.
