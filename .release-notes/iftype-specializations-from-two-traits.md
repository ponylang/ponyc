## Reject conflicting `iftype` specializations from two provided types

When a type lists two traits or interfaces that have the same method, their `iftype` specializations of it must now have the same guards, in the same order. Otherwise, the type must have its own unguarded method and at least one specialization. A specialization doesn't count if its guard always holds or never holds for the type arguments. Before, `ponyc` accepted some types where the specializations differ.

It accepted a type with one method of its own when both traits got their unguarded method from the same trait:

```pony
trait Base
  fun f(): U8 => 0

trait Left[A: Any val] is Base
  fun f(): U8 iftype A <: U8 => 1

trait Right[A: Any val] is Base
  fun f(): U8 iftype A <: (U8 | U16) => 2

primitive P[A: Any val] is (Left[A] & Right[A])
  fun f(): U8 => 3
```

`P`'s method ran for every type argument, and the specializations in `Left` and `Right` never ran.

It also accepted a type where one trait's specializations have no body, but only with the traits in one order:

```pony
trait Named[A: Any val]
  fun f(): U8
  fun f(): U8 iftype A <: U8

trait Bodies[A: Any val]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: U8 => 1
  fun f(): U8 iftype A <: (U8 | U16) => 2

primitive P[A: Any val] is (Bodies[A] & Named[A])
```

`ponyc` now rejects both with "provided types have different iftype specializations of method 'f', local unguarded method and specialization required". To fix the error, give the type its own unguarded method and at least one specialization. They replace everything the type would inherit for that method, so write every specialization the type needs. Here `P[U8].f()` returns `1` and `P[U16].f()` returns `2`. To keep the old result, give each specialization the same body as the unguarded method:

```pony
primitive P[A: Any val] is (Left[A] & Right[A])
  fun f(): U8 => 3
  fun f(): U8 iftype A <: U8 => 1
  fun f(): U8 iftype A <: (U8 | U16) => 2
```

A trait or interface that only declares the method, without a body or specializations, still combines with one that has specializations.
