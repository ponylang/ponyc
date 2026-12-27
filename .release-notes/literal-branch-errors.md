## Report one error for a numeric literal that can't take the type of the other branches

When a numeric literal in one branch of a control structure, such as an `if`, a `match` or a loop, can't take the type of the other branches, `ponyc` now reports only that problem. Previously, `ponyc` reported it and then one or more errors that came from it, some of which were wrong. For example, the only mistake in this program is that `256` doesn't fit in a `U8`:

```pony
primitive Example
  fun apply(c: Bool): Any val =>
    if c then 256 else U8(0) end
```

You used to get `Multiple possible types for literal` as well, although `U8` is the only possible type. Now you only get `Literal value is out of range for type (U8)`.

The same applies to a mistake in another value of the same `match`, loop, array literal or tuple. `let a = [1; U8("a")]` used to give a second error, `could not infer literal type, no valid types found`, for the `1`. Now you only get the error for `U8("a")`. A `match` on a literal, like `match 1 | 2 => 3 | 4 => 5 end`, gave the same error once for each case and once more for the whole `match`. Now you get it once. If a value inside a `match` or loop has a mistake, an expression that needs the type of that value can still get a second error, like a literal next to the whole `match` or loop.

A mistake in an argument of a generic call also gave a second error if `ponyc` needed that argument to work out the type of another one. With `fun g[T: Any #any](x: {(T): T}, y: T)`, a call like `g({(x) => x}, if c then U8("a") else U8(1) end)` also got you `a lambda parameter must specify a type or be inferable from context`. Now you only get the error for `U8("a")`.

`ponyc` also failed with an internal error for some valid programs where an operator in a branch has an integer and a float literal as operands, like `y is (if c then 1 + 1.5 elseif d then U8(0) else None end)` with a `y: (F64 | None)`. It made a `U8` of the `1` and an `F64` of the `1.5`. Now they're both an `F64`. For the same reason, `256 + 1.5` is valid there now. It was an error, because `256` doesn't fit in a `U8`.

`ponyc` could also crash when an element after a literal had no value, like in `let a = if c then [1; (error)] else [as U8: 1] end`. Now you get an error for `(error)`.

The errors `could not infer literal type, ambiguous union` and `Cannot infer a literal type with multiple formal parameters` pointed at one of the types, which could be in the standard library. They now point at the literal.
