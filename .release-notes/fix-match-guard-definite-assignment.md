## Fix definite assignment for uninitialised var locals in match guards

Previously, `ponyc` accepted programs that declared an uninitialised `var` local in an unparenthesized `match` guard without assigning it on every path through the guard, as long as the case body assigned it. `ponyc` also accepted these programs when the guard assigned the variable only conditionally, such as in an `if` branch or on the right-hand side of a short-circuiting `and` or `or`. When the guard evaluated to `false`, the case could exit without assigning the variable.

`ponyc` now rejects such programs with `Local variable k is not assigned a value in all code paths`. To fix affected code, initialise the `var` at declaration, assign it on every path through the guard that doesn't jump away (for example, with `return` or `error`), or declare it inside the case body if only the body uses it.

Before:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = 1
    let c = env.args.size() > 1
    match x
    | let v: U8 if var k: U8; c and ((k = 1); true) =>
      k = 2
    else
      None
    end
```

After:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = 1
    let c = env.args.size() > 1
    match x
    | let v: U8 if var k: U8 = 0; c and ((k = 1); true) =>
      k = 2
    else
      None
    end
```
