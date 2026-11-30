## Fix compiler crash when `runtime_override_defaults` calls a primitive function that uses private code

The `runtime_override_defaults` method of the `Main` actor can call functions on primitives. The compiler crashed with a segmentation fault when such a function, in another package, used a private type, a private method, or a private constructor from its own package. For example, `F64.sqrt` calls a private constructor in the builtin package, so the compiler crashed on this program:

```pony
actor Main
  new create(env: Env) => None

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    F64(4).sqrt()
```

The program now compiles. Some builtin number methods, such as `divc` and `string()`, crashed the compiler the same way. They no longer crash it, but the compiler still rejects them with "the runtime_override_defaults method of the Main actor can only call functions on primitives". `divc` calls builtin code that uses methods on a type parameter, and `string()` creates a `String`, which is a class.
