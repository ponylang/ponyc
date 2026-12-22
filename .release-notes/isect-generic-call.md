## Fix generic calls on intersections failing because of code that never runs

In a generic call on an intersection, such as `(T1 & T2)`, only one of the types needs a method that accepts the type argument. When another of the types had a method that doesn't accept it, `ponyc` could crash, or reject the program because of code that never runs with that type argument. This happened when that other method had a default body, or when the program used a class that implements only that other type.

```pony
interface val Named
  fun name(): String

trait val TakesNamed
  fun describe[A: Named](a: A): String

trait val TakesAny
  fun describe[A: Any val](a: A): String

class val OnlyNamed is TakesNamed
  fun describe[A: Named](a: A): String => a.name()

class val Both is (TakesNamed & TakesAny)
  fun describe[A: Any val](a: A): String => "both"

actor Main
  new create(env: Env) =>
    let only: TakesNamed = OnlyNamed
    let both: (TakesAny & TakesNamed) = Both
    env.out.print(both.describe[U8](1))
```

`ponyc` rejected this program with "can't find a compatible 'name' method on type 'U8 ref'". It now compiles and prints `both`.

Some calls like this one can still fail. The cases we know of are:

- The type argument, or the constraint that it doesn't meet, has an `iso` or a `trn` in its own type arguments, such as `Array[String iso]`.
- The type argument, or the constraint that it doesn't meet, uses a recursive type alias.
- The constraint that the type argument doesn't meet uses `this->`.
- Only the capability of the type argument is wrong, such as `Array[U8] tag` for the constraint `Array[U8] #read`.
