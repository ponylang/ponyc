## Accept a tuple as the condition for a single type parameter

You can use a tuple on the right side of an `iftype` if the left side is a tuple with the same number of type parameters, as in `iftype (A, B) <: (U8, U8)`. If the left side was a single type parameter, `ponyc` gave you the error "constraint contains a tuple". You also got it for a tuple in the tuple, as in `iftype (A, B) <: ((U8, U8), U8)`. Now this program compiles and prints `3`:

```pony
primitive Sum
  fun apply[A](a: A): U8 =>
    iftype A <: (U8, U8) then
      (let x, let y) = consume a
      x + y
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(Sum[(U8, U8)]((1, 2)).string())
```

In the `then` branch, `a._1` works too, and you can pass the value to a method that takes a `(U8, U8)`. The tuple can also be an alias or an element of another tuple. If the value can also be something other than a tuple, as in `iftype A <: ((U8, U8) | None)`, use a `match` on it first. All of this works for the condition of a method as well, as in `fun f[A](a: A): U8 iftype A <: (U8, U8)`.

Two things don't work yet. You can't use a tuple such as `(U8(1), U8(2))` as an `A` in that branch. And if you match on the value, a number in a pattern needs a type, so write `(_, U8(7))` and not `(_, 7)`.

A tuple still can't be the constraint of a type parameter, as in `[A: (U8, U8)]`.
