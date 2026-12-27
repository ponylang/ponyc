## Fix `ponyc` rejecting capability sets in `iftype` method specialization guards

`ponyc` previously rejected capability sets (`#read`, `#send`, `#share`, `#alias`, `#any`, `#send*`, or `#any*`) on the right-hand side of an `iftype` method specialization guard, both with a base type (such as `Any #read`) and without one (such as `#send`), reporting that a capability set can only appear in a type constraint or `iftype` condition.

```pony
primitive P
  fun f[T: Any #any](x: T): U8 iftype T <: Any #read => 1
  fun f[T: Any #any](x: T): U8 => 2

  fun g[T](x: T): U8 iftype T <: #share => 1
  fun g[T](x: T): U8 => 2
```

`ponyc` now accepts capability sets on the right-hand side of `iftype` method specialization guards, matching `iftype` expressions.
