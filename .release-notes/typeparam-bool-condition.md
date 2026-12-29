## Accept a type parameter constrained to `Bool` as a condition

Previously, `ponyc` rejected a value whose type was a type parameter constrained to `Bool` (such as `A: Bool val`) when used as the condition of an `if`, `while`, or `repeat`, as a `match` guard, or when returned by `eq` in a `match` value pattern.

```pony
primitive P
  fun f[A: Bool val](x: A): String =>
    if x then "t" else "f" end
```

`ponyc` now accepts values of type parameters constrained to `Bool` (including chained constraints, intersection constraints, `iftype` narrowings, and unions such as `(A | Bool)`) in those positions. Compound union and intersection `match` value patterns also now accept `this->Bool box` and `Bool`-constrained type parameters as the return type of `eq`.
