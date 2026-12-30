## Fix automatic constructor recovery when another type parameter constrains the target

`ponyc` now applies automatic constructor recovery to constructor calls targeting a constructable type parameter whose single concrete capability (`iso`, `trn`, or `val`) is fixed by another type parameter whose constraint directly or transitively references the target (alone or together with the target's own constraint). The constraining type parameter can be in the same parameter list or on a method of an enclosing generic type.

```pony
interface Make
  new ref create()

class Box[T]

primitive P
  fun rev[A: Make #read, B: (Box[A] & Box[Make val])](): A =>
    A.create()
```

Previously, the compiler failed to recover `A.create()` to `val` because `A`'s own constraint is `Make #read`, even though `B`'s constraint fixes `A` to `val` on every valid instantiation.
