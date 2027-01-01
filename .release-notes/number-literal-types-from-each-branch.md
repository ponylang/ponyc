## Give a number literal its type from each of the other branches

A number literal in a branch of an `if`, or of another control expression, gets its type from the other branches. Before, an `Any val` in one of those branches could hide the number type of another one. So this program was an error, although it compiled with the `300` in the last branch:

```pony
actor Main
  new create(env: Env) => None

  fun f(c: Bool, d: Bool, a: Any val, n: U16): Any val =>
    if c then 300 elseif d then a else n end
```

Now `ponyc` looks at each branch on its own, and their order makes no difference. Only number types and numeric type parameters count. A trait or an interface doesn't, even if only one number type fits it.

That changes some programs that compiled before. If the other branches have no number type, the literal needs one:

```pony
actor Main
  new create(env: Env) => None

  fun before(c: Bool, r: Real[U8] val): Any val =>
    if c then 1 else r end

  fun after(c: Bool, r: Real[U8] val): Any val =>
    if c then U8(1) else r end
```

Your program can still compile, but with another type for the literal. That happens if the number type of another branch counts for the literal now, and didn't before. The branch can be in the same `if` or in a control expression around it. In both of these, the `1` was a `U8`, and now it's a `U16`. Write `U8(1)` if you want the `U8`:

```pony
actor Main
  new create(env: Env) => None

  fun f(c: Bool, d: Bool, n: U16, r: Real[U8] val): Any val =>
    if c then n elseif d then 1 else r end

  fun g(c: Bool, d: Bool, n: U16, r: Real[U8] val): Any val =>
    if c then
      n
    else
      if d then 1 else r end
    end
```

An `elseif` is part of the whole `if` now. Before, the last `elseif` and the `else` got their types first, without looking at the branches before them. Now it's an error if the other branches have different number types:

```pony
actor Main
  new create(env: Env) => None

  fun before(c: Bool, d: Bool, n: U16, m: U8): Any val =>
    if c then n elseif d then 2 else m end

  fun after(c: Bool, d: Bool, n: U16, m: U8): Any val =>
    if c then n elseif d then U8(2) else m end
```

The same goes for `ifdef`.

A `recover` makes no difference anymore. In this program, the `1.5` can't be a `U8`, so it took the `F32` from the outer `if`. The `U8` counts for the outer `if` too, so there are two types now, and you have to write the one that you want:

```pony
actor Main
  new create(env: Env) => None

  fun before(c: Bool, d: Bool, u: U8): Any val =>
    if c then F32(1) else recover val if d then 1.5 else u end end end

  fun after(c: Bool, d: Bool, u: U8): Any val =>
    if c then F32(1) else recover val if d then F32(1.5) else u end end end
```

Without the `recover`, it was an error already.
