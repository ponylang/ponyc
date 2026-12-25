## Fix slow compilation of behavior parameters with nested type aliases

The parameters of a behavior, an actor's constructor, and an `iso`, `trn` or `val` constructor of a class or struct have to be sendable. Checking that could take a very long time when a parameter's type was built from several levels of type aliases, and each level used the one below more than once:

```pony
trait val A
trait val B
trait val C

type P0 is A
type L1 is (P0 | B)
type R1 is (P0 | C)
type P1 is (L1 | R1)
type L2 is (P1 | B)
type R2 is (P1 | C)
type P2 is (L2 | R2)
// and so on

actor Main
  new create(env: Env) => None
  be apply(x: P2) => None
```

Each level of aliases doubled the time that `ponyc` spent on that parameter. With 22 levels, a program like this took 5 seconds to check. Now it takes less than a second, and another level adds very little.
