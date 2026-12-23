## Reject more uses of expressions that have no value

Some expressions have no value. `_` is one, and so is an assignment to something that has no old value, such as `let x: U8 = 1`. `ponyc` already rejected most uses of them. It rejects three more kinds now.

### `_` on its own

`_` only means something where a value goes into it. These did nothing, and each of them is an error now, as `let _: U32` already was:

```pony
actor Main
  new create(env: Env) =>
    _
    let _
    var _
    var _: U32
```

That includes a branch, such as `if x then foo() else _ end`, and `break _`. Leave it out, or write `None`. You can still assign to `_`, with or without a declaration, and use it in patterns, in `for` loops, and for lambda parameters and captures.

### The body of a `recover`

The body of a `recover` is always used, even if you don't use the `recover` itself. These are errors now:

```pony
actor Main
  new create(env: Env) =>
    recover let x: U8 = 1 end
    recover _ = U8(1) end
    None
```

A body that has a value now gets the checks of a value that you use, too. If a method with a `ref` receiver returns a mutable object, you can't call it on an `iso` in a `recover`, because the object could be part of the `iso`:

```pony
class C
  fun ref child(): C => C

actor Main
  new create(env: Env) =>
    let c: C iso = C
    recover c.child() end
```

Without the `recover`, `c.child()` compiles, because nothing uses the result. The branches of an `if` in a `recover` also need types that can be in one union.

### A number next to a branch without a value

A number without a type takes its type from the other branches. A branch without a value has no type to give, so this is an error now:

```pony
actor Main
  new create(env: Env) =>
    let cond = env.args.size() > 1
    if cond then let x: U8 = 1 else 2 end
    None
```

`ponyc` already rejected it with `_ = U8(1)` in place of `let x: U8 = 1`. It's also an error with the first assignment to a `var` or a field, and with an assignment to something that you've consumed. Leave the number out, write `None` in its place, or give it a type, such as `U8(2)`.
