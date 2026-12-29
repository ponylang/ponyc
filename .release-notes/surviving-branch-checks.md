## Make `_final`, `\noalloc\`, and consumed-field receiver checks order-independent and enforce a 1024-combination limit

In `_final`, `ponyc` previously rejected valid method calls when a receiver's type constraint narrowed to a single safe concrete type through intersected unions (such as `((C1 val | C2 val) & (C1 val | C3 val))`) or included an impossible intersection in a union (such as `(C1 val | (C2 val & C3 val))`). `ponyc` now accepts these calls when every satisfiable combination of members in the receiver's constraint narrows to the same concrete type and that type's method does not send messages or create actors.

In `\noalloc\` methods and consumed-field verification, reordering members of `&` or `|` in a receiver's type constraint, or calling a generic helper multiple times while a `var` field is consumed, could previously change whether a program compiled. `ponyc` now produces the same result regardless of `&` or `|` member order, checks each call site independently, and no longer hits a combination limit on receiver constraints made of flat unions, flat intersections, or an intersection with a single flat union.

In `_final` (and in `\noalloc\` when calling a method not marked `\noalloc\`), `ponyc` now rejects a call when a receiver's constraint intersects a concrete type with multiple multi-arm unions whose combinations exceed 1024 (for example, 11 two-arm unions such as `C1 val & (K0 | K1) & ... & (K20 | K21)`, or 7 three-arm unions). Previously, `ponyc` accepted those calls without checking the intersected unions. If existing code hits this limit, simplify the constraint so the intersected unions stay within 1024 combinations (or, in `\noalloc\`, mark the called method `\noalloc\`):

```pony
// Before (2^11 = 2048 combinations; rejected in `_final` or if `m` is not `\noalloc\`)
actor A[X: (C1 val & (K0 | K1) & ... & (K20 | K21))]
  let x: X
  new create(x': X) => x = x'
  fun _final() => x.m()

// After (stay within 1024 combinations, or mark `C1.m` `\noalloc\` for `\noalloc\` callers)
actor A[X: (C1 val & (K0 | K1) & ... & (K18 | K19))]
  let x: X
  new create(x': X) => x = x'
  fun _final() => x.m()
```
