## Reject primitives that clash with synthesized eq or ne

When a `primitive` does not declare or inherit `eq` or `ne`, the compiler synthesizes them. Previously, a `primitive` with a case-differing method (`eQ`, `nE`) or a conflicting file-level `use` alias (`use eq = ...`, `use eQ = ...`) compiled with broken or missing synthesized equality methods, and a `primitive` method parameter or local named `eq` or `ne` (or differing only by case) shadowed the synthesized method without error.

The compiler now rejects these clashes with a `can't reuse name` error, just as it does for explicit `eq` and `ne` methods. This also applies to object literals and lambdas that become primitives (no fields or captures, no behaviours, and no mutating capability).

If existing code defines a conflicting method, alias, parameter, or local on a `primitive`, rename the conflicting declaration:

```pony
// Before (compiled previously, now rejected)
primitive P
  fun eQ(that: P): Bool => false

// After
primitive P
  fun matches(that: P): Bool => false
```
