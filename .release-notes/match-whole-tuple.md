## Fix `match` and `as` reading a tuple with the wrong layout

If you matched a whole tuple through a type alias or a type parameter, you could get garbage or a crash. It happened when the tuple's elements didn't have the same types as the ones in the pattern. This program crashed:

```pony
type X is (Any val, Any val)

actor Main
  new create(env: Env) =>
    let x: (X | None) = (U8(109), U8(110))
    match x
    | let v: X => env.out.print(try (v._2 as U8).string() else "not a U8" end)
    end
```

It prints 110 now. The same goes for `x as X`, and for a value in a pattern whose `eq` takes an `X`.

Taking a tuple such as `X` out of a union can box its elements, because an `Any val` can hold a number. So you can't do that in a `\noalloc\` method anymore. If no element has a type such as `Any val` or `(U8 | None)`, which can hold a number or a tuple, it still works there.
