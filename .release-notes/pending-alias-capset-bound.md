## Fix capability-set bounds on type alias parameters in lambda types

Previously, a lambda type parameter constrained by a type alias's type parameter with a capability set had no upper bound, so valid programs such as the following failed with "the subtype has no constraint":

```pony
class Need[A: Any #any]
type L[X: Any #any] is {[A: X #read](Need[A]): None}
```

At the same time, the compiler accepted some invalid programs:

- The compiler accepted `A` where a constraint required `X`'s capability even when `A`'s constraint replaced `X`'s capability with a capability set, although `X` and `A` can be instantiated with incompatible capabilities:

```pony
class Same[X: Any #any, A: X]
type L[X: Any #any] is {[A: X #any](Same[X, A]): None}
```

- When a capability or viewpoint followed a capability set on a union-constrained alias parameter, the compiler dropped union members whose original capability was not in the set:

```pony
trait T1
trait T2
class Need2[A: T2 box]
type L[X: (T1 ref | T2 val)] is {[A: X #send](Need2[A box]): None}
```

Valid programs that constrain a lambda type parameter with a capability set on a type alias parameter now compile, and the invalid programs above are now rejected with a type error.
