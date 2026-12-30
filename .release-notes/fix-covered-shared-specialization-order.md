## Fix order-dependent subtyping for unreachable `iftype` specializations

Swapping `is (L & R)` to `is (R & L)` could change whether `ponyc` accepted a type's provides list or a conversion to an interface when the two traits or interfaces contributed an unreachable `iftype` method specialization. This happened when type-parameter constraints forced two type parameters to share the same concrete type argument (for example `[Z: C #read, Y: Z]` where `C` is a class and an earlier `A <: Y` guard covers a later `A <: Z` guard).

`ponyc` now omits those unreachable specializations during provides-list and interface subtyping checks, so both `is`-list orders produce the same result. Valid conversions to an interface with an unreachable specialization covered this way now also compile.
