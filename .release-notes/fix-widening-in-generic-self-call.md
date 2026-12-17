## Fix type argument inference failing when a generic calls itself

When an argument's capability isn't allowed by a type parameter's constraint, the compiler infers a type argument with a capability that is. It didn't do this for some calls inside the generic being called:

```pony
class Pair[A, B: (A & Any #send)]
  new create(a: A, b: B) => None

  fun again(s: String ref) =>
    let u: (A | String tag) = s
    Pair(u, s)
```

The call to `Pair` was an error, because `B` was inferred as `String ref`, which isn't sendable. `B` is now inferred as `String tag`, as it already was for the same call in another class.
