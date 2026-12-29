## Fix valid programs rejected because of an `iftype` method that is never chosen

A method with an `iftype` condition is never chosen if no type meets the condition. The condition of the second `find` here needs an `Empty` that has an `item` method, and there is none:

```pony
interface Has[X: Any val]
  fun item(): X

class val Empty

interface val Lookup
  fun find[A: Any val, B: Any val](): (B | None)
  fun find[A: Any val, B: Any val](): B iftype A <: Empty val and A <: Has[B] val

primitive Never
  fun find[A: Any val, B: Any val](): (B | None) => None

actor Main
  new create(env: Env) =>
    let l: Lookup = Never
```

`ponyc` didn't see that if the interface or the class had a type parameter in it, like the `B` in `Has[B]`. So it rejected this program, although a `Never` is a `Lookup`. It compiles now.

If a constraint fits no type at all, like `(Empty val & Has[B] val)`, `ponyc` can now reject a class that uses the type parameter with an `iftype` method. No program could use such a class.

`ponyc` can also report more specializations that never run. With the program above, a method with the condition `iftype A <: Lookup` and then one with `iftype A <: Never` is an error, because the first one already covers a `Never`. Remove the second one.
