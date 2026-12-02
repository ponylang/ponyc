## Fix `or` `iftype` guards on a method's own type parameter

Previously, an `iftype` specialization guard using `or` failed to compile with `can't reuse name` when the guard constrained a type parameter declared on the method itself:

```pony
primitive P
  fun f[A: Any val](a: A): U8 => 0
  fun f[A: Any val](a: A): U8 iftype A <: U32 val or A <: U8 val => 1
```

This code now compiles, and calls to `P.f` dispatch to the specialization when a branch matches, the same as single-clause and `and` guards on method type parameters.
