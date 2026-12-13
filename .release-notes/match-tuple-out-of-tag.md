## Reject matching a tuple out of an `Any tag`

A `match` or `as` could extract the elements of a tuple held as an `Any tag`, or as another empty interface with a `tag` capability. A `tag` is opaque, so the garbage collector doesn't trace the tuple's elements through it, and the extracted elements could already be freed:

```pony
actor Holder
  var _saved: Any tag = None
  new create() =>
    _saved = (Foo, USize(1))
    extract()

  be extract() =>
    match _saved
    | (let f: Foo tag, _) => None // f could point at a freed Foo
    end
```

This is now a compile error. The same applies when the `Any tag` is inside a tuple or a union, such as a field of type `((Any tag, U32) | None)`, and to an empty interface whose capability can be `tag`, such as a type parameter constrained by `Any`, `Any #share` or `Any #alias`. Keep the tuple with a capability that can read it, such as `Any val`, if you need to match its elements later:

```pony
actor Holder
  var _saved: Any val = None
  new create() =>
    _saved = (recover val Foo end, USize(1))
    extract()

  be extract() =>
    match _saved
    | (let f: Foo val, _) => None
    end
```

A tuple pattern also can't match an intersection that includes `Any tag`, such as `((Foo tag, Foo tag) & Any tag)`, even though the tuple member could supply the elements.

Generic code that matches a tuple out of an unconstrained type parameter still compiles. When the type argument is an empty interface with a `tag` capability, such as `Any tag`, that case no longer matches at runtime.
