## Report an error if `ponyc` can't tell what a type argument is

If you leave out the type arguments of a call, `ponyc` works them out from the arguments. If a type parameter has a default, `ponyc` uses it when the arguments fit it, and the type of the arguments when they don't. For some types `ponyc` can't tell if an argument fits. One reason is a check that would never end, as with an interface that has a method that returns the same interface with a bigger type argument:

```pony
interface val Nested[T: Any #any]
  fun add(y: U8): Nested[Nested[T]]

primitive P
  fun wrap[X: Any val = (Nested[None] | String)](x: X): Array[X] => [x]

actor Main
  new create(env: Env) =>
    let a: Array[U8] = P.wrap(U8(1))
```

`U8` has an `add` that takes a `U8`, so it could be a `Nested[None]`. `ponyc` treated "can't tell" as "doesn't fit", ignored the default, and made `X` a `U8`. Now you get an error that shows the default and `U8`, and you have to write the type argument:

```pony
    let a: Array[U8] = P.wrap[U8](U8(1))
```

If the argument has a type that you can't write, such as an object literal, use an interface that it fits as the type argument.

`ponyc` also can't tell if an argument fits when it can't compare a method that has an `iftype` specialization with the method of an interface.

You also get an error if the type argument depends on whether a type is allowed by the type parameter's constraint, or on which one of two arguments has the more general type, and `ponyc` can't tell. If there are too many checks like that in one call, it's an error even if they don't change the type arguments.

A call on an intersection type has one more change. If `ponyc` couldn't tell whether the type arguments are valid for the method of one member, it ignored that member and called the method of the other one. This call used the `f` of `B`:

```pony
interface val A
  fun f[X: (Nested[None] | String)](x: X): None

interface val B
  fun f[X: Any val](x: X): None

primitive Q
  fun g(r: (A & B)) =>
    r.f[U8](1)
```

Now it's an error, even though the call writes its type argument. First assign the receiver to a variable with the type that you want:

```pony
primitive Q
  fun g(r: (A & B)) =>
    let b: B = r
    b.f[U8](1)
```
