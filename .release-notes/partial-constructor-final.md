## Don't run `_final` on an object whose partial constructor failed

When a partial constructor raised an error, Pony still ran the object's `_final`, and the `_final` of each of its `embed` fields. Those finalisers could read fields that the constructor never set:

```pony
use @malloc[Pointer[U8]](size: USize)
use @free[None](ptr: Pointer[U8] tag)

class Buffer
  let _ptr: Pointer[U8]
  new create(size: USize) ? =>
    if size == 0 then error end
    _ptr = @malloc(size)
  fun _final() => @free(_ptr)

actor Main
  new create(env: Env) =>
    try Buffer(0)? end
```

Here `Buffer._final` passed an unset pointer to `free`.

Now, if a partial constructor raises an error, `_final` doesn't run on the object or on its `embed` fields. This is also true when the constructor set every field, or stored `this` somewhere, before it raised.

So `_final` is no longer a cleanup path for a constructor that raises an error. Before the constructor raises, release anything it acquired, such as a file descriptor:

```pony
use @open[I32](path: Pointer[U8] tag, flags: I32)
use @close[I32](fd: I32)

class Handle
  let _fd: I32
  new create(path: String, ok: Bool) ? =>
    _fd = @open(path.cstring(), 0)
    if _fd == -1 then error end
    if not ok then
      @close(_fd)
      error
    end
  fun _final() => @close(_fd)

actor Main
  new create(env: Env) =>
    try Handle("/dev/null", false)? end
```

 An `embed` field that the constructor built before it raised doesn't run its `_final` either, so it can't release what it holds. Make it a `let` field if its `_final` must run.
