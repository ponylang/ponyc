## Reject generic match patterns that can be `iso^` or `trn^`

The compiler accepted a `match` capture such as `let y: T^` when `T` is a type parameter that can be `iso` or `trn`, such as `T: Inner #send`. For a type argument that makes the capture `iso^` or `trn^`, such as `Inner iso`, the case never matched, so an exhaustive `match` crashed at run time:

```pony
class Inner

actor Main
  fun f[T: Inner #send](x: T): String =>
    match consume x
    | let y: T^ => "matched"
    end

  new create(env: Env) =>
    let i: Inner iso = recover Inner end
    env.out.print(f[Inner iso](consume i))
```

Now the compiler rejects the capture with `this pattern can never match`, as it already rejected `let y: Inner iso^`. It rejects the capture in the generic function itself, so the program no longer compiles even if it uses only type arguments such as `Inner val`, which worked before. Capture the value without the `^`, as `let y: T`:

```pony
  fun f[T: Inner #send](x: T): String =>
    match consume x
    | let y: T => "matched"
    end
```

A value pattern whose `eq` method takes a `^` type parameter that can be `iso` or `trn`, such as `fun eq(that: A^): Bool` for `A: Inner #send`, had a related bug. When `A` was `Inner iso`, the case never matched, and the `match` took its `else` branch. Now the compiler rejects that pattern with the same error. Declare the parameter without the `^`, as `fun eq(that: A): Bool`.
