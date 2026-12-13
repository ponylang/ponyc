## Fix tuple intersections and garbage collection of values in unions and intersections

Pony rejected an intersection of a tuple with a type that isn't a tuple, such as `Any val`, as an invalid type, even when every element of the tuple is compatible with the other type:

```pony
actor Main
  new create(env: Env) =>
    let t: (USize, USize) = (1, 2)
    let x: ((USize, USize) & Any val) = t
```

The compiler rejected the assignment with "Invalid type for field of assignment". A tuple has no capability of its own, so Pony now accepts the intersection when each element's capability is compatible with the other type's capability, and this program compiles. An intersection with an element that isn't compatible, such as `((String ref, USize) & Any val)`, is still an invalid type.

A value of such an intersection works like the tuple when you assign it, pass it, send it, or store it. You can match on it too, though a capture can't take a capability that the other type doesn't allow, such as `String ref` from `((String ref, USize) & Any box)`. As with any intersection with `Any tag`, a match can't capture `((String val, USize) & Any tag)` out of a union. You can't read its elements (`x._1`) or destructure it directly, and you can't assign an untyped tuple literal such as `(1, 2)` to it directly; go through the tuple type first.

The garbage collector didn't trace some objects that a program could still reach through an intersection with `Any tag`. It missed them when the intersection's other member was a tuple that holds objects, as in a generic `(T & Any tag)` with `T` a tuple, or a union whose members have different capabilities, such as `((String ref | Array[U8] val) & Any tag)`. It also missed them when the intersection was inside a union or a tuple, as in a generic `((T & Any tag) | None)` or in `(((String iso & Any tag), U8) | None)`. It could free those objects while the program still used them, and the program then read freed memory. These objects are now kept alive, both in an actor's own fields and when the value is sent to another actor. A method call on a matched capture of an intersection with a tuple, such as `| let y: ((U8, U8) & Named val) => y.name()`, also crashed the compiler, and now compiles.

A related problem happened without an intersection. When a union held a tuple with an element whose type is an interface or trait, such as `Any val`, or a union with a tuple member, such as `((String val, USize) | None)`, and the program assigned it a tuple whose element is itself a tuple, the garbage collector didn't trace the objects in that element, in an actor's own fields or when the value was sent:

```pony
let t: ((String val, USize), U32) = ((s, 1), 7)
let u: ((((String val, USize) | None), U32) | None) = t
```

The garbage collector could free `s` while `u` still held it. The same happened when the element held a tuple boxed with another type, such as a union of tuples:

```pony
let p: ((String val, USize) | (String val, U8)) = (s, USize(1))
let t: (((String val, USize) | (String val, U8)), U32) = (p, 7)
let u: (((String val, (USize | U8)), U32) | None) = t
```

The garbage collector now traces those objects.

The garbage collector also crashed when a union held a tuple with a bare lambda, a struct or a `Pointer` in an element where another tuple member of the union has an object type or a different struct type, such as `((Any val, U32) | (@{(): None}, U32) | None)` or `((S ref, U32) | (T ref, U32) | None)` where `S` and `T` are structs. When such a union held an object in that element instead, such as a `(Foo ref, U32)` in `((S ref, U32) | (Foo ref, U32) | None)` where `Foo` is a class, the garbage collector read the object as the struct. It could then free objects that the program still used. The same happened in an element whose type is a union with a struct member, such as `(((S ref | Foo ref), U32) | None)`, and in a field of a union type with a struct member and members of different capabilities, such as `(S ref | Foo ref | String val | None)`. The garbage collector now reads each element as the type of the value it holds.
