## Fix "not enough arguments" when each method that can run has a default

When a method has more than one version with an `iftype` guard, a call could be rejected with "not enough arguments" although each version that it can run has a default argument.

```pony
class val K[A: Any val]
  new val create() => None
  fun f(x: U8): U8 => x
  fun f(x: U8 = 1): U8 iftype A <: U8 => x
  fun f(x: U8 = 2): U8 iftype A <: Any val => x

primitive G[B: Any val]
  fun apply(): U8 => K[B].f()
```

In `G`, the compiler can't tell yet whether `B` is a `U8`. The third `f` accepts every `B`, so the first one, without a default, never runs. This program compiles now, and `G[U8]()` is `1` and `G[U16]()` is `2`.

A call still can't omit an argument if its default is `__loc` in one of the versions and something else in another.
