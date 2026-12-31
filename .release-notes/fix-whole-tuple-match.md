## Fix crashes when a `match` or `as` binds a whole tuple as another type

A tuple can match a type by its elements without being a subtype of it. If you captured such a tuple whole, `ponyc` could crash, or your program could crash or read a value that the garbage collector had freed. This program crashed:

```pony
actor Main
  new create(env: Env) =>
    let x: (((U8 | String), Bool) | F32) = (U8(7), true)
    env.out.print(f(x))

  fun f(x: (((U8 | String), Bool) | F32)): String =>
    match x
    | let p: ((U8, Bool) | F32) => "first"
    | (let s: String, let b: Bool) => "second, size " + s.size().string()
    end
```

It prints `first` now. A case takes a tuple if each element has the right type when the program runs, and you get a value of the type that you wrote. This works for a capture, for `let _: T`, for a value pattern whose `eq` takes the tuple as another type, and for `as`. It works inside a tuple pattern too, and in generic code.

A `match` or `as` with `Any`, or with another interface that has no methods, takes a tuple if each element is an `Any` when the program runs. If `NoSup` is a `\nosupertype\` class, a `((U64 | NoSup), Bool)` with a `U64` in it matches `let a: Any val`. One with a `NoSup` in it doesn't. Before, `ponyc` rejected that case with `this pattern can never match`.
