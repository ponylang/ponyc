## Fix type aliases being rejected in the subject of an `iftype`

You couldn't use a type alias on the left side of `<:` in an `iftype` condition or guard, even when it stood for a type parameter. The compiler said that the subtype "must be a type parameter or a tuple of type parameters".

```pony
type Id[X] is X
type Pair[X, Y] is (X, Y)

primitive P
  fun one[A: Any val](a: A): String =>
    iftype Id[A] <: String val then a else "" end

  fun two[A: Any val, B: Any val](a: A, b: B): String =>
    iftype Pair[A, B] <: (String val, U8) then a else "" end

  fun guarded[A: Any val](a: A): String iftype Id[A] <: String val => a

  fun guarded[A: Any val](a: A): String => ""
```

All of these now compile. The aliases in a subject have to stand for a type parameter or a tuple of different type parameters. An alias can also add `!` or `^`. If that gives more than one of them, it's an error unless they're all `^`, so you can't use `Id[A!]^`.

This also fixes a valid `iftype` being rejected inside another one in an object literal or a lambda, when the outer one narrows the constraint of the inner one's type parameter. With `[A: Any #any, B: A]`, that's an `iftype` on `B` inside one on `A`.
