## Fix intersections of a tuple with a type that isn't a tuple

An intersection of a tuple with a type that isn't a tuple, such as `Any val`, was always rejected as an invalid type, even when every element of the tuple is compatible with the other type:

```pony
actor Main
  new create(env: Env) =>
    let t: (USize, USize) = (1, 2)
    let x: ((USize, USize) & Any val) = t
```

The compiler rejected the assignment with "Invalid type for field of assignment". A tuple has no capability of its own, so Pony now accepts the intersection when every element of the tuple can have the other type's capability, and this program compiles. An intersection with an element that isn't compatible, such as `((String ref, USize) & Any val)`, is still an invalid type.

A value of such an intersection works like the tuple when you assign it, pass it, store it, or match on it. You can't read its elements (`x._1`) or destructure it directly, and you can't assign an untyped tuple literal such as `(1, 2)` to it directly; go through the tuple type first.

A generic type that is an intersection with `Any tag`, such as `(T & Any tag)` with `T` a tuple that holds objects, didn't keep those objects alive. The garbage collector could free them while the program still used them, and the program then read freed memory. They are now kept alive.
