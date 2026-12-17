## Fix match capture soundness checks for viewpoint-adapted types

Previously, the compiler rejected two kinds of valid matches on viewpoint-adapted types. First, it rejected capturing `iso` or `trn` from an ephemeral viewpoint-adapted operand, such as `(consume o).inner` where `o` is `Outer[A] iso`, `inner` has type `A`, and `A: Inner ref`. Second, it rejected capturing `box->A` or `val->A` (where `A` is constrained to `iso`, `trn`, `#send`, or `#any`) from a non-ephemeral operand. Conversely, invalid matches that captured a viewpoint-adapted `iso` or `trn` (such as `iso->A` or `trn->A` with `A: Inner ref`) from a non-ephemeral operand compiled instead of failing. At run time, the program either failed to match the arm or hit unreachable code and crashed.

Both kinds of valid captures now compile. Invalid captures such as `let y: iso->A` without consuming the `match` operand now fail to compile with `this capture is unsound`.

To fix affected code that captures a viewpoint-adapted `iso` or `trn` from a local variable or parameter, consume the `match` operand:

Before:

```pony
class Inner

actor Main
  fun take[A: Inner ref](x: Inner iso) =>
    match x
    | let y: iso->A => None
    end

  new create(env: Env) => None
```

After:

```pony
class Inner

actor Main
  fun take[A: Inner ref](x: Inner iso) =>
    match consume x
    | let y: iso->A => None
    end

  new create(env: Env) => None
```
