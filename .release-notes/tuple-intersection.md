## Fix intersections of a tuple with a type that isn't a tuple

An intersection of a tuple with a type that isn't a tuple, such as `Any val`, was always rejected as an invalid type, even when every element of the tuple is compatible with the other type:

```pony
actor Main
  new create(env: Env) =>
    let t: (USize, USize) = (1, 2)
    let x: ((USize, USize) & Any val) = t
```

The compiler rejected the assignment with "Invalid type for field of assignment". A tuple has no capability of its own, so it is now compatible with a type that isn't a tuple when each of its elements is, and this program compiles. An intersection with an element that isn't compatible, such as `((String ref, USize) & Any val)`, is still an invalid type.

A value of such an intersection works like the tuple when you assign it, pass it, store it, or match on it. You can't read its elements (`x._1`) or destructure it directly; assign it to the tuple type first.
