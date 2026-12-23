## Report a `None` that can't be reached

`ponyc` gives an error for code after an expression that always jumps away, because it can never run. It missed that if the code was a `None` at the end of a method, a branch, a loop body or a sequence in parentheses:

```pony
actor Main
  new create(env: Env) =>
    env.out.print(f(true).string())

  fun f(c: Bool): (U8 | None) =>
    if c then return 1 else return 2 end
    None
```

This is an `unreachable code` error now, as it already was with a `U8(7)` in place of the `None`. Remove the `None`.
