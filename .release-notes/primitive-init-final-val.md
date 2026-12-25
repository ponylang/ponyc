## Fix the capability of `this->` in the `_init` and the `_final` of a primitive

The runtime called the `_init` and the `_final` of a primitive with a `box` receiver, so `this->` was `box` in them. It should be `val`, as it is when you call a method directly on the primitive, such as `P.f()`. An `iftype` on `this->` could choose the wrong branch. This program printed "not val":

```pony
use @printf[I32](fmt: Pointer[U8] tag, ...)

class Holder

primitive Which
  fun apply[A: Any #any]() =>
    iftype A <: Any val then
      @printf("val\n".cstring())
    else
      @printf("not val\n".cstring())
    end

primitive P
  fun _init() => Which[this->Holder ref]()

actor Main
  new create(env: Env) => None
```

Now `this->` is `val` there, and the program prints "val". `ponyc` now also checks the `_final` of a primitive for that. If the code that runs for a `val` isn't valid, for example because it allocates in a method with `\noalloc\`, you get an error now. Nothing changes for the `_final` of a class or an actor.
