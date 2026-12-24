## Fix `--thin-lto` builds rejecting some `\noalloc\` calls on an intersection

A release build made with `--thin-lto` rejected some `\noalloc\` methods that call a method on an intersection, even though nothing in them allocates:

```pony
trait T
  fun \noalloc\ m(a: (U32, String)): None

interface I
  fun m(a: (U32, (String | None))): None

class C is T
  new create() => None
  fun \noalloc\ m(a: (U32, (String | None | Main))): None => None

class D is T
  new create() => None
  fun \noalloc\ m(a: (U32, (String | None | Main))): None => None

actor Main
  new create(env: Env) =>
    f(C)
    f(D)

  fun \noalloc\ f(x: (T & I)): None => x.m((1, "a"))
```

The error said `function 'Main_box_f_oo' is marked \noalloc\ but performs an indirect call (bare lambda)`, although the program has no bare lambda. It could happen when the methods in the intersection had different parameter or result types. This program now compiles.
