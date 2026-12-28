## Fix numeric literal types in a tuple depending on the order of its elements

A numeric literal in one branch of an `if`, a `match`, a `try` or a loop can take its type from the other branches. In a tuple, that depended on the order of the elements. If one literal couldn't take its type from the other branches, the literals before it still did, and the ones after it didn't. So this program didn't compile, although it did with the two elements of each tuple swapped:

```pony
primitive P
  fun f(c: Bool) =>
    let r: ((F64 | String), (U8 | U16)) =
      if c then (2.5, 1) else ("a", U8(0)) end
```

Now the order makes no difference. Either all literals in the tuple take their types from the other branches, or each one uses the declared type first. If that allows more than one type, the literal takes the one from the other branches. Here the `2.5` is an `F64` and the `1` is a `U8`.

A literal in a program that already compiled can get another type because of this, without an error. That needs a tuple in which one literal can't take its type from the other branches, and another one can, but the declared type gives it a different type. Here, the `1` and the `2` used to be `U8`s and are `U16`s now:

```pony
primitive P
  fun f(c: Bool) =>
    let r: (((U16, U16), None) | (Any val, (F64 | String))) =
      if c then ((1, 2), 2.5) else ((U8(0), U8(1)), "s") end
```

It can also happen if a branch has an `if`, a `match`, a `try` or a loop in a tuple, a `recover` or an array. A literal in there can now take its type from the inner branches where it used to take it from the outer ones, or the other way around.

If a literal is out of the range of the type it gets now, like a `300` for a `U8`, that's an error.

A few programs only compiled because of the order of the elements, and are errors now. One kind is an `iftype` in a tuple, or in an array that takes its type from another branch. It doesn't use the types of its other branches after the declared type:

Before:

```pony
primitive P
  fun f[A: Any val]() =>
    let r: (((U8 | U16), (F64 | String)), U8) =
      (iftype A <: U8 then (1, 2.5) else (U8(0), "a") end, 1)
```

After:

```pony
primitive P
  fun f[A: Any val]() =>
    let r: (((U8 | U16), (F64 | String)), U8) =
      (iftype A <: U8 then (U8(1), 2.5) else (U8(0), "a") end, 1)
```

The other kind is a generic call that has to work out its type arguments from an `if`, a `match`, a `try`, a loop or an `iftype` that has another one in a branch. It's an error if a branch of the inner one is a tuple in which one literal can take its type from the other inner branches and another one can't:

Before:

```pony
primitive P
  fun g[X: Any val](x: X) => None

  fun f(c: Bool, d: Bool) =>
    g(if c then
      if d then (1, 2.5) else (U8(0), "a") end
    else
      (U16(0), F32(1))
    end)
```

After:

```pony
primitive P
  fun g[X: Any val](x: X) => None

  fun f(c: Bool, d: Bool) =>
    g(if c then
      if d then (U8(1), F32(2.5)) else (U8(0), "a") end
    else
      (U16(0), F32(1))
    end)
```

You always get the type you want if you write it, as in `U8(1)`.
