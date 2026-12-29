## Fix wrong errors for code that a `\noalloc\` method doesn't run

In a `\noalloc\` method, an FFI call, a call of a bare lambda, and a virtual call to a method that isn't `\noalloc\` are errors. `ponyc` also reported them in the method's own default arguments, in an `ifdef` branch that the build doesn't take, in an `iftype` branch that the constraints rule out, and in an `until` condition that nothing reaches:

```pony
use @puts[I32](s: Pointer[U8] tag)

primitive Example
  fun \noalloc\ in_ifdef(): U8 =>
    ifdef debug then @puts("debug".cstring()) end
    1

  fun \noalloc\ in_iftype[A: U8](): U8 =>
    iftype A <: String then @puts("never".cstring()) end
    1

  fun \noalloc\ in_until(): U8 =>
    repeat
      return 1
    until
      @puts("never".cstring()) == 0
    end

  fun \noalloc\ in_default(x: I32 = @puts("default".cstring())): I32 =>
    x

actor Main
  new create(env: Env) =>
    Example.in_ifdef()
    Example.in_iftype[U8]()
    Example.in_until()
    Example.in_default(1)
```

This program now compiles in a release build. In a debug build, `in_ifdef` is still an error, because the FFI call runs there.

A default argument isn't part of the method that declares it. It runs as part of a call that leaves out the argument. So if a `\noalloc\` method calls `in_default` without an argument, a release build reports an error. A debug build doesn't.
