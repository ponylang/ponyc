## Reject a default argument that can raise an error

A default argument can no longer raise an error. The compiler accepted a default argument such as `Q()?`. A call that left the argument out could then raise an error with no `?` on the call to show it, and the method that made the call had to be partial or handle the error. A partial application of such a method crashed the compiler:

```pony
primitive Q
  fun apply(): U8 ? => error

primitive P
  fun f(a: U8 = Q()?): U8 => a

actor Main
  new create(env: Env) =>
    let g = P~f()
    env.out.print(g().string())
```

The declaration of `f` is now a compile error: "a default argument can't raise an error". It is an error even when every call passes the argument. A default argument can still call a partial method when it handles the error itself.

Before:

```pony
primitive P
  fun f(a: U8 = Q()?): U8 => a
```

After:

```pony
primitive P
  fun f(a: U8 = try Q()? else 0 end): U8 => a
```

After you wrap the default argument in `try`, some callers no longer raise an error. A method that was partial only because of the default argument must drop its `?`. A `try` that had no other error must go. The compiler reports each one: "function signature is marked as partial but the function body cannot raise an error" or "try expression never results in an error". It does not report a method with a body in a trait or interface; that method can keep its `?`.

When no value makes sense as a fallback, remove the default argument. Each caller then passes the value and writes the `?` itself, for example `P.f(Q()?)`, and keeps its `?` or `try`.

A partial lambda, or an object literal with a partial method, is still a valid default argument. The error is raised when the lambda or method is called, not when the default argument is evaluated.
