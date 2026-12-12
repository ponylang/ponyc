## Fix tuple intersections and garbage collection of tuples in unions and intersections

An intersection of a tuple with a type that isn't a tuple, such as `Any val`, was rejected as an invalid type when you wrote it in a type, even when every element of the tuple is compatible with the other type:

```pony
actor Main
  new create(env: Env) =>
    let t: (USize, USize) = (1, 2)
    let x: ((USize, USize) & Any val) = t
```

The compiler rejected the assignment with "Invalid type for field of assignment". A tuple has no capability of its own, so Pony now accepts the intersection when each element's capability is compatible with the other type's capability, and this program compiles. An intersection with an element that isn't compatible, such as `((String ref, USize) & Any val)`, is still an invalid type.

A value of such an intersection works like the tuple when you assign it, pass it, send it, or store it. You can match on it too, though a capture can't take a capability that the other type doesn't allow, such as `String ref` from `((String ref, USize) & Any box)`. You can't read its elements (`x._1`) or destructure it directly, and you can't assign an untyped tuple literal such as `(1, 2)` to it directly; go through the tuple type first.

The garbage collector didn't trace the objects in a value of an intersection with `Any tag` when the intersection's other member was a tuple that holds objects, as in a generic `(T & Any tag)` with `T` a tuple, or a union whose members have different capabilities, such as `((String ref | Array[U8] val) & Any tag)`. It could free those objects while the program still used them, and the program then read freed memory. A method call on a matched capture of such an intersection, such as `| let y: ((U8, U8) & Named val) => y.name()`, also crashed the compiler, and now compiles. The same happened when such an intersection was a member of a union, as in a generic `((T & Any tag) | None)`. These objects are now kept alive, both in an actor's own fields and when the value is sent to another actor.

A related problem didn't need an intersection. When a union held a tuple whose element type is a union with a tuple member or an interface, such as `(String val, USize) | None` or `Any val`, and the program assigned it a tuple whose element is a plain tuple, the garbage collector didn't trace the objects in that element:

```pony
let t: ((String val, USize), U32) = ((s, 1), 7)
let u: ((((String val, USize) | None), U32) | None) = t
```

The garbage collector could free `s` while `u` still held it. It now traces those objects.
