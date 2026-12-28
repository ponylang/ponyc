## Accept more programs with a union inside an `&` in a constraint

A constraint or an `iftype` condition can have a union inside an `&`, such as `((Circle | Square) & Round)`. If `Square` isn't `Round`, every type that meets this constraint is a `Circle`. `ponyc` didn't use that, and rejected valid programs. This one was an error and compiles now:

```pony
trait val Shape

trait val Round
  fun radius(): U64

class val Circle is (Shape & Round)
  new val create() => None
  fun radius(): U64 => 1

class val Square is Shape
  new val create() => None

primitive Show
  fun apply[T: Shape](x: T) =>
    iftype T <: ((Circle | Square) & Round) then
      let circle: Circle = x
    end

actor Main
  new create(env: Env) =>
    Show[Circle](Circle)
```

Some programs stop compiling, because `ponyc` rejects a check that can't fail. This is the same as for a type parameter with the constraint `Circle`. Leave out the `else` of a `match` whose cases take every possible type, and use the value directly instead of an `as` that always works. Such a `match` without an `else` doesn't have `None` in its type any more. With the types above:

Before:

```pony
primitive Radius
  fun by_match[T: ((Circle | Square) & Round)](x: T): U64 =>
    match x
    | let circle: Circle => circle.radius()
    else
      0
    end

  fun by_as[T: ((Circle | Square) & Round)](x: T): U64 =>
    try (x as Circle).radius() else 0 end
```

After:

```pony
primitive Radius
  fun by_match[T: ((Circle | Square) & Round)](x: T): U64 =>
    match x
    | let circle: Circle => circle.radius()
    end

  fun by_as[T: ((Circle | Square) & Round)](x: T): U64 =>
    let circle: Circle = x
    circle.radius()
```

An `iftype` specialization of a method is an error if an earlier one takes all of its types. Remove the later one.

Before:

```pony
class Report[T: Any val]
  fun kind(): String => "other"
  fun kind(): String iftype T <: Circle => "circle"
  fun kind(): String iftype T <: ((Circle | Square) & Round) => "round"
```

After:

```pony
class Report[T: Any val]
  fun kind(): String => "other"
  fun kind(): String iftype T <: Circle => "circle"
```

`ponyc` stops at a limit if a constraint or an `iftype` condition combines large unions in more than 1,024 possible ways. A method with `iftype` specializations that compiled before can then give the error "cannot decide whether a previous guard shadows this specialization". Use smaller unions.
