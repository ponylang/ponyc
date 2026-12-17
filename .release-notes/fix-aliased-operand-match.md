## Fix matching a type parameter's alias as the type parameter

The compiler accepted a match or `as` that turned a value of a type parameter's alias type, such as `T!`, into a `T`. That is unsafe: with `T` bound to `A iso`, `T!` is `A tag`, so the value can be an `A val`, and the match would give an `A iso` for it. The compiler accepted this program:

```pony
class A
  var v: U64 = 0
  fun ref set(n: U64) => v = n

primitive P
  fun unalias[T: A #send](x: (T! | None)): T ? =>
    consume x as T

actor Main
  new create(env: Env) =>
    let a: A val = recover val A end
    try
      P.unalias[A iso](a)?.set(42)
    end
```

The compiler now rejects this match with "this capture violates capabilities". To get a `T`, match a value of type `T` that you consume, or match the alias as `T!`.
