## Fix crash or wrong result when calling a bare function through a trait

A class can override a trait's bare function with one that accepts a wider parameter type. When the trait's parameter was a number, a `Bool` or a tuple and the override's was a type such as `Any val` or `(U8 | None)`, calling the function through the trait, or passing it to C with `addressof`, could make the compiler crash or fail with a "Module verification failed" error:

```pony
trait T
  fun @f(x: U8): U64

class C is T
  fun @f(x: Any val): U64 =>
    match x
    | let u: U8 => u.u64() + 100
    else 0
    end

actor Main
  new create(env: Env) =>
    let t: T val = C
    env.out.print(t.f(42).string())
```

The same could happen when a function had two or more parameters and the override returned a narrower type, such as `U64` where the trait returns `Any val`.

An override can also return `None` where the trait's bare function returns a wider type, such as `(U64 | None)` or `Any val`. Such a program compiled, but the caller could get a garbage value instead of `None`. This one printed `0`:

```pony
trait T
  fun @f(): (U64 | None)

class C is T
  fun @f(): None => None

actor Main
  new create(env: Env) =>
    let t: T val = C
    match t.f()
    | None => env.out.print("none")
    | let u: U64 => env.out.print(u.string())
    end
```

Both programs now give the right result: the first prints `142` and the second prints `none`. Calls through interfaces, unions and intersections, and functions passed to C with `addressof`, are fixed too.
