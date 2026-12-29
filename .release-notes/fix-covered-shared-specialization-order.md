## Fix order-dependent subtyping for unreachable `iftype` specializations

When a type inherited `iftype` method specializations from two traits or interfaces and a later specialization could never run because type-parameter constraints force two type parameters to share the same concrete type argument (for example `[Z: C #read, Y: Z]` where `C` is a class and `A <: Y` covers `A <: Z`), swapping `is (L & R)` to `is (R & L)` could change whether `ponyc` accepted the type's provides list or accepted a conversion to an interface.

`ponyc` now ignores such unreachable specializations during provides-list and interface subtyping checks, so checking produces the same result regardless of `is`-list order. Valid conversions to an interface with a later specialization covered by an earlier one under shared type arguments now also compile.
