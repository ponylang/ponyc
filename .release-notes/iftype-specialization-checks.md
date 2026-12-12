## Fix checks that ignored `iftype` method specializations

Several checks that follow a call into the method it runs checked the method's default instead of the `iftype` specializations the call can run. Programs could break the rules those checks enforce, and some valid programs were rejected.

When a method's default was `\noalloc\`, `ponyc` didn't require its specializations to be `\noalloc\` too. A class providing a `\noalloc\` trait method could add an allocating specialization, and a `\noalloc\` method calling through the trait would run it:

```pony
trait val Worker
  fun \noalloc\ work[T: Any val](x: T): USize

primitive Impl is Worker
  fun work[T: Any val](x: T): USize iftype T <: U8 =>
    Array[U8](100).size()
  fun \noalloc\ work[T: Any val](x: T): USize =>
    0

primitive Caller
  fun \noalloc\ run(w: Worker): USize =>
    w.work[U8](1)
```

`ponyc` now rejects a specialization that isn't `\noalloc\` when its default is.

These checks now look at every specialization the call can run with its type arguments, and at the default method when the call can run it:

- A virtual call from a `\noalloc\` method. For a union receiver, `ponyc` checks the method of each member type.
- A `_final` method's check that it doesn't create actors or send messages.
- The check that a method doesn't read a field it has consumed before reassigning it.
- The check that `Main`'s `runtime_override_defaults` calls only functions on primitives. For a union receiver, `ponyc` checks the method of each member type.

So this `_final`, which sent a message through a specialization, no longer compiles:

```pony
actor Sink
  be got() => None

class C
  let _s: Sink = Sink
  fun ping[T: Any val]() iftype T <: U8 => _s.got()
  fun ping[T: Any val]() => None

actor D
  let _c: C = C
  fun _final() => _c.ping[U8]()
```

When a guard depends on a type parameter that is still open, such as generic code that calls `ping[X]()` with its own `X`, `ponyc` counts the specialization as one the call can run.

A `\noalloc\` method can now call a `\noalloc\` specialization when the call can't run a default that isn't `\noalloc\`. `ponyc` used to reject this program because the default isn't `\noalloc\`, although `work[U8]` never runs it:

```pony
trait val Worker
  fun \noalloc\ work[T: Any val](x: T): USize iftype T <: U8
  fun work[T: Any val](x: T): USize

primitive Caller
  fun \noalloc\ run_u8(w: Worker): USize =>
    w.work[U8](1)
```
