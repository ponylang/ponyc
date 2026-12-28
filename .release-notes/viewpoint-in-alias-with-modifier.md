## Fix a compiler crash on a viewpoint in an alias with a `!` or `^` in an `iftype` condition

The compiler crashed on an `iftype` condition that uses a type alias with a `!` or a `^` in it, if the type argument is a viewpoint of the type parameter that the condition is about:

```pony
type Al[X] is X!

class W[A: Any #read]
  fun f() => iftype A <: Al[A->A] then None end
```

The type on the right side of a condition can't be a viewpoint, so this isn't a valid program. You now get the error for that. The same goes for a condition on a method, and for such an alias in the constraint of a type parameter.
