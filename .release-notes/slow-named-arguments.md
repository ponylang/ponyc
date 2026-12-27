## Fix slow compilation of calls with named arguments on constrained type parameters

A call with a named argument on a value whose type is a type parameter could take very long to compile when the constraint reached the same union through many other type parameters. For example, when each type parameter names the two before it:

```pony
class C
  fun g(x: U8) => None
class D
  fun g(x: U8) => None
class E
  fun g(x: U8) => None

primitive P
  fun f[
    X0: (C | D),
    X1: (X0 | E),
    X2: (X1 & (X0 | E)),
    X3: (X2 & (X1 | E)),
    X4: (X3 & (X2 | E))](x: X4)
  =>
    x.g(where x = 1)
```

The compile time went up quickly with each level. With 14 levels like these, the call took more than 30 seconds to compile. It now takes well under a second.

The compiler could also run out of memory for a call with a named argument on a parameter with a viewpoint, such as `x: box->A`, when the constraint of `A` was a type alias that repeats other type aliases. Its memory use doubled with each level of aliases. It no longer does.
