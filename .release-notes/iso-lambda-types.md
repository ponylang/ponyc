## Fix `iso` and `trn` lambdas not getting their types from a union

If you leave out the types of a lambda's parameters, `ponyc` takes them from the type that the lambda is assigned to. For a union, `ponyc` rules out the members that the lambda can't be. It ruled out too many if you wrote `iso` or `trn` on the lambda:

```pony
actor Main
  new create(env: Env) =>
    let f: ({(U8): U8} val | {(U8, U8): U8} val) = {(x) => x} iso
```

This was an error, "a lambda parameter must specify a type or be inferable from context". A lambda is a new object, so an `iso` one can also be a `val`. Now `x` is a `U8` here, and the program compiles.

This can also make a lambda ambiguous that wasn't before. In the next program, `x` was a `U8`, because `ponyc` ruled out the `ref` type:

```pony
actor Main
  new create(env: Env) =>
    let f: ({(U8): U8} iso | {(U16): U16} ref) = {(x) => x} iso
```

The lambda can be either type, so this is an error now. Write the type of the parameter:

```pony
actor Main
  new create(env: Env) =>
    let f: ({(U8): U8} iso | {(U16): U16} ref) = {(x: U8) => x} iso
```

The same can happen with a result type that you leave out. Write it on the lambda too, such as `{(x: U8): U8 => x} iso`.
