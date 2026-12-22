## Fix rejection of valid generic calls that need a concrete type argument

When a type parameter's constraint has a constructor, its type argument has to be a concrete type. `ponyc` didn't take that into account when it inferred a type argument for a call to a generic method or to a generic type's constructor. It could choose a type that isn't concrete and then reject the call:

```pony
primitive P
  fun take_read[A: String #read](s: A): USize => s.size()

actor Main
  new create(env: Env) =>
    let r: String ref = String
    let u: (String ref | String val) = r
    P.take_read(u)
```

```
a constructable constraint can only be fulfilled by a concrete type argument
```

`String box` is concrete and accepts both a `String ref` and a `String val`, so `ponyc` now infers `String box`.

A call could also fail when the type parameter had a default type argument that the argument fits, and the argument was a consumed value whose type isn't concrete, such as a type parameter that can be `iso` or `trn`:

```pony
primitive P
  fun take[A: String #any = String val](s: A) => None

  fun forward[T: (String iso | String trn)](t: T) =>
    take(consume t)
```

`ponyc` inferred `T` for `A` instead of using the default. `T` isn't concrete, so the call was an error. `ponyc` now uses the default, `String val`.
