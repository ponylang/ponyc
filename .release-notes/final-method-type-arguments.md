## Fix rejection of a `_final` that calls a generic method which can't send a message

A `_final` can't create an actor or send a message, and neither can the methods that it calls. For a generic method, `ponyc` checked the body without the type arguments of the call. So it rejected this program, although the method only creates an actor if `X` is an `A`:

```pony
actor A

primitive Maker
  fun make[X: Any #any]() =>
    iftype X <: A then A end

class C
  fun _final() =>
    Maker.make[U8]()
```

`ponyc` gave the error "_final cannot create actors or send messages". Now this program compiles.

`ponyc` could also crash on a `_final` that calls a method of a generic type. That happened if a type argument had a field with the name of a method that the code calls on it in a branch of an `iftype` that never runs.
