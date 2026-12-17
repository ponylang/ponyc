## Fix type argument inference for a call with an untyped lambda as a `break` value

When an argument of a generic call is a loop, the value of a `break` in the loop can be a lambda with an untyped parameter. The compiler reported an error for some of these calls:

```pony
primitive P
  fun apply[A](f: {(A): A}, x: A): A => x

actor Main
  new create(env: Env) =>
    var c: Bool = true
    P(
      while c do
        break {(y) => y}
      else
        {(y: U32): U32 => y}
      end,
      U32(1))
```

The error was "a lambda parameter must specify a type or be inferable from context". The same lambda as the value of the loop's body compiled. The call now compiles: the compiler infers `A` from the other argument first, and then the type of `y` from `A`.

A lambda with an untyped parameter, or an array literal with no element type, doesn't give a type argument. As the value of a `break` it could, and that was a mistake. Some calls that relied on it are now errors, "could not infer the type arguments". The same values outside a `break` were already errors. Give the value a type, or write the type arguments:

```pony
primitive Q
  fun apply[A](a: A) => None
```

Before:

```pony
Q(while c do break [U32(1)] else Array[U32] end)
```

After:

```pony
Q(while c do break [as U32: 1] else Array[U32] end)
```
