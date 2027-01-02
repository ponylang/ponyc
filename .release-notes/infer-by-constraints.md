## Infer a type argument that fits because of another type parameter

The constraint of one type parameter can say what another one has to be. Here, `B` has to be a `Box[D]` and a `Box[C val]`, so `D` has to be a `C val`, and you can send it:

```pony
class C

class Box[T]

primitive P
  fun id[X: Any #send](x: X): X^ => consume x

  fun f[D: C #read, B: (Box[D] & Box[C val])](d: D): D =>
    id(d)
```

`ponyc` only looked at the constraint of `D`, which also allows a `ref` and a `box`. So it inferred another type argument for `X`, and this was an error unless you wrote `id[D](d)`. It compiles now.

It's the same for a default type argument. `ponyc` uses the default if the arguments fit it, and the constraints of other type parameters now count for that.

This can change a program that already compiled, because a call can get another type argument. With the `id` and `f` from above, `id(d)` used `C tag` for `X` if nothing needed the result to be a `D`:

```pony
class Inv[T]

primitive Q
  fun wrap[X: Any #send](x: X): Inv[X] =>
    Inv[X]

  fun g[D: C #read, B: (Box[D] & Box[C val])](d: D): Inv[C tag] =>
    wrap(d)
```

Now `wrap(d)` is an `Inv[D]`, so `g` is an error. Write the type argument if you need the other one:

```pony
  fun g[D: C #read, B: (Box[D] & Box[C val])](d: D): Inv[C tag] =>
    wrap[C tag](d)
```

It's also an error now if a lambda, an object literal or a partial application captures the result, and nothing in it names `B`. It doesn't know then that `D` is a `C val`, so it can't have an `Inv[D]` from `wrap(d)`. Write `wrap[C tag](d)` there too. And a call on a union can need the type argument, if its members now get different ones.

The arguments of a partial application still give the same type arguments as before. `P~id(d)` uses `C tag`.
