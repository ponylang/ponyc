## Make an `else` that a `repeat` loop can never run an error

The `else` of a `repeat` loop runs only after a `continue`, or a `break` without a value, that can run in the loop's body or condition. Without one, a written `else` never runs, but the compiler accepted it. It even used the type of its value for the loop's type. That `else` is now the error "unreachable code":

```pony
actor Main
  new create(env: Env) =>
    let n: (U32 | String) =
      repeat U32(1) until true else "never" end
    env.out.print(n.string())
```

Leave out the `else`. The loop then has only the type of its body:

```pony
actor Main
  new create(env: Env) =>
    let n: U32 = repeat U32(1) until true end
    env.out.print(n.string())
```

If you want a value for a loop that ends early, give the `break` a value.

An `until` condition that never runs, because the body always leaves the loop, is still allowed. An error or a send in it no longer counts for the code around the loop. If it was the only thing that could raise an error, the compiler now tells you that a `try` around the loop "never results in an error", or that the method "is marked as partial but the function body cannot raise an error":

```pony
actor Main
  new create(env: Env) =>
    try
      repeat
        env.out.print("once")
        return
      until check()? end
    end

  fun check(): Bool ? => error
```

Remove the `try` or the `?`. The other way around, a method with such a loop no longer needs a `?`.

The compiler also no longer reports a variable that is consumed or not assigned in a condition that never runs. This program was rejected with "can't use a consumed local or field in an expression", and compiles now:

```pony
actor Main
  new create(env: Env) =>
    let s: String iso = "once".clone()
    repeat
      env.out.print(consume s)
      return
    until s.size() > 10 end
```
