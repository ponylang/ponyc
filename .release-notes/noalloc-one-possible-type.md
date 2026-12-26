## Fix the check of `\noalloc\` calls if a constraint leaves only one type

If the constraint of a type parameter has unions in an intersection, it can rule out some of the types in them. `ponyc` didn't always notice when only one concrete type was left.

A debug build accepted this call, although `A` can only be an `Act`, and a `\noalloc\` method can't call a behaviour. A release build failed in the linker, without the location of the call:

```pony
actor Act
  be name() => None

class Slow
  fun tag name() => None

primitive Caller
  fun \noalloc\ run[A: ((Slow tag | Act) & Act)](a: A) => a.name()
```

It's now an error at the call in both builds.

Other valid calls were rejected. In this example, `A` can only be a `Slow`, so the call is as good as one with the constraint `A: Slow tag`:

```pony
class Slower
  fun tag name() => None

class Third
  fun tag name() => None

primitive Caller
  fun \noalloc\ run[A: ((Slow tag | Slower tag) & (Slow tag | Third tag))](a: A) =>
    a.name()
```

This compiles now. So does a call on a value that is one class with different capabilities, such as a `(Slow val | Slow ref)`.
