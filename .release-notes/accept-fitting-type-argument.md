## Accept a type argument that fits because of another type parameter

The constraint of one type parameter can say what another one has to be. Here, `B` has to be a `Box[A]` and a `Box[U8]`, so `A` has to be a `U8`:

```pony
class Box[A]

class Counter[N: U8]

primitive P
  fun f[A: Any val, B: (Box[A] & Box[U8])](): Counter[A] =>
    Counter[A]
```

`ponyc` only looked at the constraint of `A`, and gave the error "type argument is outside its constraint". It compiles now.

`ponyc` also accepts a type argument in these cases:

- Two type parameters have to be the same. With `[Z: C #any, Y: Z]` and a class `C`, you can use `Z` where the constraint is `Y`, and the other way round.
- No type can be one of the members of a union. With `[Z: (C #any & (C ref | D val))]` and two classes `C` and `D`, `Z` has to be a `C ref`, because nothing is both a `C` and a `D`.
- A union in a constraint leaves a choice, and the type argument fits for each member that is left.
- The type argument is a union of type parameters that have to be the same. With `[A: C #read, B: A]` and a class `C`, `(A | B)` is one concrete type.

The constraints decide two more things now:

- A method with an `iftype` guard can match a method of a trait or an interface whose guard names another type parameter, if the two have to be the same.
- You don't have to write `recover` around a constructor call if the declared type is a viewpoint such as `D->C ref`, and the constraints make that a `val`.

In a lambda, an object literal or a partial application, `ponyc` only uses the constraints of the type parameters that it names.
