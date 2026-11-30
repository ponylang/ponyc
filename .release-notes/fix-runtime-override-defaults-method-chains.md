## Fix `runtime_override_defaults` accepting calls to non-primitives through method chains

The `runtime_override_defaults` method of the `Main` actor may only call functions on primitives. The compiler didn't apply that rule to method chains (`x.>f()`). It accepted a chained call on a variable or parameter whose type is a class or an actor. It also didn't check the body of a primitive function called through a chain. Both gaps applied in `runtime_override_defaults` and in every primitive function it calls, directly or through other calls. A program that created an actor inside a primitive function called through a chain compiled and then segfaulted when it started. For example, the compiler accepted this program even though `P.f` calls a method on a class:

```pony
class Foo
  new create() => None
  fun get(): U32 => 4

primitive P
  fun f(): U32 => Foo.get()

actor Main
  new create(env: Env) => None
  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    P.>f()
```

The compiler now rejects it with "the runtime_override_defaults method of the Main actor can only call functions on primitives". A chained call is now checked the same way as the same call written with `.` instead of `.>`. Method chains on primitives still compile.
