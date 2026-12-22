## Fix compiler crashes when using a tuple as an interface

`ponyc` stopped with an internal failure when you read a tuple from a field and used it as an interface, if the receiver wasn't `ref`:

```pony
class Pair
  let _pair: (Array[U8] ref, U8) = ([1], 2)

  fun apply(): Any box =>
    _pair
```

It crashed, or stopped with the same internal failure, when you consumed a tuple to a different capability and used it as an interface:

```pony
actor Main
  new create(env: Env) =>
    let x: (I64, U8) = (5, 5)
    let y: Any box = consume box x
```

Two other uses of a tuple as an interface failed the same way: the old value of a tuple field that you assign to through an `iso` or `trn` receiver, and, inside a `recover` expression, a tuple parameter that isn't sendable. All of these now compile.
