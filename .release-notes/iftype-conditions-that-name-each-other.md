## Fix valid `iftype` conditions on type parameters that name each other being rejected

`ponyc` rejected an `iftype` condition or guard if its right side had a type parameter whose constraint names the one that the condition tests:

```pony
primitive P
  fun f[A: Any val, B: (A | None)](a: A): (B | None) =>
    iftype A <: B then a else None end
```

The error was "type parameter constraint has no valid capability". The program compiles now.

Two parts of one condition can also name each other's type parameter now:

```pony
primitive P
  fun same[A: Any val, B: Any val](): Bool =>
    iftype (A, B) <: (B, A) then true else false end
```

If such a condition has more on its right side, as in `iftype (A, B) <: ((B & Stringable val), A)`, you may only be able to call `string` on an `A`. Assign the `B` to a variable of type `A` first then.

A condition whose right side names its own type parameter outside of a type argument, such as `iftype A <: (A | None)`, is still an error.
