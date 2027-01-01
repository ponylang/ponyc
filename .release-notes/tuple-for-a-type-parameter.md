## Accept a tuple for a type parameter whose type argument is a tuple

If the type argument of a trait or an interface was a tuple, `ponyc` could reject a class that has the right methods. This program gave you the error "the type parameter has no lower bounds":

```pony
interface val Taker[X]
  fun take[Y: X](y: X): String

class val TakesAny[X]
  new val create() => None
  fun take[Y: X](y: Y): String => "taken"

actor Main
  new create(env: Env) =>
    let t: Taker[(U8, U8)] = TakesAny[(U8, U8)]
    env.out.print(t.take[(U8, U8)]((1, 2)))
```

With `U8` in place of `(U8, U8)`, it compiled. Now it compiles with the tuple too. A `match` on such an object, which was an error before, also works.
