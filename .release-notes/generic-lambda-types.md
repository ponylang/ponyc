## Fix a crash with generic lambdas that leave out types

If you leave out a type in a lambda, it comes from the type that the lambda is used as. If that type's method has type parameters, and so does the lambda, `ponyc` crashed when you called the lambda:

```pony
interface val Same
  fun apply[A: Any val](a: A): A

actor Main
  new create(env: Env) =>
    let f: Same = {[B: Any val](b) => b }
    env.out.print(f[String]("hi"))
```

`b` got the type `A`, which belongs to the method of `Same`. Now it's a `B`, and the program prints `hi`. If you left out only the result, or only the type of the parameter, you got the error "function body isn't the result type". That works now too.

If a lambda is used as a union of interfaces, and one of them has a method with as many type parameters as the lambda, those with a different number no longer count. So `{(n) => n + 1 }` works for `(Same | {(U8): U8} val)`, where you had to write the types before.

If the numbers are different, the lambda no longer gets a type that uses the type parameters of the method. This compiled before if `Same` is an `interface ref`, and it's an error now:

```pony
let f: (Same | Any val) = {(b) => b } val
```

Write the types instead:

```pony
let f: (Same | Any val) = {(b: String): String => b } val
```

The lambda's type parameter also no longer gets the constraint of the method's. If both had the same name, this compiled before, and it's an error now, because `A` can be any `val` type in the lambda:

```pony
interface val Show
  fun apply[A: Stringable val](a: A): String

let f: Show = {[A: Any val](a) => a.string() }
```

Write the constraint in the lambda too:

```pony
let f: Show = {[A: Stringable val](a) => a.string() }
```
