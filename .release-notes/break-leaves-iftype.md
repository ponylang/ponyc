## Check a `break` value with the type it has outside of the `iftype` it leaves

Inside an `iftype`, a value can have a narrower type than outside of it. When a `break` took such a value out of the `iftype`, `ponyc` checked it with the type from inside. It now uses the type that the value has outside, as it does when the `iftype` is inside an `if`. Some programs that compiled before are now errors:

```pony
trait val Bar
  fun bar(): Bool

primitive P
  fun f[A: Any val](a: A, b: A, c: Bool): A =>
    while c do
      iftype A <: Bar then break a else break b end
    else
      b
    end
```

Outside of the `iftype`, the type of the first `break` value is `Bar`, and a `Bar` isn't an `A`. The error is "function body isn't the result type".

If each branch has a `break`, give the `iftype` its own `let` with a declared type, and use that for the `break`:

```pony
    while c do
      let value: A = iftype A <: Bar then a else b end
      break value
    else
      b
    end
```

If the `break` only runs under a condition, assign the value to a `var` that you declare before the loop, and use a `break` without a value:

```pony
  // Before
  fun find[A: Any val](xs: Array[A], z: A): A =>
    for x in xs.values() do
      iftype A <: Bar then if x.bar() then break x end end
      z
    else
      z
    end

  // After
  fun find[A: Any val](xs: Array[A], z: A): A =>
    var result: A = z
    for x in xs.values() do
      iftype A <: Bar then if x.bar() then result = x; break end end
    end
    result
```

If the loop's value is the method's result, as it is here, you can also change `break x` to `return x`. A `return` value is checked with the type from inside the `iftype`.

Some programs that were errors before now compile. In this one, `Box[A]` has a different type inside the `iftype`, so `ponyc` didn't recover the constructor call after the first `break`:

```pony
class Key

class Box[A]

primitive P
  fun f[A: Key #read](c: Bool): Box[A] val =>
    while c do
      iftype A <: Key box then break Box[A] else break Box[A] end
    else
      Box[A]
    end
```
