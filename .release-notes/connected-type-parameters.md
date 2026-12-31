## Accept a value that fits because of another type parameter

The constraint of one type parameter can say what another one has to be. In the branch of this `iftype`, `B` is both a `Box[A]` and a `Box[U8]`, so `A` is `U8`:

```pony
class Box[A]

primitive P
  fun f[A: Any val, B: Box[A]](a: A): U8 =>
    iftype B <: Box[U8] then
      a
    else
      0
    end
```

`ponyc` only looked at the constraint of `A`, and gave the error "function body isn't the result type". It compiles now. The same is true for an assignment, an argument, a `return`, a default argument, an element of an array, and an argument of an FFI function or a partial application.

This works because `Box` is a class. With a trait or an interface in its place, a type can be both, so `A` can be another type.

`ponyc` also uses the constraint of a type parameter that has to be the same as another one. With `[A: Any val, K: U8, B: (Box[A] & Box[K])]`, an `A` is a `U8`. With `[Z: C #read, Y: Z]`, `Y` has to be the same as `Z`, so a `Get[Z]` is a `Get[Y]` for an interface `Get` with a method that returns its type parameter.

If no type argument fits, there is never a value of that type, so it fits everywhere. `ponyc` accepts code like this now too:

```pony
primitive P
  fun f[A: String](a: A) =>
    iftype A <: U8 then
      let b: Bool = a
    end
```

An `iftype` compares capabilities exactly, so the same goes for an `A: String ref` with `iftype A <: String box`. That branch never runs, and `ponyc` no longer reports an assignment of an `A` in it.

This is only about where a value can go. These are still errors, although the types would allow them:

- You can't call a method of `U8` on `a`. If `A` has to be a tuple, you can't take it apart with an assignment or `_1`. Assign it to a variable of the type that it has to be first.
- In a lambda or an object literal, `a` isn't a `U8` because of an `iftype` around the literal, or because of a type parameter that the literal doesn't name. Assign it to a `U8` outside the literal first.
- If the argument of a partial application is an `iftype`, its branches don't use this. Assign the `iftype` to a variable first.
- You can't use `A` as the type argument for a type parameter that has to be a `U8`.
- A new object doesn't become an `iso` or a `val` because the type parameter has to be one, unless the constraint of the type parameter names the class of the object. Write a `recover`.
- `ponyc` doesn't combine the capabilities of two type parameters that have to be the same. With `[A: C #any, K: Any val, B: (Box[A] & Box[K])]`, an `A` isn't a `C val`.
- `ponyc` doesn't find what a type parameter has to be if it takes a union to say so, such as `((Box[A] & Box[U8]) | (Pair[A] & Pair[U8]))`.

If `ponyc` can't tell whether any type argument fits, a value that needs that is an error, and the error says so.
