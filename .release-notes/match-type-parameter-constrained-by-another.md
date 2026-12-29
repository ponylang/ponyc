## Fix the check of a match on a type parameter with another type parameter in its constraint

`ponyc` compiled some unsafe matches on a type parameter whose constraint names another type parameter. This one compiled:

```pony
interface Named
  fun name(): String

primitive P
  fun f[X: Named #read, A: (X | None)](x: X) =>
    match x
    | let y: A => None
    end
```

If a `Dog` is a `Named`, `X` can be `(Dog ref | Dog val)` and `A` can be `Dog ref`. Then `x` can hold a `Dog val`, which isn't an `A`, and a match can't tell the two apart when the program runs. It's an error now, as it already was with `A: X`. To compile it, match an `X` as an `X` with `let y: X`, or give `X` a constraint with only one capability, such as `Named val`.

Some safe matches were errors, and compile now:

```pony
class Cat
class Dog

primitive P
  fun f[X: Dog #any, Y: (X | Cat val), A: Y](x: Y) =>
    match consume x
    | let y: A => None
    end
```

`X` can only be one type here, so a `Dog` in `x` always has the same capability as a `Dog` in `A`.
