## Fix match and as capability checks on non-ephemeral iso and trn operands

`ponyc` previously treated a non-ephemeral `iso` or `trn` operand in a `match` or `as` expression as ephemeral when checking it against a trait, interface, or a pattern of the same type parameter. As a result, a `match` or `as` expression could alias a non-ephemeral `iso` as `val`, `ref`, `box`, `trn`, or `iso` (or a non-ephemeral `trn` as `val`, `ref`, or `trn`) without consuming it, creating duplicate mutable aliases or simultaneous mutable and immutable references to the same object.

`ponyc` now rejects these matches and casts at compile time. Consume the operand before matching or casting when transferring or changing the capability of an `iso` or `trn`:

```pony
// Before (compiled unsoundly; now fails to compile)
fun bad(x: Foo iso): Trait val ? =>
  match x
  | let y: Trait val => y
  else
    error
  end

// After (consumes x before matching)
fun good(x: Foo iso): Trait val ? =>
  match consume x
  | let y: Trait val => y
  else
    error
  end
```
