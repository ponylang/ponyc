## Fix value patterns in inherited methods that take more values than they should

When a class inherits a method from a trait, a value pattern in that method, such as `this`, tested for the type that the `eq` of the class takes. That can be more than the `eq` of the trait takes, and the body of the method is only checked with the `eq` of the trait. This program printed `same`:

```pony
trait Same
  fun matches(x: (U8 | String)): String =>
    match x
    | this => "same"
    else
      "different"
    end

  fun eq(that: U8): Bool

class Anything is Same
  fun eq(that: (U8 | String)): Bool => true

actor Main
  new create(env: Env) =>
    env.out.print(Anything.matches("text"))
```

It prints `different` now. The `match` only calls `eq` with values that the `eq` of the trait takes, and any other value goes to the next case. That's the same as for a pattern whose type is a type parameter.

There's an exception for a tuple whose type comes from a type argument or from the narrower result of a method. If that type isn't a subtype of the tuple that the `eq` of the trait takes, the pattern doesn't match, even when each element fits. For example, a `((U8 | None), Bool)` that holds `(1, true)` doesn't match when the `eq` of the trait takes a `(U8, Bool)`.
