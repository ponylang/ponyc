## Fix the check of a match on a type parameter with an `&` and unions in its constraint

`ponyc` checked each side of an `&` alone when a `match` or an `as` had a type parameter with an `&` and a union in its constraint. So some safe matches were errors, and some unsafe ones compiled.

This safe match was an error with "this capture violates capabilities":

```pony
interface Named
  fun name(): String

class Dog is Named
  fun name(): String => "dog"

primitive P
  fun f[A: (Dog #any & (Dog trn | Any val))](x: Named trn) =>
    match consume x
    | let y: A => None
    end
```

`Dog #any` allows a `Dog iso`, and a `Named trn` can't be matched as one. But `A` can't be a `Dog iso`, because the union doesn't allow it. This program compiles now.

An unsafe match could compile if its pattern had a viewpoint. This one compiled, although `A` can be a `Dog iso`:

```pony
primitive P
  fun f[A: ((Dog #any | Named #share) & (Dog #any | Named box))](x: Named trn) =>
    match consume x
    | let y: iso->A => None
    end
```

It's an error now. To compile it, match a type that a `Named trn` can be matched as, such as `let y: Dog val`.

A few safe matches are errors now too. They match an `X!`, where `X` is a type parameter that can be a union. For example, with `[X: Named #read, A: (X & (X | Any #share))]`, an `X!` could be matched as an `A`. `ponyc` can't tell that from the unsafe match of an `X`.
