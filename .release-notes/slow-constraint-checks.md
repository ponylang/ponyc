## Fix slow compilation of type parameter constraints when type aliases repeat

Checking the constraint of a type parameter could take very long when the constraint was built from several levels of type aliases, and each level used the one below more than once:

```pony
class C
class D
class E

type A1 is (C | D)
type A2 is (A1 & (A1 | E))
type A3 is (A2 & (A2 | E))
type A4 is (A3 & (A3 | E))

class Holder[T: A4]
```

The time nearly doubled with each level. With 16 levels like these, the program took 52 seconds to compile. It now takes about 2 seconds. Using a type parameter with such a constraint as a type argument was slow in the same way, and that's fixed too.

The same happened when the constraints of two type parameters named each other through generic aliases. With `type J0[Y] is (T & Y)`, `type J1[Y] is (J0[Y] & J0[Y])`, and so on up to `J12`, it took more than a minute to report that the type parameters in `fun f[A: J12[B], B: J12[A]]` can't appear directly in their own constraints. The error now comes right away.
