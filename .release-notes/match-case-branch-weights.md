## Fix `\likely\` and `\unlikely\` on match cases

The `\likely\` and `\unlikely\` annotations on a match case only had an effect when the case's pattern was a single capture or value without parentheses. They did nothing for a tuple pattern or a pattern in parentheses, and they never applied to the check of the case's guard.

```pony
actor Main
  new create(env: Env) =>
    describe(env, (U32(1), "a"))

  fun describe(env: Env, x: ((U32, String) | (U32, Bool) | None)) =>
    match x
    | \likely\ (let n: U32, let s: String) => env.out.print(s)
    | \unlikely\ (let n: U32, let b: Bool) if b => env.out.print("true")
    else
      env.out.print("other")
    end
```

The compiler ignored both annotations in this program. It now applies them to each check of the pattern and to the result of the guard.
