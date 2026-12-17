## Fix type argument inference for a call with an untyped bare lambda argument

When a parameter's type is a bare lambda type that names a type parameter, you couldn't pass it a bare lambda with an untyped parameter unless you wrote the type arguments:

```pony
primitive P
  fun apply[A](f: @{(A): A}, x: A): A => x

actor Main
  new create(env: Env) =>
    P(@{(y) => y}, U32(1))
```

This was an error, "a lambda parameter must specify a type or be inferable from context". The same call with a regular lambda, `{(y) => y}`, compiled. Both now compile: the compiler infers `A` from the other argument, and then the type of `y` from `A`.
