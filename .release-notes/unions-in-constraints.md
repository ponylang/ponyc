## Fix valid programs rejected because of unions in constraints

`ponyc` rejected some valid programs with a union in the constraint of a type parameter. The ones below now compile.

The constraint of a type parameter can name a second type parameter, and the constraint of the second one can be a union. Here, `A` can only be a `Circle`, because a `Square` isn't `Round`:

```pony
trait val Shape
trait val Round

class val Circle is (Shape & Round)
  new val create() => None

class val Square is Shape
  new val create() => None

primitive Show
  fun apply[S: (Circle | Square), A: (S & Round)](a: A): Circle => a

actor Main
  new create(env: Env) =>
    Show[Circle, Circle](Circle)
```

This works where you assign a value, pass it as an argument, return it or put it in an array. `Round` has to be a trait or another concrete type; an interface doesn't rule out a class in the constraint of another type parameter. `ponyc` still rejects a program like this if the constraints of the type parameters in an `&` have more than 64 types, if the `&` itself has more than 256 types, or if the unions in the `&` and in those constraints together give more than 128 combinations.

In the same places, if a constraint has an `&` inside a union, a value now has only the capabilities that all members of the `&` allow. With `[A: ((Shape #any & Any val) | Round ref)]`, you can use an `A` as a `(Shape val | Round ref)`. This doesn't apply if the type argument can be a tuple, because the elements of a tuple can have different capabilities. It also doesn't apply to an alias of more than 256 types.

Nothing else uses these rules yet. A type argument or an override that needs one of them is still an error, and `ponyc` doesn't apply them to `match` cases.
