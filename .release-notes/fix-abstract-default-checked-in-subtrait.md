## Fix a trait's abstract method default argument being checked again in every subtrait

When a trait or interface provided another one that had an abstract method with a default argument, ponyc checked that default again in the providing trait, as code in the providing trait's package. A default that used a private name from its own package failed to compile as soon as a trait in another package provided its trait. And a bad default was reported once for every trait in the chain.

```pony
// lib/lib.pony
primitive _Priv
  fun v(): U8 => 1

trait T0
  fun g(x: U8 = _Priv.v()): U8
```

```pony
// main.pony
use l = "lib"

trait S1 is l.T0
```

This program failed with "can't lookup fields or methods on private types from other modules". It now compiles. ponyc checks the default once, where it is written, and a call through `S1` uses that default.
