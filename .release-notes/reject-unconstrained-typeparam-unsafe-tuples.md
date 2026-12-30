## Reject matching empty interfaces against unconstrained or bare capability-set type parameters that can be unsafe tuples

`ponyc` now rejects `match` and `as` expressions that match a unique empty interface (such as `Any iso` or `Any trn`) against an unconstrained type parameter (`[T]`) or a type parameter constrained by a bare capability set (such as `[T: #any]`, `[T: #send]`, `[T: #read]`, `[T: #alias]`, `[T: #any*]`, or `[T: #send*]`) when the type parameter can be instantiated with an unsafe tuple.

Previously, `ponyc` accepted these matches at the generic definition and only rejected them when instantiated with concrete type arguments, leaving uninstantiated generic definitions unchecked even though a tuple instantiation (such as `(String iso, String iso)` or `(String ref, String val)`) cannot safely be extracted from `Any iso`.

### Breaking change

Generic code that matches `Any iso` or `Any trn` against an unconstrained or bare capability-set type parameter (such as `[T]` or `[T: #send]`) now fails to compile unless the type parameter is constrained to a capability set whose tuple elements can safely alias (such as `#share`) or viewed through `box->`:

```pony
// Before (previously compiled at definition, now rejected):
primitive Extract
  fun apply[T: #send](x: Any iso): (T | None) =>
    match consume x
    | let t: T => consume t
    end

// After (constrain to #share or view through box->):
primitive Extract
  fun apply[T: #share](x: Any iso): (T | None) =>
    match consume x
    | let t: T => t
    end
```
