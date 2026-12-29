## Stop preferring exact parameter count when inferring lambda types from unions

Previously, when a non-bare lambda literal with trailing default parameters, or a non-bare partial application of a method with trailing default parameters, matched more than one callable type with different parameter counts in an expected union or intersection, `ponyc` preferred the candidate with the same parameter count. Because trailing default parameters make the shorter callable type a valid match too, `ponyc` no longer prefers an exact parameter-count match.

If your code relied on exact parameter count to infer an omitted parameter type, return type, or capability, write that annotation explicitly on the lambda literal when it selects the intended candidate, or assign the lambda or partial application to a `let` with the intended callable type first.

Before:

```pony
primitive P
  fun f() =>
    let l: ({(U16): U16} val | {(U8, U8): U8} val) =
      {(x, y: U8 = 1) => x + y}
```

After:

```pony
primitive P
  fun f() =>
    let l: ({(U16): U16} val | {(U8, U8): U8} val) =
      {(x: U8, y: U8 = 1) => x + y}
```
